# Phase 1 Repository Foundation and Shared Protocol Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build a clean C11 repository foundation and a host-tested, allocation-free UART protocol library shared by Linux and STM32.

**Architecture:** The shared library contains no operating-system or HAL dependencies. It provides CRC16-CCITT-FALSE, bounded frame encoding and incremental stream parsing, plus typed payload codecs; Linux and STM32 will wrap this library in platform-specific serial services in the next phase.

**Tech Stack:** C11, CMake 3.20+, CTest, GCC or Clang, GitHub Actions Ubuntu runner.

## Global Constraints

- Source text uses UTF-8 and LF; C identifiers and protocol constants use ASCII.
- Explanatory comments are in Chinese and focus on invariants, ownership, bounds, wire format, and failure behavior.
- `shared/protocol` must not call heap allocation, stdio, pthread, Linux APIs, STM32 HAL, or floating-point functions.
- The wire protocol version is `1`; maximum payload length is exactly `64` bytes.
- Multi-byte wire values use little-endian encoding and are never serialized with packed C structs.
- CRC is CRC16-CCITT-FALSE: polynomial `0x1021`, initial value `0xFFFF`, no reflection, no final XOR.
- Host builds use C11 with warnings treated as errors.
- Every task follows red-green-refactor and ends with a focused commit.
- Motion source code is reference-only and must not be copied or linked.
- This phase creates no Linux UI, GStreamer, Web, or STM32 HAL integration code.

## Scope Boundary

The approved project is split into four independently reviewed execution phases:

1. Repository foundation and shared protocol, covered completely by this plan.
2. STM32 application modules, Linux serial service, command retry, and simulator integration.
3. GStreamer capture, ALSA/MKV recording, event service, and HTTP monitoring.
4. LVGL HMI, fault recovery, performance checks, long-run testing, and delivery documentation.

Passing this plan proves only the shared protocol foundation. It does not claim that the complete monitoring terminal is implemented.

---

## File Map

| File | Responsibility |
|---|---|
| `.gitattributes` | Enforce LF for source and scripts while preserving binary files. |
| `.gitignore` | Exclude host/ARM builds, IDE metadata, recordings, screenshots, secrets, and generated STM32 output. |
| `CMakeLists.txt` | Define the host protocol library and CTest executables. |
| `cmake/Warnings.cmake` | Apply compiler-specific strict warning flags. |
| `tests/test_harness.h` | Minimal dependency-free assertion macros. |
| `shared/protocol/av_crc16.h/.c` | CRC16-CCITT-FALSE implementation. |
| `shared/protocol/av_protocol.h/.c` | Frame encoder and incremental byte-stream parser. |
| `shared/protocol/av_messages.h/.c` | Typed telemetry, command, and ACK payload codecs. |
| `tests/protocol/test_crc16.c` | Golden CRC vectors and boundary behavior. |
| `tests/protocol/test_protocol.c` | Frame, fragmentation, concatenation, corruption, and resynchronization tests. |
| `tests/protocol/test_messages.c` | Exact payload byte layout and validation tests. |
| `scripts/check-host.sh` | Reproducible configure, build, and test command. |
| `.github/workflows/host-tests.yml` | Run host tests on every push and pull request. |
| `docs/protocol.md` | Human-readable version 1 wire contract. |

---

### Task 1: Repository Hygiene, Host Test Harness, and CRC16

**Files:**
- Create: `.gitattributes`
- Create: `.gitignore`
- Create: `CMakeLists.txt`
- Create: `cmake/Warnings.cmake`
- Create: `tests/test_harness.h`
- Create: `shared/protocol/av_crc16.h`
- Create: `shared/protocol/av_crc16.c`
- Create: `tests/protocol/test_crc16.c`

**Interfaces:**
- Consumes: Standard C headers `<stddef.h>` and `<stdint.h>`.
- Produces: `uint16_t av_crc16_ccitt_false(const uint8_t *data, size_t length)`.

- [ ] **Step 1: Add repository text and generated-file rules**

Create `.gitattributes`:

```gitattributes
* text=auto eol=lf
*.bat text eol=crlf
*.png binary
*.jpg binary
*.jpeg binary
*.ttf binary
*.mkv binary
*.elf binary
*.bin binary
```

Create `.gitignore`:

```gitignore
/build*/
/.cache/
/.superpowers/
/.vscode/
/.idea/
*.user
*.swp
*.bak

# STM32CubeIDE generated output and workspace state
/.metadata/
/stm32/Debug/
/stm32/Release/
/stm32/.settings/
*.launch

# Runtime state
/data/
*.mkv
*.mkv.part
*.jpg
*.ppm
*.log
*.token
```

- [ ] **Step 2: Add the strict CMake host-test skeleton**

Create `cmake/Warnings.cmake`:

```cmake
function(edge_enable_warnings target)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE
            -Wall
            -Wextra
            -Wpedantic
            -Werror
        )
    elseif(MSVC)
        target_compile_options(${target} PRIVATE /W4 /WX)
    endif()
endfunction()
```

Create `CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.20)

project(edge_av_monitor VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(EDGE_BUILD_TESTS "Build host-side tests" ON)

include(cmake/Warnings.cmake)

add_library(edge_protocol STATIC
    shared/protocol/av_crc16.c
)

target_include_directories(edge_protocol PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/shared/protocol
)

edge_enable_warnings(edge_protocol)

if(EDGE_BUILD_TESTS)
    include(CTest)
    enable_testing()

    add_executable(test_crc16 tests/protocol/test_crc16.c)
    target_include_directories(test_crc16 PRIVATE tests)
    target_link_libraries(test_crc16 PRIVATE edge_protocol)
    edge_enable_warnings(test_crc16)
    add_test(NAME crc16 COMMAND test_crc16)
endif()
```

- [ ] **Step 3: Add reusable assertion macros**

Create `tests/test_harness.h`:

```c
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
```

