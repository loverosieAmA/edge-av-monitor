#ifndef EVENT_LOG_H
#define EVENT_LOG_H

#include <stdbool.h>

bool event_log_append_line(const char *path, const char *line);

#endif
