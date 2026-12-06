#include "command.h"
#include "drivers/vga.h"
#include "lib/string.h"

static char *skip_spaces(char *text)
{
    while (*text == ' ' || *text == '\t') {
        text++;
    }
    return text;
}

const char *shell_next_word(char **args)
{
    char *word = skip_spaces(*args);
    char *end = word;
    while (*end && *end != ' ' && *end != '\t') {
        end++;
    }
    if (*end) {
        *end++ = '\0';
    }
    *args = skip_spaces(end);
    return *word ? word : NULL;
}

static void print_entry(const shell_command_t *command)
{
    vga_write(command->name);
    vga_write(" - ");
    vga_write(command->description);
    vga_putchar('\n');
}

static void list_commands(const shell_command_t *commands)
{
    for (; commands->name; commands++) {
        print_entry(commands);
    }
}

/* Consume the command path, leaving the leaf's arguments in the same buffer. */
static const shell_command_t *resolve(const shell_command_t *commands, char **args)
{
    const shell_command_t *match = NULL;
    const char *name;
    while ((name = shell_next_word(args))) {
        match = commands;
        while (match->name && strcmp(match->name, name) != 0) {
            match++;
        }
        if (!match->name) {
            vga_write("Unknown command '");
            vga_write(name);
            vga_write("'. Type 'help'.\n");
            return NULL;
        }
        if (!match->children) {
            break;
        }
        commands = match->children;
    }
    return match;
}

void shell_execute_line(const shell_command_t *commands, char *line)
{
    const shell_command_t *command = resolve(commands, &line);
    if (command) {
        if (command->children) {
            list_commands(command->children);
        } else {
            command->run(line);
        }
    }
}

void shell_print_help(const shell_command_t *commands, char *path)
{
    if (!*skip_spaces(path)) {
        list_commands(commands);
        return;
    }
    const shell_command_t *command = resolve(commands, &path);
    if (command) {
        if (*path) {
            vga_write(command->name);
            vga_write(" has no subcommands.\n");
        } else if (command->children) {
            list_commands(command->children);
        } else {
            print_entry(command);
        }
    }
}
