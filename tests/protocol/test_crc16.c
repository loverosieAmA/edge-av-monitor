#include "av_crc16.h"
#include "test_harness.h"

static int test_standard_vector(void)
{
    static const uint8_t input[] = "123456789";
    TEST_ASSERT_EQ_U16(0x29B1u,
                       av_crc16_ccitt_false(input, sizeof(input) - 1u));
    return EXIT_SUCCESS;
}

static int test_empty_input_keeps_initial_value(void)
{
    TEST_ASSERT_EQ_U16(0xFFFFu, av_crc16_ccitt_false(NULL, 0));
    return EXIT_SUCCESS;
}

int main(void)
{
    if(test_standard_vector() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    if(test_empty_input_keeps_initial_value() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
