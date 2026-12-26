#include "internal.h"
#include "../layer_00/clock.h"
#include "../layer_00/numeric_text.h"
#include <math.h>
#include <limits.h>
#include <stdbool.h>
#include <string.h>

int32_t vbv_timer(float *out) {
    float value=0;int32_t error=vbvrt_timer_read(&value);
    if(!error && (!isfinite(value) || value<0 || value>86400))error=5;
    if(!error)memcpy(out,&value,sizeof(value));return error;
}

static const int month_days[]={31,28,31,30,31,30,31,31,30,31,30,31};
static int leap(int year) {return year%4==0 && (year%100!=0 || year%400==0);}

static int32_t read_clock_time(VbaLocalTime *now) {
    int32_t error = vbvrt_local_clock_read(now);
    if (error) return error;
    if (now->hour < 0 || now->hour > 23 || now->minute < 0 || now->minute > 59 ||
        now->second < 0 || now->second > 59
    ) {
        return 6;
    }
    return 0;
}

static int32_t local_date_time(VbaVariant *out, bool include_time) {
    VbaLocalTime now;
    int32_t error = read_clock_time(&now);
    if (error) return error;
    if (now.year < 100 || now.year > 9999 || now.month < 1 || now.month > 12 ||
        now.day < 1 || now.day > month_days[now.month - 1] + (now.month == 2 && leap(now.year))
    ) {
        return 6;
    }

    double date = 0;
    error = vbv_dateserial_date(&date, (int16_t)now.year, (int16_t)now.month, (int16_t)now.day);
    if (error) return error;
    if (include_time) {
        double fraction = (now.hour * 3600 + now.minute * 60 + now.second) / 86400.0;
        date += date < 0 ? -fraction : fraction;
    }
    if (!vbvrt_date_valid(date)) return 6;

    *out = (VbaVariant){.vt = V_DATE, .value.r8 = date};
    return 0;
}

int32_t vbv_date(VbaVariant *out) {
    return local_date_time(out, false);
}

int32_t vbv_now(VbaVariant *out) {
    return local_date_time(out, true);
}

int32_t vbv_time(VbaVariant *out) {
    VbaLocalTime now;
    int32_t error = read_clock_time(&now);
    if (error) return error;

    double time;
    error = timeserial_date(&time, (int16_t)now.hour, (int16_t)now.minute, (int16_t)now.second);
    if (error) return error;

    *out = (VbaVariant){.vt = V_DATE, .value.r8 = time};
    return 0;
}

static int32_t clock_string(
    VbaString *out, double date, VbaDatePicture picture, const VbaLocale *locale
) {
    locale = vbvrt_locale_data(locale);
    int length = vbvrt_date_format_picture(NULL, date, picture, locale);
    uint16_t *units = vbvrt_bstr_alloc(NULL, (uint32_t)length);
    if (!units) return 14;
    vbvrt_date_format_picture(units, date, picture, locale);

    *out = (VbaString){.data = units};
    return 0;
}

int32_t vbv_date_string(VbaString *out, const VbaLocale *locale) {
    VbaVariant date;
    int32_t error = vbv_date(&date);
    if (error) return error;
    return clock_string(out, date.value.r8, VBA_DATE_SHORT, locale);
}

int32_t vbv_time_string(VbaString *out, const VbaLocale *locale) {
    VbaVariant time;
    int32_t error = vbv_time(&time);
    if (error) return error;
    return clock_string(out, time.value.r8, VBA_TIME_LONG, locale);
}

