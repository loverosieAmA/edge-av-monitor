#ifndef TIME_SYNC_SERVICE_H
#define TIME_SYNC_SERVICE_H

#include <stdbool.h>
#include <stddef.h>

#define TIME_SYNC_MAX_SERVERS 4u
#define TIME_SYNC_SERVER_CAPACITY 254u

bool time_sync_service_init(void);
void time_sync_service_shutdown(void);
bool time_sync_parse_servers(
    const char *value,
    char servers[TIME_SYNC_MAX_SERVERS][TIME_SYNC_SERVER_CAPACITY],
    size_t *count);
unsigned int time_sync_retry_delay(unsigned int failure_count);

#endif
