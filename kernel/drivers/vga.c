#include "vga.h"
#include "types.h"
#include "arch/io.h"

// https://github.com/torvalds/linux/blob/master/include/video/vga.h

static size_t cursor_row = 0;
static size_t cursor_col = 0;
static u8 color = 0;
static volatile u16 *buffer = VGA_MEMORY;

static inline u16 make_entry(char c, u8 entry_color)
{
    return (u16) ((u16) entry_color << 8) | (u8) c;
}

// crtc registers on ports 0x3D4 / 0x3D5
/*static inline void outb(u16 port, u8 val)
{
    __asm__ volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}*/

/*static inline u8 inb(u16 port)
{
    u8 ret;
    __asm__ volatile("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}*/

static void update_hardware_cursor(void)
{
    u16 pos = (u16) (cursor_row * VGA_WIDTH + cursor_col);
    outb(0x3D4, 14);
    outb(0x3D5, (u8) (pos >> 8));
    outb(0x3D4, 15);
    outb(0x3D5, (u8) (pos & 0xFF));
}

void vga_enable_cursor(u8 start_scanline, u8 end_scanline)
{
    outb(0x3D4, 0x0A);
    outb(0x3D5, (u8) ((inb(0x3D5) & 0xC0) | start_scanline));
    outb(0x3D4, 0x0B);
    outb(0x3D5, (u8) ((inb(0x3D5) & 0xE0) | end_scanline));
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
    update_hardware_cursor();
}

void vga_get_cursor_pos(size_t *row, size_t *col)
{
    *row = cursor_row;
    *col = cursor_col;
}

void vga_clear(void)
{
    vga_set_color(VGA_COLOR_WHITE, VGA_COLOR_BLACK);

    for (size_t y = 0; y < VGA_HEIGHT; y++) {
        for (size_t x = 0; x < VGA_WIDTH; x++) {
            buffer[y * VGA_WIDTH + x] = make_entry(' ', color);
        }
    }

    cursor_row = 0;
    cursor_col = 0;
    update_hardware_cursor();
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
    update_hardware_cursor();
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

// writes one char without touching the hardware cursor; callers update it once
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
    update_hardware_cursor();
}

void vga_backspace(void)
{
    backspace_raw();
    update_hardware_cursor();
}

void vga_write(const char *str)
{
    for (size_t i = 0; str[i] != '\0'; i++) {
        put_char_raw(str[i]);
    }
    update_hardware_cursor();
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

void vga_set_blink(bool enabled)
{
    u8 value;

    inb(0x3DA);
    outb(0x3C0, 0x10);
    value = inb(0x3C1);

    if (enabled)
        value |= (1 << 3);
    else
        value &= ~(1 << 3);

    inb(0x3DA);
    outb(0x3C0, 0x10);
    outb(0x3C0, value);
    outb(0x3C0, 0x20);
}

void vga_init(void)
{
    vga_set_blink(false);

    vga_set_color(VGA_COLOR_WHITE, VGA_COLOR_BLACK);
    vga_enable_cursor(0, 15); // full-height blinking cursor
    vga_clear();
}
