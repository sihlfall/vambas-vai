#ifndef VBA_LOCALE_WINDOWS_H
#define VBA_LOCALE_WINDOWS_H

/* Startup/export only. Some NLS implementations reject abbreviated genitive
   queries with ERROR_INVALID_FLAGS. Read their date-picture form instead;
   conversion workers never call either Windows API. */
static int vbvrt_locale_windows_text(const WCHAR *name, LCTYPE type, WCHAR *out, int capacity) {
    if (GetLocaleInfoEx(name, type, out, capacity)) return 1;
    if (GetLastError() != ERROR_INVALID_FLAGS ||
        type < (LOCALE_SABBREVMONTHNAME1 | LOCALE_RETURN_GENITIVE_NAMES) ||
        type > ((LOCALE_SABBREVMONTHNAME1 + 11) | LOCALE_RETURN_GENITIVE_NAMES)
    ) return 0;
    SYSTEMTIME date = {
        .wYear = 2000,
        .wMonth = (WORD)(type - (LOCALE_SABBREVMONTHNAME1 | LOCALE_RETURN_GENITIVE_NAMES) + 1),
        .wDay = 1
    };
    WCHAR formatted[256];
    int n = GetDateFormatEx(name, 0, &date, L"d MMM", formatted, 256, NULL);
    if (n < 4 || formatted[0] != '1' || formatted[1] != ' ' || n - 2 > capacity) return 0;
    for (int i = 2; i < n; i++) {
        out[i - 2] = formatted[i];
    }
    return 1;
}

/* Owned backing storage is separate from the immutable published table. Both
   executable startup and LocaleExport use this reader and the same policies. */
typedef struct {
    char name[LOCALE_NAME_MAX_LENGTH];
    uint16_t text[6][256];
    uint16_t dates[69][256];
    char grouping[2][32];
    uint16_t medium_time[256];
    uint16_t short_time[256];
} VbaLocaleWindowsStorage;

/* P7 Medium/Short Time use these pictures, not NLS SSHORTTIME. Quote the
   effective separator so alphabetic punctuation cannot become pattern tokens. */
static int vbvrt_locale_windows_time_pattern(
    uint16_t *out, const uint16_t *separator, int medium
) {
    size_t bytes = medium ? 7 : 4;
    size_t text_bytes = 0;
    int quoted = 0;
    for (size_t i = 0; separator[i]; i++) {
        uint16_t c = separator[i];
        size_t width = c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
        if (c >= 0xd800 && c <= 0xdbff) {
            if (separator[i + 1] < 0xdc00 || separator[i + 1] > 0xdfff) return 0;
            width = 4;
            i++;
        } else if (c >= 0xdc00 && c <= 0xdfff) {
            return 0;
        }
        text_bytes += width;
        bytes += width + (c == '\'');
        if (c != '\'') quoted = 1;
        if (text_bytes > 64) return 0;
    }
    if (quoted) bytes += 2;
    if (bytes > 128) return 0;
    /* Empty/all-apostrophe literals need no surrounding quotes: wrapping ''
       would itself emit an extra apostrophe in the NLS pattern grammar. */
    size_t n = 0;
    out[n++] = medium ? 'h' : 'H';
    out[n++] = medium ? 'h' : 'H';
    if (quoted) out[n++] = '\'';
    for (size_t i = 0; separator[i]; i++) {
        out[n++] = separator[i];
        if (separator[i] == '\'') out[n++] = '\'';
    }
    if (quoted) out[n++] = '\'';
    out[n++] = 'm';
    out[n++] = 'm';
    if (medium) {
        out[n++] = ' ';
        out[n++] = 't';
        out[n++] = 't';
    }
    out[n] = 0;
    return 1;
}

static int vbvrt_locale_windows_read_text(const WCHAR *name, LCTYPE type, uint16_t *out) {
    return vbvrt_locale_windows_text(name, type, (WCHAR *)out, 256);
}

