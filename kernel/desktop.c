#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FRAMEBUFFER_TAG 8u
#define FRAMEBUFFER_RGB 1u
#define FRAMEBUFFER_LIMIT 0x100000000ull
#define TILE_COUNT 6u

typedef struct __attribute__((packed)) {
    uint32_t type;
    uint32_t size;
} multiboot_tag_t;

typedef struct __attribute__((packed)) {
    uint32_t type;
    uint32_t size;
    uint64_t address;
    uint32_t pitch;
    uint32_t width;
    uint32_t height;
    uint8_t bits_per_pixel;
    uint8_t framebuffer_type;
    uint16_t reserved;
    uint8_t red_position;
    uint8_t red_size;
    uint8_t green_position;
    uint8_t green_size;
    uint8_t blue_position;
    uint8_t blue_size;
} multiboot_framebuffer_tag_t;

typedef struct {
    volatile uint32_t *pixels;
    uint32_t pitch;
    uint32_t width;
    uint32_t height;
    uint8_t red_position;
    uint8_t red_size;
    uint8_t green_position;
    uint8_t green_size;
    uint8_t blue_position;
    uint8_t blue_size;
    bool ready;
} framebuffer_t;

static framebuffer_t display;
static uint32_t selected_tile;
static int32_t open_app = -1;

static inline uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static const char *tile_names[TILE_COUNT] = {
    "FILES", "BROWSER", "STORE", "SETTINGS", "ABOUT", "TERMINAL",
};

static const uint8_t tile_colors[TILE_COUNT][3] = {
    {0x00, 0x9f, 0xd8}, {0x00, 0x78, 0xd4}, {0x1d, 0xa8, 0x5a},
    {0xe0, 0x7a, 0x2d}, {0xc4, 0x4d, 0x63}, {0x48, 0x56, 0x9b},
};

bool desktop_init(uint32_t information_address)
{
    if (information_address == 0u) {
        return false;
    }

    const uint8_t *information = (const uint8_t *)(uintptr_t)information_address;
    uint32_t total_size = *(const uint32_t *)information;
    if (total_size < 16u || total_size > 1024u * 1024u) {
        return false;
    }

    uint32_t offset = 8u;
    while (offset + sizeof(multiboot_tag_t) <= total_size) {
        const multiboot_tag_t *tag = (const multiboot_tag_t *)(information + offset);
        if (tag->size < sizeof(multiboot_tag_t) || tag->size > total_size - offset) {
            return false;
        }
        if (tag->type == 0u) {
            break;
        }
        if (tag->type == FRAMEBUFFER_TAG && tag->size >= sizeof(multiboot_framebuffer_tag_t)) {
            const multiboot_framebuffer_tag_t *framebuffer =
                (const multiboot_framebuffer_tag_t *)tag;
            uint64_t byte_count = (uint64_t)framebuffer->pitch * framebuffer->height;
            bool channels_valid = framebuffer->red_size > 0u && framebuffer->green_size > 0u &&
                                  framebuffer->blue_size > 0u && framebuffer->red_size <= 8u &&
                                  framebuffer->green_size <= 8u && framebuffer->blue_size <= 8u &&
                                  framebuffer->red_position + framebuffer->red_size <= 32u &&
                                  framebuffer->green_position + framebuffer->green_size <= 32u &&
                                  framebuffer->blue_position + framebuffer->blue_size <= 32u;
            if (framebuffer->framebuffer_type != FRAMEBUFFER_RGB ||
                framebuffer->bits_per_pixel != 32u || framebuffer->width < 960u ||
                framebuffer->height < 720u || framebuffer->pitch < framebuffer->width * 4u ||
                (framebuffer->pitch & 3u) != 0u || !channels_valid ||
                framebuffer->address >= FRAMEBUFFER_LIMIT ||
                byte_count > FRAMEBUFFER_LIMIT - framebuffer->address) {
                return false;
            }
            display.pixels = (volatile uint32_t *)(uintptr_t)framebuffer->address;
            display.pitch = framebuffer->pitch;
            display.width = framebuffer->width;
            display.height = framebuffer->height;
            display.red_position = framebuffer->red_position;
            display.red_size = framebuffer->red_size;
            display.green_position = framebuffer->green_position;
            display.green_size = framebuffer->green_size;
            display.blue_position = framebuffer->blue_position;
            display.blue_size = framebuffer->blue_size;
            display.ready = true;
            return true;
        }
        offset = (offset + tag->size + 7u) & ~7u;
    }
    return false;
}

static uint32_t rgb(uint8_t red, uint8_t green, uint8_t blue)
{
    uint32_t red_value = red >> (8u - display.red_size);
    uint32_t green_value = green >> (8u - display.green_size);
    uint32_t blue_value = blue >> (8u - display.blue_size);
    return (red_value << display.red_position) | (green_value << display.green_position) |
           (blue_value << display.blue_position);
}

