#pragma once

/* End each table with {0}. A leaf has a handler; a group has a child table.
 * The handler borrows the remaining words in the writable input line until it returns.
 */
typedef struct shell_command {
    const char *name;
    const char *description;
    void (*run)(char *args);
    const struct shell_command *children;
} shell_command_t;

/* Split off one word in place and advance args past the separator. NULL at end. */
const char *shell_next_word(char **args);
void shell_execute_line(const shell_command_t *commands, char *line);
void shell_print_help(const shell_command_t *commands, char *path);
