#include "numeric_text.h"
#include "conversion.h"
#include "currency.h"
#include "decimal_type.h"
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <limits.h>

static int numeric_text_space(uint16_t c) {
    return vbvrt_conversion_space(c);
}

static int numeric_radix_digit(uint16_t c) {
    return c >= '0' && c <= '9' ?
        c - '0'
    : c >= 'A' && c <= 'F' ?
        c - 'A' + 10
    : c >= 'a' && c <= 'f' ?
        c - 'a' + 10
    :
        -1;
}

/* Whether the first character after leading whitespace is '&'. */
int vbvrt_numeric_is_radix(const uint16_t *text, uint32_t n) {
    uint32_t i = 0;
    while (i < n && numeric_text_space(text[i])) i++;
    return i < n && text[i] == '&';
}

/* "&H" hexadecimal, or "&O" octal, which also accepts the bare "&". Only
   outer whitespace is allowed: "-&H10" and "&H10&" fail with 13. The digits
   are two's complement at the target's width, as OleAut32 reads them at every
   captured LCID (2026-12-18):
   - 16 bits (Integer): "&HFFFF" is -1. A wider value is read at 32 bits, so
     "&HFFFFFFFF" is also -1 and "&H10000" overflows the caller's range.
   - 32 bits (Long and the other types): "&HFFFF" is 65535, "&HFFFFFFFF" -1.
   - 64 bits (LongLong): "&HFFFFFFFF" is 4294967295.
   A value wider than 32 bits is a LongLong otherwise: "&H100000000" is 2^32.
   UNSURE: values wider than 32 bits outside LongLong, the reading of 64-bit
   values ("&HFFFFFFFFFFFFFFFF" is -1 here) and error 6 beyond 64 bits have
   not been measured. */
struct ExpectedInt64 vbvrt_numeric_radix_width(
    const uint16_t *text, uint32_t n, int width
) {
    uint32_t i = 0;
    while (i < n && numeric_text_space(text[i])) i++;
    if (i == n || text[i] != '&') return (struct ExpectedInt64) { .err_code = 13 };
    i++;

    int shift = 3;
    if (i < n && (text[i] == 'H' || text[i] == 'h')) {
        shift = 4;
        i++;
    } else if (i < n && (text[i] == 'O' || text[i] == 'o')) {
        i++;
    }

    uint64_t raw = 0;
    uint32_t digits = 0;
    while (i < n) {
        int d = numeric_radix_digit(text[i]);
        if (d < 0 || d >= 1 << shift) break;
        if (raw >> (64 - shift)) return (struct ExpectedInt64) { .err_code = 6 };
        raw = (raw << shift) | (uint64_t)d;
        digits++;
        i++;
    }
    while (i < n && numeric_text_space(text[i])) i++;
    if (!digits || i < n) return (struct ExpectedInt64) { .err_code = 13 };
    int64_t value = width == 16 && raw <= UINT16_MAX ?
        (int16_t)(uint16_t)raw
    : width != 64 && raw <= UINT32_MAX ?
        (int32_t)(uint32_t)raw
    :
        (int64_t)raw;
    return (struct ExpectedInt64) { .value = value };
}

struct ExpectedInt64 vbvrt_numeric_radix(const uint16_t *text, uint32_t n) {
    return vbvrt_numeric_radix_width(text, n, 32);
}

int vbvrt_numeric_parse(
    NumericDecimal *out, const uint16_t *text, uint32_t length,
    const VbaLocale *locale
) {
    return vbvrt_numeric_parse_width(out, text, length, 32, locale);
}

static size_t numeric_match(const uint16_t *text, size_t n, const uint16_t *word) {
    if (!word || !*word) return 0;
    size_t i = 0;
    while (word[i]) {
        if (i == n || text[i] != word[i]) return 0;
        i++;
    }
    return i;
}

static void numeric_trim(VbaNumericText *text) {
    while (text->length && numeric_text_space(*text->text)) {
        text->text++;
        text->length--;
    }
    while (text->length && numeric_text_space(text->text[text->length - 1])) {
        text->length--;
    }
}

static size_t numeric_suffix(const VbaNumericText *text, const uint16_t *word) {
    if (!word) return 0;
    size_t n = 0;
    while (word[n]) n++;
    return n && n <= text->length &&
        numeric_match(text->text + text->length - n, n, word) ? n : 0;
}

