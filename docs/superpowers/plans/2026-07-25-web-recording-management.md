# Web Recording Management Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a low-overhead, read-only Web recording catalog and secure MKV downloads, improve LVGL video-page readability, enable asynchronous startup time synchronization, and make Release the default LVGL build.

**Architecture:** A new `recording_catalog` merges the bounded recording directory, `events.log`, and the current `recording_service` snapshot. Testable HTTP-contract helpers format the list JSON and validate routes, while `web_monitor_service` retains the accept loop and delegates MKV streaming to one bounded worker. A separate `time_sync_service` owns `ntpdate` retries and RTC persistence without blocking LVGL.

**Tech Stack:** C11, POSIX threads and file APIs, embedded HTML/CSS/JavaScript, LVGL, CMake, FFmpeg as an existing runtime dependency, Ubuntu ARM cross-toolchain.

## Global Constraints

- Do not add or run CTest; compile focused test binaries directly when an Ubuntu compiler is available.
- Do not add third-party dependencies, browser playback, transcoding, Web recording control, deletion, or authentication.
- Keep Web behavior read-only and document that port 8080 is for a trusted LAN only.
- Keep the existing 640x360 camera preview, 5 FPS recording input, MKV lifecycle, 600-second manual limit, 10-second alarm window, and 20-file retention policy.
- Never expose or download `.part`; only regular `manual-*.mkv` and `alarm-*.mkv` files may be downloaded.
- The recording list page size is exactly 20 and refreshes every 5 seconds only while visible.
- Do not launch `ffprobe`, a transcoder, or another FFmpeg process for Web metadata.
- Preserve ARMv7-A, Thumb, NEON, and hard-float toolchain flags; default an otherwise unspecified single-config build to Release.
- Preserve `progress.md` and `stm32/edge_av_stm32/.metadata/` outside functional commits.

---

## File Structure

**Create:**

- `integrations/lvgl_hmi_lab/src/recording_catalog.h`: catalog types and public list/download API.
- `integrations/lvgl_hmi_lab/src/recording_catalog.c`: directory scan, log merge, filtering, paging, and safe `openat()`.
- `integrations/lvgl_hmi_lab/src/web_recording_api.h`: list-query parsing, download-route parsing, and JSON writer interface.
- `integrations/lvgl_hmi_lab/src/web_recording_api.c`: bounded HTTP target parsing and 16 KiB JSON formatting.
- `integrations/lvgl_hmi_lab/src/web_monitor_page.h`: embedded page declaration.
- `integrations/lvgl_hmi_lab/src/web_monitor_page.c`: responsive tabs, recording table, filters, paging, and visibility-aware polling.
- `integrations/lvgl_hmi_lab/src/time_sync_service.h`: asynchronous lifecycle API.
- `integrations/lvgl_hmi_lab/src/time_sync_service.c`: server parsing, retry policy, child-process timeout, and RTC writeback.
- `integrations/lvgl_hmi_lab/tests/test_recording_catalog.c`: standalone catalog/parser/security tests.
- `integrations/lvgl_hmi_lab/tests/test_web_recording_api.c`: standalone query, route, and JSON tests.
- `integrations/lvgl_hmi_lab/tests/test_time_sync_policy.c`: standalone hostname and retry-policy tests.

**Modify:**

- `integrations/lvgl_hmi_lab/src/web_monitor_service.h`: pass recording directory and event log paths.
- `integrations/lvgl_hmi_lab/src/web_monitor_service.c`: add recording routes and bounded download worker.
- `integrations/lvgl_hmi_lab/src/alarm_event_service.c`: append alarm recording duration when completion is available.
- `integrations/lvgl_hmi_lab/src/model.c`: initialize and shut down the time service and extended Web service.
- `integrations/lvgl_hmi_lab/main.c`: set the process timezone before timestamps are used.
- `integrations/lvgl_hmi_lab/src/page_video.c`: high-contrast header, status, information, FPS, and recording bands.
- `integrations/lvgl_hmi_lab/CMakeLists.txt`: default Release and compile the new production sources.
- `integrations/lvgl_hmi_lab/apply.sh`: copy all new production source/header files.
- `integrations/lvgl_hmi_lab/README.md`: Release build, Web list/download, timezone, NTP, and acceptance instructions.
- `progress.md`: record implementation and later real-board acceptance without adding it to functional commits.

---

