#include "rtc.h"
#include "io.h"

static uint8_t cmos_read(uint8_t reg)
{
    outb(0x70, reg | 0x80);
    return inb(0x71);
}

static bool update_in_progress(void)
{
    return (cmos_read(0x0A) & 0x80) != 0;
}

static int bcd_to_bin(uint8_t v)
{
    return (v & 0x0F) + ((v >> 4) * 10);
}

void rtc_read(datetime_t *dt)
{
    while (update_in_progress())
        ;

    uint8_t sec = cmos_read(0x00);
    uint8_t min = cmos_read(0x02);
    uint8_t hour = cmos_read(0x04);
    uint8_t day = cmos_read(0x07);
    uint8_t mon = cmos_read(0x08);
    uint8_t year = cmos_read(0x09);
    uint8_t century = cmos_read(0x32);
    uint8_t regB = cmos_read(0x0B);

    bool pm = (hour & 0x80) != 0;
    hour &= 0x7F;

    if (!(regB & 0x04)) {
        sec = (uint8_t)bcd_to_bin(sec);
        min = (uint8_t)bcd_to_bin(min);
        hour = (uint8_t)bcd_to_bin(hour);
        day = (uint8_t)bcd_to_bin(day);
        mon = (uint8_t)bcd_to_bin(mon);
        year = (uint8_t)bcd_to_bin(year);
        century = (uint8_t)bcd_to_bin(century);
    }

    if (!(regB & 0x02) && pm && hour < 12)
        hour = (uint8_t)(hour + 12);
    if (!(regB & 0x02) && !pm && hour == 12)
        hour = 0;

    int y = 2000 + year;
    if (century >= 19 && century <= 21)
        y = century * 100 + year;

    /* local time for Asia/Yekaterinburg (UTC+5) */
    hour = (uint8_t)(hour + 5);
    if (hour >= 24) {
        hour = (uint8_t)(hour - 24);
        day++;
        static const int mdays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        int mdays_feb = ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0) ? 29 : 28;
        int dim = (mon == 2) ? mdays_feb : mdays[mon - 1];
        if (day > dim) {
            day = 1;
            mon++;
            if (mon > 12) {
                mon = 1;
                y++;
            }
        }
    }

    dt->year = y;
    dt->month = mon;
    dt->day = day;
    dt->hour = hour;
    dt->minute = min;
    dt->second = sec;
}

const char *month_name_ru(int month)
{
    static const char *names[] = {
        "января", "февраля", "марта", "апреля", "мая", "июня",
        "июля", "августа", "сентября", "октября", "ноября", "декабря",
    };
    if (month < 1 || month > 12)
        return "";
    return names[month - 1];
}
