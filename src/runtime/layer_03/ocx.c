#ifdef _WIN32
#define COBJMACROS
#include "ocx.h"
#include "com_dispatch.h"
#include "com_errors.h"
#include "com_event_sources.h"
#include "../layer_02/declare.h"
#include "../layer_02/errors_internal.h"
#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

struct VbaOcxView {
    IOleObject object;
    IOleInPlaceObject in_place;
    IPropertyPage2 page;
    IProvideClassInfo2 class_info;
    VbaObject *owner;
    const VbaOcxClass *type;
    IOleClientSite *client;
    IOleInPlaceSite *active;
    IOleAdviseHolder *advice;
    IPropertyPageSite *page_site;
    VbaOcxPage *page_context;
    IUnknown **selection;
    ULONG selected;
    DISPID edit_property;
    BOOL edit_pending;
    HWND window;
    SIZEL extent;
    BOOL changing_site;
    BOOL disposing;
};

struct VbaOcxPage {
    VbaOcxView *view;
    HWND window;
    WNDPROC original;
    unsigned references;
    int16_t scale_mode;
    int dirty;
    int32_t event_error;
    HWND focused_control;
    BOOL validating;
    void (*close_surface)(void *);
    void *surface;
};

static IOleObjectVtbl object_vtable;
static IOleInPlaceObjectVtbl in_place_vtable;
static IPropertyPage2Vtbl page_vtable;
static IProvideClassInfo2Vtbl info_vtable;

#define VIEW(iface, member) ((VbaOcxView *)((char *)(iface) - offsetof(VbaOcxView, member)))

static IUnknown *identity(VbaOcxView *view) {
    return (IUnknown *)vbvrt_object_unknown(view->owner);
}

#define OCX_IUNKNOWN(prefix, type, member) \
static HRESULT STDMETHODCALLTYPE prefix##_query(type *self, REFIID iid, void **out) { \
    return com_source_query(VIEW(self, member)->owner, iid, out); \
} \
static ULONG STDMETHODCALLTYPE prefix##_retain(type *self) { \
    return IUnknown_AddRef(identity(VIEW(self, member))); \
} \
static ULONG STDMETHODCALLTYPE prefix##_release(type *self) { \
    return IUnknown_Release(identity(VIEW(self, member))); \
}

OCX_IUNKNOWN(object, IOleObject, object)
OCX_IUNKNOWN(in_place, IOleInPlaceObject, in_place)
OCX_IUNKNOWN(page, IPropertyPage2, page)
OCX_IUNKNOWN(info, IProvideClassInfo2, class_info)

static HRESULT status(VbaOcxView *view) {
    if (view->disposing) return CO_E_OBJNOTCONNECTED;
    return com_source_view_status(view->owner);
}

static HRESULT win_error(void) {
    DWORD error = GetLastError();
    return error ? HRESULT_FROM_WIN32(error) : E_FAIL;
}

static LRESULT CALLBACK page_window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    VbaOcxPage *page = (VbaOcxPage *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    WNDPROC original = page->original;
    if (message == WM_NCDESTROY) {
        page->window = NULL;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)original);
    }
    if (message == WM_COMMAND && lparam && GetParent((HWND)lparam) == hwnd) {
        vbvrt_ocx_page_retain(page);
        int32_t error = (int32_t)SendMessageW((HWND)lparam, VBA_OCX_PAGE_COMMAND, wparam, 0);
        vbvrt_ocx_page_event_error(page, error);
        vbvrt_ocx_page_release(page);
        return 0;
    }
    if ((message == WM_HSCROLL || message == WM_VSCROLL) && lparam && GetParent((HWND)lparam) == hwnd) {
        vbvrt_ocx_page_retain(page);
        int32_t error = (int32_t)SendMessageW((HWND)lparam, VBA_UI_SCROLL, wparam, 0);
        vbvrt_ocx_page_event_error(page, error);
        vbvrt_ocx_page_release(page);
        return 0;
    }
    if (message == VBA_OCX_PAGE_EVENT_ERROR) {
        vbvrt_ocx_page_event_error(page, (int32_t)wparam);
        return 0;
    }
    if (message == VBA_OCX_PAGE_FOCUS) {
        if (IsChild(hwnd, (HWND)lparam)) page->focused_control = (HWND)lparam;
        return 0;
    }
    if (message == VBA_OCX_PAGE_SCALE_MODE) return page->scale_mode;
    if (message == WM_CTLCOLOREDIT || message == WM_CTLCOLORSTATIC || message == WM_CTLCOLORLISTBOX) {
        LRESULT brush = SendMessageW((HWND)lparam, VBA_OCX_PAGE_COLOR, wparam, 0);
        if (brush) return brush;
    }
    if (message == WM_DRAWITEM) {
        const DRAWITEMSTRUCT *item = (const DRAWITEMSTRUCT *)lparam;
        if (item && (item->CtlType == ODT_BUTTON || item->CtlType == ODT_LISTBOX)) {
            return SendMessageW(item->hwndItem, VBA_UI_DRAW_ITEM, 0, lparam);
        }
    }
    return CallWindowProcW(original, hwnd, message, wparam, lparam);
}

