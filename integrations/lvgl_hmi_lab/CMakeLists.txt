cmake_minimum_required(VERSION 3.10)

project(lvgl_hmi_lab C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_subdirectory(lvgl)

add_executable(lvgl_hmi_lab
    main.c
    src/hal_fb.c
    src/app.c
    src/model.c
    src/page_home.c
    src/page_control.c
    src/page_chart.c
    src/page_setting.c
    src/page_log.c
    src/ui_theme.c
    src/ui_dialog.c
    src/fonts/font_cn_20.c
    src/fonts/font_cn_28.c
    src/sensor_mpu6050.c
    src/serial_comm.c
    src/alarm_event_service.c
    src/alarm_video_recorder.c
    src/event_log.c
    src/recording_encoder.c
    src/recording_service.c
    src/web_monitor_service.c
    src/edge/av_crc16.c
    src/edge/av_protocol.c
    src/edge/av_messages.c
    src/edge/av_state_store.c
    src/edge/av_serial_service.c
    src/edge/av_posix_serial.c
    src/v4l2_camera.c
    src/page_video.c
)

target_include_directories(lvgl_hmi_lab PRIVATE
    .
    src
    src/edge
    lvgl
)

target_link_libraries(lvgl_hmi_lab PRIVATE
    lvgl
    m
    pthread
)
add_executable(camera_test
    tools/camera_test.c
    src/v4l2_camera.c
)

target_include_directories(camera_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