static int vbvrt_locale_windows_number(const WCHAR *name, LCTYPE type, uint8_t *out) {
    DWORD n;
    if (!GetLocaleInfoEx(name, type | LOCALE_RETURN_NUMBER, (WCHAR *)&n, sizeof(n) / sizeof(WCHAR))) return 0;
    if (n > 255) return 0;
    *out = (uint8_t)n;
    return 1;
}

static int vbvrt_locale_windows_grouping(const WCHAR *name, LCTYPE type, char *out) {
    WCHAR text[32];
    if (!GetLocaleInfoEx(name, type, text, 32)) return 0;
    size_t i = 0;
    for (; text[i]; i++) {
        if (text[i] != ';' && (text[i] < '0' || text[i] > '9')) return 0;
        out[i] = (char)text[i];
    }
    out[i] = 0;
    return 1;
}

static int vbvrt_locale_windows_snapshot(
    VbaLocale *out, VbaLocaleWindowsStorage *storage
) {
    WCHAR name[LOCALE_NAME_MAX_LENGTH];
    if (!GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH)) {
        return 5;
    }
    char ascii[LOCALE_NAME_MAX_LENGTH];
    size_t n = 0;
    for (; name[n]; n++) {
        if (name[n] > 127) return 5;
        ascii[n] = (char)name[n];
    }
    ascii[n] = 0;
    LCID lcid = LocaleNameToLCID(name, 0);
    if (!lcid) return 5;
    /* Flags-0 Boolean names and floating precision are universal in the
       built-in tables. Windows supplies all regional number fields. */
    const VbaLocale *base = NULL;
    for (uint32_t i = 0; i < vbvrt_locale_builtin_count; i++) {
        const VbaLocale *locale = vbvrt_locale_builtins[i];
        if (locale->lcid == lcid) base = locale;
    }
    /* Unknown regions use explicit invariant formatting/collation policy for
       settings NLS cannot supply. Their NLS conversion fields are still read. */
    if (!base) {
        for (uint32_t i = 0; i < vbvrt_locale_builtin_count; i++) {
            if (vbvrt_locale_builtins[i]->lcid == 0x007f) base = vbvrt_locale_builtins[i];
        }
    }
    if (!base) return 5;
    VbaLocale value = *base;
    value.lcid = lcid;
    value.iso = 0;
    const LCTYPE types[] = {
        LOCALE_SDECIMAL, LOCALE_SNEGATIVESIGN, LOCALE_STHOUSAND,
        LOCALE_SCURRENCY, LOCALE_SMONDECIMALSEP, LOCALE_SMONTHOUSANDSEP
    };
    for (size_t i = 0; i < sizeof(types) / sizeof(*types); i++) {
        if (!vbvrt_locale_windows_read_text(name, types[i], storage->text[i])) {
            return 5;
        }
    }
    value.decimal_separator = storage->text[0];
    value.negative_sign = storage->text[1];
    value.group_separator = storage->text[2];
    value.currency_symbol = storage->text[3];
    value.currency_decimal_separator = storage->text[4];
    value.currency_group_separator = storage->text[5];
    if (!vbvrt_locale_windows_grouping(name, LOCALE_SGROUPING, storage->grouping[0]) ||
        !vbvrt_locale_windows_grouping(name, LOCALE_SMONGROUPING, storage->grouping[1]) ||
        !vbvrt_locale_windows_number(name, LOCALE_INEGNUMBER, &value.negative_format) ||
        !vbvrt_locale_windows_number(name, LOCALE_ILZERO, &value.leading_zero) ||
        !vbvrt_locale_windows_number(name, LOCALE_IDIGITS, &value.digits) ||
        !vbvrt_locale_windows_number(name, LOCALE_ICURRENCY, &value.currency_positive_format) ||
        !vbvrt_locale_windows_number(name, LOCALE_INEGCURR, &value.currency_negative_format) ||
        !vbvrt_locale_windows_number(name, LOCALE_ICURRDIGITS, &value.currency_digits)
    ) return 5;
    value.grouping = storage->grouping[0];
    value.currency_grouping = storage->grouping[1];
    const LCTYPE date_types[] = {
        LOCALE_SSHORTDATE, LOCALE_SLONGDATE, LOCALE_STIMEFORMAT, LOCALE_S1159, LOCALE_S2359,
        LOCALE_SDATE, LOCALE_STIME
    };
    for (size_t i = 0; i < sizeof(date_types) / sizeof(*date_types); i++) {
        if (!vbvrt_locale_windows_read_text(name, date_types[i], storage->dates[i])) return 5;
    }
    value.short_date = storage->dates[0];
    value.long_date = storage->dates[1];
    value.time_format = storage->dates[2];
    value.am = storage->dates[3];
    value.pm = storage->dates[4];
    value.date_separator = storage->dates[5];
    value.time_separator = storage->dates[6];
    unsigned at = 7;
    const LCTYPE bases[] = {
        LOCALE_SMONTHNAME1, LOCALE_SABBREVMONTHNAME1,
        LOCALE_SMONTHNAME1 | LOCALE_RETURN_GENITIVE_NAMES,
        LOCALE_SABBREVMONTHNAME1 | LOCALE_RETURN_GENITIVE_NAMES,
        LOCALE_SDAYNAME1, LOCALE_SABBREVDAYNAME1
    };
    const uint16_t **groups[] = {
        value.months, value.abbreviated_months, value.genitive_months,
        value.abbreviated_genitive_months, value.days, value.abbreviated_days
    };
    for (unsigned group = 0; group < 6; group++) {
        unsigned count = group < 4 ? 12 : 7;
        for (unsigned i = 0; i < count; i++) {
            if (!vbvrt_locale_windows_read_text(name, bases[group] + i, storage->dates[at])) return 5;
            groups[group][i] = storage->dates[at++];
        }
    }
    DWORD maximum;
    if (!vbvrt_locale_windows_number(name, LOCALE_IFIRSTDAYOFWEEK, &value.first_day_of_week) ||
        !vbvrt_locale_windows_number(name, LOCALE_IFIRSTWEEKOFYEAR, &value.first_week_of_year) ||
        !GetCalendarInfoEx(name, CAL_GREGORIAN, NULL, CAL_ITWODIGITYEARMAX | CAL_RETURN_NUMBER, NULL, 0, &maximum) ||
        maximum < 99 || maximum > 9999
    ) return 5;
    value.two_digit_year_max = (uint16_t)maximum;
    memcpy(storage->name, ascii, n + 1);
    value.name = storage->name;
    value.group_digits = strcmp(value.grouping, "0") != 0;
    value.currency_group_digits = strcmp(value.currency_grouping, "0") != 0;
    value.currency_leading_zero = value.leading_zero;
    /* P7 isolates number dependencies for percent punctuation/digits/sign.
       Suffix % and ILZERO are explicit provisional policy, not isolated NLS
       percent/leading-zero dependencies. See LOCALE_FORMAT_CONTRACT F4-7. */
    value.percent_symbol = (const uint16_t *)u"%";
    value.percent_decimal_separator = value.decimal_separator;
    value.percent_group_separator = value.group_separator;
    value.percent_grouping = value.grouping;
    value.percent_group_digits = value.group_digits;
    value.percent_leading_zero = value.leading_zero;
    value.percent_negative_format = value.negative_format;
    value.percent_digits = value.digits;
    /* Compatibility is selected per entry point/dialect, never by bitness. */
    value.emulate_vba_week_number_bug = 1;
    if (!vbvrt_locale_windows_time_pattern(storage->medium_time, value.time_separator, 1) ||
        !vbvrt_locale_windows_time_pattern(storage->short_time, value.time_separator, 0)
    ) return 5;
    value.medium_time = storage->medium_time;
    value.short_time = storage->short_time;
    if (!vbvrt_locale_valid(&value)) return 5;
    *out = value;
    return 0;
}
#endif