- [ ] **Step 4: Write a compilable CRC stub and failing golden-vector test**

Create `shared/protocol/av_crc16.h`:

```c
#ifndef AV_CRC16_H
#define AV_CRC16_H

#include <stddef.h>
#include <stdint.h>

uint16_t av_crc16_ccitt_false(const uint8_t *data, size_t length);

#endif
```

Create the initial `shared/protocol/av_crc16.c`:

```c
#include "av_crc16.h"

uint16_t av_crc16_ccitt_false(const uint8_t *data, size_t length)
{
    (void)data;
    (void)length;
    return 0;
}
```

Create `tests/protocol/test_crc16.c`:

```c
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
```

- [ ] **Step 5: Configure, build, and verify the red test**

Run:

```bash
cmake -S . -B build-host -DEDGE_BUILD_TESTS=ON
cmake --build build-host --parallel
ctest --test-dir build-host -R crc16 --output-on-failure
```

Expected: build succeeds; CTest reports `crc16` failed because the stub returns `0x0000` instead of `0x29B1`.

- [ ] **Step 6: Implement CRC16-CCITT-FALSE**

Replace `shared/protocol/av_crc16.c` with:

```c
#include "av_crc16.h"

uint16_t av_crc16_ccitt_false(const uint8_t *data, size_t length)
{
    uint16_t crc = 0xFFFFu;

    if(data == NULL && length != 0u) {
        return 0u;
    }

    for(size_t i = 0; i < length; ++i) {
        crc ^= (uint16_t)data[i] << 8;

        for(unsigned int bit = 0; bit < 8u; ++bit) {
            if((crc & 0x8000u) != 0u) {
                crc = (uint16_t)((crc << 1) ^ 0x1021u);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }

    return crc;
}
```

- [ ] **Step 7: Verify CRC tests pass**

Run:

```bash
cmake --build build-host --parallel
ctest --test-dir build-host -R crc16 --output-on-failure
```

Expected: `100% tests passed, 0 tests failed out of 1`.

- [ ] **Step 8: Commit Task 1**

```bash
git add .gitattributes .gitignore CMakeLists.txt cmake \
    shared/protocol/av_crc16.* tests/test_harness.h tests/protocol/test_crc16.c
git commit -m "build: add host C test foundation"
```

---

### Task 2: Bounded Frame Encoder and Incremental Parser

**Files:**
- Create: `shared/protocol/av_protocol.h`
- Create: `shared/protocol/av_protocol.c`
- Create: `tests/protocol/test_protocol.c`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `av_crc16_ccitt_false()` from Task 1.
- Produces: `av_protocol_encode()`, `av_protocol_parser_init()`, and `av_protocol_parser_feed()`.
- Produces types: `av_frame_t`, `av_protocol_parser_t`, and `av_frame_handler_t`.

- [ ] **Step 1: Define the exact public frame API**

Create `shared/protocol/av_protocol.h`:

```c
#ifndef AV_PROTOCOL_H
#define AV_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#define AV_PROTOCOL_SOF0 0xA5u
#define AV_PROTOCOL_SOF1 0x5Au
#define AV_PROTOCOL_VERSION 1u
#define AV_PROTOCOL_MAX_PAYLOAD 64u
#define AV_PROTOCOL_HEADER_SIZE 7u
#define AV_PROTOCOL_CRC_SIZE 2u
#define AV_PROTOCOL_MAX_FRAME_SIZE \
    (AV_PROTOCOL_HEADER_SIZE + AV_PROTOCOL_MAX_PAYLOAD + AV_PROTOCOL_CRC_SIZE)

typedef struct {
    uint8_t version;
    uint8_t type;
    uint8_t sequence;
    uint16_t payload_length;
    uint8_t payload[AV_PROTOCOL_MAX_PAYLOAD];
} av_frame_t;

typedef struct {
    uint8_t buffer[AV_PROTOCOL_MAX_FRAME_SIZE];
    size_t used;
    size_t expected;
    uint32_t crc_errors;
    uint32_t length_errors;
    uint32_t version_errors;
} av_protocol_parser_t;

typedef void (*av_frame_handler_t)(const av_frame_t *frame, void *context);

size_t av_protocol_encode(uint8_t type,
                          uint8_t sequence,
                          const uint8_t *payload,
                          uint16_t payload_length,
                          uint8_t *output,
                          size_t output_capacity);

void av_protocol_parser_init(av_protocol_parser_t *parser);

size_t av_protocol_parser_feed(av_protocol_parser_t *parser,
                               const uint8_t *data,
                               size_t length,
                               av_frame_handler_t handler,
                               void *context);

#endif
```

- [ ] **Step 2: Write failing frame and stream tests**

Create `tests/protocol/test_protocol.c`:

