#ifndef XTX_RTC_H
#define XTX_RTC_H

#include "types.h"

typedef struct datetime {
    int year, month, day, hour, minute, second;
} datetime_t;

void rtc_read(datetime_t *dt);
const char *month_name_ru(int month);

#endif