static int64_t floor_div(int64_t n,int64_t divisor) {
    int64_t q=n/divisor;return q-(n%divisor<0);
}
static int64_t year_days(int year) {
    int64_t n=(int64_t)year-1;
    return 365*n+floor_div(n,4)-floor_div(n,100)+floor_div(n,400);
}
static int64_t epoch(void) {return year_days(1899)+363;}
/* Caller validates Date first. Recover whole seconds without a day carry. */
static int time_seconds(double date) {
    double seconds=floor(fabs(date-trunc(date))*86400.0+0.0001);
    return seconds>86399 ? 86399 : (int)seconds;
}
static void date_fields(double date,int *year,int *month,int *day) {
    int64_t days=(int64_t)trunc(date)+epoch();int low=100,high=10000;
    while(low+1<high){int middle=low+(high-low)/2;if(year_days(middle)<=days)low=middle;else high=middle;}
    int d=(int)(days-year_days(low)),m=0;
    while(m<11 && d>=month_days[m]+(m==1 && leap(low))){d-=month_days[m]+(m==1 && leap(low));m++;}
    *year=low;*month=m+1;*day=d+1;
}

int32_t vbv_dateserial_date(double *out,int16_t year,int16_t month,int16_t day) {
    int y=year;
    if(y>=0 && y<=99)y+=y<=29?2000:1900;
    if(y<100 || y>9999)return 5;
    int offset=(int)month-1,years=(int)floor_div(offset,12);
    y+=years;int m=offset-years*12; /* zero-based normalized month */
    int64_t days=year_days(y)+(int)day-1;
    for(int i=0;i<m;i++)days+=month_days[i]+(i==1 && leap(y));
    if(days<year_days(100) || days>=year_days(10000))return 5;
    *out=(double)(days-epoch());return 0;
}
int32_t timeserial_date(double *out,int16_t hour,int16_t minute,int16_t second) {
    int32_t seconds=(int32_t)hour*3600+(int32_t)minute*60+second;
    *out=(double)seconds/86400.0;return 0;
}
int32_t vbv_datepart_value(int16_t *out,double date,int32_t component) {
    if(component<VBA_DATE_YEAR || component>VBA_DATE_SECOND)return 5;
    if(!vbvrt_date_valid(date))return 6;
    int result;
    if(component>=VBA_DATE_HOUR) {
        /* Compensate for representational error at whole-second boundaries,
           including the largest Date serials, without carrying into a new day. */
        int n=time_seconds(date);
        result=component==VBA_DATE_HOUR ? n/3600 : component==VBA_DATE_MINUTE ? n/60%60 : n%60;
    } else {
        int year,month,day;date_fields(date,&year,&month,&day);
        result=component==VBA_DATE_YEAR ? year : component==VBA_DATE_MONTH ? month : day;
    }
    *out=(int16_t)result;return 0;
}
static int constructor(
    VbaVariant *out, const VbaVariant *a, const VbaVariant *b, const VbaVariant *c, int time,
    const VbaLocale *conversion_locale
) {
    int16_t x=0,y=0,z=0;double value=0;
    int error=vbv_variant_to(&x,a,V_I2, conversion_locale);
    if(!error)error=vbv_variant_to(&y,b,V_I2, conversion_locale);
    if(!error)error=vbv_variant_to(&z,c,V_I2, conversion_locale);
    if(!error)error=time ? timeserial_date(&value,x,y,z) : vbv_dateserial_date(&value,x,y,z);
    if(!error)*out=(VbaVariant){.vt=V_DATE,.value.r8=value};
    return error;
}
int32_t vbv_dateserial(
    VbaVariant *out, const VbaVariant *year, const VbaVariant *month, const VbaVariant *day,
    const VbaLocale *conversion_locale
) {
    return constructor(out,year,month,day,0, conversion_locale);
}
int32_t vbv_timeserial(
    VbaVariant *out, const VbaVariant *hour, const VbaVariant *minute, const VbaVariant *second,
    const VbaLocale *conversion_locale
) {
    return constructor(out,hour,minute,second,1, conversion_locale);
}
int32_t vbv_date_component(
    VbaVariant *out, const VbaVariant *source, int32_t component, const VbaLocale *conversion_locale
) {
    if(component<VBA_DATE_YEAR || component>VBA_DATE_SECOND)return 5;
    VbaVariant owner={0},value={0},converted={0},result={0};
    int error=vbvrt_object_operand(&owner,&source, conversion_locale);
    if(!error)error=vbvrt_borrow(&value,source);
    if(!error && value.vt==V_NULL)result.vt=V_NULL;
    else if(!error) {
        error=vbvrt_convert(&converted,&value,V_DATE, conversion_locale);
        if(!error){result.vt=V_I2;error=vbv_datepart_value(&result.value.i2,converted.value.r8,component);}
    }
    vbv_variant_clear(&owner);vbv_variant_clear(&converted);
    if(!error)*out=result;
    return error;
}
int32_t weekday_date(int16_t *out,double date,int32_t first_day) {
    if(first_day<1 || first_day>7)return 5;
    if(!vbvrt_date_valid(date))return 6;
    int day=((int32_t)trunc(date)+7-first_day)%7;
    if(day<0)day+=7;
    *out=(int16_t)(day+1);return 0;
}
int32_t vbv_weekday(
    VbaVariant *out, const VbaVariant *source, const VbaVariant *first_day,
    const VbaLocale *conversion_locale
) {
    int32_t first=0;int error=vbv_variant_to(&first,first_day,V_I4, conversion_locale);if(error)return error;
    if(first<1 || first>7)return 5;
    VbaVariant owner={0},value={0},converted={0},result={0};
    error=vbvrt_object_operand(&owner,&source, conversion_locale);
    if(!error)error=vbvrt_borrow(&value,source);
    if(!error && value.vt==V_NULL)result.vt=V_NULL;
    else if(!error) {
        error=vbvrt_convert(&converted,&value,V_DATE, conversion_locale);
        if(!error){result.vt=V_I2;error=weekday_date(&result.value.i2,converted.value.r8,first);}
    }
    vbv_variant_clear(&owner);vbv_variant_clear(&converted);
    if(!error)*out=result;
    return error;
}
static int32_t locale_name(VbaString *out, const uint16_t *name) {
    uint32_t length = 0;
    while (name[length]) length++;
    uint16_t *units = vbvrt_bstr_alloc(name, length);
    if (!units) return 14;

    *out = (VbaString){.data = units};
    return 0;
}
int32_t vbv_month_name(
    VbaString *out, int32_t month, int16_t abbreviate, const VbaLocale *locale
) {
    if (month < 1 || month > 12) return 5;
    locale = vbvrt_locale_data(locale);
    return locale_name(
        out, abbreviate ? locale->abbreviated_months[month - 1] : locale->months[month - 1]
    );
}
int32_t vbv_weekday_name(
    VbaString *out, int32_t weekday, int16_t abbreviate, int32_t first_day,
    const VbaLocale *locale
) {
    if (weekday < 1 || weekday > 7) return 5;
    int32_t week = 0;
    int32_t error = vbvrt_week_selectors(&first_day, &week, locale);
    if (error) return error;

    /* first_day counts from Sunday = 1; the locale lists the days from Monday. */
    int32_t day = (first_day + weekday + 4) % 7;
    locale = vbvrt_locale_data(locale);
    return locale_name(out, abbreviate ? locale->abbreviated_days[day] : locale->days[day]);
}
int32_t vbv_datetime_text_date(
    double *out, const VbaString *source, int32_t time_only,
    const VbaLocale *locale
) {
    if(time_only!=0 && time_only!=1)return 5;
    int length=vbvrt_slen(source);if(length<1 || length>128)return 13;
    uint16_t units[128];for(int i=0;i<length;i++)units[i]=vbvrt_unit(source,i);
    double date = 0;
    int error = vbvrt_date_parse(&date, units, (uint32_t)length, locale);
    if (error) return error;
    if(!vbvrt_date_valid(date))return 13;
    *out=time_only ? (double)time_seconds(date)/86400.0 : trunc(date);
    return 0;
}
int32_t vbv_datetime_text(
    VbaVariant *out, const VbaString *source, int32_t time_only, const VbaLocale *conversion_locale
) {
    double date = 0;
    int error = vbv_datetime_text_date(
        &date, source, time_only, conversion_locale
    );
    if(!error)*out=(VbaVariant){.vt=V_DATE,.value.r8=date};
    return error;
}