```c
#include "av_protocol.h"
#include "test_harness.h"

typedef struct {
    size_t count;
    av_frame_t last;
} collector_t;

static void collect_frame(const av_frame_t *frame, void *context)
{
    collector_t *collector = context;
    collector->last = *frame;
    collector->count++;
}

static int test_encode_and_fragmented_parse(void)
{
    static const uint8_t payload[] = {0x10u, 0x20u, 0x30u};
    uint8_t encoded[AV_PROTOCOL_MAX_FRAME_SIZE];
    size_t encoded_length = av_protocol_encode(
        0x11u, 0x42u, payload, sizeof(payload), encoded, sizeof(encoded));

    TEST_ASSERT_EQ_SIZE(12u, encoded_length);
    TEST_ASSERT_EQ_U8(AV_PROTOCOL_SOF0, encoded[0]);
    TEST_ASSERT_EQ_U8(AV_PROTOCOL_SOF1, encoded[1]);

    av_protocol_parser_t parser;
    collector_t collector = {0};
    av_protocol_parser_init(&parser);

    for(size_t i = 0; i < encoded_length; ++i) {
        av_protocol_parser_feed(
            &parser, &encoded[i], 1u, collect_frame, &collector);
    }

    TEST_ASSERT_EQ_SIZE(1u, collector.count);
    TEST_ASSERT_EQ_U8(0x11u, collector.last.type);
    TEST_ASSERT_EQ_U8(0x42u, collector.last.sequence);
    TEST_ASSERT_EQ_U16(sizeof(payload), collector.last.payload_length);
    TEST_ASSERT_MEM_EQ(payload, collector.last.payload, sizeof(payload));
    return EXIT_SUCCESS;
}

static int test_concatenated_frames(void)
{
    uint8_t first[AV_PROTOCOL_MAX_FRAME_SIZE];
    uint8_t second[AV_PROTOCOL_MAX_FRAME_SIZE];
    uint8_t stream[AV_PROTOCOL_MAX_FRAME_SIZE * 2u];
    static const uint8_t one[] = {1u};
    static const uint8_t two[] = {2u};

    size_t first_length = av_protocol_encode(
        0x20u, 1u, one, sizeof(one), first, sizeof(first));
    size_t second_length = av_protocol_encode(
        0x20u, 2u, two, sizeof(two), second, sizeof(second));

    memcpy(stream, first, first_length);
    memcpy(stream + first_length, second, second_length);

    av_protocol_parser_t parser;
    collector_t collector = {0};
    av_protocol_parser_init(&parser);
    size_t delivered = av_protocol_parser_feed(
        &parser,
        stream,
        first_length + second_length,
        collect_frame,
        &collector);

    TEST_ASSERT_EQ_SIZE(2u, delivered);
    TEST_ASSERT_EQ_SIZE(2u, collector.count);
    TEST_ASSERT_EQ_U8(2u, collector.last.sequence);
    return EXIT_SUCCESS;
}

static int test_crc_error_does_not_hide_next_frame(void)
{
    uint8_t valid[AV_PROTOCOL_MAX_FRAME_SIZE];
    uint8_t stream[AV_PROTOCOL_MAX_FRAME_SIZE * 2u];
    static const uint8_t payload[] = {0x55u, 0xAAu};
    size_t length = av_protocol_encode(
        0x30u, 7u, payload, sizeof(payload), valid, sizeof(valid));

    memcpy(stream, valid, length);
    stream[length - 1u] ^= 0x01u;
    memcpy(stream + length, valid, length);

    av_protocol_parser_t parser;
    collector_t collector = {0};
    av_protocol_parser_init(&parser);
    av_protocol_parser_feed(
        &parser, stream, length * 2u, collect_frame, &collector);

    TEST_ASSERT_EQ_SIZE(1u, collector.count);
    TEST_ASSERT_EQ_SIZE(1u, parser.crc_errors);
    return EXIT_SUCCESS;
}

static int test_oversized_length_resynchronizes(void)
{
    static const uint8_t malformed[] = {
        AV_PROTOCOL_SOF0, AV_PROTOCOL_SOF1, AV_PROTOCOL_VERSION,
        0x01u, 0x01u, 65u, 0u
    };
    uint8_t valid[AV_PROTOCOL_MAX_FRAME_SIZE];
    uint8_t stream[sizeof(malformed) + AV_PROTOCOL_MAX_FRAME_SIZE];
    size_t valid_length = av_protocol_encode(
        0x40u, 9u, NULL, 0u, valid, sizeof(valid));

    memcpy(stream, malformed, sizeof(malformed));
    memcpy(stream + sizeof(malformed), valid, valid_length);

    av_protocol_parser_t parser;
    collector_t collector = {0};
    av_protocol_parser_init(&parser);
    av_protocol_parser_feed(
        &parser,
        stream,
        sizeof(malformed) + valid_length,
        collect_frame,
        &collector);

    TEST_ASSERT_EQ_SIZE(1u, collector.count);
    TEST_ASSERT_EQ_SIZE(1u, parser.length_errors);
    TEST_ASSERT_EQ_U8(9u, collector.last.sequence);
    return EXIT_SUCCESS;
}

static int test_corrupted_in_range_length_recovers_nested_frame(void)
{
    uint8_t corrupted[AV_PROTOCOL_MAX_FRAME_SIZE];
    uint8_t valid[AV_PROTOCOL_MAX_FRAME_SIZE];
    uint8_t stream[AV_PROTOCOL_MAX_FRAME_SIZE * 2u];
    static const uint8_t payload[] = {0x33u};
    size_t corrupted_length = av_protocol_encode(
        0x50u, 10u, payload, sizeof(payload), corrupted, sizeof(corrupted));
    size_t valid_length = av_protocol_encode(
        0x50u, 11u, payload, sizeof(payload), valid, sizeof(valid));

    /* 将 1 字节长度破坏为 11，使解析器吞入后续完整帧后才发现 CRC 错误。 */
    corrupted[5] = 11u;
    memcpy(stream, corrupted, corrupted_length);
    memcpy(stream + corrupted_length, valid, valid_length);

    av_protocol_parser_t parser;
    collector_t collector = {0};
    av_protocol_parser_init(&parser);
    av_protocol_parser_feed(
        &parser,
        stream,
        corrupted_length + valid_length,
        collect_frame,
        &collector);

    TEST_ASSERT_EQ_SIZE(1u, collector.count);
    TEST_ASSERT_EQ_U8(11u, collector.last.sequence);
    TEST_ASSERT_EQ_SIZE(1u, parser.crc_errors);
    return EXIT_SUCCESS;
}

int main(void)
{
    if(test_encode_and_fragmented_parse() != EXIT_SUCCESS) return EXIT_FAILURE;
    if(test_concatenated_frames() != EXIT_SUCCESS) return EXIT_FAILURE;
    if(test_crc_error_does_not_hide_next_frame() != EXIT_SUCCESS) return EXIT_FAILURE;
    if(test_oversized_length_resynchronizes() != EXIT_SUCCESS) return EXIT_FAILURE;
    if(test_corrupted_in_range_length_recovers_nested_frame() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
```

