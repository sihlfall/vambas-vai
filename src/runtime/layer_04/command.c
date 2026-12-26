#include "command.h"
#include "internal.h"
#include <string.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <crt_externs.h>
#else
extern char **environ;
#endif
static int32_t command_argc;
static char **command_argv;
static VbaString installed;
static int overridden;
void vbv_command_init(int32_t argc,char **argv){command_argc=argc;command_argv=argv;}
int32_t command_set(const VbaString *tail, const VbaLocale *conversion_locale) {
    if(!tail){vbvrt_string_drop(installed);installed=(VbaString){0};overridden=0;return 0;}
    VbaVariant snapshot={0};VbaString value={0};
    int32_t error=vbv_variant_copy_from_string(&snapshot,tail);
    if(!error)error=vbv_variant_to(&value,&snapshot,V_BSTR, conversion_locale);
    vbv_variant_clear(&snapshot);
    if(!error){vbvrt_string_drop(installed);installed=value;overridden=1;}return error;
}
#ifndef _WIN32
static uint32_t decode_unit(const unsigned char **text) {
    const unsigned char *p = *text;
    uint32_t c = *p++;
    int more = 0;
    uint32_t minimum = 0;
    if (c >= 0xc2 && c <= 0xdf) {
        c &= 31;
        more = 1;
        minimum = 0x80;
    } else if (c >= 0xe0 && c <= 0xef) {
        c &= 15;
        more = 2;
        minimum = 0x800;
    } else if (c >= 0xf0 && c <= 0xf4) {
        c &= 7;
        more = 3;
        minimum = 0x10000;
    } else if (c >= 128) {
        c = 0xfffd;
    }
    for (int i = 0; i < more; i++) {
        if ((*p & 0xc0) != 0x80) {
            *text = p;
            return 0xfffd;
        }
        c = (c << 6) | (*p++ & 63);
    }
    *text = p;
    if (c < minimum || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) return 0xfffd;
    return c;
}

static uint32_t decode_utf16(uint16_t *out, const unsigned char **text) {
    uint32_t c = decode_unit(text);
    if (c < 0x10000) {
        out[0] = (uint16_t)c;
        return 1;
    }
    c -= 0x10000;
    out[0] = (uint16_t)(0xd800 + (c >> 10));
    out[1] = (uint16_t)(0xdc00 + (c & 1023));
    return 2;
}

static uint32_t decode(uint16_t *out, const unsigned char *text) {
    uint32_t n = 0;
    while (*text) {
        n += decode_utf16(out + n, &text);
    }
    return n;
}
#endif
int32_t vbv_command(void *out,int32_t dollar, const VbaLocale *conversion_locale) {
    if(dollar!=0 && dollar!=1)return 5;
    VbaVariant result={.vt=V_BSTR};int32_t error=0;
    if(overridden)error=vbv_variant_copy_from_string(&result,&installed);
    else {
#ifdef _WIN32
        const WCHAR *tail=GetCommandLineW();int quoted=0;
        while(*tail){if(*tail=='"')quoted=!quoted;else if(!quoted && (*tail==' ' || *tail=='\t'))break;tail++;}
        while(*tail==' ' || *tail=='\t')tail++;
        size_t n=wcslen(tail);if(n>INT32_MAX)return 7;
        result.value.pointer=vbvrt_bstr_alloc((const uint16_t*)tail,(uint32_t)n);
#else
        size_t capacity=0;
        for(int32_t i=1;command_argv && i<command_argc;i++) {
            size_t size=strlen(command_argv[i]);
            if(size>INT32_MAX-1 || capacity>(size_t)INT32_MAX-size-1)return 7;
            capacity+=size+1;
        }
        uint16_t *units=malloc((capacity+1)*sizeof(*units));if(!units)return 7;
        uint32_t length=0;
        for(int32_t i=1;command_argv && i<command_argc;i++) {
            if(i>1)units[length++]=' ';
            length+=decode(units+length,(const unsigned char*)command_argv[i]);
        }
        result.value.pointer=vbvrt_bstr_alloc(units,length);free(units);
#endif
        if(!result.value.pointer)error=14;
    }
    if(!error) {
        if(dollar)error=vbv_variant_to(out,&result,V_BSTR, conversion_locale);
        else {memcpy(out,&result,sizeof(result));result=(VbaVariant){0};}
    }
    vbv_variant_clear(&result);return error;
}

