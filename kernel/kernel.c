#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MULTIBOOT2_BOOT_MAGIC 0x36d76289u
#define COM1 0x3f8u
#define PIT_HZ 100u
#define TASK_COUNT 3u
#define TASK_STACK_SIZE 16384u

#define SYS_WRITE 1u
#define SYS_GETPID 2u
#define SYS_YIELD 3u

#define VFS_DIRECTORY 1u
#define VFS_FILE 2u

typedef struct __attribute__((packed)) {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t attributes;
    uint16_t offset_middle;
    uint32_t offset_high;
    uint32_t reserved;
} idt_gate_t;

typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint64_t base;
} idt_register_t;

typedef struct vfs_node {
    const char *name;
    uint32_t type;
    const uint8_t *data;
    uint64_t size;
} vfs_node_t;

typedef struct {
    uint64_t *stack_pointer;
    uint64_t pid;
    uint8_t stack[TASK_STACK_SIZE] __attribute__((aligned(16)));
} task_t;

static idt_gate_t idt[256] __attribute__((aligned(16)));
static volatile uint64_t timer_ticks;
static task_t tasks[TASK_COUNT];
static volatile int32_t running_task = -1;
static uint64_t *bootstrap_stack_pointer;
static const uint8_t motd[] = "CARBON-OS kernel is running.\n";
static vfs_node_t vfs_root_node;
static vfs_node_t vfs_motd_node;

extern uint8_t __kernel_start[];
extern uint8_t __kernel_end[];
extern void isr_unhandled(void);
extern void isr_timer(void);
extern void isr_syscall(void);
extern void context_switch(uint64_t **old_stack, uint64_t **new_stack);
extern void task_return_trap(void);
extern bool desktop_init(uint32_t information_address);
extern void desktop_task(void);

static inline void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void io_wait(void)
{
    outb(0x80u, 0u);
}

static void serial_init(void)
{
    outb(COM1 + 1u, 0x00u);
    outb(COM1 + 3u, 0x80u);
    outb(COM1 + 0u, 0x01u);
    outb(COM1 + 1u, 0x00u);
    outb(COM1 + 3u, 0x03u);
    outb(COM1 + 2u, 0xc7u);
    outb(COM1 + 4u, 0x0bu);
}

static void serial_putc(char value)
{
    for (uint32_t attempt = 0; attempt < 100000u; ++attempt) {
        if ((inb(COM1 + 5u) & 0x20u) != 0u) {
            outb(COM1, (uint8_t)value);
            return;
        }
    }
}

static void serial_write_n(const char *text, size_t length)
{
    for (size_t index = 0; index < length; ++index) {
        if (text[index] == '\n') {
            serial_putc('\r');
        }
        serial_putc(text[index]);
    }
}

static void serial_write(const char *text)
{
    size_t length = 0;
    while (text[length] != '\0') {
        ++length;
    }
    serial_write_n(text, length);
}

static void serial_write_hex(uint64_t value)
{
    static const char digits[] = "0123456789abcdef";
    serial_write("0x");
    for (int shift = 60; shift >= 0; shift -= 4) {
        serial_putc(digits[(value >> (uint32_t)shift) & 0x0fu]);
    }
}

static void idt_set_gate(uint8_t vector, void (*handler)(void), uint8_t attributes)
{
    uintptr_t address = (uintptr_t)handler;
    idt[vector].offset_low = (uint16_t)address;
    idt[vector].selector = 0x08u;
    idt[vector].ist = 0u;
    idt[vector].attributes = attributes;
    idt[vector].offset_middle = (uint16_t)(address >> 16);
    idt[vector].offset_high = (uint32_t)(address >> 32);
    idt[vector].reserved = 0u;
}

static void idt_init(void)
{
    for (uint32_t vector = 0; vector < 256u; ++vector) {
        idt_set_gate((uint8_t)vector, isr_unhandled, 0x8eu);
    }
    idt_set_gate(32u, isr_timer, 0x8eu);
    idt_set_gate(0x80u, isr_syscall, 0x8eu);

    const idt_register_t register_value = {
        .limit = (uint16_t)(sizeof(idt) - 1u),
        .base = (uint64_t)(uintptr_t)idt,
    };
    __asm__ volatile("lidt %0" : : "m"(register_value));
}

static void pic_init(void)
{
    outb(0x20u, 0x11u);
    io_wait();
    outb(0xa0u, 0x11u);
    io_wait();
    outb(0x21u, 0x20u);
    io_wait();
    outb(0xa1u, 0x28u);
    io_wait();
    outb(0x21u, 0x04u);
    io_wait();
    outb(0xa1u, 0x02u);
    io_wait();
    outb(0x21u, 0x01u);
    io_wait();
    outb(0xa1u, 0x01u);
    io_wait();
    outb(0x21u, 0xfeu);
    outb(0xa1u, 0xffu);
}

