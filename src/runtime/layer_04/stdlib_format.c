#include "stdlib_format.h"
#include "internal.h"
#include "../layer_00/floating.h"
#include "../layer_00/numeric_text.h"
#include "../layer_02/errors_internal.h"
#include <string.h>
#include <math.h>
#include "../layer_00/uint96.h"

/* Little-endian decimal digits. Exact expansion of any binary64 needs at most
   767 coefficient digits and scale 1074. The final fixed-point text needs at
   most 311 integer digits (percent), 103 separators and 255 fractional digits.
   Integer arithmetic keeps rounding independent of libc locale and fenv. */
typedef struct {uint8_t digits[1100];int count,scale,negative;} FormatMagnitude;

#ifdef __SIZEOF_INT128__
static void format_integer(FormatMagnitude *out,unsigned __int128 value) {
    out->count=0;
    do {out->digits[out->count++]=(uint8_t)(value%10);value/=10;}while(value);
}
#else
static void format_coefficient(FormatMagnitude *out,VbaUInt96 value) {
    out->count=0;
    do {out->digits[out->count++]=(uint8_t)vbvrt_u96_div(&value,10);}while(!vbvrt_u96_zero(value));
}
static void format_integer(FormatMagnitude *out,uint64_t value) {format_coefficient(out,vbvrt_u96(value,0));}
#endif
static int format_multiply(FormatMagnitude *out,int factor) {
    int carry=0;
    for(int i=0;i<out->count;i++) {
        int value=out->digits[i]*factor+carry;
        out->digits[i]=(uint8_t)(value%10);carry=value/10;
    }
    if(carry) {
        if(out->count==(int)sizeof(out->digits))return 6;
        out->digits[out->count++]=(uint8_t)carry;
    }
    return 0;
}
static int format_magnitude(
    FormatMagnitude *out, const VbaVariant *source, const VbaLocale *conversion_locale
) {
    VbaVariant v={0};int error=vbvrt_borrow(&v,source);if(error)return error;
    if(v.vt==V_BSTR) {
        VbaVariant converted={0};error=vbvrt_convert(&converted,&v,V_R8, conversion_locale);
        if(error)return error;v=converted;
    }
    int64_t integral=0;
    switch(v.vt) {
    case V_EMPTY:format_integer(out,0);return 0;
    case V_UI1:integral=v.value.byte;break;
    case V_I2:integral=v.value.i2;break;
    case V_I4:integral=v.value.i4;break;
    case V_I8:integral=v.value.i8;break;
    case V_BOOL:integral=v.value.boolean ? -1 : 0;break;
    case V_CY:integral=v.value.i8;out->scale=4;break;
    case V_DECIMAL:
#ifdef __SIZEOF_INT128__
        format_integer(out,((unsigned __int128)v.decimal.hi<<64)|v.decimal.lo);
#else
        format_coefficient(out,vbvrt_u96(v.decimal.lo,v.decimal.hi));
#endif
        out->scale=v.decimal.scale;out->negative=v.decimal.sign!=0;return 0;
    case V_R4:case V_R8:case V_DATE: {
        double number=v.vt==V_R4 ? v.value.r4 : v.value.r8;
        if(!isfinite(number) || (v.vt==V_DATE && !vbvrt_date_valid(number)))return 6;
        uint64_t bits=0;memcpy(&bits,&number,sizeof(bits));
        int exponent=(int)((bits>>52)&2047);
        uint64_t fraction=bits&UINT64_C(0xfffffffffffff);
        if(exponent){fraction|=UINT64_C(1)<<52;exponent-=1075;}else exponent=-1074;
        format_integer(out,fraction);out->negative=(int)(bits>>63);
        if(!fraction)return 0;
        out->scale=exponent<0 ? -exponent : 0;
        for(int i=0;i<(exponent<0 ? -exponent : exponent);i++) {
            error=format_multiply(out,exponent<0 ? 5 : 2);if(error)return error;
        }
        return 0;
    }
    case V_NULL:return 94;
    default:return 13;
    }
    out->negative=integral<0;
    format_integer(out,integral<0 ? UINT64_C(0)-(uint64_t)integral : (uint64_t)integral);
    return 0;
}

/* Round once, half away from zero, after percent's exact decimal shift. Keep
   all stored Currency/Decimal digits and the exact binary floating value. */
static int format_round(FormatMagnitude *value,int places) {
    int cut=value->scale-places;
    if(cut>0) {
        int round_up=cut<=value->count && value->digits[cut-1]>=5;
        if(cut>=value->count)format_integer(value,0);
        else {value->count-=cut;memmove(value->digits,value->digits+cut,(size_t)value->count);}
        if(round_up) {
            int i=0;
            while(i<value->count && value->digits[i]==9)value->digits[i++]=0;
            if(i==value->count) {
                if(value->count==(int)sizeof(value->digits))return 6;
                value->digits[value->count++]=1;
            } else value->digits[i]++;
        }
    } else if(cut<0) {
        int shift=-cut;
        if(shift>(int)sizeof(value->digits)-value->count)return 6;
        memmove(value->digits+shift,value->digits,(size_t)value->count);
        memset(value->digits,0,(size_t)shift);value->count+=shift;
    }
    value->scale=places;
    while(value->count>1 && !value->digits[value->count-1])value->count--;
    if(value->count==1 && !value->digits[0])value->negative=0;
    return 0;
}
static int format_tristate(int value) {return value==-2 || value==-1 || value==0;}

