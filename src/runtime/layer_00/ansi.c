#include "ansi.h"
#include "locale.h"
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
#endif

/* Numeric String characters use the ANSI code page, unlike ChrW. Windows uses
   its ACP; the portable runtime's explicit ANSI profile is Windows-1252. */
#ifndef _WIN32
enum { TURKISH = 1254 };

static const uint16_t high[32] = {
    0x20ac, 0x81, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021,
    0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0x8d, 0x17d, 0x8f,
    0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
    0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x9d, 0x17e, 0x178
};

static uint16_t decode_byte(uint8_t byte, uint32_t codepage) {
    if (codepage == TURKISH) {
        switch (byte) {
        case 0x8e: case 0x9e: return byte;
        case 0xd0: return 0x11e;
        case 0xdd: return 0x130;
        case 0xde: return 0x15e;
        case 0xf0: return 0x11f;
        case 0xfd: return 0x131;
        case 0xfe: return 0x15f;
        }
    }
    return byte >= 128 && byte < 160 ? high[byte - 128] : byte;
}

/* Replacements for U+0100 to U+017F, as measured for StrConv. See
   llvm/audits/text-comparison/2026-12-23-casing. */
static const char latin[] =
    "AaAaAaCcCcCcCcDd" "DdEeEeEeEeEeGgGg" "GgGgHhHhIiIiIiIi" "Ii\?\?JjKk\?LlLlLl\?"
    "\?LlNnNnNn\?\?\?OoOo" "Oo\?\?RrRrRrSsSsSs" "\?\?TtTtTtUuUuUuUu" "UuUuWwYy\?ZzZzZz\?";

static uint8_t encode_unit(uint16_t unit, uint32_t codepage) {
    if (unit < 128) return (uint8_t)unit;
    if (unit < 256 && decode_byte((uint8_t)unit, codepage) == unit) return (uint8_t)unit;
    for (int byte = 128; byte < 256; byte++) {
        if (decode_byte((uint8_t)byte, codepage) == unit) return (uint8_t)byte;
    }
    if (unit >= 0x100 && unit < 0x180) return (uint8_t)latin[unit - 0x100];
    if (unit >= 0xff01 && unit <= 0xff5e) return (uint8_t)(unit - 0xfee0);
    switch (unit) {
    case 0xdd: return 'Y';
    case 0xfd: return 'y';
    case 0x301: return 0xb4;
    case 0x2003: case 0x3000: return ' ';
    case 0x3a3: return codepage == TURKISH ? '?' : 'S';
    case 0x3c3: return codepage == TURKISH ? '?' : 's';
    default: return '?';
    }
}
#endif
uint16_t vbvrt_ansi_decode_byte(uint8_t byte) {
#ifdef _WIN32
    char c=(char)byte; WCHAR unit=0;
    if(!MultiByteToWideChar(CP_ACP,0,&c,1,&unit,1)) return byte;
    return (uint16_t)unit;
#else
    return decode_byte(byte, 1252);
#endif
}
int vbvrt_ansi_encode_unit(int16_t *out,uint16_t unit) {
    int error=0;
    uint16_t code=0;
#ifdef _WIN32
    WCHAR wide=(WCHAR)unit;char bytes[8];
    int count=WideCharToMultiByte(CP_ACP,0,&wide,1,bytes,sizeof(bytes),NULL,NULL);
    if(count==1)code=(uint8_t)bytes[0];
    else if(count==2)code=(uint16_t)(((uint16_t)(uint8_t)bytes[0]<<8)|(uint8_t)bytes[1]);
    else error=5;
#else
    code='?'; /* Unrepresentable UTF-16 units use the ANSI replacement. */
    if(unit<128 || (unit>=160 && unit<=255))code=unit;
    else for(int i=0;i<32;i++)if(high[i]==unit){code=(uint16_t)(i+128);break;}
#endif
    if(!error)memcpy(out,&code,sizeof(code));
    return error;
}