int vbvrt_numeric_prepare(
    VbaNumericText *out, const uint16_t *text, size_t length,
    const VbaLocale *locale
) {
    if (!text) return 13;
    const VbaLocale *data = vbvrt_locale_data(locale);
    VbaNumericText value = { .text = text, .length = length, .locale = data };
    numeric_trim(&value);
    int sign = 0;
    int currency = 0;
    if (!data->iso && value.length && value.text[0] == '(') {
        if (value.length < 2 || value.text[value.length - 1] != ')') return 13;
        value.text++;
        value.length -= 2;
        value.negative = 1;
        sign = 1;
        numeric_trim(&value);
    }
    for (;;) {
        size_t n = numeric_match(value.text, value.length, data->negative_sign);
        int minus = n != 0;
        if (!n && value.length && value.text[0] == '+') n = 1;
        if (n) {
            if (sign) return 13;
            sign = 1;
            value.negative = minus;
            value.text += n;
            value.length -= n;
        } else if (!data->iso && (n = numeric_match(value.text, value.length, data->currency_symbol))) {
            if (currency) return 13;
            currency = 1;
            value.text += n;
            value.length -= n;
        } else if (!data->iso && (n = numeric_suffix(&value, data->negative_sign))) {
            if (sign) return 13;
            sign = 1;
            value.negative = 1;
            value.length -= n;
        } else if (!data->iso && value.length && value.text[value.length - 1] == '+') {
            if (sign) return 13;
            sign = 1;
            value.length--;
        } else if (!data->iso && (n = numeric_suffix(&value, data->currency_symbol))) {
            if (currency) return 13;
            currency = 1;
            value.length -= n;
        } else {
            break;
        }
        numeric_trim(&value);
    }
    if (!value.length) return 13;
    *out = value;
    return 0;
}

uint32_t vbvrt_numeric_token(
    const uint16_t *text, size_t length, const VbaLocale *data, size_t *used
) {
    size_t n = numeric_match(text, length, data->decimal_separator);
    if (!n && !data->iso) n = numeric_match(text, length, data->currency_decimal_separator);
    if (n) {
        *used = n;
        return '.';
    }
    if (!data->iso) {
        n = numeric_match(text, length, data->group_separator);
        if (!n) n = numeric_match(text, length, data->currency_group_separator);
        /* ASCII space is a grouping alias for narrow NBSP (P2) and for
           the older NBSP locale data (P7). This does not make NBSP an
           alias for narrow NBSP in the newer data. */
        if (!n && *text == ' ' && data->group_separator &&
            (data->group_separator[0] == 0x202f || data->group_separator[0] == 0x00a0) &&
            !data->group_separator[1]
        ) n = 1;
        if (n) {
            *used = n;
            return VBA_NUMERIC_GROUP;
        }
    }
    n = numeric_match(text, length, data->negative_sign);
    *used = n ? n : 1;
    if (n) return '-';
    /* A literal dot is valid only when it matched a configured token. */
    return *text == '.' ? VBA_NUMERIC_INVALID : *text;
}

int vbvrt_numeric_parse_width(
    NumericDecimal *out, const uint16_t *text, uint32_t length, int radix_bits,
    const VbaLocale *locale
) {
    locale = vbvrt_locale_data(locale);
    if (vbvrt_numeric_is_radix(text, length)) {
        struct ExpectedInt64 n = vbvrt_numeric_radix_width(text, length, radix_bits);
        if (n.err_code) return n.err_code;
        NumericDecimal d = { .negative = n.value < 0 };
        uint64_t magnitude = n.value < 0 ?
            UINT64_C(0) - (uint64_t)n.value : (uint64_t)n.value;
        d.magnitude = vbvrt_nb_u64(magnitude);
        *out = d;
        return 0;
    }
    if (!length || length > 1024) return 13;
    VbaNumericText value;
    int error = vbvrt_numeric_prepare(&value, text, length, locale);
    if (error) return error;
    uint16_t normalized[1025];
    uint32_t used = 0;
    if (value.negative) normalized[used++] = '-';
    int digits = 0, exponent = 0;
    for (size_t at = 0; at < value.length;) {
        size_t consumed;
        uint32_t c = vbvrt_numeric_token(
            value.text + at, value.length - at, value.locale, &consumed
        );
        at += consumed;
        if (c == VBA_NUMERIC_GROUP) {
            if (!digits || exponent) return 13;
            continue;
        }
        if (c == VBA_NUMERIC_INVALID) return 13;
        if (c == 'E' || c == 'e' || c == 'D' || c == 'd') exponent = 1;
        if (c >= '0' && c <= '9') digits++;
        normalized[used++] = (uint16_t)c;
    }
    return vbvrt_numeric_parse_universal(out, normalized, used);
}

