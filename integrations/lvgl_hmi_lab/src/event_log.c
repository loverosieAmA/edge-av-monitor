#include "event_log.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>

static pthread_mutex_t event_log_lock = PTHREAD_MUTEX_INITIALIZER;

bool event_log_append_line(const char *path, const char *line)
{
    if(path == NULL || line == NULL || path[0] == '\0'
       || line[0] == '\0' || strchr(line, '\n') != NULL
       || strchr(line, '\r') != NULL) {
        return false;
    }

    pthread_mutex_lock(&event_log_lock);
    FILE *file = fopen(path, "a");
    bool ok = file != NULL;
    if(ok && fputs(line, file) == EOF) {
        ok = false;
    }
    if(ok && fputc('\n', file) == EOF) {
        ok = false;
    }
    if(file != NULL && fclose(file) != 0) {
        ok = false;
    }
    pthread_mutex_unlock(&event_log_lock);
    return ok;
}