void vbvrt_ocx_page_retain(VbaOcxPage *page) {
    page->references++;
}

void vbvrt_ocx_page_release(VbaOcxPage *page) {
    if (page && !--page->references) free(page);
}

void vbvrt_ocx_page_event_error(VbaOcxPage *page, int32_t error) {
    if (error && !page->event_error) page->event_error = error;
}

int32_t vbvrt_ocx_page_validate(VbaOcxPage *page) {
    if (!page || !page->window) return 91;
    if (page->validating) return 0;
    HWND target = GetFocus();
    if (!IsChild(page->window, target) || IsChild(page->focused_control, target)) {
        target = page->focused_control;
    }
    if (!IsChild(page->window, target)) return 0;
    vbvrt_ocx_page_retain(page);
    page->validating = TRUE;
    int32_t error = (int32_t)SendMessageW(target, VBA_OCX_PAGE_VALIDATE, 0, 0);
    page->validating = FALSE;
    vbvrt_ocx_page_release(page);
    return error;
}

HWND vbvrt_ocx_page_window(VbaOcxPage *page) {
    return page ? page->window : NULL;
}

int16_t vbvrt_ocx_page_scale_mode(const VbaOcxPage *page) {
    return page ? page->scale_mode : 1;
}

void vbvrt_ocx_page_set_scale_mode(VbaOcxPage *page, int16_t scale_mode) {
    page->scale_mode = scale_mode;
}

void vbvrt_ocx_page_surface(VbaOcxPage *page, void (*close)(void *), void *surface) {
    page->close_surface = close;
    page->surface = surface;
}

int32_t vbvrt_ocx_page_count(VbaOcxPage *page) {
    return page && page->view ? (int32_t)page->view->selected : 0;
}

int32_t vbvrt_ocx_page_item(VbaObject **out, VbaOcxPage *page, int32_t index) {
    if (index < 0 || index >= vbvrt_ocx_page_count(page)) return 381;
    IUnknown *selected = page->view->selection[index];
    IUnknown_AddRef(selected);
    HRESULT hr = vbv_com_dispatch_import(out, selected);
    IUnknown_Release(selected);
    if (SUCCEEDED(hr)) return 0;
    return hr == E_OUTOFMEMORY ? 7 : 438;
}

int vbvrt_ocx_page_dirty(VbaOcxPage *page) {
    return page && page->dirty;
}

void vbvrt_ocx_page_set_dirty(VbaOcxPage *page, int dirty) {
    if (!page || !page->view) return;
    page->dirty = dirty != 0;
    IPropertyPageSite *site = page->view->page_site;
    if (site) {
        IPropertyPageSite_AddRef(site);
        IPropertyPageSite_OnStatusChange(site, page->dirty ? PROPPAGESTATUS_DIRTY : 0);
        IPropertyPageSite_Release(site);
    }
}

static HRESULT page_call(VbaOcxView *view, VbaLifecycle handler, int prepare, VbaString *name) {
    if (!prepare && !handler && !name) return S_OK;
    VbaErrorGuard guard;
    int32_t dll_error = vbvrt_declare_last_error();
    vbvrt_error_enter(&guard);
    int32_t error;
    if (prepare) {
        error = view->type->page_prepare(guard.error, view->owner, (intptr_t)view->page_context);
    } else if (name) {
        error = view->type->page_edit_property(guard.error, view->owner, name);
    } else {
        error = handler(guard.error, view->owner);
    }
    IErrorInfo *exception = NULL;
    HRESULT hr = error ? com_exception_snapshot(NULL, &exception, error, &IID_IPropertyPage) : S_OK;
    if (exception) {
        SetErrorInfo(0, exception);
        IErrorInfo_Release(exception);
    }
    vbvrt_error_leave(&guard);
    vbvrt_declare_error_restore(dll_error);
    return hr;
}