int vbvrt_numeric_parse_universal(
    NumericDecimal *out, const uint16_t *text, uint32_t length
) {
    if(!length || length>1024)return 13;
    char ascii[1025];
    for(uint32_t i=0;i<length;i++){if(text[i]>127 || !text[i])return 13;ascii[i]=(char)text[i];}
    ascii[length]=0;char *p=ascii;
    while(*p==' '||*p=='\t'||*p=='\r'||*p=='\n')p++;
    NumericDecimal d={0};if(*p=='-'||*p=='+')d.negative=*p++=='-';
    int digits=0,point=0,overflow=0;
    while((*p>='0'&&*p<='9') || (*p=='.'&&!point)) {
        if(*p=='.'){point=1;p++;continue;}
        overflow|=vbvrt_nb_mul_small(&d.magnitude,10);NumericBig next=vbvrt_nb_add(d.magnitude,vbvrt_nb_u64((unsigned)(*p-'0')));overflow|=nb_compare(next,d.magnitude)<0;d.magnitude=next;
        digits++;d.scale+=point;p++;
    }
    if(!digits)return 13;
    if(*p=='e'||*p=='E'||*p=='d'||*p=='D') {
        p++;int negative=0,exponent=0;
        if(*p=='-'||*p=='+')negative=*p++=='-';
        if(*p<'0'||*p>'9')return 13;
        while(*p>='0'&&*p<='9'){if(exponent<10000)exponent=exponent*10+(*p-'0');p++;}
        if(exponent>10000)exponent=10000;
        d.scale+=negative?exponent:-exponent;
    }
    while(*p==' '||*p=='\t'||*p=='\r'||*p=='\n')p++;
    if(*p)return 13;
    if(overflow)return 6;
    while(d.scale<0){if(vbvrt_nb_mul_small(&d.magnitude,10))return 6;d.scale++;}
    *out=d;return 0;
}

int vbvrt_numeric_format(char *out,NumericDecimal d) {
    if(vbvrt_nb_zero(d.magnitude))d.negative=0;
    char reverse[80];int count=0;
    do {reverse[count++]=(char)('0'+vbvrt_nb_div_small(&d.magnitude,10));}while(!vbvrt_nb_zero(d.magnitude));
    int used=0;if(d.negative)out[used++]='-';
    if(count<=d.scale){out[used++]='0';out[used++]='.';for(int i=count;i<d.scale;i++)out[used++]='0';}
    for(int i=count-1;i>=0;i--){out[used++]=reverse[i];if(i==d.scale && d.scale && count>d.scale)out[used++]='.';}
    if(d.scale){while(used && out[used-1]=='0')used--;if(used && out[used-1]=='.')used--;}
    if(used==0 || (used==1&&out[0]=='-'))out[used++]='0';out[used]=0;return used;
}

int vbvrt_date_valid(double n) {return isfinite(n) && n>-657435.0 && n<2958466.0;}

static int date_leap(int y){return !(y%4) && (y%100 || !(y%400));}

static int64_t date_year_days(int y){int64_t n=y-1;return n*365+n/4-n/100+n/400;}

static const int date_months[]={31,28,31,30,31,30,31,31,30,31,30,31};
int vbvrt_date_valid_day(int year, int month, int day) {
    return month >= 1 && month <= 12 && day >= 1 &&
        day <= date_months[month - 1] + (month == 2 && date_leap(year));
}