uint32_t vbvrt_ansi_lcid(int32_t lcid, const VbaLocale *locale) {
#ifdef _WIN32
    int named = locale && locale->lcid && !locale->iso && !vbvrt_locale_is_os(locale);
    if (!lcid && named) return locale->lcid;
    if (!lcid || lcid == LOCALE_USER_DEFAULT) return GetUserDefaultLCID();
    if (lcid == LOCALE_SYSTEM_DEFAULT) return GetSystemDefaultLCID();
    return IsValidLocale((LCID)lcid, LCID_SUPPORTED) ? (uint32_t)lcid : 0;
#else
    enum { INVARIANT = 127, USER_DEFAULT = 1024, SYSTEM_DEFAULT = 2048 };
    if (!lcid || lcid == USER_DEFAULT || lcid == SYSTEM_DEFAULT) {
        return locale && locale->lcid ? locale->lcid : INVARIANT;
    }
    if (lcid == INVARIANT) return INVARIANT;
    for (uint32_t i = 0; i < vbvrt_locale_builtin_count; i++) {
        if (vbvrt_locale_builtins[i]->lcid == (uint32_t)lcid) return (uint32_t)lcid;
    }
    return 0;
#endif
}

uint32_t vbvrt_ansi_codepage(uint32_t lcid) {
#ifdef _WIN32
    DWORD codepage = 0;
    int size = GetLocaleInfoW(
        lcid, LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER,
        (LPWSTR)&codepage, sizeof(codepage) / sizeof(WCHAR)
    );
    /* Languages without an ANSI code page report zero. */
    return size && codepage ? codepage : GetACP();
#else
    return (lcid & 0x3ff) == 0x1f ? TURKISH : 1252;
#endif
}

#ifdef _WIN32
int32_t vbvrt_ansi_encode(
    void **out, const VbaStringView *source, uint32_t codepage
) {
    if (!source->data) {
        *out = NULL;
        return 0;
    }
    int length = (int)source->length;
    int bytes = length ? WideCharToMultiByte(
        codepage, 0, (const WCHAR *)source->data, length, NULL, 0, NULL, NULL
    ) : 0;
    void *buffer = vbvrt_bstr_alloc_bytes(NULL, (uint32_t)bytes);
    if (!buffer) return 7;
    if (bytes) {
        (void)WideCharToMultiByte(
            codepage, 0, (const WCHAR *)source->data, length, buffer, bytes, NULL, NULL
        );
    }
    *out = buffer;
    return 0;
}

int32_t vbvrt_ansi_decode(
    VbaString *out, const void *source, uint32_t codepage
) {
    if (!source) {
        *out = (VbaString){0};
        return 0;
    }
    UINT bytes = SysStringByteLen((BSTR)source);
    int length = bytes ? MultiByteToWideChar(
        codepage, 0, source, (int)bytes, NULL, 0
    ) : 0;
    uint16_t *text = vbvrt_bstr_alloc_bytes(NULL, (uint32_t)length * 2);
    if (!text) return 7;
    if (length) {
        (void)MultiByteToWideChar(
            codepage, 0, source, (int)bytes, (WCHAR *)text, length
        );
    }
    *out = (VbaString){.data = text};
    return 0;
}
#else
int32_t vbvrt_ansi_encode(
    void **out, const VbaStringView *source, uint32_t codepage
) {
    if (!source->data) {
        *out = NULL;
        return 0;
    }
    uint8_t *bytes = (uint8_t *)vbvrt_bstr_alloc_bytes(NULL, source->length);
    if (!bytes) return 7;
    for (uint32_t i = 0; i < source->length; i++) {
        uint16_t unit;
        memcpy(&unit, (const unsigned char *)source->data + (size_t)i * 2, 2);
        bytes[i] = encode_unit(unit, codepage);
    }
    *out = bytes;
    return 0;
}

int32_t vbvrt_ansi_decode(
    VbaString *out, const void *source, uint32_t codepage
) {
    if (!source) {
        *out = (VbaString){0};
        return 0;
    }
    uint32_t length = vbvrt_bstr_bytes(source);
    uint16_t *text = vbvrt_bstr_alloc(NULL, length);
    if (!text) return 7;
    for (uint32_t i = 0; i < length; i++) {
        text[i] = decode_byte(((const uint8_t *)source)[i], codepage);
    }
    *out = (VbaString){.data = text};
    return 0;
}
#endif