/* The parser retains literal flags so quoted/escaped punctuation never becomes a
   placeholder, date token, section delimiter, or numeric scale operator. */
typedef struct {uint16_t c;uint8_t literal;} FormatToken;
typedef struct {uint16_t units[8192];int length,error;} FormatText;
static void pattern_put(FormatText *out,uint16_t c) {
    if(out->length==(int)(sizeof(out->units)/sizeof(*out->units)))out->error=5;
    else out->units[out->length++]=c;
}
static void pattern_ascii(FormatText *out,const char *s) {while(*s)pattern_put(out,(unsigned char)*s++);}
static void pattern_number(FormatText *out,int n,int width) {
    char digits[32];int size=0;
    do{digits[size++]=(char)('0'+n%10);n/=10;}while(n);
    while(width>size){pattern_put(out,'0');width--;}
    while(size)pattern_put(out,(uint16_t)digits[--size]);
}
static int pattern_lower(int c) {return c>='A' && c<='Z'?c+32:c;}
static int pattern_name(const FormatToken *p,int n,const char *name) {
    int i=0;for(;i<n && name[i];i++)if(p[i].literal || pattern_lower(p[i].c)!=pattern_lower(name[i]))return 0;
    return i==n && !name[i];
}
static int pattern_parse(FormatToken *tokens,int *bounds,const uint16_t *text,int n) {
    int used=0,section=0,quoted=0;bounds[0]=0;
    for(int i=0;i<n;i++) {
        int c=text[i];
        if(c=='"'){quoted=!quoted;continue;}
        if(!quoted && c=='\\') {if(++i==n)break;tokens[used++]=(FormatToken){text[i],1};continue;}
        if (!quoted && c == '[') {
            int end = i + 1;
            while (end < n && text[end] != ']') end++;
            if (end < n) {
                i = end;
                continue;
            }
        }
        if(!quoted && c==';') {if(section==3)break;bounds[++section]=used;continue;}
        tokens[used++]=(FormatToken){(uint16_t)c,(uint8_t)quoted};
    }
    bounds[++section]=used;return section;
}
static void pattern_units(FormatText *out, const uint16_t *units, uint32_t length) {
    if (length > sizeof(out->units) / sizeof(*out->units) - (size_t)out->length) {
        out->error = 5;
        return;
    }
    if (length) memcpy(out->units + out->length, units, length * sizeof(*units));
    out->length += (int)length;
}

static void pattern_word(FormatText *out, const uint16_t *word) {
    for (; *word && !out->error; word++) pattern_put(out, *word);
}

static void pattern_date_picture(FormatText *out, double date, VbaDatePicture picture, const VbaLocale *locale) {
    int length = vbvrt_date_format_picture(NULL, date, picture, locale);
    if (length < 0 || (size_t)length > sizeof(out->units) / sizeof(*out->units) - (size_t)out->length) {
        out->error = 5;
        return;
    }
    vbvrt_date_format_picture(out->units + out->length, date, picture, locale);
    out->length += length;
}

static int format_date_operand(double *out, const VbaVariant *source, const VbaLocale *locale) {
    if (source->vt == V_R8) {
        if (vbvrt_double_signaling(source->value.r8)) return 6;
        return vbvrt_date_round_for_format(out, source->value.r8);
    }
    if (source->vt == V_R4) {
        if (vbvrt_single_signaling(source->value.r4)) return 6;
        return vbvrt_date_round_for_format(out, (double)source->value.r4);
    }
    VbaVariant date = {0};
    int error = vbvrt_convert(&date, source, V_DATE, locale);
    if (error) return error;
    return vbvrt_date_round_for_format(out, date.value.r8);
}

static int pattern_meridiem(const FormatToken *p, int length) {
    if (length >= 5 && pattern_name(p, 5, "am/pm")) return 5;
    if (length >= 4 && pattern_name(p, 4, "ampm")) return 4;
    if (length >= 3 && pattern_name(p, 3, "a/p")) return 3;
    return 0;
}

