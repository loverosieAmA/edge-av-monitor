#include "av_posix_serial.h"
#include "test_harness.h"

#include <poll.h>
#include <pty.h>
#include <stdint.h>
#include <unistd.h>

static int open_test_pty(int *master_fd, char *slave_name)
{
    int slave_fd = -1;
    if(openpty(master_fd, &slave_fd, slave_name, NULL, NULL) != 0) {
        return -1;
    }
    close(slave_fd);
    return 0;
}

static int test_bidirectional_io_and_reopen(void)
{
    int master_fd = -1;
    char slave_name[128] = {0};
    TEST_ASSERT_TRUE(open_test_pty(&master_fd, slave_name) == 0);

    av_posix_serial_t *serial = av_posix_serial_create(slave_name, 115200u);
    TEST_ASSERT_TRUE(serial != NULL);
    av_serial_transport_t transport = av_posix_serial_make_transport(serial);
    TEST_ASSERT_TRUE(transport.open != NULL);
    TEST_ASSERT_TRUE(transport.open(transport.context));

    static const uint8_t from_stm32[] = {0xA5u, 0x5Au, 0x01u, 0x02u};
    TEST_ASSERT_TRUE(write(master_fd, from_stm32, sizeof(from_stm32))
                     == (ssize_t)sizeof(from_stm32));

    uint8_t received[sizeof(from_stm32)] = {0};
    int count = transport.read(
        transport.context, received, sizeof(received), 200u);
    TEST_ASSERT_TRUE(count == (int)sizeof(from_stm32));
    TEST_ASSERT_MEM_EQ(from_stm32, received, sizeof(from_stm32));

    static const uint8_t to_stm32[] = {0x10u, 0x20u, 0x30u};
    TEST_ASSERT_TRUE(transport.write(
        transport.context, to_stm32, sizeof(to_stm32))
        == (int)sizeof(to_stm32));

    struct pollfd readable = {.fd = master_fd, .events = POLLIN};
    TEST_ASSERT_TRUE(poll(&readable, 1u, 200) == 1);
    uint8_t command[sizeof(to_stm32)] = {0};
    TEST_ASSERT_TRUE(read(master_fd, command, sizeof(command))
                     == (ssize_t)sizeof(command));
    TEST_ASSERT_MEM_EQ(to_stm32, command, sizeof(to_stm32));

    transport.close(transport.context);
    TEST_ASSERT_TRUE(transport.open(transport.context));
    transport.close(transport.context);
    av_posix_serial_destroy(serial);
    close(master_fd);
    return EXIT_SUCCESS;
}

static int test_master_hangup_reports_disconnect(void)
{
    int master_fd = -1;
    char slave_name[128] = {0};
    TEST_ASSERT_TRUE(open_test_pty(&master_fd, slave_name) == 0);

    av_posix_serial_t *serial = av_posix_serial_create(slave_name, 115200u);
    TEST_ASSERT_TRUE(serial != NULL);
    av_serial_transport_t transport = av_posix_serial_make_transport(serial);
    TEST_ASSERT_TRUE(transport.open(transport.context));

    close(master_fd);
    uint8_t byte = 0u;
    TEST_ASSERT_TRUE(transport.read(transport.context, &byte, 1u, 200u) < 0);

    transport.close(transport.context);
    av_posix_serial_destroy(serial);
    return EXIT_SUCCESS;
}

static int test_rejects_unsupported_baudrate(void)
{
    TEST_ASSERT_TRUE(av_posix_serial_create("/dev/null", 12345u) == NULL);
    return EXIT_SUCCESS;
}

int main(void)
{
    if(test_bidirectional_io_and_reopen() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    if(test_master_hangup_reports_disconnect() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    if(test_rejects_unsupported_baudrate() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