enum {INTERVAL_YEAR=1,INTERVAL_QUARTER,INTERVAL_MONTH,INTERVAL_YEARDAY,INTERVAL_DAY,
      INTERVAL_WEEKDAY,INTERVAL_WEEK,INTERVAL_HOUR,INTERVAL_MINUTE,INTERVAL_SECOND};
static int interval_code(const VbaString *text) {
    static const char *const names[]={"yyyy","q","m","y","d","w","ww","h","n","s"};
    int n=vbvrt_slen(text);if(n<1 || n>4)return 0;
    for(int i=0;i<10;i++) {
        int j=0;while(j<n && names[i][j]) {uint16_t unit=vbvrt_unit(text,j);if(unit>='A' && unit<='Z')unit+=32;if(unit!=(unsigned char)names[i][j])break;j++;}
        if(j==n && !names[i][j])return i+1;
    }
    return 0;
}
static int week_options(int32_t first,int32_t week) {return first<1 || first>7 || week<1 || week>3 ? 5 : 0;}
int32_t vbvrt_week_selectors(int32_t *first, int32_t *week, const VbaLocale *locale) {
    if (*first < 0 || *first > 7 || *week < 0 || *week > 3) return 5;
    locale = vbvrt_locale_data(locale);
    if (*first == 0) *first = (locale->first_day_of_week + 1) % 7 + 1;
    if (*week == 0) {
        static const int32_t rules[] = {1, 3, 2};
        *week = rules[locale->first_week_of_year];
    }
    return 0;
}