static int pattern_date(
    FormatText *out, const FormatToken *p, int n, const VbaVariant *source, int first, int week,
    const VbaLocale *locale
) {
    double date;
    int error = format_date_operand(&date, source, locale);
    if (error) return error;
    VbaDateFields fields = vbvrt_date_fields(date);
    int weekday = ((int)trunc(date) + 5) % 7;
    if (weekday < 0) weekday += 7;
    int meridiem = 0;
    for (int i = 0; i < n && !meridiem; i++) meridiem = pattern_meridiem(p + i, n - i);
    int previous = 0;
    for (int i = 0; i < n && !out->error;) {
        if (p[i].literal) {
            pattern_put(out, p[i++].c);
            continue;
        }
        int c = pattern_lower(p[i].c);
        int marker = pattern_meridiem(p + i, n - i);
        if (marker) {
            if (marker == 4) {
                pattern_word(out, fields.hour < 12 ? locale->am : locale->pm);
            } else {
                int offset = fields.hour < 12 ? 0 : marker / 2 + 1;
                pattern_put(out, p[i + offset].c);
                if (marker == 5) pattern_put(out, p[i + offset + 1].c);
            }
            i += marker;
            continue;
        }
        int run = 1;
        while (i + run < n && !p[i + run].literal && pattern_lower(p[i + run].c) == c) run++;
        if (c == 'd') {
            if (run <= 2) pattern_number(out, fields.day, run);
            else if (run == 3) pattern_word(out, locale->abbreviated_days[weekday]);
            else if (run == 4) pattern_word(out, locale->days[weekday]);
            else pattern_date_picture(out, date, run == 5 ? VBA_DATE_SHORT : VBA_DATE_LONG, locale);
        } else if (c == 'm') {
            if (run <= 2) {
                pattern_number(out, previous == 'h' ? fields.minute : fields.month, run);
            } else if (run == 3) {
                const uint16_t *name = locale->abbreviated_months[fields.month - 1];
                pattern_units(out, name, vbvrt_format_month_length(name));
            } else {
                pattern_word(out, locale->months[fields.month - 1]);
            }
        } else if (c == 'y') {
            if (run == 1) {
                double january;
                error = vbv_dateserial_date(&january, (int16_t)fields.year, 1, 1);
                if (error) return error;
                pattern_number(out, (int)(trunc(date) - january) + 1, 1);
            } else {
                pattern_number(out, run == 2 ? fields.year % 100 : fields.year, run == 2 ? 2 : 4);
            }
        } else if (c == 'h') {
            int hour = fields.hour;
            if (meridiem) hour = (hour + 11) % 12 + 1;
            pattern_number(out, hour, run == 1 ? 1 : 2);
        } else if (c == 'n' || c == 's') {
            pattern_number(out, c == 'n' ? fields.minute : fields.second, run == 1 ? 1 : 2);
        } else if (c == 'q') {
            pattern_number(out, (fields.month - 1) / 3 + 1, 1);
        } else if (c == 'w') {
            int16_t value;
            if (run == 1) {
                error = weekday_date(&value, date, first);
            } else {
                error = vbvrt_week_number(&value, date, first, week, locale->emulate_vba_week_number_bug);
            }
            if (error) return error;
            pattern_number(out, value, 1);
        } else if (c == 'c' || (c == 't' && run == 5)) {
            pattern_date_picture(out, date, c == 'c' ? VBA_DATE_GENERAL : VBA_TIME_LONG, locale);
        } else if (c == '/' || c == ':') {
            const uint16_t *separator = c == '/' ? locale->date_separator : locale->time_separator;
            for (int j = 0; j < run && !out->error; j++) pattern_word(out, separator);
        } else {
            for (int j = 0; j < run; j++) pattern_put(out, p[i + j].c);
        }
        if (c == 'h' || c == 'm' || c == 'n' || c == 's') previous = c;
        i += run;
    }
    return out->error;
}

static int pattern_string(
    FormatText *out, const FormatToken *p, int n, const VbaVariant *source,
    const VbaLocale *locale
) {
    VbaVariant text = {0};
    if (source->vt != V_NULL) {
        int error = vbvrt_convert(&text, source, V_BSTR, locale);
        if (error) return error;
    }
    uint16_t *units = text.value.pointer;
    int length = (int)vbvrt_bstr_len(units);
    int slots = 0;
    int left = 0;
    int casing = 0;
    for (int i = 0; i < n; i++) {
        if (p[i].literal) continue;
        switch (p[i].c) {
        case '@': case '&':
            slots++;
            break;
        case '!':
            left = 1;
            break;
        case '<': case '>':
            casing = p[i].c;
            break;
        }
    }
    if (casing) {
        length = (int)vbvrt_format_case(units, units, (uint32_t)length, casing == '>', locale);
    }
    int pos = left ? (length > slots ? length - slots : 0) : (length < slots ? length - slots : 0);
    if (!slots && !left) pattern_units(out, units, (uint32_t)length);
    for (int i = 0; i < n && !out->error; i++) {
        int c = p[i].c;
        if (!p[i].literal && (c == '!' || c == '<' || c == '>')) continue;
        if (!p[i].literal && (c == '@' || c == '&')) {
            slots--;
            if (pos < 0 || pos >= length) {
                if (c == '@') pattern_put(out, ' ');
            } else if (!left && !slots) {
                pattern_units(out, units + pos, (uint32_t)(length - pos));
            } else {
                pattern_put(out, units[pos]);
            }
            pos++;
        } else {
            pattern_put(out, c);
        }
    }
    vbv_variant_clear(&text);
    return out->error;
}

static int pattern_digit(const FormatToken *p) {return !p->literal && (p->c=='0' || p->c=='#');}
static void pattern_groups(uint8_t *marks, int width, const char *grouping) {
    int size = *grouping - '0';
    int trailing = 0;
    while (size > 0 && width > size) {
        width -= size;
        trailing += size;
        marks[trailing] = 1;
        if (!grouping[1]) break;
        if (grouping[2] != '0') {
            grouping += 2;
            size = *grouping - '0';
        }
    }
}

static void pattern_number_token(FormatText *out, const FormatToken *p, const VbaLocale *locale) {
    if (!p->literal && p->c == '%') pattern_word(out, locale->percent_symbol);
    else pattern_put(out, p->c);
}

