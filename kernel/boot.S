.set MB2_HEADER_MAGIC, 0xe85250d6
.set MB2_ARCH_I386, 0

.section .multiboot, "a"
.balign 8
mb2_header_start:
    .long MB2_HEADER_MAGIC
    .long MB2_ARCH_I386
    .long mb2_header_end - mb2_header_start
    .long -(MB2_HEADER_MAGIC + MB2_ARCH_I386 + (mb2_header_end - mb2_header_start))
    .short 5
    .short 0
    .long 20
    .long 1024
    .long 768
    .long 32
    .balign 8
    .short 0
    .short 0
    .long 8
mb2_header_end:

.section .text.boot, "ax"
.code32
.global _start
.type _start, @function
_start:
    cli
    cld
    movl %eax, boot_magic
    movl %ebx, boot_info

    movl $page_tables_start, %edi
    xorl %eax, %eax
    movl $((page_tables_end - page_tables_start) / 4), %ecx
    rep stosl

    movl $page_dirs, %eax
    orl $0x3, %eax
    movl %eax, pdpt_table
    movl $page_dirs + 4096, %eax
    orl $0x3, %eax
    movl %eax, pdpt_table + 8
    movl $page_dirs + 8192, %eax
    orl $0x3, %eax
    movl %eax, pdpt_table + 16
    movl $page_dirs + 12288, %eax
    orl $0x3, %eax
    movl %eax, pdpt_table + 24

    movl $pdpt_table, %eax
    orl $0x3, %eax
    movl %eax, pml4_table

    movl $page_dirs, %edi
    xorl %ecx, %ecx
1:
    movl %ecx, %eax
    shll $21, %eax
    orl $0x83, %eax
    movl %eax, (%edi)
    movl $0, 4(%edi)
    addl $8, %edi
    incl %ecx
    cmpl $2048, %ecx
    jne 1b

    lgdt gdt64_pointer
    movl %cr4, %eax
    orl $0x20, %eax
    movl %eax, %cr4

    movl $pml4_table, %eax
    movl %eax, %cr3

    movl $0xc0000080, %ecx
    rdmsr
    orl $0x100, %eax
    wrmsr

    movl %cr0, %eax
    orl $0x80000000, %eax
    movl %eax, %cr0
    ljmp $0x08, $long_mode_entry

.code64
long_mode_entry:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    xorw %ax, %ax
    movw %ax, %fs
    movw %ax, %gs
    movq $stack_top, %rsp
    andq $-16, %rsp
    xorq %rbp, %rbp
    movl boot_magic(%rip), %edi
    movl boot_info(%rip), %esi
    call kernel_main
2:
    cli
    hlt
    jmp 2b

.section .rodata
.balign 8
gdt64:
    .quad 0
    .quad 0x00af9a000000ffff
    .quad 0x00cf92000000ffff
gdt64_end:
gdt64_pointer:
    .word gdt64_end - gdt64 - 1
    .long gdt64

.section .bss
.balign 8
boot_magic:
    .long 0
boot_info:
    .long 0
.balign 4096
page_tables_start:
pml4_table:
    .skip 4096
pdpt_table:
    .skip 4096
page_dirs:
    .skip 16384
page_tables_end:
.balign 16
stack_bottom:
    .skip 16384
stack_top:

.section .note.GNU-stack, "", @progbits
