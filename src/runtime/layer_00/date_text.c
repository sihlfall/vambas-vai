#include "numeric_text.h"
#include "conversion.h"
#include "clock.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Date identifiers use the alphabets of the initial locale set. General VBA
   casing and collation remain separate from this parser. */
static uint16_t date_lower(uint16_t c, const VbaLocale *locale) {
    if ((locale->lcid & 0x3FF) == 0x1F) {
        if (c == 'I') return 0x131;
        if (c == 0x130) return 'i';
    }
    if (c == 0x11E || c == 0x15E) return c + 1;
    if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7)) return c + 32;
    return c;
}

static uint32_t date_match(
    const uint16_t *text, uint32_t n, const uint16_t *name, const VbaLocale *locale
) {
    uint32_t i = 0;
    while (name[i] && i < n && date_lower(text[i], locale) == date_lower(name[i], locale)) i++;
    return !name[i] ? i : 0;
}

static int date_order(const uint16_t *pattern) {
    int quoted = 0;
    for (uint32_t i = 0; pattern[i]; i++) {
        if (pattern[i] == '\'') quoted = !quoted;
        if (quoted) continue;
        if (pattern[i] == 'M') return 0;
        if (pattern[i] == 'd') {
            uint32_t start = i;
            while (pattern[i + 1] == 'd') i++;
            if (i - start < 2) return 1;
        }
        if (pattern[i] == 'y') return 2;
    }
    return 0;
}

typedef struct {
    int value;
    uint32_t digits;
    int month;
    uint16_t separator;
} DateToken;

static void date_trim(const uint16_t **text, uint32_t *n) {
    while (*n && vbvrt_conversion_space(**text)) {
        (*text)++;
        (*n)--;
    }
    while (*n && vbvrt_conversion_space((*text)[*n - 1])) (*n)--;
}

