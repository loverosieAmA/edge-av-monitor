#ifndef APP_H
#define APP_H

#include "lvgl/lvgl.h"

void app_create(void);
void app_switch_page(int page_id);

enum {
    PAGE_HOME = 0,
    PAGE_CONTROL,
    PAGE_CHART,
    PAGE_SETTING,
    PAGE_LOG,
    PAGE_VIDEO,
    PAGE_COUNT
};

#endif