HRESULT ocx_view_prepare(VbaOcxView *view) {
    if (!view->type->page_prepare) return S_OK;
    VbaOcxPage *page = malloc(sizeof(*page));
    if (!page) return E_OUTOFMEMORY;
    *page = (VbaOcxPage){.view = view, .references = 1, .scale_mode = 1};
    view->page_context = page;
    page->window = CreateWindowExW(
        WS_EX_CONTROLPARENT, L"STATIC", NULL, WS_POPUP | WS_CLIPCHILDREN,
        0, 0, MulDiv(view->extent.cx, 96, 2540), MulDiv(view->extent.cy, 96, 2540),
        NULL, NULL, NULL, NULL
    );
    if (!page->window) return win_error();
    SetWindowLongPtrW(page->window, GWLP_USERDATA, (LONG_PTR)page);
    page->original = (WNDPROC)SetWindowLongPtrW(page->window, GWLP_WNDPROC, (LONG_PTR)page_window_proc);
    if (!page->original) return win_error();
    return page_call(view, NULL, 1, NULL);
}

static HRESULT dimensions(const RECT *rect, int *width, int *height) {
    if (!rect) return E_POINTER;
    int64_t w = (int64_t)rect->right - rect->left;
    int64_t h = (int64_t)rect->bottom - rect->top;
    if (w < 0 || h < 0 || w > INT_MAX || h > INT_MAX) return E_INVALIDARG;
    *width = (int)w;
    *height = (int)h;
    return S_OK;
}

static HRESULT create_window(VbaOcxView *view, HWND parent, const RECT *rect) {
    int w, h;
    HRESULT hr = dimensions(rect, &w, &h);
    if (FAILED(hr)) return hr;
    if (!parent || !IsWindow(parent)) return E_INVALIDARG;
    HWND window = CreateWindowExW(
        0, L"STATIC", view->type->caption, WS_CHILD | WS_CLIPSIBLINGS,
        rect->left, rect->top, w, h, parent, NULL, NULL, NULL
    );
    if (!window) return win_error();
    view->window = window;
    return S_OK;
}

static void destroy_window(VbaOcxView *view) {
    HWND window = view->window;
    view->window = NULL;
    if (window) DestroyWindow(window);
}

static HRESULT set_rects(VbaOcxView *view, const RECT *rect, const RECT *clip) {
    if (!view->window) return OLE_E_NOT_INPLACEACTIVE;
    int w, h;
    HRESULT hr = dimensions(rect, &w, &h);
    if (FAILED(hr)) return hr;
    RECT visible = *rect;
    if (clip) IntersectRect(&visible, rect, clip);
    HRGN region = IsRectEmpty(&visible)?
        CreateRectRgn(0, 0, 0, 0)
    :
        CreateRectRgn(visible.left - rect->left, visible.top - rect->top,
                      visible.right - rect->left, visible.bottom - rect->top);
    if (!region) return win_error();
    if (!SetWindowPos(view->window, NULL, rect->left, rect->top, w, h, SWP_NOACTIVATE | SWP_NOZORDER) ||
        !SetWindowRgn(view->window, region, TRUE)
    ) {
        hr = win_error();
        DeleteObject(region);
        return hr;
    }
    return S_OK;
}

static HRESULT deactivate(VbaOcxView *view) {
    IOleInPlaceSite *site = view->active;
    view->active = NULL;
    destroy_window(view);
    if (!site) return S_OK;
    HRESULT hr = IOleInPlaceSite_OnInPlaceDeactivate(site);
    IOleInPlaceSite_Release(site);
    return hr;
}