static void fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t color)
{
    if (x >= display.width || y >= display.height) {
        return;
    }
    if (width > display.width - x) {
        width = display.width - x;
    }
    if (height > display.height - y) {
        height = display.height - y;
    }
    for (uint32_t row = y; row < y + height; ++row) {
        uint64_t row_offset = (uint64_t)row * (display.pitch / sizeof(uint32_t));
        for (uint32_t column = x; column < x + width; ++column) {
            display.pixels[row_offset + column] = color;
        }
    }
}

static void outline_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                         uint32_t thickness, uint32_t color)
{
    fill_rect(x, y, width, thickness, color);
    fill_rect(x, y + height - thickness, width, thickness, color);
    fill_rect(x, y, thickness, height, color);
    fill_rect(x + width - thickness, y, thickness, height, color);
}

static const uint8_t *glyph(char value)
{
    static const uint8_t letters[26][5] = {
        {2, 5, 7, 5, 5}, {6, 5, 6, 5, 6}, {3, 4, 4, 4, 3}, {6, 5, 5, 5, 6},
        {7, 4, 6, 4, 7}, {7, 4, 6, 4, 4}, {3, 4, 5, 5, 3}, {5, 5, 7, 5, 5},
        {7, 2, 2, 2, 7}, {1, 1, 1, 5, 2}, {5, 5, 6, 5, 5}, {4, 4, 4, 4, 7},
        {5, 7, 7, 5, 5}, {5, 7, 7, 7, 5}, {2, 5, 5, 5, 2}, {6, 5, 6, 4, 4},
        {2, 5, 5, 7, 3}, {6, 5, 6, 5, 5}, {3, 4, 2, 1, 6}, {7, 2, 2, 2, 2},
        {5, 5, 5, 5, 7}, {5, 5, 5, 5, 2}, {5, 5, 7, 7, 5}, {5, 5, 2, 5, 5},
        {5, 5, 2, 2, 2}, {7, 1, 2, 4, 7},
    };
    static const uint8_t digits[10][5] = {
        {7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {6, 1, 7, 4, 7}, {6, 1, 3, 1, 6},
        {5, 5, 7, 1, 1}, {7, 4, 6, 1, 6}, {3, 4, 7, 5, 7}, {7, 1, 2, 2, 2},
        {7, 5, 7, 5, 7}, {7, 5, 7, 1, 6},
    };
    static const uint8_t blank[5] = {0, 0, 0, 0, 0};
    static const uint8_t colon[5] = {0, 2, 0, 2, 0};
    static const uint8_t period[5] = {0, 0, 0, 0, 2};
    static const uint8_t dash[5] = {0, 0, 7, 0, 0};
    static const uint8_t slash[5] = {1, 1, 2, 4, 4};

    if (value >= 'a' && value <= 'z') {
        value = (char)(value - 'a' + 'A');
    }
    if (value >= 'A' && value <= 'Z') {
        return letters[value - 'A'];
    }
    if (value >= '0' && value <= '9') {
        return digits[value - '0'];
    }
    if (value == ':') return colon;
    if (value == '.') return period;
    if (value == '-') return dash;
    if (value == '/') return slash;
    return blank;
}

static void draw_text(uint32_t x, uint32_t y, const char *text, uint32_t scale, uint32_t color)
{
    uint32_t cursor = x;
    while (*text != '\0') {
        const uint8_t *rows = glyph(*text++);
        for (uint32_t row = 0; row < 5u; ++row) {
            for (uint32_t column = 0; column < 3u; ++column) {
                if ((rows[row] & (1u << (2u - column))) != 0u) {
                    fill_rect(cursor + column * scale, y + row * scale, scale, scale, color);
                }
            }
        }
        cursor += 4u * scale;
    }
}

static uint32_t tile_color(uint32_t tile)
{
    return rgb(tile_colors[tile][0], tile_colors[tile][1], tile_colors[tile][2]);
}

static void draw_taskbar(void)
{
    uint32_t bar_y = display.height - 58u;
    fill_rect(0u, bar_y, display.width, 58u, rgb(20, 29, 38));
    fill_rect(24u, bar_y + 13u, 32u, 32u, rgb(0, 159, 216));
    draw_text(72u, bar_y + 20u, "CARBON OS", 3u, rgb(235, 243, 246));
    draw_text(display.width - 210u, bar_y + 24u, "QEMU DESKTOP", 2u, rgb(160, 177, 188));
}

static void draw_home(void)
{
    fill_rect(0u, 0u, display.width, display.height, rgb(14, 23, 31));
    draw_text(64u, 46u, "CARBON OS", 6u, rgb(238, 244, 246));
    draw_text(66u, 100u, "ARROWS MOVE - ENTER OPEN - ESC BACK", 3u, rgb(144, 164, 174));

    for (uint32_t tile = 0; tile < TILE_COUNT; ++tile) {
        uint32_t column = tile % 3u;
        uint32_t row = tile / 3u;
        uint32_t x = 64u + column * 292u;
        uint32_t y = 150u + row * 190u;
        fill_rect(x, y, 270u, 168u, tile_color(tile));
        fill_rect(x + 18u, y + 18u, 30u, 30u, rgb(255, 255, 255));
        draw_text(x + 64u, y + 25u, tile_names[tile], 4u, rgb(255, 255, 255));
        if (tile == 0u) {
            draw_text(x + 18u, y + 124u, "LOCAL VFS", 2u, rgb(232, 245, 249));
        } else if (tile == 1u) {
            draw_text(x + 18u, y + 124u, "WEB ENGINE NEXT", 2u, rgb(232, 245, 249));
        } else if (tile == 2u) {
            draw_text(x + 18u, y + 124u, "PACKAGE DEMO", 2u, rgb(232, 245, 249));
        } else if (tile == 3u) {
            draw_text(x + 18u, y + 124u, "SYSTEM STATUS", 2u, rgb(232, 245, 249));
        } else if (tile == 4u) {
            draw_text(x + 18u, y + 124u, "BUILD PREVIEW", 2u, rgb(232, 245, 249));
        } else {
            draw_text(x + 18u, y + 124u, "SERIAL CONSOLE", 2u, rgb(232, 245, 249));
        }
        if (tile == selected_tile) {
            outline_rect(x - 4u, y - 4u, 278u, 176u, 3u, rgb(255, 255, 255));
        }
    }
    draw_taskbar();
}

static void draw_app(void)
{
    static const char *details[TILE_COUNT][3] = {
        {"ROOT", "/MOTD", "IN-MEMORY FILESYSTEM"},
        {"BROWSER SHELL", "NETWORK NOT READY", "WEB RENDERER NEXT"},
        {"APP STORE", "NO REPOSITORIES", "PACKAGE SERVICE NEXT"},
        {"DISPLAY FRAMEBUFFER", "TIMER 100 HZ", "LOCAL LOGIN NEXT"},
        {"X86_64 MULTIBOOT2", "KERNEL BUILD PREVIEW", "MORE SERVICES IN PROGRESS"},
        {"KERNEL SERIAL LOG", "COM1 115200 BAUD", "QEMU SERIAL OUTPUT"},
    };
    uint32_t tile = (uint32_t)open_app;
    uint32_t panel_x = 64u;
    uint32_t panel_y = 84u;
    uint32_t panel_width = display.width - 128u;
    uint32_t panel_height = display.height - 164u;

    fill_rect(0u, 0u, display.width, display.height, rgb(14, 23, 31));
    fill_rect(panel_x, panel_y, panel_width, panel_height, rgb(29, 40, 49));
    fill_rect(panel_x, panel_y, panel_width, 62u, tile_color(tile));
    draw_text(panel_x + 24u, panel_y + 20u, tile_names[tile], 5u, rgb(255, 255, 255));
    draw_text(panel_x + 28u, panel_y + 132u, details[tile][0], 4u, rgb(237, 243, 246));
    draw_text(panel_x + 28u, panel_y + 222u, details[tile][1], 3u, rgb(190, 207, 214));
    draw_text(panel_x + 28u, panel_y + 292u, details[tile][2], 3u, rgb(190, 207, 214));
    draw_text(panel_x + 28u, panel_y + panel_height - 54u, "ESC TO START", 3u,
              rgb(0, 190, 170));
    draw_taskbar();
}

static uint8_t poll_keyboard(void)
{
    static bool extended = false;
    if ((inb(0x64u) & 1u) == 0u) {
        return 0u;
    }
    uint8_t code = inb(0x60u);
    if (code == 0xe0u) {
        extended = true;
        return 0u;
    }
    if ((code & 0x80u) != 0u) {
        extended = false;
        return 0u;
    }
    if (extended) {
        extended = false;
        if (code == 0x4bu) return 0x80u;
        if (code == 0x4du) return 0x81u;
        if (code == 0x48u) return 0x82u;
        if (code == 0x50u) return 0x83u;
        return 0u;
    }
    return code;
}

void desktop_task(void)
{
    if (!display.ready) {
        return;
    }
    draw_home();
    for (;;) {
        uint8_t key = poll_keyboard();
        if (key == 0x01u) {
            open_app = -1;
            draw_home();
        } else if (key == 0x1cu && open_app < 0) {
            open_app = (int32_t)selected_tile;
            draw_app();
        } else if (key == 0x80u && open_app < 0) {
            selected_tile = (selected_tile + TILE_COUNT - 1u) % TILE_COUNT;
            draw_home();
        } else if (key == 0x81u && open_app < 0) {
            selected_tile = (selected_tile + 1u) % TILE_COUNT;
            draw_home();
        } else if ((key == 0x82u || key == 0x83u) && open_app < 0) {
            selected_tile = (selected_tile + 3u) % TILE_COUNT;
            draw_home();
        } else if (key >= 0x02u && key <= 0x07u) {
            open_app = (int32_t)(key - 0x02u);
            draw_app();
        }
    }
}
