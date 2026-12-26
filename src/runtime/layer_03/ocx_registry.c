#ifdef _WIN32
#include "ocx.h"
#include <comcat.h>
#include <stdlib.h>
#include <wchar.h>

static LSTATUS set_text(HKEY key, const WCHAR *name, const WCHAR *value) {
    DWORD bytes = (DWORD)((wcslen(value) + 1) * sizeof(*value));
    return RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *)value, bytes);
}

static LSTATUS set_subkey(HKEY key, const WCHAR *name, const WCHAR *value) {
    HKEY child = NULL;
    LSTATUS error = RegCreateKeyExW(key, name, 0, NULL, 0, KEY_SET_VALUE, NULL, &child, NULL);
    if (error) return error;
    if (value) error = set_text(child, NULL, value);
    RegCloseKey(child);
    return error;
}

static LSTATUS matches(HKEY root, const WCHAR *key, const WCHAR *expected) {
    DWORD bytes = (DWORD)((wcslen(expected) + 1) * sizeof(*expected));
    WCHAR *value = malloc(bytes);
    if (!value) return ERROR_OUTOFMEMORY;
    LSTATUS error = RegGetValueW(root, key, NULL, RRF_RT_REG_SZ, NULL, value, &bytes);
    if (!error && _wcsicmp(value, expected) != 0) error = ERROR_ALREADY_EXISTS;
    if (error == ERROR_MORE_DATA || error == ERROR_UNSUPPORTED_TYPE) error = ERROR_ALREADY_EXISTS;
    free(value);
    return error;
}

static LSTATUS create_key(HKEY root, const WCHAR *path, HKEY *out) {
    DWORD disposition;
    LSTATUS error = RegCreateKeyExW(
        root, path, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, out, &disposition
    );
    if (!error && disposition != REG_CREATED_NEW_KEY) {
        RegCloseKey(*out);
        *out = NULL;
        error = ERROR_ALREADY_EXISTS;
    }
    return error;
}

static LSTATUS remove_empty(HKEY root, const WCHAR *path) {
    HKEY key;
    LSTATUS error = RegOpenKeyExW(root, path, 0, KEY_READ, &key);
    if (error == ERROR_FILE_NOT_FOUND) return ERROR_SUCCESS;
    if (error) return error;
    DWORD subkeys, values;
    error = RegQueryInfoKeyW(key, NULL, NULL, NULL, &subkeys, NULL, NULL, &values, NULL, NULL, NULL, NULL);
    RegCloseKey(key);
    if (!error && !subkeys && !values) error = RegDeleteKeyW(root, path);
    return error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : error;
}

static LSTATUS remove_value(HKEY root, const WCHAR *path, const WCHAR *value) {
    LSTATUS error = RegDeleteKeyValueW(root, path, value);
    if (error && error != ERROR_FILE_NOT_FOUND) return error;
    return path ? remove_empty(root, path) : ERROR_SUCCESS;
}

static void component_paths(const VbaOcxClass *type, WCHAR *guid, WCHAR *class_path, WCHAR *category) {
    StringFromGUID2(&type->factory.clsid, guid, 39);
    wcscpy(class_path, L"CLSID\\");
    wcscat(class_path, guid);
    wcscpy(category, L"Implemented Categories\\");
    StringFromGUID2(&CATID_Control, category + wcslen(category), 39);
}

static LSTATUS remove_component(HKEY root, const VbaOcxClass *type, const WCHAR *module) {
    WCHAR guid[39], class_path[45], category[64];
    component_paths(type, guid, class_path, category);
    HKEY class;
    LSTATUS error = RegOpenKeyExW(root, class_path, 0, KEY_READ | KEY_WRITE, &class);
    if (error == ERROR_FILE_NOT_FOUND) return ERROR_SUCCESS;
    if (error) return error;
    error = matches(class, L"InprocServer32", module);
    if (!error) {
        HKEY progid;
        error = RegOpenKeyExW(root, type->progid, 0, KEY_READ | KEY_WRITE, &progid);
        if (!error) {
            if (matches(progid, L"CLSID", guid) == ERROR_SUCCESS) {
                error = remove_value(progid, NULL, NULL);
                if (!error) error = remove_value(progid, L"CLSID", NULL);
            }
            RegCloseKey(progid);
            if (!error) error = remove_empty(root, type->progid);
        } else if (error == ERROR_FILE_NOT_FOUND) {
            error = ERROR_SUCCESS;
        }
        if (!error) error = remove_value(class, L"ProgID", NULL);
        if (!error && type->kind == VBA_OCX_CONTROL) {
            error = remove_empty(class, L"Control");
            if (!error) error = remove_empty(class, category);
            if (!error) error = remove_empty(class, L"Implemented Categories");
        }
        if (!error) error = remove_value(class, NULL, NULL);
        if (!error) error = remove_value(class, L"InprocServer32", L"ThreadingModel");
        if (!error) error = remove_value(class, L"InprocServer32", NULL);
    } else if (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_NOT_FOUND) {
        RegCloseKey(class);
        return ERROR_SUCCESS;
    }
    RegCloseKey(class);
    return error ? error : remove_empty(root, class_path);
}