### Task 1: Recording Catalog

**Files:**
- Create: `integrations/lvgl_hmi_lab/src/recording_catalog.h`
- Create: `integrations/lvgl_hmi_lab/src/recording_catalog.c`
- Create: `integrations/lvgl_hmi_lab/tests/test_recording_catalog.c`

**Interfaces:**
- Consumes: `recording_service_get_status(recording_status_t *)` and standard recording filenames/log fields.
- Produces: `recording_catalog_init()`, `recording_catalog_shutdown()`, `recording_catalog_get_page()`, and `recording_catalog_open_download()`.

- [ ] **Step 1: Define the catalog contract and failing standalone tests**

Use these public shapes in `recording_catalog.h`:

```c
#define RECORDING_CATALOG_PAGE_SIZE 20u
#define RECORDING_CATALOG_NAME_CAPACITY RECORDING_FILENAME_CAPACITY
#define RECORDING_CATALOG_TIME_CAPACITY 32u

typedef enum { RECORDING_FILTER_ALL, RECORDING_FILTER_MANUAL,
               RECORDING_FILTER_ALARM } recording_filter_t;
typedef enum { RECORDING_ITEM_MANUAL, RECORDING_ITEM_ALARM,
               RECORDING_ITEM_MANUAL_ALARM } recording_item_type_t;
typedef enum { RECORDING_ITEM_RECORDING, RECORDING_ITEM_COMPLETE }
    recording_item_state_t;
typedef enum { RECORDING_ITEM_AUDIO_UNKNOWN, RECORDING_ITEM_AUDIO_OK,
               RECORDING_ITEM_AUDIO_FALLBACK_NO_AUDIO,
               RECORDING_ITEM_AUDIO_FAILED } recording_item_audio_t;
typedef enum { RECORDING_CATALOG_OK, RECORDING_CATALOG_INVALID,
               RECORDING_CATALOG_NOT_FOUND,
               RECORDING_CATALOG_UNAVAILABLE } recording_catalog_result_t;

typedef struct {
    char name[RECORDING_CATALOG_NAME_CAPACITY];
    char started_at[RECORDING_CATALOG_TIME_CAPACITY];
    recording_item_type_t type;
    recording_item_state_t state;
    recording_item_audio_t audio;
    bool duration_known;
    unsigned int duration_seconds;
    uint64_t size_bytes;
} recording_catalog_item_t;

typedef struct {
    unsigned int page;
    unsigned int page_size;
    unsigned int total;
    size_t count;
    recording_catalog_item_t items[RECORDING_CATALOG_PAGE_SIZE];
} recording_catalog_page_t;

bool recording_catalog_init(const char *directory, const char *event_log_path);
void recording_catalog_shutdown(void);
recording_catalog_result_t recording_catalog_get_page(
    recording_filter_t filter, unsigned int page,
    recording_catalog_page_t *output);
recording_catalog_result_t recording_catalog_open_download(
    const char *name, int *fd, uint64_t *size_bytes);
```

The test must create a temporary directory containing 20 completed manual/alarm files, a malformed log line, a `MANUAL+ALARM` line, an old alarm line without duration, one symlink, and one `.mkv.part`. Stub `recording_service_get_status()` with one active session so the ordered result has 21 records. Define this test helper before the assertions:

```c
static const recording_catalog_item_t *find_item(
    const recording_catalog_page_t *page, const char *name)
{
    for(size_t i = 0u; i < page->count; ++i) {
        if(strcmp(page->items[i].name, name) == 0) {
            return &page->items[i];
        }
    }
    return NULL;
}

assert(recording_catalog_get_page(RECORDING_FILTER_ALL, 1u, &page)
       == RECORDING_CATALOG_OK);
assert(page.page_size == 20u && page.total == 21u && page.count == 20u);
assert(recording_catalog_get_page(RECORDING_FILTER_ALL, 2u, &page)
       == RECORDING_CATALOG_OK && page.count == 1u);
assert(recording_catalog_get_page(RECORDING_FILTER_MANUAL, 1u, &page)
       == RECORDING_CATALOG_OK);
assert(find_item(&page, "manual-2026-07-25_20-00-00-0001.mkv") != NULL);
assert(recording_catalog_get_page(RECORDING_FILTER_ALARM, 1u, &page)
       == RECORDING_CATALOG_OK);
const recording_catalog_item_t *combined = find_item(
    &page, "manual-2026-07-25_20-00-00-0001.mkv");
assert(combined != NULL && combined->type == RECORDING_ITEM_MANUAL_ALARM);
const recording_catalog_item_t *old_alarm = find_item(
    &page, "alarm-2026-07-25_19-00-00-0002.mkv");
assert(old_alarm != NULL && old_alarm->duration_known == false);
assert(recording_catalog_open_download("../events.log", &fd, &size)
       == RECORDING_CATALOG_INVALID);
assert(recording_catalog_open_download(
           "manual-2026-07-25_18-00-00-0003.mkv", &fd, &size)
       == RECORDING_CATALOG_NOT_FOUND);
assert(recording_catalog_open_download(
           "manual-2026-07-25_21-00-00-0004.mkv.part", &fd, &size)
       == RECORDING_CATALOG_INVALID);
```