static int pattern_numeric(
    FormatText *out, const FormatToken *p, int n, FormatMagnitude value, int automatic_sign,
    const char *special, const VbaLocale *locale
) {
    int first=-1,last=-1,decimal=-1,places=0,minimum=0,slots=0,grouping=0,scale=0,exponent_at=-1,exponent_digits=0,exponent_sign=0;
    for(int i=0;i<n;i++)if(!p[i].literal) {
        if((p[i].c=='e' || p[i].c=='E') && i+2<n && (p[i+1].c=='+' || p[i+1].c=='-') && pattern_digit(p+i+2)) {
            exponent_at=i;exponent_sign=p[i+1].c=='+';for(int j=i+2;j<n && pattern_digit(p+j);j++)exponent_digits++;break;
        }
        if(p[i].c=='%')scale+=2;
        if(p[i].c=='.' && decimal<0)decimal=i;
        if(pattern_digit(p+i)){if(first<0)first=i;last=i;if(decimal>=0){places++;if(p[i].c=='0')minimum=places;}else slots++;}
    }
    if(first<0){for(int i=0;i<n;i++)pattern_number_token(out,p+i,locale);return out->error;}
    int end=decimal<0?last+1:decimal;
    for(int i=first;i<end;i++)if(!p[i].literal && p[i].c==',') {
        int more=0;for(int j=i+1;j<end;j++)if(pattern_digit(p+j))more=1;
        if(more)grouping=1;else scale-=3;
    }
    for(int i=last+1;i<n && !p[i].literal && p[i].c==',';i++)scale-=3;
    value.scale-=scale;
    int exponent=0;
    if(exponent_at>=0) {
        exponent=value.count-value.scale-(slots?slots:1);
        if(value.count==1 && value.digits[0]==0)exponent=0;
        value.scale+=exponent;
    }
    int error=format_round(&value,places);if(error)return error;
    if(exponent_at>=0 && value.count-places>slots) {value.scale++;exponent++;error=format_round(&value,places);if(error)return error;}
    int whole=value.count-places;if(whole<0)whole=0;
    int mandatory=0;for(int i=first;i<end;i++)if(!p[i].literal && p[i].c=='0')mandatory++;
    if(whole==1 && value.digits[places]==0 && !mandatory)whole=0;
    int width=whole>mandatory?whole:mandatory,remaining=width,position=width-1;
    uint8_t group_at[sizeof(value.digits)] = {0};
    if(grouping)pattern_groups(group_at,width,locale->grouping);
    if(automatic_sign && value.negative)pattern_word(out,locale->negative_sign);
    for(int i=0;i<(decimal>=0 && decimal<first?decimal:first);i++)pattern_number_token(out,p+i,locale);
    /* Extra significant integer digits precede the first placeholder. */
    int extra=width>slots?width-slots:0;
    while(extra--) {
        int at=places+position--;pattern_put(out,(uint16_t)('0'+(at<value.count?value.digits[at]:0)));
        if(group_at[--remaining])pattern_word(out,locale->group_separator);
    }
    int pending=slots;
    for(int i=first;i<end;i++) {
        if(pattern_digit(p+i)) {
            pending--;
            if(position>=0 && (position>=pending || p[i].c=='0')) {
                int at=places+position--;
                if (special && position < 0) pattern_ascii(out, special);
                else pattern_put(out,(uint16_t)('0'+(at<value.count?value.digits[at]:0)));
                if(group_at[--remaining])pattern_word(out,locale->group_separator);
            }
        } else if(p[i].literal || p[i].c!=',')pattern_number_token(out,p+i,locale);
    }
    if (special && !slots) pattern_ascii(out, special);
    int shown=places;
    while(shown>minimum && (places-shown>=value.count || value.digits[places-shown]==0))shown--;
    if(decimal>=0) {
        pattern_word(out, locale->decimal_separator);
        int digit=0;
        for(int i=decimal+1;i<=last;i++) {
            if(pattern_digit(p+i)) {if(digit<shown){int at=places-1-digit;pattern_put(out,(uint16_t)('0'+(at<value.count?value.digits[at]:0)));}digit++;}
            else if(p[i].literal || p[i].c!=',')pattern_number_token(out,p+i,locale);
        }
    }
    int suffix=last+1;
    if(exponent_at>=0) {
        pattern_put(out,p[exponent_at].c);
        if(exponent<0 || exponent_sign)pattern_put(out,exponent<0?'-':'+');
        pattern_number(out,exponent<0?-exponent:exponent,exponent_digits);
        suffix=exponent_at+2+exponent_digits;
    }
    for(int i=suffix;i<n;i++)if(p[i].literal || p[i].c!=',')pattern_number_token(out,p+i,locale);
    return out->error;
}
static uint64_t pattern_float_bits(const VbaVariant *value) {
    if (value->vt == V_R8) return vbvrt_double_bits(value->value.r8);
    if (value->vt == V_R4) {
        /* Format widens a Single after quieting a signaling NaN. */
        uint32_t bits = vbvrt_single_bits(value->value.r4);
        if (vbvrt_single_signaling(value->value.r4)) bits |= UINT32_C(0x00400000);
        float single;
        memcpy(&single, &bits, sizeof(single));
        return vbvrt_double_bits((double)single);
    }
    return 0;
}

static int pattern_nonfinite(uint64_t bits) {
    return (bits & UINT64_C(0x7ff0000000000000)) == UINT64_C(0x7ff0000000000000);
}

