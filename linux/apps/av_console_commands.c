#include "av_console_commands.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool av_console_parse_command(const char *line, av_console_command_t *command)
{
    if(command == NULL) {
        return false;
    }
    memset(command, 0, sizeof(*command));
    if(line == NULL) {
        return false;
    }

    char action[16] = {0};
    char value[16] = {0};
    char extra[2] = {0};
    int fields = sscanf(line, " %15s %15s %1s", action, value, extra);

    if(fields == 1 && strcmp(action, "quit") == 0) {
        command->type = AV_CONSOLE_COMMAND_QUIT;
        return true;
    }
    if(fields != 2) {
        /* 控制命令只允许两个 token，多余内容不能被静默忽略。 */
        return false;
    }

    if(strcmp(action, "buzzer") == 0) {
        if(strcmp(value, "on") == 0) {
            command->type = AV_CONSOLE_COMMAND_BUZZER;
            command->value.buzzer_enabled = true;
            return true;
        }
        if(strcmp(value, "off") == 0) {
            command->type = AV_CONSOLE_COMMAND_BUZZER;
            command->value.buzzer_enabled = false;
            return true;
        }
        return false;
    }

    if(strcmp(action, "mode") == 0) {
        if(strcmp(value, "auto") == 0) {
            command->type = AV_CONSOLE_COMMAND_MODE;
            command->value.mode = AV_MODE_AUTO;
            return true;
        }
        if(strcmp(value, "manual") == 0) {
            command->type = AV_CONSOLE_COMMAND_MODE;
            command->value.mode = AV_MODE_MANUAL;
            return true;
        }
        return false;
    }

    if(strcmp(action, "threshold") == 0) {
        char *end = NULL;
        errno = 0;
        long threshold = strtol(value, &end, 10);
        if(errno != 0 || end == value || *end != '\0'
           || threshold < 200L || threshold > 800L) {
            return false;
        }
        command->type = AV_CONSOLE_COMMAND_THRESHOLD;
        command->value.threshold_x10 = (int16_t)threshold;
        return true;
    }

    return false;
}
