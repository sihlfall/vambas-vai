#ifndef VAMBAS_OCX_H
#define VAMBAS_OCX_H

#include "com_typeinfo.h"

#ifdef _WIN32
#include <olectl.h>

enum { VBA_OCX_AUTOMATION, VBA_OCX_CONTROL, VBA_OCX_PROPERTY_PAGE };

/* Matches the immutable table emitted by llvm/ocx.go. */
typedef struct {
    VbaComClass factory;
    const WCHAR *progid;
    const WCHAR *caption;
    uint32_t kind;
    int32_t width, height;
    int32_t (*page_prepare)(void *error, VbaObject *owner, intptr_t context);
    VbaLifecycle page_selection_changed, page_apply_changes;
    int32_t (*page_edit_property)(void *error, VbaObject *owner, VbaString *name);
} VbaOcxClass;

typedef struct VbaOcxView VbaOcxView;
typedef struct VbaOcxPage VbaOcxPage;
#define VBA_OCX_PAGE_COMMAND (WM_APP + 0x51)
#define VBA_OCX_PAGE_EVENT_ERROR (WM_APP + 0x52)
#define VBA_OCX_PAGE_FOCUS (WM_APP + 0x53)
#define VBA_OCX_PAGE_VALIDATE (WM_APP + 0x54)
#define VBA_OCX_PAGE_COLOR (WM_APP + 0x55)
#define VBA_UI_DRAW_ITEM (WM_APP + 0x56)
#define VBA_UI_SCROLL (WM_APP + 0x57)
#define VBA_OCX_PAGE_SCALE_MODE (WM_APP + 0x58)
HRESULT com_ocx_attach(VbaObject *owner, const VbaOcxClass *type);
VbaOcxView *ocx_view_create(VbaObject *owner, const VbaOcxClass *type);
HRESULT ocx_view_prepare(VbaOcxView *view);
void *ocx_view_query(VbaOcxView *view, REFIID iid);
void ocx_view_dispose(VbaOcxView *view);
void vbvrt_ocx_page_retain(VbaOcxPage *page);
void vbvrt_ocx_page_release(VbaOcxPage *page);
HWND vbvrt_ocx_page_window(VbaOcxPage *page);
int16_t vbvrt_ocx_page_scale_mode(const VbaOcxPage *page);
void vbvrt_ocx_page_set_scale_mode(VbaOcxPage *page, int16_t scale_mode);
/* The borrowed surface releases its child windows before the page window. */
void vbvrt_ocx_page_surface(VbaOcxPage *page, void (*close)(void *), void *surface);
int32_t vbvrt_ocx_page_count(VbaOcxPage *page);
int32_t vbvrt_ocx_page_item(VbaObject **out, VbaOcxPage *page, int32_t index);
int vbvrt_ocx_page_dirty(VbaOcxPage *page);
void vbvrt_ocx_page_set_dirty(VbaOcxPage *page, int dirty);
void vbvrt_ocx_page_event_error(VbaOcxPage *page, int32_t error);
int32_t vbvrt_ocx_page_validate(VbaOcxPage *page);

HRESULT vbv_ocx_get_class_object_v3(
    const VbaOcxClass *classes, size_t count, REFCLSID clsid, REFIID iid,
    void **out, const char *locale, const VbaComLibrary *library
);
HRESULT vbv_ocx_can_unload(
    const VbaOcxClass *classes, size_t count, const VbaComLibrary *library,
    void (*clear)(void)
);
HRESULT vbv_ocx_register(const VbaOcxClass *classes, size_t count, int32_t install);
#endif

#endif