static void pattern_vb6_nonfinite(FormatText *out, uint64_t bits, const VbaLocale *locale) {
    uint64_t magnitude = bits & UINT64_C(0x7fffffffffffffff);
    if (bits >> 63) pattern_put(out, '-');
    if (magnitude == UINT64_C(0x7ff0000000000000)) {
        pattern_ascii(out, "1.#INF");
    } else if (bits == UINT64_C(0xfff8000000000000)) {
        pattern_ascii(out, "1.#IND");
    } else {
        pattern_put(out, '1');
        pattern_word(out, locale->decimal_separator);
        pattern_ascii(out, "#R");
    }
}

static int pattern_publish(VbaString *out, const FormatText *text) {
    if (text->error) return text->error;
    VbaStringView view = { (uint32_t)text->length, text->units };
    return vbvrt_string_from_view(out, &view);
}

static int pattern_general(
    VbaString *out, VbaVariant value, int32_t dialect, const VbaLocale *locale
) {
    if (value.vt == V_BSTR) {
        VbaVariant converted = {0};
        int error = vbvrt_convert(&converted, &value, V_R8, locale);
        if (error == 13 || error == 6) error = vbvrt_convert(&converted, &value, V_DATE, locale);
        if (!error) value = converted;
        else if (error != 13) return error;
    }
    if (value.vt == V_DATE) {
        double date;
        int error = vbvrt_date_round_for_format(&date, value.value.r8);
        if (error) return error;
        FormatText text = {0};
        pattern_date_picture(&text, date, VBA_DATE_GENERAL, locale);
        return pattern_publish(out, &text);
    }
    uint64_t bits = pattern_float_bits(&value);
    if (pattern_nonfinite(bits)) {
        FormatText text = {0};
        if (dialect == VBA_FORMAT_DIALECT_VB6) {
            pattern_vb6_nonfinite(&text, bits, locale);
        } else {
            const char *word = vbvrt_nonfinite_text(bits);
            if (*word == '-') {
                pattern_word(&text, locale->negative_sign);
                word++;
            }
            pattern_ascii(&text, word);
        }
        return pattern_publish(out, &text);
    }
    if (dialect == VBA_FORMAT_DIALECT_VB6 && bits == UINT64_C(0x8000000000000000)) {
        value = (VbaVariant){.vt = V_R8};
    }
    return vbv_variant_to(out, &value, V_BSTR, locale);
}

static int pattern_currency(FormatText *out, FormatMagnitude value, const char *special, const VbaLocale *locale) {
    static const char *const positive[] = {"$n", "n$", "$ n", "n $"};
    static const char *const negative[] = {
        "($n)", "-$n", "$-n", "$n-", "(n$)", "-n$", "n-$", "n$-",
        "-n $", "-$ n", "n $-", "$ n-", "$ -n", "n- $", "($ n)", "(n $)"
    };
    int places = locale->currency_digits;
    int error = format_round(&value, places);
    if (error) return error;
    const char *picture = value.negative ? negative[locale->currency_negative_format] :
        positive[locale->currency_positive_format];
    FormatToken number[15] = {{'#', 0}, {',', 0}, {'#', 0}, {'#', 0}, {'0', 0}};
    int n = 5;
    if (places) number[n++] = (FormatToken){'.', 0};
    for (int i = 0; i < places; i++) number[n++] = (FormatToken){'0', 0};
    int start = locale->iso && !locale->currency_group_digits ? 4 : 0;
    for (; *picture && !out->error; picture++) {
        if (*picture == '$') {
            pattern_word(out, locale->currency_symbol);
        } else if (*picture == '-') {
            pattern_word(out, locale->negative_sign);
        } else if (*picture == 'n') {
            error = pattern_numeric(out, number + start, n - start, value, 0, special, locale);
            if (error) return error;
        } else {
            pattern_put(out, (uint16_t)*picture);
        }
    }
    return out->error;
}

enum FormatPatternKind { FORMAT_LITERAL, FORMAT_STRING, FORMAT_DATE, FORMAT_NUMERIC };

static enum FormatPatternKind pattern_kind(const FormatToken *p, int n) {
    for (int i = 0; i < n; i++) {
        if (p[i].literal) continue;
        int c = pattern_lower(p[i].c);
        if (pattern_digit(p + i)) return FORMAT_NUMERIC;
        if (c == '@' || c == '&' || c == '<' || c == '>' || c == '!') return FORMAT_STRING;
        if ((c >= 'a' && c <= 'z' && strchr("dmyhnswqc", c)) || pattern_meridiem(p + i, n - i) ||
            (c == 't' && n - i >= 5 && pattern_name(p + i, 5, "ttttt"))
        ) return FORMAT_DATE;
    }
    return FORMAT_LITERAL;
}