int vbvrt_date_parse_with_clock_error(
    double *out, int *clock_failed, const uint16_t *units, uint32_t n,
    const VbaLocale *locale
) {
    locale = vbvrt_locale_data(locale);
    *clock_failed = 0;
    if (!locale->iso) {
        return vbvrt_date_parse_named(out, clock_failed, units, n, locale);
    }
    while (n && vbvrt_conversion_space(*units)) {
        units++;
        n--;
    }
    while (n && vbvrt_conversion_space(units[n - 1])) n--;
    if (n != 8 && n != 10 && n != 19) return 13;
    for (uint32_t i = 0; i < n; i++) {
        uint16_t separator = 0;
        if (n != 8 && (i == 4 || i == 7)) {
            separator = '-';
        } else if (n == 19 && i == 10) {
            separator = ' ';
        } else if (
            (n == 8 && (i == 2 || i == 5)) ||
            (n == 19 && (i == 13 || i == 16))
        ) {
            separator = ':';
        }
        if (separator) {
            if (units[i] != separator) return 13;
        } else if (units[i] < '0' || units[i] > '9') {
            return 13;
        }
    }
    return vbvrt_date_parse_universal(out, units, n);
}

int vbvrt_date_parse(
    double *out, const uint16_t *units, uint32_t n, const VbaLocale *locale
) {
    int clock_failed;
    return vbvrt_date_parse_with_clock_error(out, &clock_failed, units, n, locale);
}

int vbvrt_date_parse_universal(double *out,const uint16_t *units,uint32_t n) {
    if(!n || n>128)return 13;char text[129];
    for(uint32_t i=0;i<n;i++){if(units[i]>127 || !units[i])return 13;text[i]=(char)units[i];}text[n]=0;
    while(n && (text[n-1]==' ' || text[n-1]=='\t'))text[--n]=0;
    int y=1899,m=12,d=30,h=0,minute=0,s=0,used=0,date=0;
    if(n>=10 && text[4]=='-' && text[7]=='-') {
        if(sscanf(text,"%4d-%2d-%2d%n",&y,&m,&d,&used)!=3)return 13;date=1;
    }
    if(date) {if(used!=10)return 13;for(int i=0;i<10;i++)if(i!=4 && i!=7 && (text[i]<'0'||text[i]>'9'))return 13;}
    char *p=text+used;
    if(date && *p) {if(*p!='T' && *p!=' ')return 13;p++;if(!*p)return 13;}
    if(*p) {
        if(strlen(p)!=8 || p[2]!=':' || p[5]!=':')return 13;
        for(int i=0;i<8;i++)if(i!=2 && i!=5 && (p[i]<'0'||p[i]>'9'))return 13;
        int count=0;if(sscanf(p,"%2d:%2d:%2d%n",&h,&minute,&s,&count)!=3)return 13;p+=count;
    }
    while(*p==' '||*p=='\t')p++;
    if (
        *p || (!date && !used && p == text) ||
        y < 100 || y > 9999 || !vbvrt_date_valid_day(y, m, d) ||
        h < 0 || h > 23 || minute < 0 || minute > 59 || s < 0 || s > 59
    ) return 13;
    int64_t days=date_year_days(y)+d-1;
    for(int i=1;i<m;i++)days+=date_months[i-1]+(i==2&&date_leap(y));
    int64_t epoch=date_year_days(1899)+363;
    double fraction=(h*3600+minute*60+s)/86400.0;
    *out=(double)(days-epoch)+(days<epoch?-fraction:fraction);return 0;
}

VbaDateFields vbvrt_date_fields(double n) {
    int64_t days = (int64_t)trunc(n) + date_year_days(1899) + 363;
    int y = 100;
    while (y < 9999 && date_year_days(y + 1) <= days) y++;
    int day = (int)(days - date_year_days(y));
    int m = 1;
    while (m < 12 && day >= date_months[m - 1] + (m == 2 && date_leap(y))) {
        day -= date_months[m - 1] + (m == 2 && date_leap(y));
        m++;
    }
    /* Recover whole seconds at the Date range boundaries, as the builtins do. */
    int seconds = (int)floor(fabs(n - trunc(n)) * 86400.0 + 0.0001);
    if (seconds > 86399) seconds = 86399;
    return (VbaDateFields) {
        .year = y,
        .month = m,
        .day = day + 1,
        .hour = seconds / 3600,
        .minute = seconds / 60 % 60,
        .second = seconds % 60,
    };
}


