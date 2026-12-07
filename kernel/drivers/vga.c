#include "drivers/vga.h"
#include "types.h"
#include "arch/boot.h"

static size_t cursor_row = 0;
static size_t cursor_col = 0;
static u8 color = 0;
static u16 buffer[VGA_WIDTH * VGA_HEIGHT];
static u16 shown[VGA_WIDTH * VGA_HEIGHT]; // what is on screen, so only changes get drawn
static u8 *fb = NULL;
static u32 pitch = 0;

extern const u8 font[]; // 256 glyphs, 8x16

static const u32 palette[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF,
};

static inline u16 make_entry(char c, u8 entry_color)
{
    return (u16) ((u16) entry_color << 8) | (u8) c;
}

static void draw_cell(size_t i, bool cursor)
{
    const u8 *glyph = font + (buffer[i] & 0xFF) * 16;
    u32 fg = palette[(buffer[i] >> 8) & 0xF];
    u32 bg = palette[buffer[i] >> 12];
    u8 *line = fb + i / VGA_WIDTH * 16 * pitch + i % VGA_WIDTH * 8 * sizeof(u32);

    for (int y = 0; y < 16; y++, line += pitch) {
        u8 bits = cursor && y >= 14 ? 0xFF : glyph[y];
        for (int x = 0; x < 8; x++) {
            ((volatile u32 *) line)[x] = (bits & (0x80 >> x)) ? fg : bg;
        }
    }
}

static void flush(void)
{
    if (!fb) {
        return;
    }
    for (size_t i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) {
        if (buffer[i] != shown[i]) {
            draw_cell(i, false);
            shown[i] = buffer[i];
        }
    }
    size_t cur = cursor_row * VGA_WIDTH + cursor_col;
    draw_cell(cur, true);
    shown[cur] = 0xFFFF; // forces a redraw once the cursor leaves
}

void vga_fb_init(u64 addr, u32 fb_pitch)
{
    fb = (u8 *) PHYS_TO_VIRT_DIRECT(addr);
    pitch = fb_pitch;
    flush();
}

void vga_set_color(u8 fg, u8 bg)
{
    color = (u8) (fg | (bg << 4));
}

void vga_set_cursor_pos(size_t row, size_t col)
{
    if (row >= VGA_HEIGHT || col >= VGA_WIDTH) {
        return;
    }
    cursor_row = row;
    cursor_col = col;
    flush();
}

void vga_get_cursor_pos(size_t *row, size_t *col)
{
    *row = cursor_row;
    *col = cursor_col;
}

void vga_clear(void)
{
    for (size_t y = 0; y < VGA_HEIGHT; y++) {
        for (size_t x = 0; x < VGA_WIDTH; x++) {
            buffer[y * VGA_WIDTH + x] = make_entry(' ', color);
        }
    }

    cursor_row = 0;
    cursor_col = 0;
    flush();
}

static void scroll_raw(void)
{
    // move every row up by one
    for (size_t y = 1; y < VGA_HEIGHT; y++) {
        for (size_t x = 0; x < VGA_WIDTH; x++) {
            buffer[(y - 1) * VGA_WIDTH + x] = buffer[y * VGA_WIDTH + x];
        }
    }

    // clear last line
    for (size_t x = 0; x < VGA_WIDTH; x++) {
        buffer[(VGA_HEIGHT - 1) * VGA_WIDTH + x] = make_entry(' ', color);
    }

    if (cursor_row > 0) {
        cursor_row--;
    }
}

void vga_scroll(void)
{
    scroll_raw();
    flush();
}

static void newline(void)
{
    cursor_col = 0;
    if (++cursor_row == VGA_HEIGHT) {
        scroll_raw();
    }
}

static void backspace_raw(void)
{
    if (cursor_col == 0) {
        if (cursor_row == 0) {
            return;
        }
        cursor_row--;
        cursor_col = VGA_WIDTH - 1;
    } else {
        cursor_col--;
    }
    buffer[cursor_row * VGA_WIDTH + cursor_col] = make_entry(' ', color);
}

static void put_char_raw(char c)
{
    if (c == '\n') {
        newline();
    } else if (c == '\r') {
        cursor_col = 0;
    } else if (c == '\b') {
        backspace_raw();
    } else if (c == '\t') {
        // tab, multiples of 8
        do {
            buffer[cursor_row * VGA_WIDTH + cursor_col] = make_entry(' ', color);
        } while (++cursor_col % 8 != 0 && cursor_col < VGA_WIDTH);
        if (cursor_col >= VGA_WIDTH) {
            newline();
        }
    } else {
        buffer[cursor_row * VGA_WIDTH + cursor_col] = make_entry(c, color);
        if (++cursor_col == VGA_WIDTH) {
            newline();
        }
    }
}

void vga_putchar(char c)
{
    put_char_raw(c);
    flush();
}

void vga_backspace(void)
{
    backspace_raw();
    flush();
}

void vga_write(const char *str)
{
    for (size_t i = 0; str[i] != '\0'; i++) {
        put_char_raw(str[i]);
    }
    flush();
}

void vga_write_hex(u64 value)
{
    const char *digits = "0123456789ABCDEF";
    char tmp[17];
    int i = 16;
    tmp[i--] = '\0';
    if (value == 0) {
        vga_putchar('0');
        return;
    }
    while (value && i >= 0) {
        tmp[i--] = digits[value & 0xF];
        value >>= 4;
    }
    vga_write(&tmp[i + 1]);
}

void vga_init(void)
{
    vga_set_color(VGA_COLOR_WHITE, VGA_COLOR_BLACK);
    vga_clear();
}