static int pattern_render(
    VbaString *out, const VbaVariant *value, const VbaString *picture, int32_t first, int32_t week,
    int32_t dialect, const VbaLocale *locale
) {
    if (value->vt == V_ERROR || value->vt == V_RECORD || (value->vt & V_ARRAY)) return 13;
    FormatToken tokens[257];
    int bounds[5];
    uint32_t length = vbvrt_bstr_len(picture->data);
    int sections = pattern_parse(tokens, bounds, picture->data, length > 257 ? 257 : (int)length);
    const FormatToken *p = tokens;
    int n = bounds[1];

    FormatText text = {0};
    enum FormatPatternKind kind = pattern_kind(p, n);
    if (value->vt == V_NULL || (value->vt == V_EMPTY && kind == FORMAT_STRING)) {
        if (kind == FORMAT_STRING && sections >= 2) {
            p += bounds[1];
            n = bounds[2] - bounds[1];
            int error = pattern_string(&text, p, n, value, locale);
            if (error) return error;
        } else if (kind == FORMAT_NUMERIC && sections == 4) {
            for (int i = bounds[3]; i < bounds[4]; i++) pattern_put(&text, tokens[i].c);
        }
        return pattern_publish(out, &text);
    }
    if (!length || (sections == 1 && pattern_name(p, n, "general number"))) {
        return pattern_general(out, *value, dialect, locale);
    }
    static const char *const dates[] = {
        "general date", "long date", "short date", "long time", "short time", "medium date", "medium time"
    };
    for (int i = 0; sections == 1 && i < (int)(sizeof(dates) / sizeof(*dates)); i++) {
        if (!pattern_name(p, n, dates[i])) continue;
        double date;
        int error = format_date_operand(&date, value, locale);
        if (error == 13 && value->vt == V_BSTR) return vbv_variant_to(out, value, V_BSTR, locale);
        if (error) return error;
        pattern_date_picture(&text, date, (VbaDatePicture)i, locale);
        return pattern_publish(out, &text);
    }

    const char *named_numeric = NULL;
    int currency = 0;
    if (sections == 1) {
        if (pattern_name(p, n, "fixed")) named_numeric = "0.00";
        else if (pattern_name(p, n, "standard")) named_numeric = "#,##0.00";
        else if (pattern_name(p, n, "percent")) named_numeric = "0.00%";
        else if (pattern_name(p, n, "scientific")) named_numeric = "0.00E+00";
        else if (pattern_name(p, n, "currency")) currency = 1;
        else if (pattern_name(p, n, "yes/no") || pattern_name(p, n, "true/false") || pattern_name(p, n, "on/off")) {
            int16_t truth;
            int error = vbv_variant_to(&truth, value, V_BOOL, locale);
            if (error) return error;
            if (pattern_name(p, n, "yes/no")) pattern_ascii(&text, truth ? "Yes" : "No");
            else if (pattern_name(p, n, "on/off")) pattern_ascii(&text, truth ? "On" : "Off");
            else pattern_word(&text, truth ? locale->true_text : locale->false_text);
            return pattern_publish(out, &text);
        }
    }
    if (named_numeric) {
        n = 0;
        for (; *named_numeric; named_numeric++) tokens[n++] = (FormatToken){(uint16_t)*named_numeric, 0};
        kind = FORMAT_NUMERIC;
    }

    int error = 0;
    if (kind == FORMAT_STRING && !currency) {
        if (value->vt == V_BSTR && !vbvrt_bstr_len(value->value.pointer) && sections >= 2) {
            p += bounds[1];
            n = bounds[2] - bounds[1];
        }
        error = pattern_string(&text, p, n, value, locale);
    } else if (kind == FORMAT_DATE && !currency) {
        error = pattern_date(&text, p, n, value, first, week, locale);
        if (error == 13 && value->vt == V_BSTR) return vbv_variant_to(out, value, V_BSTR, locale);
    } else if (kind == FORMAT_NUMERIC || currency) {
        VbaVariant number = *value;
        if (value->vt == V_BSTR) {
            error = vbvrt_convert(&number, value, V_R8, locale);
            if (error) return error;
        }
        uint64_t bits = pattern_float_bits(&number);
        FormatMagnitude magnitude = {0};
        const char *special = NULL;
        if (pattern_nonfinite(bits)) {
            if (dialect == VBA_FORMAT_DIALECT_VB6) {
                pattern_vb6_nonfinite(&text, bits, locale);
                return pattern_publish(out, &text);
            }
            special = vbvrt_nonfinite_text(bits);
            magnitude.negative = *special == '-';
            special += magnitude.negative;
            format_integer(&magnitude, 1);
        } else {
            error = format_magnitude(&magnitude, &number, locale);
            if (error) return error;
            if (number.vt == V_R4 || number.vt == V_R8 || number.vt == V_DATE) {
                int significant = number.vt == V_R4 ? locale->single_digits : locale->double_digits;
                if (magnitude.count > significant) {
                    error = format_round(&magnitude, magnitude.scale - magnitude.count + significant);
                    if (error) return error;
                }
            }
        }
        if (currency) {
            error = pattern_currency(&text, magnitude, special, locale);
        } else {
            int section = magnitude.negative && sections >= 2 ? 1 : 0;
            if (magnitude.count == 1 && magnitude.digits[0] == 0 && sections >= 3) section = 2;
            if (bounds[section] == bounds[section + 1]) section = 0;
            if (section) {
                p += bounds[section];
                n = bounds[section + 1] - bounds[section];
            }
            error = pattern_numeric(&text, p, n, magnitude, section == 0, special, locale);
        }
    } else {
        for (int i = 0; i < n; i++) pattern_put(&text, p[i].c);
    }
    if (error) return error;
    return pattern_publish(out, &text);
}

