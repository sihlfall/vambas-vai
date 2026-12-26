#include "../layer_02/internal.h"

#ifdef _WIN32
#include <windows.h>
#include <string.h>

static int32_t resource_argument(
    LPCWSTR *out, const VbaVariant *argument, const VbaLocale *locale
) {
    VbaVariant value;
    int32_t status = vbvrt_borrow(&value, argument);
    if (status) return status;
    if (value.vt == V_BSTR) {
        *out = value.value.pointer ? value.value.pointer : L"";
        return 0;
    }
    if (value.vt == V_NULL || value.vt == V_UNKNOWN || value.vt == V_DISPATCH ||
        value.vt == V_ERROR || value.vt == V_RECORD || (value.vt & V_ARRAY)
    ) return 13;

    int32_t id;
    status = vbv_variant_to(&id, &value, V_I4, locale);
    if (status) return status == 6 ? 5 : status;
    if (id < INT16_MIN || id > UINT16_MAX) return 5;
    *out = MAKEINTRESOURCEW((uint16_t)id);
    return 0;
}
#endif

int32_t vbv_load_res_data(
    VbaVariant *out, const VbaVariant *index, const VbaVariant *format,
    const VbaLocale *locale
) {
#ifdef _WIN32
    static const int module_anchor = 0;
    HMODULE module;
    if (!GetModuleHandleExW(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        (LPCWSTR)&module_anchor, &module
    )) return 5;

    LPCWSTR name, type;
    int32_t status = resource_argument(&name, index, locale);
    if (status) return status;
    status = resource_argument(&type, format, locale);
    if (status) return status;

    /* In VB6, numeric format 6 takes a string ID. A string name for the
       format (including "#6") requests ordinary raw resource bytes. */
    if (type == MAKEINTRESOURCEW(6)) {
        if (!IS_INTRESOURCE(name)) return 5;
        LPCWSTR text;
        return LoadStringW(module, (UINT)(uintptr_t)name, (LPWSTR)&text, 0) ? 13 : 326;
    }

    HRSRC resource = FindResourceW(module, name, type);
    if (!resource) return 326;
    HGLOBAL loaded = LoadResource(module, resource);
    if (!loaded) return 326;
    DWORD size = SizeofResource(module, resource);
    const void *bytes = LockResource(loaded);
    if (!bytes && size) return 326;
    if (size > INT32_MAX - 3) return 7;

    /* VB6 rounds raw resource data up to a four-byte boundary. */
    VbaArrayBound bound = {.lower = 0, .count = (size + 3) & ~3u};
    VbaArray *array;
    status = vbvrt_array_create(&array, V_UI1, 1, &bound);
    if (status) return status;
    if (size) memcpy(array->data, bytes, size);
    if (bound.count > size) memset((uint8_t *)array->data + size, 0, bound.count - size);
    *out = (VbaVariant){.vt = V_ARRAY | V_UI1, .value.pointer = array};
    return 0;
#else
    (void)out;
    (void)index;
    (void)format;
    (void)locale;
    return 453;
#endif
}
