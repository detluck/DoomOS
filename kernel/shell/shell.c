#include "shell.h"
#include "command.h"
#include "arch/timer.h"
#include "drivers/vga.h"
#include "keyboard.h"
#include "lib/kprintf.h"

#define SHELL_LINE_CAPACITY 128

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

static const shell_command_t commands[] = {
    {.name = "help",
     .description = "List commands or show help for a command.",
     .run = command_help},
    {.name = "clear", .description = "Clear the screen.", .run = command_clear},
    {.name = "time", .description = "Show kernel uptime in milliseconds.", .run = command_time},
    {0},
};

static void command_help(char *args)
{
    shell_print_help(commands, args);
}

void shell_run(void)
{
    char line[SHELL_LINE_CAPACITY];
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