static int64_t week_start(int year,int first,int week) {
    int64_t january=year_days(year)-epoch();
    int offset=(int)((january+7-first)%7);if(offset<0)offset+=7;
    int64_t start=january-offset;
    if((week==2 && 7-offset<4) || (week==3 && offset))start+=7;
    return start;
}

int32_t vbvrt_week_number(int16_t *out, double date, int32_t first, int32_t week, int legacy) {
    if (!vbvrt_date_valid(date)) return 6;
    int year, month, day;
    date_fields(date, &year, &month, &day);
    int64_t days = (int64_t)trunc(date);
    int64_t start = week_start(year, first, week);
    if (days < start) {
        start = week_start(year - 1, first, week);
    } else if (week != 1) {
        int64_t next = week_start(year + 1, first, week);
        /* The first day of a leap year's four-day week can report 53 in the
           preceding December. See the P7 audit at
           llvm/audits/locale-data/2026-12-20-p7 and Microsoft's report:
           https://learn.microsoft.com/en-us/office/troubleshoot/access/functions-return-wrong-week-number */
        if (days >= next && !(legacy && week == 2 && leap(year + 1) && days == next)) {
            start = next;
        }
    }
    *out = (int16_t)((days - start) / 7 + 1);
    return 0;
}

static int32_t datepart_value(
    int16_t *out, double date, int code, int32_t first, int32_t week, int legacy
) {
    if (!code) return 5;
    if (code == INTERVAL_WEEK) return vbvrt_week_number(out, date, first, week, legacy);
    if (!vbvrt_date_valid(date)) return 6;
    static const int components[] = {
        [INTERVAL_YEAR] = VBA_DATE_YEAR, [INTERVAL_MONTH] = VBA_DATE_MONTH,
        [INTERVAL_DAY] = VBA_DATE_DAY, [INTERVAL_HOUR] = VBA_DATE_HOUR,
        [INTERVAL_MINUTE] = VBA_DATE_MINUTE, [INTERVAL_SECOND] = VBA_DATE_SECOND
    };
    if (components[code]) return vbv_datepart_value(out, date, components[code]);
    if (code == INTERVAL_WEEKDAY) return weekday_date(out, date, first);
    int year, month, day;
    date_fields(date, &year, &month, &day);
    int result = code == INTERVAL_QUARTER ? (month - 1) / 3 + 1 :
        (int)((int64_t)trunc(date) + epoch() - year_days(year) + 1);
    *out = (int16_t)result;
    return 0;
}