static int format_expression(
    VbaVariant *value, VbaVariant *owner, const VbaVariant *expression, void *error_context,
    int propagate_getter, int is_datetime, const VbaLocale *locale
) {
    int error = vbvrt_borrow(value, expression);
    if (error || value->vt != V_DISPATCH) return error;
    if (!value->value.pointer) return is_datetime ? 13 : 91;
    if (propagate_getter) {
        error = vbv_object_value_at(owner, expression, 0, error_context, locale);
    } else {
        /* P7 reports incompatible default members as type mismatch for
           FormatDateTime and VB6 Format, while a missing member stays 438. */
        VbaErrorGuard guard;
        vbvrt_error_enter(&guard);
        error = vbvrt_object_value(owner, expression, locale);
        vbvrt_error_leave(&guard);
        if (error && error != 438 && error != 7 && error != 14) return 13;
    }
    if (error) return error;
    *value = *owner;
    return 0;
}

/* Numeric-family input is frozen here after compiler argument preparation.
   P7 numeric-rounding uses 7/15 significant digits before decimal scaling;
   Currency and Decimal keep their exact coefficients. */
static int format_prepare_magnitude(
    FormatMagnitude *out, const VbaVariant *value, const VbaLocale *locale
) {
    int error = format_magnitude(out, value, locale);
    if (error) return error;
    if (value->vt == V_R4 || value->vt == V_R8 || value->vt == V_DATE) {
        int significant = value->vt == V_R4 ? locale->single_digits : locale->double_digits;
        if (out->count > significant) {
            error = format_round(out, out->scale - out->count + significant);
            if (error) return error;
        }
    }
    return 0;
}

static void format_numeric_layout(
    FormatText *out, const FormatText *amount, const char *picture,
    const VbaLocale *locale
) {
    for (; *picture; picture++) {
        if (*picture == '$') {
            pattern_word(out, locale->currency_symbol);
        } else if (*picture == '-') {
            pattern_word(out, locale->negative_sign);
        } else if (*picture == '%') {
            pattern_word(out, locale->percent_symbol);
        } else if (*picture == 'n') {
            pattern_units(out, amount->units, (uint32_t)amount->length);
        } else {
            pattern_put(out, (uint16_t)*picture);
        }
    }
}

int32_t vbv_format_numeric(
    VbaString *out, const VbaVariant *expression, int32_t places, int32_t leading,
    int32_t parens, int32_t grouping, int32_t operation, void *error_context,
    int32_t dialect, const VbaLocale *locale
) {
    if (operation < VBA_FORMAT_NUMBER || operation > VBA_FORMAT_CURRENCY ||
        places < -1 || places > 255 || !format_tristate(leading) ||
        !format_tristate(parens) || !format_tristate(grouping)
    ) return 5;
    locale = vbvrt_locale_data(locale);
    int currency = operation == VBA_FORMAT_CURRENCY;
    int percent = operation == VBA_FORMAT_PERCENT;
    const uint16_t *decimal = currency ? locale->currency_decimal_separator :
        percent ? locale->percent_decimal_separator : locale->decimal_separator;
    const uint16_t *separator = currency ? locale->currency_group_separator :
        percent ? locale->percent_group_separator : locale->group_separator;
    const char *groups = currency ? locale->currency_grouping :
        percent ? locale->percent_grouping : locale->grouping;
    if (places == -1) {
        places = currency ?
            locale->currency_digits
        : percent ?
            locale->percent_digits
        :
            locale->digits;
    }
    int default_leading = currency ? locale->currency_leading_zero :
        percent ? locale->percent_leading_zero : locale->leading_zero;
    int default_grouping = currency ? locale->currency_group_digits :
        percent ? locale->percent_group_digits : locale->group_digits;
    leading = leading == -2 ? default_leading : leading != 0;
    grouping = grouping == -2 ? default_grouping : grouping != 0;

    VbaVariant value = {0}, owner = {0};
    int error = format_expression(&value, &owner, expression, error_context, 0, 1, locale);
    FormatText amount = {0}, text = {0};
    if (!error && value.vt != V_EMPTY && value.vt != V_NULL) {
        if (value.vt == V_BSTR) {
            VbaVariant converted = {0};
            error = vbvrt_convert(&converted, &value, V_R8, locale);
            if (error == 13) {
                error = vbvrt_convert(&converted, &value, V_DATE, locale);
            }
            if (!error) {
                value = converted;
            }
        }
        FormatMagnitude magnitude = {0};
        uint64_t bits = pattern_float_bits(&value);
        int special = pattern_nonfinite(bits);
        int vb6_special = special && dialect == VBA_FORMAT_DIALECT_VB6;
        const char *word = NULL;
        if (!error && special) {
            word = vbvrt_nonfinite_text(bits);
            magnitude.negative = *word == '-';
            word += magnitude.negative;
        } else if (!error) {
            error = format_prepare_magnitude(&magnitude, &value, locale);
            if (!error && percent) {
                magnitude.scale -= 2;
            }
            if (!error) {
                error = format_round(&magnitude, places);
            }
        }
        if (!error && vb6_special &&
            ((bits & UINT64_C(0x7fffffffffffffff)) == UINT64_C(0x7ff0000000000000) ||
             bits == UINT64_C(0xfff8000000000000))
        ) {
            pattern_vb6_nonfinite(&text, bits, locale);
        } else if (!error) {
            if (vb6_special) {
                pattern_ascii(&amount, percent ? "1#Q" : "1");
                pattern_word(&amount, decimal);
                pattern_ascii(&amount, percent ? "NB" : "#R");
            } else {
                int width = special ? (int)strlen(word) + (percent ? 2 : 0) : magnitude.count - places;
                if (width < 1) {
                    width = leading ? 1 : 0;
                }
                if (!special && !leading && width == 1 && magnitude.digits[places] == 0) {
                    width = 0;
                }
                uint8_t marks[1100] = {0};
                if (grouping) {
                    pattern_groups(marks, width, groups);
                }
                for (int i = width - 1; i >= 0; i--) {
                    if (special) {
                        int at = width - 1 - i;
                        pattern_put(&amount, at < (int)strlen(word) ? (uint16_t)word[at] : '0');
                    } else {
                        int at = i + places;
                        int digit = at < magnitude.count ? magnitude.digits[at] : 0;
                        pattern_put(&amount, (uint16_t)('0' + digit));
                    }
                    if (marks[i]) {
                        pattern_word(&amount, separator);
                    }
                }
                if (places) {
                    pattern_word(&amount, decimal);
                }
                for (int i = places - 1; i >= 0; i--) {
                    int digit = !special && i < magnitude.count ? magnitude.digits[i] : 0;
                    pattern_put(&amount, (uint16_t)('0' + digit));
                }
            }
            static const char *const number_negative[] = {"(n)", "-n", "- n", "n-", "n -"};
            static const char *const percent_negative[] = {"(n%)", "-n%", "- n%", "n-%", "n -%"};
            static const char *const currency_positive[] = {"$n", "n$", "$ n", "n $"};
            static const char *const currency_negative[] = {
                "($n)", "-$n", "$-n", "$n-", "(n$)", "-n$", "n-$", "n$-",
                "-n $", "-$ n", "n $-", "$ n-", "$ -n", "n- $", "($ n)", "(n $)"
            };
            const char *picture = currency ? currency_positive[locale->currency_positive_format] :
                percent ? "n%" : "n";
            if (magnitude.negative) {
                int style = currency ? locale->currency_negative_format :
                    percent ? locale->percent_negative_format : locale->negative_format;
                if (currency) {
                    static const int parentheses[] = {0, 0, 0, 0, 4, 4, 4, 4, 15, 14, 15, 14, 14, 15, 14, 15};
                    if (parens == -1) {
                        style = parentheses[style];
                    } else if (parens == 0) {
                        if (style == 0) {
                            style = 1;
                        } else if (style == 4) {
                            style = 5;
                        } else if (style == 14) {
                            style = 9;
                        } else if (style == 15) {
                            style = 8;
                        }
                    }
                    picture = currency_negative[style];
                } else {
                    if (parens == -1) {
                        style = 0;
                    } else if (parens == 0 && style == 0) {
                        style = 1;
                    }
                    picture = percent ? percent_negative[style] : number_negative[style];
                }
            }
            if (amount.error) {
                error = amount.error;
            } else {
                format_numeric_layout(&text, &amount, picture, locale);
            }
        }
    }
    vbv_variant_clear(&owner);
    if (error) return error;
    return pattern_publish(out, &text);
}