- [ ] **Step 3: Register the missing implementation and verify the red build**

Add to `CMakeLists.txt` immediately after `add_library(edge_protocol ...)`:

```cmake
target_sources(edge_protocol PRIVATE
    shared/protocol/av_protocol.c
)
```

Add inside `if(EDGE_BUILD_TESTS)`:

```cmake
add_executable(test_protocol tests/protocol/test_protocol.c)
target_include_directories(test_protocol PRIVATE tests)
target_link_libraries(test_protocol PRIVATE edge_protocol)
edge_enable_warnings(test_protocol)
add_test(NAME protocol COMMAND test_protocol)
```

Run:

```bash
cmake -S . -B build-host -DEDGE_BUILD_TESTS=ON
cmake --build build-host --parallel
```

Expected: build fails because `shared/protocol/av_protocol.c` does not exist. This proves the new test target is active.

- [ ] **Step 4: Implement frame encoding and incremental parsing**

Create `shared/protocol/av_protocol.c`:

```c
#include "av_protocol.h"

#include "av_crc16.h"

#include <string.h>

static void parser_align_to_header(av_protocol_parser_t *parser)
{
    size_t start = 0u;

    while(start + 1u < parser->used) {
        if(parser->buffer[start] == AV_PROTOCOL_SOF0
           && parser->buffer[start + 1u] == AV_PROTOCOL_SOF1) {
            break;
        }
        start++;
    }

    if(start + 1u < parser->used) {
        if(start != 0u) {
            memmove(parser->buffer,
                    &parser->buffer[start],
                    parser->used - start);
            parser->used -= start;
        }
    } else if(parser->used != 0u
              && parser->buffer[parser->used - 1u] == AV_PROTOCOL_SOF0) {
        parser->buffer[0] = AV_PROTOCOL_SOF0;
        parser->used = 1u;
    } else {
        parser->used = 0u;
    }
    parser->expected = 0u;
}

size_t av_protocol_encode(uint8_t type,
                          uint8_t sequence,
                          const uint8_t *payload,
                          uint16_t payload_length,
                          uint8_t *output,
                          size_t output_capacity)
{
    size_t frame_length = AV_PROTOCOL_HEADER_SIZE
                        + (size_t)payload_length
                        + AV_PROTOCOL_CRC_SIZE;

    if(output == NULL || payload_length > AV_PROTOCOL_MAX_PAYLOAD) {
        return 0u;
    }
    if(payload_length != 0u && payload == NULL) {
        return 0u;
    }
    if(output_capacity < frame_length) {
        return 0u;
    }

    output[0] = AV_PROTOCOL_SOF0;
    output[1] = AV_PROTOCOL_SOF1;
    output[2] = AV_PROTOCOL_VERSION;
    output[3] = type;
    output[4] = sequence;
    output[5] = (uint8_t)(payload_length & 0xFFu);
    output[6] = (uint8_t)(payload_length >> 8);

    if(payload_length != 0u) {
        memcpy(&output[AV_PROTOCOL_HEADER_SIZE], payload, payload_length);
    }

    uint16_t crc = av_crc16_ccitt_false(
        &output[2], 5u + (size_t)payload_length);
    output[AV_PROTOCOL_HEADER_SIZE + payload_length] =
        (uint8_t)(crc & 0xFFu);
    output[AV_PROTOCOL_HEADER_SIZE + payload_length + 1u] =
        (uint8_t)(crc >> 8);

    return frame_length;
}

void av_protocol_parser_init(av_protocol_parser_t *parser)
{
    if(parser != NULL) {
        memset(parser, 0, sizeof(*parser));
    }
}

static void parser_discard_first_byte(av_protocol_parser_t *parser)
{
    if(parser->used > 1u) {
        memmove(parser->buffer, &parser->buffer[1], parser->used - 1u);
    }
    if(parser->used != 0u) parser->used--;
    parser->expected = 0u;
}

static size_t parser_process_buffer(av_protocol_parser_t *parser,
                                    av_frame_handler_t handler,
                                    void *context)
{
    size_t delivered = 0u;

    for(;;) {
        parser_align_to_header(parser);

        if(parser->used < AV_PROTOCOL_HEADER_SIZE) return delivered;

        uint16_t payload_length = (uint16_t)parser->buffer[5]
                                | ((uint16_t)parser->buffer[6] << 8);
        if(payload_length > AV_PROTOCOL_MAX_PAYLOAD) {
            parser->length_errors++;
            parser_discard_first_byte(parser);
            continue;
        }
        parser->expected = AV_PROTOCOL_HEADER_SIZE
                         + (size_t)payload_length
                         + AV_PROTOCOL_CRC_SIZE;

        if(parser->used < parser->expected) return delivered;

        uint16_t received_crc =
            (uint16_t)parser->buffer[AV_PROTOCOL_HEADER_SIZE + payload_length]
            | ((uint16_t)parser->buffer[
                   AV_PROTOCOL_HEADER_SIZE + payload_length + 1u] << 8);
        uint16_t calculated_crc = av_crc16_ccitt_false(
            &parser->buffer[2], 5u + (size_t)payload_length);

        if(parser->buffer[2] != AV_PROTOCOL_VERSION) {
            parser->version_errors++;
            parser_discard_first_byte(parser);
            continue;
        }
        if(received_crc != calculated_crc) {
            parser->crc_errors++;
            parser_discard_first_byte(parser);
            continue;
        }

        av_frame_t frame;
        memset(&frame, 0, sizeof(frame));
        frame.version = parser->buffer[2];
        frame.type = parser->buffer[3];
        frame.sequence = parser->buffer[4];
        frame.payload_length = payload_length;
        if(payload_length != 0u) {
            memcpy(frame.payload,
                   &parser->buffer[AV_PROTOCOL_HEADER_SIZE],
                   payload_length);
        }

        size_t remaining = parser->used - parser->expected;
        if(remaining != 0u) {
            memmove(parser->buffer,
                    &parser->buffer[parser->expected],
                    remaining);
        }
        parser->used = remaining;
        parser->expected = 0u;

        if(handler != NULL) handler(&frame, context);
        delivered++;
    }
}

static size_t parser_accept_byte(av_protocol_parser_t *parser,
                                 uint8_t byte,
                                 av_frame_handler_t handler,
                                 void *context)
{
    if(parser->used >= sizeof(parser->buffer)) {
        parser->length_errors++;
        parser_discard_first_byte(parser);
    }

    parser->buffer[parser->used++] = byte;
    return parser_process_buffer(parser, handler, context);
}

size_t av_protocol_parser_feed(av_protocol_parser_t *parser,
                               const uint8_t *data,
                               size_t length,
                               av_frame_handler_t handler,
                               void *context)
{
    if(parser == NULL || (data == NULL && length != 0u)) {
        return 0u;
    }

    size_t delivered = 0u;
    for(size_t i = 0; i < length; ++i) {
        delivered += parser_accept_byte(parser, data[i], handler, context);
    }
    return delivered;
}
```