static LSTATUS write_component(
    HKEY class, HKEY progid, const VbaOcxClass *type, const WCHAR *module,
    const WCHAR *guid, const WCHAR *category
) {
    LSTATUS error = set_text(class, NULL, type->caption);
    if (error) return error;
    error = set_subkey(class, L"InprocServer32", module);
    if (error) return error;
    HKEY server;
    error = RegOpenKeyExW(class, L"InprocServer32", 0, KEY_SET_VALUE, &server);
    if (error) return error;
    error = set_text(server, L"ThreadingModel", L"Apartment");
    RegCloseKey(server);
    if (error) return error;
    error = set_subkey(class, L"ProgID", type->progid);
    if (error) return error;
    if (type->kind == VBA_OCX_CONTROL) {
        error = set_subkey(class, L"Control", NULL);
        if (error) return error;
        error = set_subkey(class, category, NULL);
        if (error) return error;
    }
    error = set_text(progid, NULL, type->caption);
    if (error) return error;
    return set_subkey(progid, L"CLSID", guid);
}

static LSTATUS install_component(HKEY root, const VbaOcxClass *type, const WCHAR *module, BOOL *created) {
    *created = FALSE;
    WCHAR guid[39], class_path[45], category[64];
    component_paths(type, guid, class_path, category);
    HKEY class = NULL;
    LSTATUS error = create_key(root, class_path, &class);
    if (error == ERROR_ALREADY_EXISTS) {
        error = RegOpenKeyExW(root, class_path, 0, KEY_READ, &class);
        if (error) return error;
        error = matches(class, L"InprocServer32", module);
        RegCloseKey(class);
        if (error) return error;
        HKEY progid;
        error = RegOpenKeyExW(root, type->progid, 0, KEY_READ, &progid);
        if (error) return error;
        error = matches(progid, L"CLSID", guid);
        RegCloseKey(progid);
        return error;
    }
    if (error) return error;
    HKEY progid = NULL;
    error = create_key(root, type->progid, &progid);
    if (!error) error = write_component(class, progid, type, module, guid, category);
    if (progid) RegCloseKey(progid);
    RegCloseKey(class);
    if (error) {
        if (progid) RegDeleteTreeW(root, type->progid);
        RegDeleteTreeW(root, class_path);
    } else {
        *created = TRUE;
    }
    return error;
}

HRESULT vbv_ocx_register(const VbaOcxClass *classes, size_t count, int32_t install) {
    static const int anchor = 0;
    HMODULE module;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)&anchor, &module)
    ) return HRESULT_FROM_WIN32(GetLastError());

    const DWORD capacity = 32768;
    WCHAR *path = malloc(capacity * sizeof(*path));
    BOOL *created = install ? calloc(count, sizeof(*created)) : NULL;
    if (!path || (install && !created)) {
        free(path);
        free(created);
        return E_OUTOFMEMORY;
    }
    DWORD length = GetModuleFileNameW(module, path, capacity);
    LSTATUS error = length ? ERROR_SUCCESS : (LSTATUS)GetLastError();
    if (length == capacity) error = ERROR_INSUFFICIENT_BUFFER;
    if (!error) {
        HKEY root = HKEY_CLASSES_ROOT;
        for (size_t i = 0; i < count; i++) {
            LSTATUS next = install ?
                install_component(root, classes + i, path, created + i)
            :
                remove_component(root, classes + i, path);
            if (next && !error) error = next;
            if (next && install) {
                for (size_t j = i; j > 0; j--) {
                    if (created[j - 1]) remove_component(root, classes + j - 1, path);
                }
                break;
            }
        }
    }
    free(created);
    free(path);
    return HRESULT_FROM_WIN32(error);
}
#endif