int32_t vbv_format_pattern(
    void *out, const VbaVariant *expression, const VbaVariant *format,
    const VbaVariant *first_day, const VbaVariant *first_week, int32_t variant,
    void *error_context, int32_t dialect, const VbaLocale *locale
) {
    int32_t first, week;
    int error = vbv_variant_to_at(&first, first_day, V_I4, error_context, locale);
    if (error) return error;
    error = vbv_variant_to_at(&week, first_week, V_I4, error_context, locale);
    if (error) return error;
    error = vbvrt_week_selectors(&first, &week, locale);
    if (error) return error;

    VbaString picture = {0};
    error = vbv_variant_to_at(&picture, format, V_BSTR, error_context, locale);
    if (error) return error;
    VbaVariant owner = {0};
    VbaVariant value;
    VbaString result = {0};
    error = format_expression(&value, &owner, expression, error_context, dialect == VBA_FORMAT_DIALECT_VBA, 0, locale);
    if (!error) error = pattern_render(&result, &value, &picture, first, week, dialect, locale);
    vbv_variant_clear(&owner);
    vbvrt_string_drop(picture);
    if (error) return error;
    if (variant) {
        *(VbaVariant *)out = (VbaVariant){.vt = V_BSTR, .value.pointer = result.data};
    } else {
        *(VbaString *)out = result;
    }
    return 0;
}

int32_t vbv_format_datetime(
    VbaString *out, const VbaVariant *expression, const VbaVariant *named,
    void *error_context, const VbaLocale *locale
) {
    int32_t format;
    int error = vbv_variant_to_at(&format, named, V_I4, error_context, locale);
    if (error) return error;
    if (format < VBA_DATE_GENERAL || format > VBA_TIME_SHORT) return 5;
    VbaVariant owner = {0};
    VbaVariant value;
    error = format_expression(&value, &owner, expression, error_context, 0, 1, locale);
    FormatText text = {0};
    if (!error && value.vt != V_NULL) {
        double date;
        error = format_date_operand(&date, &value, locale);
        if (!error) pattern_date_picture(&text, date, (VbaDatePicture)format, locale);
    }
    vbv_variant_clear(&owner);
    if (error) return error;
    return pattern_publish(out, &text);
}