- [ ] **Step 2: Run the test and confirm the missing-module failure**

Run on Ubuntu:

```sh
cc -std=c11 -Wall -Wextra -Werror -pthread \
  -Iintegrations/lvgl_hmi_lab/src \
  integrations/lvgl_hmi_lab/tests/test_recording_catalog.c \
  integrations/lvgl_hmi_lab/src/recording_catalog.c \
  -o /tmp/test_recording_catalog
```

Expected: compilation fails because `recording_catalog.h/.c` behavior is not implemented yet.

- [ ] **Step 3: Implement bounded scan, merge, filter, and download open**

Implementation requirements:

```c
/* Completed files are authoritative; only these patterns are accepted. */
static bool is_completed_name(const char *name);
static bool parse_started_at(const char *name,
                             char output[RECORDING_CATALOG_TIME_CAPACITY]);
static void merge_log_line(const char *line, metadata_entry_t entries[21],
                           size_t entry_count);
static bool matches_filter(recording_item_type_t type,
                           recording_filter_t filter);
```

Open the events directory once with `O_RDONLY | O_DIRECTORY | O_CLOEXEC`. Build the current set of at most 20 completed files, then scan `events.log` and retain metadata only for those names plus the current session. Prefer `RECORDING` results, add alarm classification from linked `ALARM` lines, derive active state from `reason_history`, sort newest first by parsed filename timestamp and name, then page.

For downloads, reject names outside `[A-Za-z0-9._-]`, `..`, non-MKV names, and `.part`; call `openat(directory_fd, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW)`, then `fstat()` and require `S_ISREG`.

- [ ] **Step 4: Run the standalone test and inspect memory bounds**

Run the command from Step 2, then:

```sh
/tmp/test_recording_catalog
```

Expected: `recording catalog tests passed`. Confirm there is no allocation proportional to the full length of `events.log`.

- [ ] **Step 5: Commit the catalog**

```sh
git add integrations/lvgl_hmi_lab/src/recording_catalog.* \
  integrations/lvgl_hmi_lab/tests/test_recording_catalog.c
git commit -m "feat: add recording catalog"
```

---

### Task 2: HTTP Recording Contract

**Files:**
- Create: `integrations/lvgl_hmi_lab/src/web_recording_api.h`
- Create: `integrations/lvgl_hmi_lab/src/web_recording_api.c`
- Create: `integrations/lvgl_hmi_lab/tests/test_web_recording_api.c`

**Interfaces:**
- Consumes: `recording_catalog_page_t` from Task 1.
- Produces: strict target parsers and a bounded JSON response used by Task 3.

- [ ] **Step 1: Write failing parser and JSON tests**

Define:

```c
#define WEB_RECORDING_JSON_CAPACITY 16384u
bool web_recording_parse_list_target(const char *target,
                                     recording_filter_t *filter,
                                     unsigned int *page);
bool web_recording_parse_download_target(
    const char *target, char name[RECORDING_CATALOG_NAME_CAPACITY]);
bool web_recording_format_page_json(
    const recording_catalog_page_t *page,
    char output[WEB_RECORDING_JSON_CAPACITY], size_t *length);
```

Assert default `/api/recordings` maps to `all, 1`, query order is accepted, unknown/duplicate keys and page zero are rejected, `%2f`, slashes, backslashes, `..`, `.part`, and non-MKV downloads are rejected, and all JSON strings are escaped. Assert `MANUAL_ALARM` and `FALLBACK_NO_AUDIO` use stable API names and active items emit `"download_url":null`.

