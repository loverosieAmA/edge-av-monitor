#include "time_sync_service.h"
#include "recording_service.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

void recording_service_get_status(recording_status_t *status)
{
    if(status != NULL) {
        memset(status, 0, sizeof(*status));
        status->state = RECORDING_STATE_IDLE;
    }
}

static void test_server_parser(void)
{
    char servers[4][254];
    size_t count = 0u;
    assert(time_sync_parse_servers(NULL, servers, &count));
    assert(count == 2u);
    assert(strcmp(servers[0], "ntp.aliyun.com") == 0);
    assert(strcmp(servers[1], "pool.ntp.org") == 0);

    assert(time_sync_parse_servers(
        "lan-time.example ntp.example.org", servers, &count));
    assert(count == 2u);
    assert(strcmp(servers[0], "lan-time.example") == 0);
    assert(strcmp(servers[1], "ntp.example.org") == 0);

    assert(!time_sync_parse_servers("", servers, &count));
    assert(!time_sync_parse_servers(
        "a b c d e", servers, &count));
    assert(!time_sync_parse_servers("bad_name.example", servers, &count));
    assert(!time_sync_parse_servers("server;touch /tmp/pwn", servers, &count));

    char long_server[255];
    memset(long_server, 'a', sizeof(long_server));
    long_server[254] = '\0';
    assert(!time_sync_parse_servers(long_server, servers, &count));
}

static void test_retry_delay(void)
{
    assert(time_sync_retry_delay(0u) == 15u);
    assert(time_sync_retry_delay(1u) == 60u);
    assert(time_sync_retry_delay(2u) == 300u);
    assert(time_sync_retry_delay(3u) == 1800u);
    assert(time_sync_retry_delay(4u) == 3600u);
    assert(time_sync_retry_delay(99u) == 3600u);
}

int main(void)
{
    test_server_parser();
    test_retry_delay();
    puts("time sync policy tests passed");
    return 0;
}
