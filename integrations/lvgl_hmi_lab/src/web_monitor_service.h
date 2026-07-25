#ifndef WEB_MONITOR_SERVICE_H
#define WEB_MONITOR_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

bool web_monitor_service_init(uint16_t port,
                              const char *camera_device,
                              int camera_width,
                              int camera_height,
                              const char *recording_directory,
                              const char *event_log_path);
void web_monitor_service_shutdown(void);

#endif