- [ ] **Step 2: Run and confirm failure**

```sh
cc -std=c11 -Wall -Wextra -Werror \
  -Iintegrations/lvgl_hmi_lab/src \
  integrations/lvgl_hmi_lab/tests/test_web_recording_api.c \
  integrations/lvgl_hmi_lab/src/web_recording_api.c \
  -o /tmp/test_web_recording_api
```

Expected: missing implementation failure.

- [ ] **Step 3: Implement exact parsing and bounded JSON writing**

Parse only the request target, never the entire raw request. Accept optional `type=all|manual|alarm` and positive decimal `page`; reject integer overflow, duplicate keys, fragments, percent-encoded path separators, and unknown query keys. Use a cursor-based `snprintf` writer that checks remaining bytes after every field. Generate download URLs only from already validated completed names.

- [ ] **Step 4: Run and pass the HTTP contract tests**

```sh
/tmp/test_web_recording_api
```

Expected: `web recording API tests passed`.

- [ ] **Step 5: Commit the HTTP contract**

```sh
git add integrations/lvgl_hmi_lab/src/web_recording_api.* \
  integrations/lvgl_hmi_lab/tests/test_web_recording_api.c
git commit -m "feat: define recording web API"
```

---

### Task 3: Web Page and Bounded Download Worker

**Files:**
- Create: `integrations/lvgl_hmi_lab/src/web_monitor_page.h`
- Create: `integrations/lvgl_hmi_lab/src/web_monitor_page.c`
- Modify: `integrations/lvgl_hmi_lab/src/web_monitor_service.h`
- Modify: `integrations/lvgl_hmi_lab/src/web_monitor_service.c`

**Interfaces:**
- Consumes: all Task 1 and Task 2 APIs.
- Produces: `GET /api/recordings` and requests such as `GET /recordings/manual-2026-07-25_20-00-00-0001.mkv` while retaining `/`, `/api/state`, and `/snapshot.bmp`.

- [ ] **Step 1: Record failing static/API checks**

Before implementation, verify these currently fail:

```sh
grep -q '/api/recordings' integrations/lvgl_hmi_lab/src/web_monitor_service.c
grep -q '录像记录' integrations/lvgl_hmi_lab/src/web_monitor_page.c
```

Expected: both commands return nonzero.

- [ ] **Step 2: Move the embedded page and implement the approved UI**

Export `web_monitor_page` and `web_monitor_page_length`. The page must contain:

```html
<nav class="tabs" aria-label="监控视图">
  <button data-tab="live" class="active">实时监控</button>
  <button data-tab="recordings">录像记录</button>
</nav>
<div class="filters" role="group" aria-label="录像类型">
  <button data-type="all" class="active">全部</button>
  <button data-type="manual">手动录像</button>
  <button data-type="alarm">报警录像</button>
</div>
```

Use a desktop table and a mobile stacked-row media query. Show type, local start time, formatted duration, formatted bytes, audio state, and download action. Poll every 5 seconds only when the recording tab and document are visible; retain filter/page; stop the existing one-second live poll while its tab is hidden. Provide loading, empty, error, and recording states without nested cards or playback elements.

- [ ] **Step 3: Extend Web initialization and routes**

Change initialization to:

```c
bool web_monitor_service_init(uint16_t port,
                              const char *camera_device,
                              int camera_width,
                              int camera_height,
                              const char *recording_directory,
                              const char *event_log_path);
```

Initialize the catalog before listener creation and close it during shutdown. Parse the first request line into a bounded method and target. Route list requests through Task 2, translate catalog `INVALID` to 400 and `UNAVAILABLE` to 503, and send the generated JSON.

- [ ] **Step 4: Implement one active plus two queued downloads**

Add a download worker, mutex, condition variable, and a two-entry pending queue. A download route calls `recording_catalog_open_download()` before enqueueing. The worker sends headers and 64 KiB chunks, aborting after 10 seconds without progress. The accept loop retains ownership of non-download sockets; queued download sockets transfer ownership to the download worker. Shutdown rejects new queue entries, closes queued sockets, wakes and joins the worker, then closes the catalog.

- [ ] **Step 5: Run static checks and review existing routes**

```sh
grep -q '/api/recordings' integrations/lvgl_hmi_lab/src/web_monitor_service.c
grep -q '录像记录' integrations/lvgl_hmi_lab/src/web_monitor_page.c
grep -q 'ffprobe' integrations/lvgl_hmi_lab/src/web_monitor_page.c && exit 1 || true
```

