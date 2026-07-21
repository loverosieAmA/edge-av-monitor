#ifndef EDGE_TEST_HARNESS_H
#define EDGE_TEST_HARNESS_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_ASSERT_TRUE(condition)                                             \
    do {                                                                        \
        if(!(condition)) {                                                      \
            fprintf(stderr, "%s:%d assertion failed: %s\n",                  \
                    __FILE__, __LINE__, #condition);                            \
            return EXIT_FAILURE;                                                \
        }                                                                       \
    } while(0)

#define TEST_ASSERT_EQ_U8(expected, actual)                                     \
    do {                                                                        \
        uint8_t edge_expected = (uint8_t)(expected);                            \
        uint8_t edge_actual = (uint8_t)(actual);                                \
        if(edge_expected != edge_actual) {                                      \
            fprintf(stderr, "%s:%d expected 0x%02X, got 0x%02X\n",           \
                    __FILE__, __LINE__, edge_expected, edge_actual);             \
            return EXIT_FAILURE;                                                \
        }                                                                       \
    } while(0)

#define TEST_ASSERT_EQ_U16(expected, actual)                                    \
    do {                                                                        \
        uint16_t edge_expected = (uint16_t)(expected);                          \
        uint16_t edge_actual = (uint16_t)(actual);                              \
        if(edge_expected != edge_actual) {                                      \
            fprintf(stderr, "%s:%d expected 0x%04X, got 0x%04X\n",           \
                    __FILE__, __LINE__, edge_expected, edge_actual);             \
            return EXIT_FAILURE;                                                \
        }                                                                       \
    } while(0)

#define TEST_ASSERT_EQ_SIZE(expected, actual)                                   \
    do {                                                                        \
        size_t edge_expected = (size_t)(expected);                              \
        size_t edge_actual = (size_t)(actual);                                  \
        if(edge_expected != edge_actual) {                                      \
            fprintf(stderr, "%s:%d expected %zu, got %zu\n",                 \
                    __FILE__, __LINE__, edge_expected, edge_actual);             \
            return EXIT_FAILURE;                                                \
        }                                                                       \
    } while(0)

#define TEST_ASSERT_MEM_EQ(expected, actual, length)                            \
    do {                                                                        \
        if(memcmp((expected), (actual), (length)) != 0) {                       \
            fprintf(stderr, "%s:%d memory differs for %zu bytes\n",          \
                    __FILE__, __LINE__, (size_t)(length));                       \
            return EXIT_FAILURE;                                                \
        }                                                                       \
    } while(0)

#endif