#ifndef _WIN32
static const char *environment_value(const char *entry, const VbaString *key) {
    const unsigned char *text = (const unsigned char *)entry;
    uint32_t length = vbvrt_bstr_len(key->data);
    uint32_t matched = 0;
    while (*text && *text != '=' && matched < length) {
        uint16_t units[2];
        uint32_t n = decode_utf16(units, &text);
        if (n > length - matched ||
            memcmp(units, key->data + matched, n * sizeof(*units))
        ) {
            return NULL;
        }
        matched += n;
    }
    return *text == '=' && matched == length && length ? (const char *)text + 1 : NULL;
}
#endif

static int32_t environment_string(VbaString *out, const VbaString *key, int32_t index) {
    uint16_t *data;
#ifdef _WIN32
    WCHAR *block = GetEnvironmentStringsW();
    if (!block) return 7;
    const WCHAR *text = NULL;
    int length = key ? vbvrt_slen(key) : 0;
    for (const WCHAR *entry = block; *entry; entry += wcslen(entry) + 1) {
        if (*entry == L'=') continue; /* Drive working directories are not variables. */
        if (key) {
            const WCHAR *equals = wcschr(entry, L'=');
            if (length && equals && equals - entry == length &&
                CompareStringOrdinal(entry, length, (const WCHAR *)key->data, length, TRUE) == CSTR_EQUAL
            ) {
                text = equals + 1;
                break;
            }
        } else if (index > 0 && --index == 0) {
            text = entry;
            break;
        }
    }
    size_t n = text ? wcslen(text) : 0;
    data = n <= INT32_MAX ? vbvrt_bstr_alloc((const uint16_t *)text, (uint32_t)n) : NULL;
    FreeEnvironmentStringsW(block);
#else
#ifdef __APPLE__
    char **entries = *_NSGetEnviron();
#else
    char **entries = environ;
#endif
    const char *text = NULL;
    for (char **entry = entries; entry && *entry; entry++) {
        if (key) {
            text = environment_value(*entry, key);
            if (text) break;
        } else if (index > 0 && --index == 0) {
            text = *entry;
            break;
        }
    }
    size_t bytes = text ? strlen(text) : 0;
    if (bytes > INT32_MAX) return 14;
    uint16_t *units = NULL;
    uint32_t length = 0;
    if (bytes) {
        units = malloc(bytes * sizeof(*units));
        if (!units) return 7;
        length = decode(units, (const unsigned char *)text);
    }
    data = vbvrt_bstr_alloc(units, length);
    free(units);
#endif
    if (!data) return 14;
    *out = (VbaString){ .data = data };
    return 0;
}

int32_t vbv_environ(
    void *out, const VbaVariant *key, int32_t dollar, const VbaLocale *conversion_locale
) {
    if (dollar != 0 && dollar != 1) return 5;
    VbaVariant value = {0};
    int error = vbvrt_borrow(&value, key);
    if (error) return error;
    VbaString name = { .data = value.vt == V_BSTR ? value.value.pointer : NULL };
    int32_t index = 0;
    if (value.vt != V_BSTR) {
        error = vbv_variant_to(&index, &value, V_I4, conversion_locale);
        if (error) return error;
    }
    VbaString result = {0};
    error = environment_string(&result, value.vt == V_BSTR ? &name : NULL, index);
    if (error) return error;
    if (dollar) {
        *(VbaString *)out = result;
    } else {
        *(VbaVariant *)out = (VbaVariant){ .vt = V_BSTR, .value.pointer = result.data };
    }
    return 0;
}