Expected: first two pass; no `ffprobe` reference. Review that `/api/state` and `/snapshot.bmp` still use `Cache-Control: no-store`.

- [ ] **Step 6: Commit Web management**

```sh
git add integrations/lvgl_hmi_lab/src/web_monitor_page.* \
  integrations/lvgl_hmi_lab/src/web_monitor_service.*
git commit -m "feat: add web recording management"
```

---

### Task 4: Asynchronous Time Synchronization

**Files:**
- Create: `integrations/lvgl_hmi_lab/src/time_sync_service.h`
- Create: `integrations/lvgl_hmi_lab/src/time_sync_service.c`
- Create: `integrations/lvgl_hmi_lab/tests/test_time_sync_policy.c`
- Modify: `integrations/lvgl_hmi_lab/main.c`
- Modify: `integrations/lvgl_hmi_lab/src/model.c`

**Interfaces:**
- Consumes: `recording_service_get_status()` to defer adjustment while busy.
- Produces: `time_sync_service_init()` and `time_sync_service_shutdown()`.

- [ ] **Step 1: Write failing policy tests**

Public API:

```c
bool time_sync_service_init(void);
void time_sync_service_shutdown(void);
bool time_sync_parse_servers(const char *value,
                             char servers[4][254], size_t *count);
unsigned int time_sync_retry_delay(unsigned int failure_count);
```

Assert the defaults are accepted, empty/5-host/254-byte/underscore/shell-metacharacter inputs are rejected, and failure counts map to `15, 60, 300, 1800, 3600, 3600` seconds.

- [ ] **Step 2: Run and confirm failure**

```sh
cc -std=c11 -Wall -Wextra -Werror -pthread \
  -Iintegrations/lvgl_hmi_lab/src \
  integrations/lvgl_hmi_lab/tests/test_time_sync_policy.c \
  integrations/lvgl_hmi_lab/src/time_sync_service.c \
  -o /tmp/test_time_sync_policy
```

Expected: missing implementation failure.

- [ ] **Step 3: Implement the worker without a shell**

Parse `EDGE_NTP_SERVERS`, defaulting to `ntp.aliyun.com pool.ntp.org`. Before each attempt, defer 15 seconds unless recording state is `IDLE`. Launch `ntpdate` directly with `fork()` followed immediately by `execvp()`, poll `waitpid(..., WNOHANG)`, and terminate after 15 seconds or shutdown. On exit zero, launch `hwclock -w` with the same bounded child helper, log success, and stop retrying. Rate-limit failure output to one line per attempt.

- [ ] **Step 4: Integrate timezone and lifecycle**

At the start of `main()` before timestamped services:

```c
(void)setenv("TZ", "Asia/Shanghai", 1);
tzset();
```

Start time sync after `recording_service_init()` and shut it down before `recording_service_shutdown()`. Initialization failure prints one message and does not abort `model_init()`.

- [ ] **Step 5: Run the policy test**

```sh
/tmp/test_time_sync_policy
```

Expected: `time sync policy tests passed`.

- [ ] **Step 6: Commit time synchronization**

```sh
git add integrations/lvgl_hmi_lab/src/time_sync_service.* \
  integrations/lvgl_hmi_lab/tests/test_time_sync_policy.c \
  integrations/lvgl_hmi_lab/main.c integrations/lvgl_hmi_lab/src/model.c
git commit -m "feat: add asynchronous time sync"
```

---

### Task 5: Alarm Metadata, Build Wiring, and Overlay Copy

**Files:**
- Modify: `integrations/lvgl_hmi_lab/src/alarm_event_service.c`
- Modify: `integrations/lvgl_hmi_lab/src/model.c`
- Modify: `integrations/lvgl_hmi_lab/CMakeLists.txt`
- Modify: `integrations/lvgl_hmi_lab/apply.sh`

**Interfaces:**
- Consumes: new modules and extended Web initializer from Tasks 1-4.
- Produces: a complete generated LVGL project and duration metadata for new alarm recordings.

- [ ] **Step 1: Add alarm duration to the success log**

When `completion_available`, append:

```c
"video=%s video_result=%s audio=%u audio_result=%s duration=%u"
```