int vbvrt_numeric_decimal_finish(VbaDecimal *out,NumericDecimal d,int digit,int sticky) {
    for(;;) {
        while(d.scale>28 || !nb_fits96(d.magnitude)) {
            if(d.scale<=0)return 6;
            sticky|=digit!=0;digit=(int)vbvrt_nb_div_small(&d.magnitude,10);d.scale--;
        }
        NumericBig rounded=d.magnitude;
        if(digit>5 || (digit==5 && (sticky || (rounded.w[0]&1)))) rounded=vbvrt_nb_add(rounded,vbvrt_nb_u64(1));
        if(nb_fits96(rounded)) {
            VbaDecimal result={0};
            result.lo=vbvrt_nb_low64(rounded);result.hi=rounded.w[2];
            result.scale=(uint8_t)d.scale;
            result.sign=d.negative && !vbvrt_nb_zero(rounded)?0x80:0;
            *out=result;return 0;
        }
        if(!d.scale)return 6;
        sticky|=digit!=0;digit=(int)vbvrt_nb_div_small(&d.magnitude,10);d.scale--;
    }
}

int vbvrt_numeric_integer_from_decimal(
    int64_t *out, NumericDecimal d,
    uint64_t positive_limit, uint64_t negative_limit
) {
    int digit = 0, sticky = 0;
    d.magnitude = vbvrt_nb_round_scale(d.magnitude, &d.scale, 0, &digit, &sticky);
    if (digit > 5 || (digit == 5 && (sticky || (d.magnitude.w[0] & 1)))) {
        d.magnitude = vbvrt_nb_add(d.magnitude, vbvrt_nb_u64(1));
    }
    uint64_t limit = d.negative ? negative_limit : positive_limit;
    if (!vbvrt_nb_fits64(d.magnitude) || vbvrt_nb_low64(d.magnitude) > limit) return 6;
    uint64_t bits = vbvrt_nb_low64(d.magnitude);
    if (d.negative) bits = UINT64_C(0) - bits;
    int64_t result;
    memcpy(&result, &bits, sizeof(result));
    *out = result;
    return 0;
}

int vbvrt_numeric_currency_from_decimal(int64_t *out, NumericDecimal d) {
    while (d.scale < 4) {
        if (vbvrt_nb_mul_small(&d.magnitude, 10)) return 6;
        d.scale++;
    }
    int digit = 0, sticky = 0;
    d.magnitude = vbvrt_nb_round_scale(d.magnitude, &d.scale, 4, &digit, &sticky);
    uint64_t limit = (uint64_t)INT64_MAX + (unsigned)d.negative;
    if (
        !vbvrt_nb_fits64(d.magnitude) || vbvrt_nb_low64(d.magnitude) > limit ||
        (vbvrt_nb_low64(d.magnitude) == limit && (digit || sticky))
    ) return 6;
    if (digit > 5 || (digit == 5 && (sticky || (d.magnitude.w[0] & 1)))) {
        d.magnitude = vbvrt_nb_add(d.magnitude, vbvrt_nb_u64(1));
    }
    uint64_t raw = vbvrt_nb_low64(d.magnitude);
    if (d.negative) raw = UINT64_C(0) - raw;
    int64_t result;
    memcpy(&result, &raw, sizeof(raw));
    *out = result;
    return 0;
}

int32_t vbv_currency_from_text(
    int64_t *out, const uint16_t *text, uint32_t length,
    const VbaLocale *locale
) {
    NumericDecimal d = {0};
    int error = vbvrt_numeric_parse(&d, text, length, locale);
    if (error) return error;
    int64_t result;
    error = vbvrt_numeric_currency_from_decimal(&result, d);
    if (error) return error;
    *out = result;
    return 0;
}

ExpectedVbaDecimal vbvrt_decimal_from_text(
    const uint16_t *text,
    uint32_t length,
    const VbaLocale *locale
) {
    NumericDecimal d = {0};
    int error = vbvrt_numeric_parse(&d, text, length, locale);
    if (error) return (ExpectedVbaDecimal) { .err_code = (uint16_t)error };
    VbaDecimal result;
    error = vbvrt_numeric_decimal_finish(&result, d, 0, 0);
    if (error) return (ExpectedVbaDecimal) { .err_code = (uint16_t)error };
    if (!vbvrt_locale_data(locale)->iso) {
        while (result.scale) {
            NumericBig magnitude = vbvrt_nb_u64(result.lo);
            magnitude.w[2] = result.hi;
            if (vbvrt_nb_div_small(&magnitude, 10)) break;
            result.lo = vbvrt_nb_low64(magnitude);
            result.hi = magnitude.w[2];
            result.scale--;
        }
        result.sign = d.negative ? 0x80 : 0;
    }
    result.reserved = 0;
    return (ExpectedVbaDecimal) { .decimal = result };
}