- [ ] **Step 5: Run the frame tests**

Run:

```bash
cmake -S . -B build-host -DEDGE_BUILD_TESTS=ON
cmake --build build-host --parallel
ctest --test-dir build-host -R protocol --output-on-failure
```

Expected: `protocol` passes; `crc16` remains passing.

- [ ] **Step 6: Run all tests and inspect warnings**

Run:

```bash
ctest --test-dir build-host --output-on-failure
```

Expected: `100% tests passed, 0 tests failed out of 2`; compilation emitted no warnings because warnings are errors.

- [ ] **Step 7: Commit Task 2**

```bash
git add CMakeLists.txt shared/protocol/av_protocol.* \
    tests/protocol/test_protocol.c
git commit -m "feat: add framed UART protocol"
```

---

### Task 3: Typed Telemetry, Command, and ACK Payloads

**Files:**
- Create: `shared/protocol/av_messages.h`
- Create: `shared/protocol/av_messages.c`
- Create: `tests/protocol/test_messages.c`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `AV_PROTOCOL_MAX_PAYLOAD` and the frame message type byte.
- Produces: message enums, `av_telemetry_t`, `av_ack_t`, and pack/unpack functions.
- Later STM32 code passes packed payloads to `av_protocol_encode()`.
- Later Linux code decodes frame payloads through these typed functions.

- [ ] **Step 1: Define message IDs, layouts, and validation API**

Create `shared/protocol/av_messages.h`:

```c
#ifndef AV_MESSAGES_H
#define AV_MESSAGES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AV_TELEMETRY_PAYLOAD_SIZE 17u
#define AV_ACK_PAYLOAD_SIZE 2u

typedef enum {
    AV_MSG_TELEMETRY = 0x01,
    AV_MSG_SET_MODE = 0x10,
    AV_MSG_SET_BUZZER = 0x11,
    AV_MSG_SET_THRESHOLD = 0x12,
    AV_MSG_ACK = 0x7E
} av_message_type_t;

typedef enum {
    AV_MODE_MANUAL = 0,
    AV_MODE_AUTO = 1
} av_mode_t;

typedef enum {
    AV_ACK_OK = 0,
    AV_ACK_INVALID_COMMAND = 1,
    AV_ACK_INVALID_VALUE = 2,
    AV_ACK_INVALID_STATE = 3,
    AV_ACK_INTERNAL_ERROR = 4
} av_ack_status_t;

typedef struct {
    uint32_t uptime_ms;
    int16_t temperature_x10;
    uint16_t light_adc;
    uint16_t temperature_adc;
    int16_t threshold_x10;
    av_mode_t mode;
    bool alarm_active;
    bool buzzer_active;
    uint16_t fault_flags;
} av_telemetry_t;

typedef struct {
    uint8_t acknowledged_sequence;
    av_ack_status_t status;
} av_ack_t;

bool av_telemetry_pack(const av_telemetry_t *message,
                       uint8_t *payload,
                       size_t capacity,
                       uint16_t *payload_length);
bool av_telemetry_unpack(const uint8_t *payload,
                         uint16_t payload_length,
                         av_telemetry_t *message);

bool av_mode_pack(av_mode_t mode,
                  uint8_t *payload,
                  size_t capacity,
                  uint16_t *payload_length);
bool av_mode_unpack(const uint8_t *payload,
                    uint16_t payload_length,
                    av_mode_t *mode);

bool av_buzzer_pack(bool enabled,
                    uint8_t *payload,
                    size_t capacity,
                    uint16_t *payload_length);
bool av_buzzer_unpack(const uint8_t *payload,
                      uint16_t payload_length,
                      bool *enabled);

bool av_threshold_pack(int16_t threshold_x10,
                       uint8_t *payload,
                       size_t capacity,
                       uint16_t *payload_length);
bool av_threshold_unpack(const uint8_t *payload,
                         uint16_t payload_length,
                         int16_t *threshold_x10);

bool av_ack_pack(const av_ack_t *message,
                 uint8_t *payload,
                 size_t capacity,
                 uint16_t *payload_length);
bool av_ack_unpack(const uint8_t *payload,
                   uint16_t payload_length,
                   av_ack_t *message);

#endif
```

- [ ] **Step 2: Write failing exact-byte and validation tests**

Create `tests/protocol/test_messages.c`:

```c
#include "av_messages.h"
#include "test_harness.h"

static int test_telemetry_exact_layout_and_round_trip(void)
{
    const av_telemetry_t input = {
        .uptime_ms = 0x01020304u,
        .temperature_x10 = -55,
        .light_adc = 0x1234u,
        .temperature_adc = 0x5678u,
        .threshold_x10 = 330,
        .mode = AV_MODE_AUTO,
        .alarm_active = true,
        .buzzer_active = false,
        .fault_flags = 0x00A5u
    };
    static const uint8_t expected[AV_TELEMETRY_PAYLOAD_SIZE] = {
        0x04u, 0x03u, 0x02u, 0x01u,
        0xC9u, 0xFFu,
        0x34u, 0x12u,
        0x78u, 0x56u,
        0x4Au, 0x01u,
        0x01u, 0x01u, 0x00u,
        0xA5u, 0x00u
    };
    uint8_t payload[AV_TELEMETRY_PAYLOAD_SIZE] = {0};
    uint16_t payload_length = 0u;
    av_telemetry_t output = {0};

    TEST_ASSERT_TRUE(av_telemetry_pack(
        &input, payload, sizeof(payload), &payload_length));
    TEST_ASSERT_EQ_U16(AV_TELEMETRY_PAYLOAD_SIZE, payload_length);
    TEST_ASSERT_MEM_EQ(expected, payload, sizeof(expected));
    TEST_ASSERT_TRUE(av_telemetry_unpack(payload, payload_length, &output));
    TEST_ASSERT_TRUE(input.uptime_ms == output.uptime_ms);
    TEST_ASSERT_TRUE(input.temperature_x10 == output.temperature_x10);
    TEST_ASSERT_TRUE(input.light_adc == output.light_adc);
    TEST_ASSERT_TRUE(input.temperature_adc == output.temperature_adc);
    TEST_ASSERT_TRUE(input.threshold_x10 == output.threshold_x10);
    TEST_ASSERT_TRUE(input.mode == output.mode);
    TEST_ASSERT_TRUE(input.alarm_active == output.alarm_active);
    TEST_ASSERT_TRUE(input.buzzer_active == output.buzzer_active);
    TEST_ASSERT_TRUE(input.fault_flags == output.fault_flags);
    return EXIT_SUCCESS;
}

static int test_command_validation(void)
{
    uint8_t payload[2] = {0};
    uint16_t payload_length = 0u;
    av_mode_t mode = AV_MODE_MANUAL;
    bool buzzer = false;
    int16_t threshold = 0;

    TEST_ASSERT_TRUE(av_mode_pack(
        AV_MODE_AUTO, payload, sizeof(payload), &payload_length));
    TEST_ASSERT_TRUE(av_mode_unpack(payload, payload_length, &mode));
    TEST_ASSERT_EQ_U8(AV_MODE_AUTO, mode);

    TEST_ASSERT_TRUE(av_buzzer_pack(
        true, payload, sizeof(payload), &payload_length));
    TEST_ASSERT_TRUE(av_buzzer_unpack(payload, payload_length, &buzzer));
    TEST_ASSERT_TRUE(buzzer);

    TEST_ASSERT_TRUE(av_threshold_pack(
        330, payload, sizeof(payload), &payload_length));
    TEST_ASSERT_TRUE(av_threshold_unpack(payload, payload_length, &threshold));
    TEST_ASSERT_EQ_U16(330u, (uint16_t)threshold);

    TEST_ASSERT_TRUE(!av_threshold_pack(
        199, payload, sizeof(payload), &payload_length));
    TEST_ASSERT_TRUE(!av_threshold_pack(
        801, payload, sizeof(payload), &payload_length));
    TEST_ASSERT_TRUE(!av_threshold_pack(
        330, payload, 1u, &payload_length));
    return EXIT_SUCCESS;
}

static int test_ack_round_trip_and_invalid_status(void)
{
    const av_ack_t input = {
        .acknowledged_sequence = 0x5Au,
        .status = AV_ACK_INVALID_STATE
    };
    uint8_t payload[AV_ACK_PAYLOAD_SIZE] = {0};
    uint16_t payload_length = 0u;
    av_ack_t output = {0};

    TEST_ASSERT_TRUE(av_ack_pack(
        &input, payload, sizeof(payload), &payload_length));
    TEST_ASSERT_EQ_U8(0x5Au, payload[0]);
    TEST_ASSERT_EQ_U8(AV_ACK_INVALID_STATE, payload[1]);
    TEST_ASSERT_TRUE(av_ack_unpack(payload, payload_length, &output));
    TEST_ASSERT_EQ_U8(input.acknowledged_sequence,
                      output.acknowledged_sequence);
    TEST_ASSERT_EQ_U8(input.status, output.status);

    payload[1] = 0xFFu;
    TEST_ASSERT_TRUE(!av_ack_unpack(payload, sizeof(payload), &output));
    return EXIT_SUCCESS;
}

int main(void)
{
    if(test_telemetry_exact_layout_and_round_trip() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    if(test_command_validation() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    if(test_ack_round_trip_and_invalid_status() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
```

- [ ] **Step 3: Register the message target and verify the red build**

Add `shared/protocol/av_messages.c` to `target_sources(edge_protocol ...)`.

Add inside `if(EDGE_BUILD_TESTS)`:

```cmake
add_executable(test_messages tests/protocol/test_messages.c)
target_include_directories(test_messages PRIVATE tests)
target_link_libraries(test_messages PRIVATE edge_protocol)
edge_enable_warnings(test_messages)
add_test(NAME messages COMMAND test_messages)
```

Run:

```bash
cmake -S . -B build-host -DEDGE_BUILD_TESTS=ON
cmake --build build-host --parallel
```

Expected: build fails because `shared/protocol/av_messages.c` does not exist.

- [ ] **Step 4: Implement typed payload codecs**

Create `shared/protocol/av_messages.c`:

```c
#include "av_messages.h"

#include <string.h>

static void put_u16_le(uint8_t *output, uint16_t value)
{
    output[0] = (uint8_t)(value & 0xFFu);
    output[1] = (uint8_t)(value >> 8);
}

static void put_u32_le(uint8_t *output, uint32_t value)
{
    output[0] = (uint8_t)(value & 0xFFu);
    output[1] = (uint8_t)((value >> 8) & 0xFFu);
    output[2] = (uint8_t)((value >> 16) & 0xFFu);
    output[3] = (uint8_t)(value >> 24);
}

static uint16_t get_u16_le(const uint8_t *input)
{
    return (uint16_t)input[0] | ((uint16_t)input[1] << 8);
}

static uint32_t get_u32_le(const uint8_t *input)
{
    return (uint32_t)input[0]
         | ((uint32_t)input[1] << 8)
         | ((uint32_t)input[2] << 16)
         | ((uint32_t)input[3] << 24);
}

static bool valid_mode(uint8_t mode)
{
    return mode == (uint8_t)AV_MODE_MANUAL
        || mode == (uint8_t)AV_MODE_AUTO;
}

static bool valid_ack_status(uint8_t status)
{
    return status <= (uint8_t)AV_ACK_INTERNAL_ERROR;
}

bool av_telemetry_pack(const av_telemetry_t *message,
                       uint8_t *payload,
                       size_t capacity,
                       uint16_t *payload_length)
{
    if(message == NULL || payload == NULL || payload_length == NULL) return false;
    if(capacity < AV_TELEMETRY_PAYLOAD_SIZE) return false;
    if(!valid_mode((uint8_t)message->mode)) return false;

    put_u32_le(&payload[0], message->uptime_ms);
    put_u16_le(&payload[4], (uint16_t)message->temperature_x10);
    put_u16_le(&payload[6], message->light_adc);
    put_u16_le(&payload[8], message->temperature_adc);
    put_u16_le(&payload[10], (uint16_t)message->threshold_x10);
    payload[12] = (uint8_t)message->mode;
    payload[13] = message->alarm_active ? 1u : 0u;
    payload[14] = message->buzzer_active ? 1u : 0u;
    put_u16_le(&payload[15], message->fault_flags);
    *payload_length = AV_TELEMETRY_PAYLOAD_SIZE;
    return true;
}

bool av_telemetry_unpack(const uint8_t *payload,
                         uint16_t payload_length,
                         av_telemetry_t *message)
{
    if(payload == NULL || message == NULL) return false;
    if(payload_length != AV_TELEMETRY_PAYLOAD_SIZE) return false;
    if(!valid_mode(payload[12]) || payload[13] > 1u || payload[14] > 1u) {
        return false;
    }

    memset(message, 0, sizeof(*message));
    message->uptime_ms = get_u32_le(&payload[0]);
    message->temperature_x10 = (int16_t)get_u16_le(&payload[4]);
    message->light_adc = get_u16_le(&payload[6]);
    message->temperature_adc = get_u16_le(&payload[8]);
    message->threshold_x10 = (int16_t)get_u16_le(&payload[10]);
    message->mode = (av_mode_t)payload[12];
    message->alarm_active = payload[13] != 0u;
    message->buzzer_active = payload[14] != 0u;
    message->fault_flags = get_u16_le(&payload[15]);
    return true;
}

bool av_mode_pack(av_mode_t mode,
                  uint8_t *payload,
                  size_t capacity,
                  uint16_t *payload_length)
{
    if(payload == NULL || payload_length == NULL || capacity < 1u
       || !valid_mode((uint8_t)mode)) {
        return false;
    }
    payload[0] = (uint8_t)mode;
    *payload_length = 1u;
    return true;
}

bool av_mode_unpack(const uint8_t *payload,
                    uint16_t payload_length,
                    av_mode_t *mode)
{
    if(payload == NULL || mode == NULL || payload_length != 1u) return false;
    if(!valid_mode(payload[0])) return false;
    *mode = (av_mode_t)payload[0];
    return true;
}

bool av_buzzer_pack(bool enabled,
                    uint8_t *payload,
                    size_t capacity,
                    uint16_t *payload_length)
{
    if(payload == NULL || payload_length == NULL || capacity < 1u) return false;
    payload[0] = enabled ? 1u : 0u;
    *payload_length = 1u;
    return true;
}

bool av_buzzer_unpack(const uint8_t *payload,
                      uint16_t payload_length,
                      bool *enabled)
{
    if(payload == NULL || enabled == NULL || payload_length != 1u) return false;
    if(payload[0] > 1u) return false;
    *enabled = payload[0] != 0u;
    return true;
}

bool av_threshold_pack(int16_t threshold_x10,
                       uint8_t *payload,
                       size_t capacity,
                       uint16_t *payload_length)
{
    if(payload == NULL || payload_length == NULL || capacity < 2u) return false;
    if(threshold_x10 < 200 || threshold_x10 > 800) return false;
    put_u16_le(payload, (uint16_t)threshold_x10);
    *payload_length = 2u;
    return true;
}

bool av_threshold_unpack(const uint8_t *payload,
                         uint16_t payload_length,
                         int16_t *threshold_x10)
{
    if(payload == NULL || threshold_x10 == NULL || payload_length != 2u) {
        return false;
    }
    int16_t value = (int16_t)get_u16_le(payload);
    if(value < 200 || value > 800) return false;
    *threshold_x10 = value;
    return true;
}

bool av_ack_pack(const av_ack_t *message,
                 uint8_t *payload,
                 size_t capacity,
                 uint16_t *payload_length)
{
    if(message == NULL || payload == NULL || payload_length == NULL) return false;
    if(capacity < AV_ACK_PAYLOAD_SIZE) return false;
    if(!valid_ack_status((uint8_t)message->status)) return false;
    payload[0] = message->acknowledged_sequence;
    payload[1] = (uint8_t)message->status;
    *payload_length = AV_ACK_PAYLOAD_SIZE;
    return true;
}

bool av_ack_unpack(const uint8_t *payload,
                   uint16_t payload_length,
                   av_ack_t *message)
{
    if(payload == NULL || message == NULL || payload_length != AV_ACK_PAYLOAD_SIZE) {
        return false;
    }
    if(!valid_ack_status(payload[1])) return false;
    message->acknowledged_sequence = payload[0];
    message->status = (av_ack_status_t)payload[1];
    return true;
}
```