static void pit_init(void)
{
    uint16_t divisor = (uint16_t)(1193182u / PIT_HZ);
    outb(0x43u, 0x36u);
    outb(0x40u, (uint8_t)divisor);
    outb(0x40u, (uint8_t)(divisor >> 8));
}

void timer_interrupt_handler(void)
{
    ++timer_ticks;
    outb(0x20u, 0x20u);
}

typedef struct __attribute__((packed)) {
    uint32_t type;
    uint32_t size;
} multiboot_tag_t;

typedef struct __attribute__((packed)) {
    uint32_t type;
    uint32_t size;
    uint32_t entry_size;
    uint32_t entry_version;
} multiboot_mmap_tag_t;

typedef struct __attribute__((packed)) {
    uint64_t address;
    uint64_t length;
    uint32_t type;
    uint32_t reserved;
} multiboot_mmap_entry_t;

static void report_memory_map(uint32_t info_address)
{
    if (info_address == 0u) {
        serial_write("Multiboot2 info pointer is null.\n");
        return;
    }

    const uint8_t *info = (const uint8_t *)(uintptr_t)info_address;
    uint32_t total_size = *(const uint32_t *)info;
    if (total_size < 16u || total_size > 1024u * 1024u) {
        serial_write("Multiboot2 info size is invalid.\n");
        return;
    }

    serial_write("Multiboot2 info bytes: ");
    serial_write_hex(total_size);
    serial_write("\n");

    uint32_t offset = 8u;
    while (offset + sizeof(multiboot_tag_t) <= total_size) {
        const multiboot_tag_t *tag = (const multiboot_tag_t *)(info + offset);
        if (tag->size < sizeof(multiboot_tag_t) || tag->size > total_size - offset) {
            serial_write("Malformed Multiboot2 tag; stopping map scan.\n");
            return;
        }
        if (tag->type == 0u) {
            break;
        }
        if (tag->type == 6u && tag->size >= sizeof(multiboot_mmap_tag_t)) {
            const multiboot_mmap_tag_t *map = (const multiboot_mmap_tag_t *)tag;
            if (map->entry_size < sizeof(multiboot_mmap_entry_t)) {
                serial_write("Invalid memory-map entry size.\n");
                return;
            }
            uint32_t entry_offset = sizeof(multiboot_mmap_tag_t);
            while (entry_offset <= tag->size && map->entry_size <= tag->size - entry_offset) {
                const multiboot_mmap_entry_t *entry =
                    (const multiboot_mmap_entry_t *)((const uint8_t *)tag + entry_offset);
                if (entry->type == 1u) {
                    serial_write("Available RAM: ");
                    serial_write_hex(entry->address);
                    serial_write(" + ");
                    serial_write_hex(entry->length);
                    serial_write("\n");
                }
                entry_offset += map->entry_size;
            }
            return;
        }
        offset = (offset + tag->size + 7u) & ~7u;
    }
    serial_write("No Multiboot2 memory-map tag found.\n");
}

void vfs_init(void)
{
    vfs_root_node = (vfs_node_t){
        .name = "/",
        .type = VFS_DIRECTORY,
        .data = NULL,
        .size = 0u,
    };
    vfs_motd_node = (vfs_node_t){
        .name = "motd",
        .type = VFS_FILE,
        .data = motd,
        .size = sizeof(motd) - 1u,
    };
}

int vfs_lookup(const char *path, const vfs_node_t **result)
{
    if (path == NULL || result == NULL) {
        return -1;
    }
    if (path[0] == '/' && path[1] == '\0') {
        *result = &vfs_root_node;
        return 0;
    }
    static const char motd_path[] = "/motd";
    size_t index = 0;
    while (motd_path[index] != '\0' && path[index] == motd_path[index]) {
        ++index;
    }
    if (motd_path[index] == '\0' && path[index] == '\0') {
        *result = &vfs_motd_node;
        return 0;
    }
    return -2;
}

int64_t vfs_read(const vfs_node_t *node, uint64_t offset, uint8_t *buffer, size_t count)
{
    if (node == NULL || buffer == NULL) {
        return -1;
    }
    if (node->type != VFS_FILE) {
        return -2;
    }
    if (offset >= node->size) {
        return 0;
    }

    size_t available = (size_t)(node->size - offset);
    size_t copied = count < available ? count : available;
    for (size_t index = 0; index < copied; ++index) {
        buffer[index] = node->data[offset + index];
    }
    return (int64_t)copied;
}