int vbvrt_date_parse_named(
    double *out, int *clock_failed, const uint16_t *text, uint32_t n,
    const VbaLocale *locale
) {
    date_trim(&text, &n);
    if (!n) return 13;
    DateToken tokens[6];
    int count = 0;
    int meridiem = -1;
    int universal_am = 0;
    while (n) {
        uint32_t matched = 0;
        int month = 0;
        int marker = -1;
        for (int m = 0; m < 12; m++) {
            const uint16_t *names[] = {
                locale->months[m], locale->abbreviated_months[m],
                locale->genitive_months[m], locale->abbreviated_genitive_months[m]
            };
            for (int i = 0; i < 4; i++) {
                uint32_t length = date_match(text, n, names[i], locale);
                if (length > matched) {
                    matched = length;
                    month = m + 1;
                }
            }
        }
        const uint16_t *markers[] = { locale->am, locale->pm, (const uint16_t *)u"AM", (const uint16_t *)u"PM" };
        for (int i = 0; i < 4; i++) {
            uint32_t length = date_match(text, n, markers[i], locale);
            if (length > matched) {
                matched = length;
                month = 0;
                marker = i % 2;
            }
        }
        DateToken token = {0};
        if (matched) {
            text += matched;
            n -= matched;
            if (marker >= 0) {
                date_trim(&text, &n);
                if (meridiem >= 0 || n || !count) return 13;
                meridiem = marker;
                universal_am = !marker && !*locale->am;
                break;
            }
            token.value = month;
            token.month = 1;
        } else {
            uint32_t value = 0;
            while (n && *text >= '0' && *text <= '9') {
                value = (value * 10 + *text - '0') & 65535;
                token.digits++;
                text++;
                n--;
            }
            if (!token.digits) return 13;
            token.value = value >= 32768 ? (int)value - 65536 : (int)value;
        }
        if (count == 6) return 13;
        uint32_t before = n;
        date_trim(&text, &n);
        int spaced = n != before;
        if (n && (*text == '/' || *text == '-' || *text == '.' || *text == ',' || *text == ':')) {
            token.separator = *text++;
            n--;
            date_trim(&text, &n);
            if (!n) return 13;
        } else if (spaced) {
            token.separator = ' ';
        }
        tokens[count++] = token;
        if (n && !token.separator && count < 2) return 13;
    }
    if (!count) return 13;
    int start = -1;
    int fields = 0;
    int dot_date = 0;
    for (uint32_t i = 0; locale->short_date[i]; i++) {
        if (locale->short_date[i] == '.') dot_date = 1;
    }
    for (int i = 0; i < count; i++) {
        uint16_t c = tokens[i].separator;
        if (c == ':' || (c == '.' && !dot_date)) {
            if (start < 0) start = i;
            if (i != start + fields) return 13;
            fields++;
        }
    }
    int h = 0;
    int minute = 0;
    int second = 0;
    if (start >= 0) {
        fields++;
        if (fields < 2 || fields > 3 || start + fields > count ||
            (start && start + fields != count)
        ) return 13;
        if ((start && tokens[start - 1].separator != ' ') ||
            (!start && fields < count && tokens[fields - 1].separator != ' ')
        ) return 13;
        int values[3] = {0};
        for (int i = 0; i < fields; i++) {
            DateToken token = tokens[start + i];
            if (token.month || token.value < 0 || token.digits > 2) return 13;
            values[i] = token.value;
        }
        h = values[0];
        minute = values[1];
        second = values[2];
        if (meridiem >= 0) {
            if (h < 1 || h > 12 || (universal_am && h != 12)) return 13;
            h = h % 12 + meridiem * 12;
        }
        if (h > 23 || minute > 59 || second > 59) return 13;
        memmove(tokens + start, tokens + start + fields, (count - start - fields) * sizeof(*tokens));
        count -= fields;
    } else if (meridiem >= 0) {
        return 13;
    }
    if (!count) {
        *out = (h * 3600 + minute * 60 + second) / 86400.0;
        return 0;
    }
    int y = 0;
    int m = 0;
    int d = 0;
    if (count != 2 && count != 3) return 13;
    DateToken a = tokens[0];
    DateToken b = tokens[1];
    int order = date_order(locale->short_date);
    if (count == 2) {
        int a_year = !a.month && (a.value > 31 || a.digits >= 3);
        int b_year = !b.month && (b.value > 31 || b.digits >= 3);
        if (a.month) {
            m = a.value;
            d = b.value;
            if (b_year) {
                y = b.value;
                d = 1;
            }
        } else if (b.month) {
            d = a.value;
            m = b.value;
            if (a_year) {
                y = a.value;
                d = 1;
            }
        } else if (a_year) {
            y = a.value;
            m = b.value;
            d = 1;
        } else if (b_year) {
            y = b.value;
            m = a.value;
            d = 1;
        } else {
            m = order == 0 ? a.value : b.value;
            d = order == 0 ? b.value : a.value;
            if (m > 12) {
                int swap = m;
                m = d;
                d = swap;
            }
        }
        if (!a_year && !b_year) {
            /* A leap year allows every day that could be valid in any year. */
            if (!vbvrt_date_valid_day(2000, m, d)) return 13;
            VbaLocalTime now;
            int error = vbvrt_local_clock_read(&now);
            if (error) {
                *clock_failed = 1;
                return error;
            }
            y = now.year;
        }
    } else if (count == 3) {
        DateToken c = tokens[2];
        if (a.month) {
            m = a.value;
            d = b.value;
            y = c.value;
        } else if (b.month) {
            m = b.value;
            y = a.digits >= 3 ? a.value : c.value;
            d = a.digits >= 3 ? c.value : a.value;
        } else if (c.month) {
            y = a.value;
            d = b.value;
            m = c.value;
        } else if (a.digits >= 3 || order == 2) {
            y = a.value;
            m = b.value;
            d = c.value;
        } else {
            m = order == 0 ? a.value : b.value;
            d = order == 0 ? b.value : a.value;
            y = c.value;
        }
        if (!a.month && !b.month && !c.month && m > 12) {
            int swap = m;
            m = d;
            d = swap;
        }
    } else {
        return 13;
    }
    if (y < 100) {
        y += locale->two_digit_year_max / 100 * 100;
        if (y > locale->two_digit_year_max) y -= 100;
    }
    if (y < 100 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31) return 13;
    char ascii[32];
    snprintf(ascii, sizeof(ascii), "%04d-%02d-%02d %02d:%02d:%02d", y, m, d, h, minute, second);
    uint16_t units[20];
    for (int i = 0; i < 19; i++) units[i] = (uint16_t)ascii[i];
    return vbvrt_date_parse_universal(out, units, 19);
}

static void date_unit(uint16_t *out, int *n, uint16_t c) {
    if (out) {
        out[*n] = c;
    }
    (*n)++;
}

uint32_t vbvrt_format_month_length(const uint16_t *name) {
    uint32_t length = 0;
    while (name[length]) length++;
    if (length && name[length - 1] == '.') length--;
    return length;
}

static void date_word(uint16_t *out, int *n, const uint16_t *text, int first, int trim_period) {
    uint32_t limit = first ? 1 : UINT32_MAX;
    if (first && text[0] >= 0xD800 && text[0] <= 0xDBFF && text[1] >= 0xDC00 && text[1] <= 0xDFFF) limit = 2;
    if (trim_period) limit = vbvrt_format_month_length(text);
    for (uint32_t i = 0; text[i] && i < limit; i++) {
        date_unit(out, n, text[i]);
    }
}

