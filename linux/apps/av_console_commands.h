#ifndef AV_CONSOLE_COMMANDS_H
#define AV_CONSOLE_COMMANDS_H

#include "av_messages.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    AV_CONSOLE_COMMAND_NONE = 0,
    AV_CONSOLE_COMMAND_BUZZER,
    AV_CONSOLE_COMMAND_MODE,
    AV_CONSOLE_COMMAND_THRESHOLD,
    AV_CONSOLE_COMMAND_QUIT
} av_console_command_type_t;

typedef struct {
    av_console_command_type_t type;
    union {
        bool buzzer_enabled;
        av_mode_t mode;
        int16_t threshold_x10;
    } value;
} av_console_command_t;

/* 只接受完整命令；多余参数或越界阈值都会返回 false。 */
bool av_console_parse_command(const char *line, av_console_command_t *command);

#endif
