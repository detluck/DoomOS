#include "shell.h"
#include "command.h"
#include "arch/timer.h"
#include "drivers/vga.h"
#include "keyboard.h"
#include "lib/kprintf.h"
#include "arch/io.h"

#define SHELL_LINE_CAPACITY 128

// DoomOS banner from Patorjk, encoded as CP437 for the VGA text console.
static const char doomos_logo[] =
    // █░░░▒▓▒░░▄                                        ▄░░░▒▓▒░░▄ ▄░░▒▓▒░░░▄
    "\xdb\xb0\xb0\xb0\xb1\xb2\xb1\xb0\xb0\xdc            "
    "                      "
    "      \xdc\xb0\xb0\xb0\xb1\xb2\xb1\xb0\xb0\xdc \xdc\xb0\xb0\xb1\xb2"
    "\xb1\xb0\xb0\xb0\xdc\n"
    // ░▒▒▓▀▀▓░░░                                        ░▒▒▓▀▀▓▒▒░ ░▒▒▓▀▀▓▒▒░
    "\xb0\xb1\xb1\xb2\xdf\xdf\xb2\xb0\xb0\xb0            "
    "                      "
    "      \xb0\xb1\xb1\xb2\xdf\xdf\xb2\xb1\xb1\xb0 \xb0\xb1\xb1\xb2\xdf"
    "\xdf\xb2\xb1\xb1\xb0\n"
    // ▒▓▓▒  ▒░░▒ ▄░░░▒▓▒░█▄ ▄░░░▒▓▒░█▄ ▄░░░▒▓▒░█▄▒▓▒░█▄ ▒▓▓▒  ▒▓▓▒ ▒▓▓▒  ▒▓▓▒
    "\xb1\xb2\xb2\xb1  \xb1\xb0\xb0\xb1 \xdc\xb0\xb0\xb0\xb1\xb2\xb1\xb0\xdb\xdc "
    "\xdc\xb0\xb0\xb0\xb1\xb2\xb1\xb0\xdb\xdc \xdc\xb0\xb0\xb0\xb1\xb2\xb1\xb0\xdb\xdc\xb1"
    "\xb2\xb1\xb0\xdb\xdc \xb1\xb2\xb2\xb1  \xb1\xb2\xb2\xb1 \xb1\xb2\xb2\xb1 "
    " \xb1\xb2\xb2\xb1\n"
    // ▓▓▓░  ░▒▒▓ ░▒▒▓▀▀▓▒▒░ ░▒▒▓▀▀▓▒▒░ ░▒▒▓▀▀▓▒▒░▀▀▓▒▒░ ▓▓▓░  ░▓▓▓ ▀▓▓▓▄ ▀▀▀▀
    "\xb2\xb2\xb2\xb0  \xb0\xb1\xb1\xb2 \xb0\xb1\xb1\xb2\xdf\xdf\xb2\xb1\xb1\xb0 "
    "\xb0\xb1\xb1\xb2\xdf\xdf\xb2\xb1\xb1\xb0 \xb0\xb1\xb1\xb2\xdf\xdf\xb2\xb1\xb1\xb0\xdf"
    "\xdf\xb2\xb1\xb1\xb0 \xb2\xb2\xb2\xb0  \xb0\xb2\xb2\xb2 \xdf\xb2\xb2\xb2\xdc"
    " \xdf\xdf\xdf\xdf\n"
    // █▓▓▓  ░▓▓▓ ▒▓▓▒  ▒▓▓▒ ▒▓▓▒  ▒▓▓▒ ▒▓▓▒  ▒▓▓▒  ▒▓▓▒ █▓▓▒  ▒▓▓█   ▀▓▒░▄
    "\xdb\xb2\xb2\xb2  \xb0\xb2\xb2\xb2 \xb1\xb2\xb2\xb1  \xb1\xb2\xb2\xb1 "
    "\xb1\xb2\xb2\xb1  \xb1\xb2\xb2\xb1 \xb1\xb2\xb2\xb1  \xb1\xb2\xb2\xb1 "
    " \xb1\xb2\xb2\xb1 \xdb\xb2\xb2\xb1  \xb1\xb2\xb2\xdb   \xdf\xb2\xb1"
    "\xb0\xdc   \n"
    // ▒▓█░  ▒▓▓▒ █▓▓▒  ▒▓▓█ █▓▓▒  ▒▓▓█ █▓▓▒  ▒▓▓█  ▒▓▓█ ▒▓▓░  ▒▓▓▒ ▄▄▄▄▀█▒▓▓▄
    "\xb1\xb2\xdb\xb0  \xb1\xb2\xb2\xb1 \xdb\xb2\xb2\xb1  \xb1\xb2\xb2\xdb "
    "\xdb\xb2\xb2\xb1  \xb1\xb2\xb2\xdb \xdb\xb2\xb2\xb1  \xb1\xb2\xb2\xdb "
    " \xb1\xb2\xb2\xdb \xb1\xb2\xb2\xb0  \xb1\xb2\xb2\xb1 \xdc\xdc\xdc\xdc\xdf"
    "\xdb\xb1\xb2\xb2\xdc\n"
    // ▒▓▓▒  ▒▓▓▒ ▒▓▓░  ▒▓▓▒ ▒▓▓░  ▒▓▓▒ █▓▓░  ▒▓▓▒  ▒▓▓▒ ▒▓▓░  ▒▓▓▒ ▒▓▓▒  ▀▓▓▒
    "\xb1\xb2\xb2\xb1  \xb1\xb2\xb2\xb1 \xb1\xb2\xb2\xb0  \xb1\xb2\xb2\xb1 "
    "\xb1\xb2\xb2\xb0  \xb1\xb2\xb2\xb1 \xdb\xb2\xb2\xb0  \xb1\xb2\xb2\xb1 "
    " \xb1\xb2\xb2\xb1 \xb1\xb2\xb2\xb0  \xb1\xb2\xb2\xb1 \xb1\xb2\xb2\xb1 "
    " \xdf\xb2\xb2\xb1\n"
    // ░▒▒▓▓▓▓▒▒▀ ▀▒▒▓▓▓▓▓▓▀ ▀▒▒▓▓▓▓▓▓▀ ▓▒▒░  ▒▓▓▒  ▒▓▓▒ ▀▒▒▓▓▓▓▒▒▀ ▀▒▒▓▓▓▓▒▒▀
    "\xb0\xb1\xb1\xb2\xb2\xb2\xb2\xb1\xb1\xdf \xdf\xb1\xb1\xb2\xb2\xb2\xb2\xb2\xb2\xdf "
    "\xdf\xb1\xb1\xb2\xb2\xb2\xb2\xb2\xb2\xdf \xb2\xb1\xb1\xb0  \xb1\xb2\xb2\xb1 "
    " \xb1\xb2\xb2\xb1 \xdf\xb1\xb1\xb2\xb2\xb2\xb2\xb1\xb1\xdf \xdf\xb1\xb1\xb2\xb2"
    "\xb2\xb2\xb1\xb1\xdf\n"
    // ▀▀▀▀▀▀▀▀▀   ▀▀▀▀▀▀▀▀   ▀▀▀▀▀▀▀▀  ▀▀▀▀  ▀▀▀▀  ▀▀▀▀  ▀▀▀▀▀▀▀▀   ▀▀▀▀▀▀▀▀
    "\xdf\xdf\xdf\xdf\xdf\xdf\xdf\xdf\xdf   \xdf\xdf\xdf\xdf\xdf\xdf\xdf\xdf  "
    " \xdf\xdf\xdf\xdf\xdf\xdf\xdf\xdf  \xdf\xdf\xdf\xdf  \xdf\xdf\xdf\xdf "
    " \xdf\xdf\xdf\xdf  \xdf\xdf\xdf\xdf\xdf\xdf\xdf\xdf   \xdf\xdf\xdf\xdf"
    "\xdf\xdf\xdf\xdf \n\n";