int32_t vbv_datepart_date_locale(
    int16_t *out, double date, const VbaString *interval, int32_t first, int32_t week,
    int32_t dialect, const VbaLocale *locale
) {
    int code = interval_code(interval);
    if (!code) return 5;
    int error = vbvrt_week_selectors(&first, &week, locale);
    if (error) return error;
    int legacy = dialect == VBA_FORMAT_DIALECT_VB6 && vbvrt_locale_data(locale)->emulate_vba_week_number_bug;
    return datepart_value(out, date, code, first, week, legacy);
}

static int interval_count(int32_t *out,double number) {
    if(!isfinite(number))return 6;
    double base=floor(number),fraction=number-base;
    double rounded=fraction<0.5?base:fraction>0.5?base+1:fmod(base,2)==0?base:base+1;
    if(rounded<INT32_MIN || rounded>INT32_MAX)return 6;
    *out=(int32_t)rounded;return 0;
}
static int encode_civil(double *out,double civil) {
    double day=floor(civil),fraction=civil-day;
    if(day<year_days(100)-epoch() || day>=year_days(10000)-epoch())return 5;
    double value=day<0?day-fraction:day+fraction;
    if(!vbvrt_date_valid(value))return 5;
    *out=value;return 0;
}
int32_t vbv_dateadd_date(double *out,double date,double number,const VbaString *interval) {
    int code=interval_code(interval);if(!code)return 5;
    int32_t count=0;int error=interval_count(&count,number);if(error)return error;
    if(!vbvrt_date_valid(date))return 6;
    if(!count){*out=date;return 0;}
    double fraction=fabs(date-trunc(date));
    if(code<=INTERVAL_MONTH) {
        int year,month,day;date_fields(date,&year,&month,&day);
        int64_t months=(int64_t)year*12+month-1+(int64_t)count*(code==INTERVAL_YEAR?12:code==INTERVAL_QUARTER?3:1);
        int64_t new_year=floor_div(months,12);if(new_year<100 || new_year>9999)return 5;
        month=(int)(months-new_year*12)+1;year=(int)new_year;
        int last=month_days[month-1]+(month==2 && leap(year));if(day>last)day=last;
        int64_t days=year_days(year)+day-1-epoch();for(int i=1;i<month;i++)days+=month_days[i-1]+(i==2 && leap(year));
        return encode_civil(out,(double)days+fraction);
    }
    double unit=code==INTERVAL_WEEK?604800:code==INTERVAL_HOUR?3600:code==INTERVAL_MINUTE?60:code==INTERVAL_SECOND?1:86400;
    /* Work in seconds before crossing the epoch. Subtracting a fractional day
       from a negative serial otherwise leaves cancellation noise near midnight.
       Recover exact whole-second inputs within the existing Date tolerance. */
    double seconds=fraction*86400.0,whole=floor(seconds+0.5);
    if(fabs(seconds-whole)<0.0001)seconds=whole;
    return encode_civil(out,(trunc(date)*86400.0+seconds+(double)count*unit)/86400.0);
}
static int64_t date_boundary(double date,int code,int first) {
    int64_t day=(int64_t)trunc(date);
    if(code<=INTERVAL_MONTH) {
        int year,month,d;date_fields(date,&year,&month,&d);(void)d;
        return code==INTERVAL_YEAR?year:code==INTERVAL_QUARTER?(int64_t)year*4+(month-1)/3:(int64_t)year*12+month-1;
    }
    if(code==INTERVAL_WEEK)return floor_div(day+7-first,7);
    if(code>=INTERVAL_HOUR) {
        int unit=code==INTERVAL_HOUR?3600:code==INTERVAL_MINUTE?60:1;
        return day*(86400/unit)+time_seconds(date)/unit;
    }
    return day;
}
int32_t vbv_datediff_date(int32_t *out,double date1,double date2,const VbaString *interval,int32_t first,int32_t week) {
    int code=interval_code(interval);if(!code)return 5;
    int error=week_options(first,week);if(error)return error;
    if(!vbvrt_date_valid(date1) || !vbvrt_date_valid(date2))return 6;
    int64_t result=date_boundary(date2,code,first)-date_boundary(date1,code,first);
    if(code==INTERVAL_WEEKDAY)result/=7;
    if(result<INT32_MIN || result>INT32_MAX)return 6;
    *out=(int32_t)result;return 0;
}
static int interval_operand(VbaString *out,const VbaVariant *source) {
    VbaVariant value={0};int error=vbvrt_borrow(&value,source);if(error)return error;
    if(value.vt!=V_BSTR)return 13;
    *out=(VbaString){.data=value.value.pointer};return interval_code(out)?0:5;
}
static int date_operand(double *out,const VbaVariant *source, const VbaLocale *conversion_locale) {
    VbaVariant value={0};int error=vbvrt_convert(&value,source,V_DATE, conversion_locale);
    if(!error && !vbvrt_date_valid(value.value.r8))error=6;
    if(!error)*out=value.value.r8;vbv_variant_clear(&value);return error;
}
int32_t vbv_datepart_dialect(
    VbaVariant *out, const VbaVariant *interval, const VbaVariant *source, const VbaVariant *first,
    const VbaVariant *week, int32_t dialect, const VbaLocale *locale
) {
    VbaString text = {0};
    int error = interval_operand(&text, interval);
    if (error) return error;
    int32_t f, w;
    error = vbv_variant_to(&f, first, V_I4, locale);
    if (error) return error;
    error = vbv_variant_to(&w, week, V_I4, locale);
    if (error) return error;
    error = vbvrt_week_selectors(&f, &w, locale);
    if (error) return error;
    double date;
    error = date_operand(&date, source, locale);
    if (error) return error;
    VbaVariant result = {.vt = V_I2};
    int legacy = dialect == VBA_FORMAT_DIALECT_VB6 && vbvrt_locale_data(locale)->emulate_vba_week_number_bug;
    error = datepart_value(&result.value.i2, date, interval_code(&text), f, w, legacy);
    if (error) return error;
    *out = result;
    return 0;
}