using `completion.duration_seconds`. Do not add a fake duration to linked sessions that have not completed; their later `RECORDING` line remains authoritative.

- [ ] **Step 2: Wire production sources and default Release**

Before `add_subdirectory(lvgl)`:

```cmake
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
```

Add `recording_catalog.c`, `web_recording_api.c`, `web_monitor_page.c`, and `time_sync_service.c` to `lvgl_hmi_lab`. Do not add the standalone tests or call `enable_testing()`.

- [ ] **Step 3: Update model Web arguments and overlay copy list**

Pass `ALARM_EVENT_DIRECTORY` and `ALARM_EVENT_LOG_PATH` to `web_monitor_service_init()`. Add every new production `.c/.h` file to the `apply.sh` source list. Keep test sources in the repository only; the generated target project does not need them.

- [ ] **Step 4: Verify the overlay manifest**

```sh
for f in recording_catalog web_recording_api web_monitor_page time_sync_service; do
  grep -q "${f}.c" integrations/lvgl_hmi_lab/CMakeLists.txt
  grep -q "${f}.c" integrations/lvgl_hmi_lab/apply.sh
  grep -q "${f}.h" integrations/lvgl_hmi_lab/apply.sh
done
```

Expected: all checks pass; `grep -q 'enable_testing' integrations/lvgl_hmi_lab/CMakeLists.txt` returns nonzero.

- [ ] **Step 5: Commit integration wiring**

```sh
git add integrations/lvgl_hmi_lab/src/alarm_event_service.c \
  integrations/lvgl_hmi_lab/src/model.c \
  integrations/lvgl_hmi_lab/CMakeLists.txt integrations/lvgl_hmi_lab/apply.sh
git commit -m "build: wire recording management services"
```

---

### Task 6: LVGL Video Page Readability

**Files:**
- Modify: `integrations/lvgl_hmi_lab/src/page_video.c`

**Interfaces:**
- Consumes: existing LVGL fonts, recording status snapshot, and 640x360 image descriptor.
- Produces: stable high-contrast video-page layout with unchanged controls.

- [ ] **Step 1: Capture the current low-contrast source assertions**

Confirm the current title and camera status do not set a font or text color:

```sh
grep -n 'lv_label_set_text(title, "视频监控")' integrations/lvgl_hmi_lab/src/page_video.c
grep -n 'status_label = lv_label_create' integrations/lvgl_hmi_lab/src/page_video.c
```

- [ ] **Step 2: Implement fixed header and information bands**

Create a 52-pixel `0x151B22` header band. Set title font to `ui_font_cn_28()` and color `0xFFFFFF`. Add a fixed 12-pixel camera LED plus a fixed-width status label using `ui_font_cn_20()` and `0xE8EEF5`; use `0x35F29A` for running and `0xFFB84D`/`0xFF6B6B` for initialization/failure.

Use a 44-pixel `0x151B22` information band below the unchanged 640x360 preview. Set sensor text to `0xD8E2F0`, FPS to white, and preserve a separate fixed 56-pixel recording-control band. Keep the 180x44 recording button and existing state machine.

- [ ] **Step 3: Make state updates change color without changing geometry**

Add one helper that updates camera LED/color/text for initializing, running, and failed states. Keep label widths fixed, use long mode for clipping/wrapping inside the status region, and ensure dynamic error text never moves the preview, FPS, or recording button.

- [ ] **Step 4: Review all 1024x600 bounds**

Calculate positions against the content area: header, 660x380 preview panel, 44-pixel information band, and recording band must fit without overlap. Verify `VIDEO_W` and `VIDEO_H` remain 640 and 360 and `video_timer` remains 100 ms.

- [ ] **Step 5: Commit the visual update**

```sh
git add integrations/lvgl_hmi_lab/src/page_video.c
git commit -m "style: improve video page readability"
```

---

### Task 7: Documentation and Ubuntu Verification

**Files:**
- Modify: `integrations/lvgl_hmi_lab/README.md`

**Interfaces:**
- Consumes: all implemented behavior.
- Produces: reproducible overlay, Release build, deployment, Web, time, and diagnostic commands.

- [ ] **Step 1: Update build and deployment documentation**

Change the CMake example to include `-DCMAKE_BUILD_TYPE=Release`. Add `/etc/localtime` setup for `Asia/Shanghai`, optional `EDGE_NTP_SERVERS`, Web tabs/list/download behavior, trusted-LAN restriction, and explicit non-goals.