- [ ] **Step 5: Run message tests and the complete suite**

Run:

```bash
cmake -S . -B build-host -DEDGE_BUILD_TESTS=ON
cmake --build build-host --parallel
ctest --test-dir build-host --output-on-failure
```

Expected: `100% tests passed, 0 tests failed out of 3`.

- [ ] **Step 6: Commit Task 3**

```bash
git add CMakeLists.txt shared/protocol/av_messages.* \
    tests/protocol/test_messages.c
git commit -m "feat: add typed protocol payloads"
```

---

### Task 4: Reproducible Host Check, CI, and Wire Documentation

**Files:**
- Create: `scripts/check-host.sh`
- Create: `.github/workflows/host-tests.yml`
- Create: `docs/protocol.md`
- Modify: `README.md` if the repository already has one; otherwise create it.

**Interfaces:**
- Consumes: The three CTest targets created by Tasks 1 through 3.
- Produces: One local verification command, one CI job, and the version 1 wire contract used by both firmware and Linux developers.

- [ ] **Step 1: Add the reproducible local check script**

Create `scripts/check-host.sh`:

```sh
#!/bin/sh
set -eu

cmake -S . -B build-host -DEDGE_BUILD_TESTS=ON
cmake --build build-host --parallel
ctest --test-dir build-host --output-on-failure
```

Run:

```bash
chmod +x scripts/check-host.sh
./scripts/check-host.sh
```

Expected: configure and build succeed; all 3 tests pass.

- [ ] **Step 2: Add GitHub Actions host verification**

Create `.github/workflows/host-tests.yml`:

```yaml
name: host-tests

on:
  push:
  pull_request:

jobs:
  protocol:
    runs-on: ubuntu-24.04
    steps:
      - uses: actions/checkout@v4
      - name: Configure
        run: cmake -S . -B build-host -DEDGE_BUILD_TESTS=ON
      - name: Build
        run: cmake --build build-host --parallel
      - name: Test
        run: ctest --test-dir build-host --output-on-failure
```

- [ ] **Step 3: Document the complete version 1 contract**

Create `docs/protocol.md` with these exact sections and values:

````markdown
# Edge AV UART Protocol Version 1

## Frame

| Offset | Size | Field | Encoding |
|---:|---:|---|---|
| 0 | 2 | Start | `A5 5A` |
| 2 | 1 | Version | `01` |
| 3 | 1 | Message type | See message table |
| 4 | 1 | Sequence | Wraps from 255 to 0 |
| 5 | 2 | Payload length | Little-endian, 0 to 64 |
| 7 | N | Payload | Message-specific |
| 7+N | 2 | CRC16 | Little-endian CRC16-CCITT-FALSE |

CRC covers bytes from Version through the final Payload byte. It excludes the
two start bytes and the CRC field itself.

## Message Types

| Value | Name | Direction | Payload |
|---:|---|---|---|
| `0x01` | TELEMETRY | STM32 to Linux | 17-byte telemetry |
| `0x10` | SET_MODE | Linux to STM32 | 1 byte, 0 manual or 1 auto |
| `0x11` | SET_BUZZER | Linux to STM32 | 1 byte, 0 off or 1 on |
| `0x12` | SET_THRESHOLD | Linux to STM32 | signed x10 Celsius, 200 to 800 |
| `0x7E` | ACK | STM32 to Linux | command sequence and status |

## Telemetry Payload

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | Uptime milliseconds |
| 4 | 2 | Temperature x10, signed |
| 6 | 2 | Light ADC |
| 8 | 2 | Temperature ADC |
| 10 | 2 | Threshold x10, signed |
| 12 | 1 | Mode |
| 13 | 1 | Alarm active |
| 14 | 1 | Buzzer active |
| 15 | 2 | Fault flags |

## ACK Status

| Value | Meaning |
|---:|---|
| 0 | Success |
| 1 | Unknown command |
| 2 | Invalid payload value |
| 3 | Command invalid in current mode |
| 4 | Internal execution error |

Linux retries a command after 200 ms and stops after 3 attempts. STM32 caches
the last 4 command sequence results and returns the cached ACK for duplicates.
Telemetry is sent every 500 ms and is not acknowledged.
````

- [ ] **Step 4: Add a minimal repository entry point**

Create or replace `README.md` with:

````markdown
# Edge AV Monitor

i.MX6ULL and STM32F103 embedded audio-video monitoring terminal.

## Host Protocol Tests

```sh
./scripts/check-host.sh
```

The approved design is in
`docs/superpowers/specs/2026-07-21-edge-av-monitor-design.md`.
The UART wire contract is in `docs/protocol.md`.
````

- [ ] **Step 5: Run final Phase 1 verification**

Run:

```bash
./scripts/check-host.sh
git diff --check
git status --short
```

Expected:

- CMake configure and build exit with status 0.
- CTest reports 3 of 3 tests passing.
- `git diff --check` produces no output.
- `git status --short` lists only the documentation, script, workflow, and README files from this task before commit.

- [ ] **Step 6: Commit Task 4**

```bash
git add README.md docs/protocol.md scripts/check-host.sh \
    .github/workflows/host-tests.yml
git commit -m "docs: document and verify shared protocol"
```

## Phase 1 Completion Gate

Phase 1 is complete only when all of the following are true:

- A clean Linux host can configure and build with the documented command.
- CTest reports CRC, frame parser, and typed message tests all passing.
- The parser test proves byte fragmentation, concatenated frames, CRC rejection, and recovery after an oversized length.
- No shared protocol source includes OS, HAL, heap, stdio, or floating-point dependencies.
- The protocol documentation matches the constants and field layouts in source.
- The repository contains no build output, IDE state, recordings, screenshots, or secrets.