int32_t vbv_dateadd(
    VbaVariant *out, const VbaVariant *interval, const VbaVariant *number, const VbaVariant *source,
    const VbaLocale *conversion_locale
) {
    VbaString text={0};double n=0,date=0;int32_t checked=0;VbaVariant result={.vt=V_DATE};
    int error=interval_operand(&text,interval);if(!error)error=vbv_variant_to(&n,number,V_R8, conversion_locale);
    if(!error)error=interval_count(&checked,n);if(!error)error=date_operand(&date,source, conversion_locale);
    if(!error)error=vbv_dateadd_date(&result.value.r8,date,n,&text);
    if(!error)*out=result;return error;
}
int32_t vbv_datediff(
    VbaVariant *out, const VbaVariant *interval, const VbaVariant *source1,
    const VbaVariant *source2, const VbaVariant *first, const VbaVariant *week,
    const VbaLocale *conversion_locale
) {
    VbaString text={0};int32_t f=0,w=0;double date1=0,date2=0;VbaVariant result={.vt=V_I4};
    int error=interval_operand(&text,interval);
    if(!error)error=vbv_variant_to(&f,first,V_I4, conversion_locale);if(!error)error=vbv_variant_to(&w,week,V_I4, conversion_locale);
    if(!error)error=week_options(f,w);if(!error)error=date_operand(&date1,source1, conversion_locale);if(!error)error=date_operand(&date2,source2, conversion_locale);
    if(!error)error=vbv_datediff_date(&result.value.i4,date1,date2,&text,f,w);
    if(!error)*out=result;return error;
}