static void date_pattern(
    uint16_t *out, int *n, VbaDateFields date, const uint16_t *pattern, const VbaLocale *locale,
    int weekday, int format_month
) {
    int quoted = 0;
    int genitive = 0;
    for (uint32_t i = 0; pattern[i];) {
        uint16_t c = pattern[i];
        if (c == '\'') {
            quoted = !quoted;
            i++;
            continue;
        }
        uint32_t j = i + 1;
        while (pattern[j] == c) j++;
        if (!quoted && c == 'd' && j - i <= 2) genitive = 1;
        i = j;
    }
    quoted = 0;
    for (uint32_t i = 0; pattern[i];) {
        uint16_t c = pattern[i];
        if (c == '\'') {
            if (pattern[i + 1] == '\'') {
                date_unit(out, n, c);
                i += 2;
                continue;
            }
            quoted = !quoted;
            i++;
            continue;
        }
        if (quoted || !(c == 'd' || c == 'M' || c == 'y' || c == 'H' || c == 'h' || c == 'm' || c == 's' || c == 't')) {
            date_unit(out, n, c);
            i++;
            continue;
        }
        uint32_t j = i + 1;
        while (pattern[j] == c) j++;
        int width = (int)(j - i);
        int number = 0;
        const uint16_t *word = NULL;
        switch (c) {
        case 'y':
            number = width == 2 ? date.year % 100 : date.year;
            break;
        case 'M':
            number = date.month;
            if (width == 3) {
                word = genitive ? locale->abbreviated_genitive_months[number - 1] :
                    locale->abbreviated_months[number - 1];
            } else if (width == 4) {
                word = genitive ? locale->genitive_months[number - 1] : locale->months[number - 1];
            }
            break;
        case 'd':
            number = date.day;
            if (width == 3) word = locale->abbreviated_days[weekday];
            else if (width == 4) word = locale->days[weekday];
            break;
        case 'H':
            number = date.hour;
            break;
        case 'h':
            number = date.hour % 12;
            if (!number) number = 12;
            break;
        case 'm':
            number = date.minute;
            break;
        case 's':
            number = date.second;
            break;
        case 't':
            word = date.hour >= 12 ? locale->pm : locale->am;
            break;
        }
        if (word) {
            date_word(out, n, word, c == 't' && width == 1, format_month && c == 'M' && width == 3);
        } else {
            char digits[16];
            int padding = width == 2 || (c == 'y' && width == 4) ? width : 1;
            int count = snprintf(digits, sizeof(digits), "%0*d", padding, number);
            for (int k = 0; k < count; k++) {
                date_unit(out, n, (uint16_t)digits[k]);
            }
        }
        i = j;
    }
}

int vbvrt_date_format(uint16_t *out, double n, const VbaLocale *locale) {
    locale = vbvrt_locale_data(locale);
    VbaDateFields date = vbvrt_date_fields(n);
    int seconds = date.hour * 3600 + date.minute * 60 + date.second;
    int date_part = locale->iso ? !seconds || trunc(n) != 0 : trunc(n) != 0;
    int time_part = locale->iso ? seconds != 0 : seconds != 0 || trunc(n) == 0;
    int weekday = ((int)trunc(n) + 5) % 7;
    if (weekday < 0) weekday += 7;
    int used = 0;
    if (date_part) {
        date_pattern(out, &used, date, locale->short_date, locale, weekday, 0);
    }
    if (date_part && time_part) {
        date_unit(out, &used, ' ');
    }
    if (time_part) {
        date_pattern(out, &used, date, locale->time_format, locale, weekday, 0);
    }
    if (out) {
        out[used] = 0;
    }
    return used;
}

int vbvrt_date_round_for_format(double *out, double value) {
    if (!vbvrt_date_valid(value)) return 6;
    double day = trunc(value);
    double seconds = floor(fabs(value - day) * 86400.0 + 0.5);
    if (seconds == 86400.0) {
        day++;
        seconds = 0;
    }
    if (!vbvrt_date_valid(day)) return 6;
    double fraction = seconds / 86400.0;
    *out = day + (day < 0 ? -fraction : fraction);
    return 0;
}

int vbvrt_date_format_picture(
    uint16_t *out, double value, VbaDatePicture picture, const VbaLocale *locale
) {
    VbaDateFields date = vbvrt_date_fields(value);
    int weekday = ((int)trunc(value) + 5) % 7;
    if (weekday < 0) weekday += 7;
    int used = 0;
    if (picture == VBA_DATE_GENERAL) {
        int date_part = trunc(value) != 0;
        int time_part = !date_part || date.hour || date.minute || date.second;
        if (date_part) date_pattern(out, &used, date, locale->short_date, locale, weekday, 1);
        if (date_part && time_part) date_unit(out, &used, ' ');
        if (time_part) date_pattern(out, &used, date, locale->time_format, locale, weekday, 1);
    } else {
        const uint16_t *pictures[] = {
            [VBA_DATE_LONG] = locale->long_date,
            [VBA_DATE_SHORT] = locale->short_date,
            [VBA_TIME_LONG] = locale->time_format,
            [VBA_TIME_SHORT] = locale->short_time,
            [VBA_DATE_MEDIUM] = locale->medium_date,
            [VBA_TIME_MEDIUM] = locale->medium_time
        };
        date_pattern(out, &used, date, pictures[picture], locale, weekday, 1);
    }
    return used;
}