static HRESULT activate(VbaOcxView *view, IOleClientSite *client, const RECT *position) {
    if (view->active) {
        if (position) return set_rects(view, position, NULL);
        return S_OK;
    }
    if (!client) return OLE_E_NOCONNECTION;
    IOleInPlaceSite *site = NULL;
    HRESULT hr = IOleClientSite_QueryInterface(client, &IID_IOleInPlaceSite, (void **)&site);
    if (FAILED(hr)) return hr;
    hr = IOleInPlaceSite_CanInPlaceActivate(site);
    if (hr == S_OK) {
        hr = IOleInPlaceSite_OnInPlaceActivate(site);
        if (SUCCEEDED(hr)) {
            RECT rect = {0}, clip = {0};
            HWND parent = NULL;
            IOleInPlaceFrame *frame = NULL;
            IOleInPlaceUIWindow *document = NULL;
            OLEINPLACEFRAMEINFO info = {.cb = sizeof(info)};
            hr = IOleInPlaceSite_GetWindow(site, &parent);
            if (SUCCEEDED(hr)) {
                hr = IOleInPlaceSite_GetWindowContext(site, &frame, &document, &rect, &clip, &info);
            }
            if (frame) IOleInPlaceFrame_Release(frame);
            if (document) IOleInPlaceUIWindow_Release(document);
            if (SUCCEEDED(hr)) {
                if (position) rect = *position;
                hr = create_window(view, parent, &rect);
            }
            if (SUCCEEDED(hr)) hr = set_rects(view, &rect, &clip);
            if (SUCCEEDED(hr)) {
                view->active = site;
                return S_OK;
            }
            destroy_window(view);
            IOleInPlaceSite_OnInPlaceDeactivate(site);
        }
    } else if (hr == S_FALSE) {
        hr = OLE_E_CANT_BINDTOSOURCE;
    }
    IOleInPlaceSite_Release(site);
    return hr;
}

static HRESULT STDMETHODCALLTYPE object_set_site(IOleObject *self, IOleClientSite *site) {
    VbaOcxView *view = VIEW(self, object);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (view->changing_site) return E_UNEXPECTED;
    if (site == view->client) return S_OK;
    view->changing_site = TRUE;
    hr = deactivate(view);
    if (SUCCEEDED(hr)) {
        if (site) IOleClientSite_AddRef(site);
        IOleClientSite *previous = view->client;
        view->client = site;
        if (previous) IOleClientSite_Release(previous);
    }
    view->changing_site = FALSE;
    return hr;
}