static void command_help(char *args);

static void command_clear(char *args)
{
    if (shell_next_word(&args)) {
        vga_write("Usage: clear\n");
        return;
    }
    vga_clear();
}

static void command_time(char *args)
{
    if (shell_next_word(&args)) {
        vga_write("Usage: time\n");
        return;
    }
    kprintf("%lu ms\n", timer_get_ms());
}

static void command_shutdown(char *args)
{
    if (shell_next_word(&args)) {
        vga_write("Usage: shutdown\n");
        return;
    }
    outw(0x604, 0x2000);
}

static const shell_command_t commands[] = {
    {.name = "help",
     .description = "List commands or show help for a command.",
     .run = command_help},
    {.name = "clear", .description = "Clear the screen.", .run = command_clear},
    {.name = "time", .description = "Show kernel uptime in milliseconds.", .run = command_time},
    {.name = "shutdown", .description = "Shutsdown.", .run = command_shutdown},
    {0},
};

static void command_help(char *args)
{
    shell_print_help(commands, args);
}

void shell_run(void)
{
    char line[SHELL_LINE_CAPACITY];

    vga_clear();
    vga_set_color(VGA_COLOR_LIGHT_GRAY, VGA_COLOR_BLACK);
    vga_write(doomos_logo);
    vga_set_color(VGA_COLOR_WHITE, VGA_COLOR_BLACK);

    for (;;) {
        vga_write("DoomOS> ");
        size_t length = 0;
        for (;;) {
            key_event_t event = keyboard_wait();
            if (!event.pressed) {
                continue;
            }
            char ascii = event.ascii;
            if (ascii == '\n') {
                vga_putchar('\n');
                break;
            }
            if (ascii == '\b' && length > 0) {
                length--;
                vga_backspace();
            } else if (ascii >= ' ' && ascii <= '~' && length < sizeof(line) - 1) {
                line[length++] = ascii;
                vga_putchar(ascii);
            }
        }
        line[length] = '\0';
        shell_execute_line(commands, line);
    }
}