static uint64_t syscall3(uint64_t number, uint64_t first, uint64_t second, uint64_t third)
{
    register uint64_t result __asm__("rax") = number;
    __asm__ volatile("int $0x80"
                     : "+a"(result)
                     : "D"(first), "S"(second), "d"(third)
                     : "rcx", "r11", "memory");
    return result;
}

uint64_t syscall_dispatch(uint64_t number, uint64_t first, uint64_t second, uint64_t third)
{
    if (number == SYS_GETPID) {
        if (running_task < 0) {
            return 0u;
        }
        return tasks[(uint32_t)running_task].pid;
    }
    if (number == SYS_YIELD) {
        if (running_task >= 0) {
            int32_t previous = running_task;
            int32_t next = (previous + 1) % (int32_t)TASK_COUNT;
            running_task = next;
            context_switch(&tasks[previous].stack_pointer, &tasks[next].stack_pointer);
        }
        return 0u;
    }
    if (number == SYS_WRITE) {
        uintptr_t address = (uintptr_t)first;
        uintptr_t kernel_start = (uintptr_t)__kernel_start;
        uintptr_t kernel_end = (uintptr_t)__kernel_end;
        if (second > 4096u || address < kernel_start || address > kernel_end ||
            second > kernel_end - address) {
            return (uint64_t)-1;
        }
        serial_write_n((const char *)address, (size_t)second);
        return second;
    }
    (void)third;
    return (uint64_t)-38;
}

static void task_initialize(task_t *task, uint64_t pid, void (*entry)(void))
{
    uintptr_t top = (uintptr_t)(task->stack + sizeof(task->stack));
    uint64_t *stack = (uint64_t *)(top & ~(uintptr_t)0x0fu);
    *--stack = (uint64_t)(uintptr_t)task_return_trap;
    *--stack = (uint64_t)(uintptr_t)entry;
    *--stack = 0u;
    *--stack = 0u;
    *--stack = 0u;
    *--stack = 0u;
    *--stack = 0u;
    *--stack = 0u;
    task->stack_pointer = stack;
    task->pid = pid;
}

static void task_alpha(void)
{
    static const char message[] = "[scheduler] task alpha running\n";
    for (;;) {
        syscall3(SYS_WRITE, (uint64_t)(uintptr_t)message, sizeof(message) - 1u, 0u);
        for (volatile uint32_t spin = 0; spin < 5000000u; ++spin) {
        }
        syscall3(SYS_YIELD, 0u, 0u, 0u);
    }
}

static void task_beta(void)
{
    static const char message[] = "[scheduler] task beta running\n";
    for (;;) {
        syscall3(SYS_WRITE, (uint64_t)(uintptr_t)message, sizeof(message) - 1u, 0u);
        for (volatile uint32_t spin = 0; spin < 5000000u; ++spin) {
        }
        syscall3(SYS_YIELD, 0u, 0u, 0u);
    }
}

static void scheduler_start(void)
{
    task_initialize(&tasks[0], 1u, task_alpha);
    task_initialize(&tasks[1], 2u, task_beta);
    task_initialize(&tasks[2], 3u, desktop_task);
    running_task = 0;
    context_switch(&bootstrap_stack_pointer, &tasks[0].stack_pointer);
}

static void halt_forever(void)
{
    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}

void kernel_main(uint32_t boot_magic, uint32_t boot_info)
{
    serial_init();
    serial_write("CARBON-OS x86_64 kernel starting\n");
    if (boot_magic != MULTIBOOT2_BOOT_MAGIC) {
        serial_write("Invalid Multiboot2 boot magic.\n");
        halt_forever();
    }

    report_memory_map(boot_info);
    if (desktop_init(boot_info)) {
        serial_write("Framebuffer desktop initialized.\n");
    } else {
        serial_write("Framebuffer desktop unavailable.\n");
    }
    vfs_init();
    const vfs_node_t *motd_node = NULL;
    uint8_t motd_buffer[64];
    if (vfs_lookup("/motd", &motd_node) == 0) {
        int64_t bytes = vfs_read(motd_node, 0u, motd_buffer, sizeof(motd_buffer));
        if (bytes > 0) {
            serial_write_n((const char *)motd_buffer, (size_t)bytes);
        }
    }

    idt_init();
    pic_init();
    pit_init();
    __asm__ volatile("sti");
    serial_write("Timer interrupts enabled; starting cooperative tasks.\n");
    scheduler_start();
    halt_forever();
}
