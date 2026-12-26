#ifndef VBA_STDLIB_DATETIME_H
#define VBA_STDLIB_DATETIME_H
#include "../layer_02/variant.h"

typedef enum {
    VBA_DATE_YEAR=1, VBA_DATE_MONTH=2, VBA_DATE_DAY=3,
    VBA_DATE_HOUR=4, VBA_DATE_MINUTE=5, VBA_DATE_SECOND=6
} VbaDateComponent;

/* Matches internal/vbaformat.Dialect in the compiler ABI. */
typedef enum {
    VBA_FORMAT_DIALECT_VBA,
    VBA_FORMAT_DIALECT_VB6
} VbaFormattingDialect;

/* Local date, date and time, or time of day at whole-second precision.
   Each returns Variant(Date) from one host snapshot and preserves output on failure. */
int32_t vbv_date(VbaVariant *out);
int32_t vbv_now(VbaVariant *out);
int32_t vbv_time(VbaVariant *out);

/* Local date and time in the selected short-date and long-time patterns. */
int32_t vbv_date_string(VbaString *out, const VbaLocale *locale);
int32_t vbv_time_string(VbaString *out, const VbaLocale *locale);

/* Gregorian profile, fixed 1930/2029 two-digit year window. Fresh outputs
   commit only on success. No host clock, locale, or Calendar state is read. */
int32_t vbv_dateserial_date(double *out,int16_t year,int16_t month,int16_t day);
int32_t timeserial_date(double *out,int16_t hour,int16_t minute,int16_t second);
int32_t vbv_datepart_value(int16_t *out,double date,int32_t component);
int32_t vbv_dateserial(
    VbaVariant *out, const VbaVariant *year, const VbaVariant *month, const VbaVariant *day,
    const VbaLocale *conversion_locale
);
int32_t vbv_timeserial(
    VbaVariant *out, const VbaVariant *hour, const VbaVariant *minute, const VbaVariant *second,
    const VbaLocale *conversion_locale
);
int32_t vbv_date_component(
    VbaVariant *out, const VbaVariant *source, int32_t component, const VbaLocale *conversion_locale
);
/* Explicit week starts 1..7; system-locale selection 0 is unsupported (5). */
int32_t weekday_date(int16_t *out,double date,int32_t first_day);
int32_t vbv_weekday(
    VbaVariant *out, const VbaVariant *source, const VbaVariant *first_day,
    const VbaLocale *conversion_locale
);
/* Names of the selected locale, as in the Format pictures mmmm, mmm, dddd and ddd.
   first_day 0 selects the first day of the week of the locale. */
int32_t vbv_month_name(
    VbaString *out, int32_t month, int16_t abbreviate, const VbaLocale *locale
);
int32_t vbv_weekday_name(
    VbaString *out, int32_t weekday, int16_t abbreviate, int32_t first_day,
    const VbaLocale *locale
);
/* Strict shared ISO parsing after declared String conversion; time_only is 0/1. */
int32_t vbv_datetime_text_date(
    double *out, const VbaString *source, int32_t time_only,
    const VbaLocale *locale
);
int32_t vbv_datetime_text(
    VbaVariant *out, const VbaString *source, int32_t time_only, const VbaLocale *conversion_locale
);
/* Case-insensitive interval codes yyyy/q/m/y/d/w/ww/h/n/s. */
int32_t vbv_datepart_date_locale(
    int16_t *out, double date, const VbaString *interval, int32_t first, int32_t week,
    int32_t dialect, const VbaLocale *locale
);
int32_t vbvrt_week_selectors(int32_t *first, int32_t *week, const VbaLocale *locale);
int32_t vbvrt_week_number(int16_t *out, double date, int32_t first, int32_t week, int legacy);
int32_t vbv_dateadd_date(double *out,double date,double number,const VbaString *interval);
int32_t vbv_datediff_date(int32_t *out,double date1,double date2,const VbaString *interval,int32_t first,int32_t week);
int32_t vbv_datepart_dialect(
    VbaVariant *out, const VbaVariant *interval, const VbaVariant *date, const VbaVariant *first,
    const VbaVariant *week, int32_t dialect, const VbaLocale *locale
);
int32_t vbv_dateadd(
    VbaVariant *out, const VbaVariant *interval, const VbaVariant *number, const VbaVariant *date,
    const VbaLocale *conversion_locale
);
int32_t vbv_datediff(
    VbaVariant *out, const VbaVariant *interval, const VbaVariant *date1, const VbaVariant *date2,
    const VbaVariant *first, const VbaVariant *week, const VbaLocale *conversion_locale
);
int32_t vbv_timer(float *out);
#endif