static HRESULT STDMETHODCALLTYPE object_get_site(IOleObject *self, IOleClientSite **out) {
    if (!out) return E_POINTER;
    *out = NULL;
    VbaOcxView *view = VIEW(self, object);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    IOleClientSite *site = view->client;
    if (site) IOleClientSite_AddRef(site);
    *out = site;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE object_verb(
    IOleObject *self, LONG verb, LPMSG message, IOleClientSite *site, LONG index,
    HWND parent, LPCRECT position
) {
    (void)message;
    (void)index;
    (void)parent;
    VbaOcxView *view = VIEW(self, object);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (view->changing_site) return E_UNEXPECTED;
    if (verb != OLEIVERB_HIDE && verb != OLEIVERB_SHOW &&
        verb != OLEIVERB_PRIMARY && verb != OLEIVERB_INPLACEACTIVATE
    ) return E_NOTIMPL;
    view->changing_site = TRUE;
    if (verb == OLEIVERB_HIDE) {
        hr = deactivate(view);
    } else {
        IOleClientSite *client = site ? site : view->client;
        hr = activate(view, client, position);
        if (SUCCEEDED(hr)) {
            ShowWindow(view->window, SW_SHOWNA);
            hr = IOleClientSite_ShowObject(client);
            if (FAILED(hr)) deactivate(view);
        }
    }
    view->changing_site = FALSE;
    return hr;
}

static HRESULT STDMETHODCALLTYPE object_close(IOleObject *self, DWORD option) {
    (void)option;
    VbaOcxView *view = VIEW(self, object);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (view->changing_site) return E_UNEXPECTED;
    view->changing_site = TRUE;
    hr = deactivate(view);
    if (view->advice) IOleAdviseHolder_SendOnClose(view->advice);
    view->changing_site = FALSE;
    return hr;
}

static HRESULT STDMETHODCALLTYPE object_clsid(IOleObject *self, CLSID *out) {
    if (!out) return E_POINTER;
    VbaOcxView *view = VIEW(self, object);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    *out = view->type->factory.clsid;
    return S_OK;
}

static WCHAR *copy_title(const VbaOcxView *view) {
    size_t bytes = (wcslen(view->type->caption) + 1) * sizeof(WCHAR);
    WCHAR *title = CoTaskMemAlloc(bytes);
    if (title) memcpy(title, view->type->caption, bytes);
    return title;
}

static HRESULT STDMETHODCALLTYPE object_user_type(IOleObject *self, DWORD form, LPOLESTR *out) {
    (void)form;
    if (!out) return E_POINTER;
    *out = NULL;
    VbaOcxView *view = VIEW(self, object);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    *out = copy_title(view);
    return *out ? S_OK : E_OUTOFMEMORY;
}

static HRESULT STDMETHODCALLTYPE object_set_extent(IOleObject *self, DWORD aspect, SIZEL *size) {
    if (!size) return E_POINTER;
    VbaOcxView *view = VIEW(self, object);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (aspect != DVASPECT_CONTENT) return DV_E_DVASPECT;
    if (size->cx < 0 || size->cy < 0) return E_INVALIDARG;
    view->extent = *size;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE object_get_extent(IOleObject *self, DWORD aspect, SIZEL *out) {
    if (!out) return E_POINTER;
    VbaOcxView *view = VIEW(self, object);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (aspect != DVASPECT_CONTENT) return DV_E_DVASPECT;
    *out = view->extent;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE object_misc(IOleObject *self, DWORD aspect, DWORD *out) {
    if (!out) return E_POINTER;
    HRESULT hr = status(VIEW(self, object));
    if (FAILED(hr)) return hr;
    if (aspect != DVASPECT_CONTENT) return DV_E_DVASPECT;
    *out = OLEMISC_INSIDEOUT | OLEMISC_ACTIVATEWHENVISIBLE | OLEMISC_NOUIACTIVATE;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE object_advise(IOleObject *self, IAdviseSink *sink, DWORD *cookie) {
    if (!sink || !cookie) return E_POINTER;
    VbaOcxView *view = VIEW(self, object);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (!view->advice) {
        hr = CreateOleAdviseHolder(&view->advice);
        if (FAILED(hr)) return hr;
    }
    return IOleAdviseHolder_Advise(view->advice, sink, cookie);
}

static HRESULT STDMETHODCALLTYPE object_unadvise(IOleObject *self, DWORD cookie) {
    VbaOcxView *view = VIEW(self, object);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    return view->advice ? IOleAdviseHolder_Unadvise(view->advice, cookie) : OLE_E_NOCONNECTION;
}

static HRESULT STDMETHODCALLTYPE object_enum_advise(IOleObject *self, IEnumSTATDATA **out) {
    if (!out) return E_POINTER;
    *out = NULL;
    VbaOcxView *view = VIEW(self, object);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    return view->advice ? IOleAdviseHolder_EnumAdvise(view->advice, out) : S_OK;
}

static HRESULT STDMETHODCALLTYPE object_names(IOleObject *self, LPCOLESTR app, LPCOLESTR object) {
    (void)app;
    (void)object;
    return status(VIEW(self, object));
}

static HRESULT STDMETHODCALLTYPE object_set_moniker(IOleObject *self, DWORD which, IMoniker *moniker) {
    (void)self;
    (void)which;
    (void)moniker;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE object_get_moniker(IOleObject *self, DWORD assign, DWORD which, IMoniker **out) {
    (void)self;
    (void)assign;
    (void)which;
    if (out) *out = NULL;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE object_init_data(IOleObject *self, IDataObject *data, BOOL create, DWORD reserved) {
    (void)self;
    (void)data;
    (void)create;
    (void)reserved;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE object_get_data(IOleObject *self, DWORD reserved, IDataObject **out) {
    (void)self;
    (void)reserved;
    if (out) *out = NULL;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE object_enum_verbs(IOleObject *self, IEnumOLEVERB **out) {
    if (!out) return E_POINTER;
    *out = NULL;
    HRESULT hr = status(VIEW(self, object));
    return FAILED(hr) ? hr : OLE_S_USEREG;
}

static HRESULT STDMETHODCALLTYPE object_update(IOleObject *self) {
    return status(VIEW(self, object));
}

static HRESULT STDMETHODCALLTYPE object_palette(IOleObject *self, LOGPALETTE *palette) {
    (void)self;
    (void)palette;
    return E_NOTIMPL;
}

static IOleObjectVtbl object_vtable = {
    object_query, object_retain, object_release, object_set_site, object_get_site,
    object_names, object_close, object_set_moniker, object_get_moniker, object_init_data,
    object_get_data, object_verb, object_enum_verbs, object_update, object_update, object_clsid,
    object_user_type, object_set_extent, object_get_extent, object_advise, object_unadvise,
    object_enum_advise, object_misc, object_palette
};

static HRESULT STDMETHODCALLTYPE in_place_window(IOleInPlaceObject *self, HWND *out) {
    if (!out) return E_POINTER;
    *out = NULL;
    VbaOcxView *view = VIEW(self, in_place);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (!view->window) return OLE_E_NOT_INPLACEACTIVE;
    *out = view->window;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE in_place_help(IOleInPlaceObject *self, BOOL enter) {
    (void)self;
    (void)enter;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE in_place_deactivate(IOleInPlaceObject *self) {
    VbaOcxView *view = VIEW(self, in_place);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (view->changing_site) return E_UNEXPECTED;
    view->changing_site = TRUE;
    hr = deactivate(view);
    view->changing_site = FALSE;
    return hr;
}

static HRESULT STDMETHODCALLTYPE in_place_ui_deactivate(IOleInPlaceObject *self) {
    return status(VIEW(self, in_place));
}

static HRESULT STDMETHODCALLTYPE in_place_rects(IOleInPlaceObject *self, LPCRECT rect, LPCRECT clip) {
    VbaOcxView *view = VIEW(self, in_place);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    return set_rects(view, rect, clip);
}

static HRESULT STDMETHODCALLTYPE in_place_undo(IOleInPlaceObject *self) {
    (void)self;
    return E_NOTIMPL;
}

static IOleInPlaceObjectVtbl in_place_vtable = {
    in_place_query, in_place_retain, in_place_release, in_place_window, in_place_help,
    in_place_deactivate, in_place_ui_deactivate, in_place_rects, in_place_undo
};

static HRESULT STDMETHODCALLTYPE page_site(IPropertyPage2 *self, IPropertyPageSite *site) {
    VbaOcxView *view = VIEW(self, page);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (site && view->page_site) return E_UNEXPECTED;
    if (site) IPropertyPageSite_AddRef(site);
    IPropertyPageSite *previous = view->page_site;
    view->page_site = site;
    if (previous) IPropertyPageSite_Release(previous);
    return S_OK;
}

static HRESULT page_edit_property(VbaOcxView *view, DISPID id) {
    if (!view->selected) return E_UNEXPECTED;
    IDispatch *selected;
    HRESULT hr = IUnknown_QueryInterface(view->selection[0], &IID_IDispatch, (void **)&selected);
    if (FAILED(hr)) return hr;
    ITypeInfo *type;
    hr = IDispatch_GetTypeInfo(selected, 0, LOCALE_USER_DEFAULT, &type);
    IDispatch_Release(selected);
    if (FAILED(hr)) return hr;
    BSTR name = NULL;
    hr = ITypeInfo_GetDocumentation(type, id, &name, NULL, NULL, NULL);
    ITypeInfo_Release(type);
    if (FAILED(hr)) return hr;
    VbaString property = {(uint16_t *)name};
    hr = page_call(view, NULL, 0, &property);
    vbvrt_string_drop(property);
    return hr;
}

static HRESULT STDMETHODCALLTYPE page_deactivate(IPropertyPage2 *self);

static HRESULT STDMETHODCALLTYPE page_activate(IPropertyPage2 *self, HWND parent, LPCRECT rect, BOOL modal) {
    (void)modal;
    VbaOcxView *view = VIEW(self, page);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (view->window || !view->page_site) return E_UNEXPECTED;
    if (view->page_context && !view->page_context->window) return E_UNEXPECTED;
    hr = create_window(view, parent, rect);
    if (FAILED(hr) || !view->page_context) return hr;
    HWND content = view->page_context->window;
    SetWindowLongPtrW(content, GWL_STYLE, WS_CHILD | WS_CLIPCHILDREN);
    SetLastError(0);
    if (!SetParent(content, view->window) && GetLastError()) {
        hr = win_error();
        SetWindowLongPtrW(content, GWL_STYLE, WS_POPUP | WS_CLIPCHILDREN);
        destroy_window(view);
        return hr;
    }
    SetWindowPos(content, NULL, 0, 0, rect->right - rect->left, rect->bottom - rect->top,
                 SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
    if (view->edit_pending) {
        IUnknown *owner = identity(view);
        IUnknown_AddRef(owner);
        view->edit_pending = FALSE;
        hr = page_edit_property(view, view->edit_property);
        if (FAILED(hr)) page_deactivate(self);
        IUnknown_Release(owner);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE page_deactivate(IPropertyPage2 *self) {
    VbaOcxView *view = VIEW(self, page);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (view->window && view->page_context && view->page_context->window) {
        HWND content = view->page_context->window;
        ShowWindow(content, SW_HIDE);
        SetLastError(0);
        if (!SetParent(content, NULL) && GetLastError()) return win_error();
        SetWindowLongPtrW(content, GWL_STYLE, WS_POPUP | WS_CLIPCHILDREN);
    }
    destroy_window(view);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE page_info(IPropertyPage2 *self, PROPPAGEINFO *out) {
    if (!out) return E_POINTER;
    VbaOcxView *view = VIEW(self, page);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    WCHAR *title = copy_title(view);
    if (!title) return E_OUTOFMEMORY;
    *out = (PROPPAGEINFO){.cb = sizeof(*out), .pszTitle = title,
                         .size = {MulDiv(view->extent.cx, 96, 2540), MulDiv(view->extent.cy, 96, 2540)}};
    return S_OK;
}

static void replace_selection(VbaOcxView *view, IUnknown **objects, ULONG count) {
    IUnknown **previous = view->selection;
    ULONG n = view->selected;
    view->selection = objects;
    view->selected = count;
    for (ULONG i = 0; i < n; i++) IUnknown_Release(previous[i]);
    free(previous);
}

static HRESULT STDMETHODCALLTYPE page_objects(IPropertyPage2 *self, ULONG count, IUnknown **objects) {
    VbaOcxView *view = VIEW(self, page);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (count && !objects) return E_POINTER;
    if (count > INT32_MAX) return E_INVALIDARG;
    if ((uint64_t)count * sizeof(*objects) > SIZE_MAX) return E_OUTOFMEMORY;
    for (ULONG i = 0; i < count; i++) {
        if (!objects[i]) return E_POINTER;
    }
    IUnknown **owned = NULL;
    if (count) {
        owned = malloc((size_t)count * sizeof(*owned));
        if (!owned) return E_OUTOFMEMORY;
        for (ULONG i = 0; i < count; i++) {
            owned[i] = objects[i];
            IUnknown_AddRef(owned[i]);
        }
    }
    IUnknown *owner = identity(view);
    IUnknown_AddRef(owner);
    replace_selection(view, owned, count);
    if (view->page_context && count) {
        vbvrt_ocx_page_set_dirty(view->page_context, 0);
        hr = page_call(view, view->type->page_selection_changed, 0, NULL);
    }
    IUnknown_Release(owner);
    return hr;
}

static HRESULT STDMETHODCALLTYPE page_show(IPropertyPage2 *self, UINT show) {
    VbaOcxView *view = VIEW(self, page);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (!view->window) return E_UNEXPECTED;
    if (show != SW_SHOW && show != SW_SHOWNORMAL && show != SW_HIDE) return E_INVALIDARG;
    ShowWindow(view->window, show);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE page_move(IPropertyPage2 *self, LPCRECT rect) {
    VbaOcxView *view = VIEW(self, page);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    hr = set_rects(view, rect, NULL);
    if (SUCCEEDED(hr) && view->page_context) {
        HWND content = view->page_context->window;
        SetWindowPos(content, NULL, 0, 0, rect->right - rect->left, rect->bottom - rect->top,
                     SWP_NOACTIVATE | SWP_NOZORDER);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE page_dirty(IPropertyPage2 *self) {
    VbaOcxView *view = VIEW(self, page);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (view->page_context && view->page_context->event_error) return DISP_E_EXCEPTION;
    return vbvrt_ocx_page_dirty(view->page_context) ? S_OK : S_FALSE;
}

static HRESULT STDMETHODCALLTYPE page_apply(IPropertyPage2 *self) {
    VbaOcxView *view = VIEW(self, page);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    VbaOcxPage *page = view->page_context;
    if (page && page->event_error) {
        page->event_error = 0;
        return DISP_E_EXCEPTION;
    }
    if (!vbvrt_ocx_page_dirty(page)) return S_OK;
    IUnknown *owner = identity(view);
    IUnknown_AddRef(owner);
    vbvrt_ocx_page_set_dirty(page, 0);
    hr = page_call(view, view->type->page_apply_changes, 0, NULL);
    IUnknown_Release(owner);
    return hr;
}

static HRESULT STDMETHODCALLTYPE page_help(IPropertyPage2 *self, LPCOLESTR path) {
    (void)self;
    (void)path;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE page_accel(IPropertyPage2 *self, MSG *message) {
    VbaOcxView *view = VIEW(self, page);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (!message) return E_POINTER;
    return view->page_site ? IPropertyPageSite_TranslateAccelerator(view->page_site, message) : S_FALSE;
}

static HRESULT STDMETHODCALLTYPE page_edit(IPropertyPage2 *self, DISPID id) {
    VbaOcxView *view = VIEW(self, page);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (!view->type->page_edit_property) return E_NOTIMPL;
    if (!view->window) {
        view->edit_property = id;
        view->edit_pending = TRUE;
        return S_OK;
    }
    IUnknown *owner = identity(view);
    IUnknown_AddRef(owner);
    hr = page_edit_property(view, id);
    IUnknown_Release(owner);
    return hr;
}

static IPropertyPage2Vtbl page_vtable = {
    page_query, page_retain, page_release, page_site, page_activate, page_deactivate, page_info,
    page_objects, page_show, page_move, page_dirty, page_apply, page_help, page_accel, page_edit
};

static HRESULT STDMETHODCALLTYPE info_get(IProvideClassInfo2 *self, ITypeInfo **out) {
    if (!out) return E_POINTER;
    *out = NULL;
    VbaOcxView *view = VIEW(self, class_info);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    VbaComTypeBinding *binding = com_type_binding(view->owner->type);
    if (!binding) return E_NOINTERFACE;
    return ITypeLib_GetTypeInfoOfGuid(binding->library->info, &view->type->factory.clsid, out);
}

static HRESULT STDMETHODCALLTYPE info_guid(IProvideClassInfo2 *self, DWORD kind, GUID *out) {
    if (!out) return E_POINTER;
    VbaOcxView *view = VIEW(self, class_info);
    HRESULT hr = status(view);
    if (FAILED(hr)) return hr;
    if (kind != GUIDKIND_DEFAULT_SOURCE_DISP_IID) return E_INVALIDARG;
    const VbaComEventTable *events = com_source_events(view->owner);
    if (!events) return E_NOINTERFACE;
    *out = events->source_iid;
    return S_OK;
}

static IProvideClassInfo2Vtbl info_vtable = {info_query, info_retain, info_release, info_get, info_guid};

VbaOcxView *ocx_view_create(VbaObject *owner, const VbaOcxClass *type) {
    VbaOcxView *view = calloc(1, sizeof(*view));
    if (!view) return NULL;
    view->object.lpVtbl = &object_vtable;
    view->in_place.lpVtbl = &in_place_vtable;
    view->page.lpVtbl = &page_vtable;
    view->class_info.lpVtbl = &info_vtable;
    view->owner = owner;
    view->type = type;
    view->extent.cx = MulDiv(type->width ? type->width : 1440, 2540, 1440);
    view->extent.cy = MulDiv(type->height ? type->height : 1440, 2540, 1440);
    return view;
}

void *ocx_view_query(VbaOcxView *view, REFIID iid) {
    if (!view) return NULL;
    if (IsEqualIID(iid, &IID_IProvideClassInfo) || IsEqualIID(iid, &IID_IProvideClassInfo2)) return &view->class_info;
    if (view->type->kind == VBA_OCX_CONTROL) {
        if (IsEqualIID(iid, &IID_IOleObject)) return &view->object;
        if (IsEqualIID(iid, &IID_IOleInPlaceObject) || IsEqualIID(iid, &IID_IOleWindow)) return &view->in_place;
    } else if (view->type->kind == VBA_OCX_PROPERTY_PAGE) {
        if (IsEqualIID(iid, &IID_IPropertyPage) ||
            (view->type->page_edit_property && IsEqualIID(iid, &IID_IPropertyPage2))) return &view->page;
    }
    return NULL;
}

void ocx_view_dispose(VbaOcxView *view) {
    if (!view) return;
    view->disposing = TRUE;
    VbaOcxPage *page = view->page_context;
    if (page) {
        page->view = NULL;
        if (page->close_surface) page->close_surface(page->surface);
        if (page->window) DestroyWindow(page->window);
        page->window = NULL;
        vbvrt_ocx_page_release(page);
    }
    deactivate(view);
    if (view->client) IOleClientSite_Release(view->client);
    if (view->advice) IOleAdviseHolder_Release(view->advice);
    if (view->page_site) IPropertyPageSite_Release(view->page_site);
    replace_selection(view, NULL, 0);
    free(view);
}
#endif