- [ ] **Step 2: Generate a fresh overlay on Ubuntu**

```sh
./integrations/lvgl_hmi_lab/apply.sh \
  ~/imx6ull_lvgl/lvgl_hmi_lab \
  ~/imx6ull_lvgl/lvgl_hmi_lab_web_recordings
```

Expected: output is created without copying prior build caches.

- [ ] **Step 3: Compile focused tests without CTest**

Run the three direct test commands from Tasks 1, 2, and 4. Expected: all three print their pass messages.

- [ ] **Step 4: Cross-compile a clean Release binary**

```sh
cmake -S ~/imx6ull_lvgl/lvgl_hmi_lab_web_recordings \
  -B ~/imx6ull_lvgl/lvgl_hmi_lab_web_recordings/build-web-recordings \
  -DCMAKE_TOOLCHAIN_FILE=toolchain-imx6ull.cmake \
  -DCMAKE_BUILD_TYPE=Release
cmake --build ~/imx6ull_lvgl/lvgl_hmi_lab_web_recordings/build-web-recordings \
  --target lvgl_hmi_lab --parallel
file ~/imx6ull_lvgl/lvgl_hmi_lab_web_recordings/build-web-recordings/lvgl_hmi_lab
```

Expected: ARM 32-bit LSB EABI5. Inspect `flags.make` for `-O3 -DNDEBUG` plus existing ARMv7-A/Thumb/NEON/hard-float flags.

- [ ] **Step 5: Commit documentation**

```sh
git add integrations/lvgl_hmi_lab/README.md
git commit -m "docs: document web recording deployment"
```

---

### Task 8: Development-Board Acceptance and Progress

**Files:**
- Modify: `progress.md` only after observed results are supplied.

**Interfaces:**
- Consumes: Release ARM binary from Task 7 and real hardware.
- Produces: acceptance evidence and an updated handoff record.

- [ ] **Step 1: Verify Web list and direct download**

Open the board's port 8080 address in a browser, exercise both tabs, filters, pagination, and recording transition. Download the newest MKV and compare its hash with the value printed by:

```sh
latest=$(find /root/edge-av-monitor/events -maxdepth 1 -name '*.mkv' \
  -type f -printf '%T@ %p\n' | sort -nr | head -n 1 | cut -d' ' -f2-)
sha256sum "$latest"
```

Expected: downloaded size and SHA256 match; VLC reaches the end with audio.

- [ ] **Step 2: Verify download security and responsiveness**

```sh
curl -i 'http://127.0.0.1:8080/recordings/../events.log'
curl -i 'http://127.0.0.1:8080/recordings/example.mkv.part'
top -b -d 1 -n 3 | grep -E 'CPU|Cpu|lvgl|ffmpeg|ffprobe'
```

Expected: invalid downloads are rejected, no `ffprobe` appears, Web state/snapshot remain responsive during a valid download, and recording-time LVGL video stays at or above 20 FPS.

- [ ] **Step 3: Verify time with and without network**

Start once without network and once after restoring network. Confirm LVGL starts immediately, then:

```sh
date
hwclock -r
```

Expected: both converge to CST after successful NTP, and a later offline reboot restores the written RTC time.

- [ ] **Step 4: Re-run recording regression checks**

Verify manual recording, alarm recording, manual-plus-alarm linking, page switching, STM32 online status, Web live preview, 600-second auto-stop, 20-file retention, and:

```sh
ls -l /root/edge-av-monitor/events/*.part 2>/dev/null
```

Expected: no residual `.part` after normal finalization.

- [ ] **Step 5: Update progress after evidence is received**

Record the exact build hash, binary SHA256, measured FPS/CPU, Web checks, security responses, time-sync results, and remaining risks in `progress.md`. Keep it uncommitted unless the user explicitly asks to commit it.

---

## Plan Self-Review

- Spec coverage: catalog, combined classification, pagination, polling, secure direct download, bounded concurrency, LVGL visual hierarchy, alarm duration, asynchronous NTP/RTC, default Release, docs, and board acceptance each have a task.
- Placeholder scan: every implementation step names concrete code, commands, and expected results; no unresolved marker remains.
- Type consistency: Tasks 2 and 3 consume the exact catalog enums and page type declared in Task 1; model lifecycle and Web initializer changes are wired in Task 5; production source names match CMake/apply steps.
