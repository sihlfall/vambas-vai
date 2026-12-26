#ifdef _WIN32
#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include "ui_ole.h"
#include "ui_win32.h"
#include <stdlib.h>

typedef struct {
    IDropTarget iface;
    ULONG refs;
    HWND hwnd;
    VbaUiOleTarget callback;
    void *context;
    IDataObject *incoming;
    VbaObject *object; /* The DataObject that shows incoming to the program. */
    POINTL last_point;
    DWORD last_keys;
    int covered; /* The pointer is over a control that takes no drops. */
} DropTarget;

static ULONG STDMETHODCALLTYPE target_retain(IDropTarget *self) {
    return ++((DropTarget *)self)->refs;
}

static void end_object(VbaObject *object) {
    if (!object) return;
    ui_ole_end_data(object);
    vbv_object_clear(&object);
}

static void target_clear(DropTarget *target) {
    IDataObject *data = target->incoming;
    VbaObject *object = target->object;
    target->incoming = NULL;
    target->object = NULL;
    end_object(object);
    if (data) IDataObject_Release(data);
}

static ULONG STDMETHODCALLTYPE target_release(IDropTarget *self) {
    DropTarget *target = (DropTarget *)self;
    ULONG refs = --target->refs;
    if (!refs) {
        target_clear(target);
        free(target);
        OleUninitialize();
    }
    return refs;
}

static HRESULT STDMETHODCALLTYPE target_query(IDropTarget *self, REFIID iid, void **out) {
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IDropTarget)) return E_NOINTERFACE;
    target_retain(self);
    *out = self;
    return S_OK;
}

static void target_deliver(DropTarget *target, DWORD keys, POINTL point, DWORD *effect, int16_t state, int drop) {
    DWORD allowed = *effect;
    *effect = DROPEFFECT_NONE;
    IDataObject *data = target->incoming;
    VbaUiOleTarget callback = target->callback;
    if (!callback || !data) return;
    POINT local = {point.x, point.y};
    MapWindowPoints(NULL, target->hwnd, &local, 1);
    int16_t button = ((keys & MK_LBUTTON) ? 1 : 0) |
        ((keys & MK_RBUTTON) ? 2 : 0) | ((keys & MK_MBUTTON) ? 4 : 0);
    int16_t shift = ((keys & MK_SHIFT) ? 1 : 0) |
        ((keys & MK_CONTROL) ? 2 : 0) | ((keys & MK_ALT) ? 4 : 0);
    int32_t result = (int32_t)allowed;
    target_retain(&target->iface);
    IDataObject_AddRef(data);
    /* Held here while the handler runs: disabling drops or closing the window
       in a handler ends the drag, but the handler can still use its data. */
    VbaObject *object = target->object;
    target->object = NULL;
    callback(target->context, data, &object, &result, button, shift, local.x, local.y, state, drop);
    if (target->incoming == data && !target->object) {
        target->object = object;
    } else {
        end_object(object);
    }
    IDataObject_Release(data);
    /* A Drop handler may disable further drops while processing this one. */
    if (drop || target->callback) *effect = (DWORD)result & allowed;
    target_release(&target->iface);
}

/* An enabled control in the window keeps a drop from it, even if the control
   takes no drops itself: llvm/audits/data-object/2026-12-25-vb6-wine. */
static int target_covered(const DropTarget *target, POINTL point) {
    return ui_win32_covered(target->hwnd, (POINT){point.x, point.y});
}

static HRESULT STDMETHODCALLTYPE target_enter(
    IDropTarget *self, IDataObject *data, DWORD keys, POINTL pt, DWORD *effect
) {
    DropTarget *target = (DropTarget *)self;
    target_clear(target);
    if (!target->callback) {
        *effect = DROPEFFECT_NONE;
        return S_OK;
    }
    IDataObject_AddRef(data);
    target->incoming = data;
    target->last_keys = keys;
    target->last_point = pt;
    target->covered = target_covered(target, pt);
    if (target->covered) {
        *effect = DROPEFFECT_NONE;
        return S_OK;
    }
    target_deliver(target, keys, pt, effect, 0, 0);
    return S_OK;
}

/* Tells the program that the pointer has left, and ends its DataObject. */
static void target_end(DropTarget *target) {
    DWORD effect = DROPEFFECT_NONE;
    target_retain(&target->iface);
    target_deliver(target, target->last_keys, target->last_point, &effect, 1, 0);
    VbaObject *object = target->object;
    target->object = NULL;
    end_object(object);
    target_release(&target->iface);
}

static HRESULT STDMETHODCALLTYPE target_over(IDropTarget *self, DWORD keys, POINTL pt, DWORD *effect) {
    DropTarget *target = (DropTarget *)self;
    int was_covered = target->covered;
    target->covered = target_covered(target, pt);
    if (target->covered) {
        *effect = DROPEFFECT_NONE;
        if (!was_covered) target_end(target);
        return S_OK;
    }
    target->last_keys = keys;
    target->last_point = pt;
    target_deliver(target, keys, pt, effect, was_covered ? 0 : 2, 0);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE target_leave(IDropTarget *self) {
    DropTarget *target = (DropTarget *)self;
    target_retain(self);
    if (!target->covered) target_end(target);
    target_clear(target);
    target_release(self);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE target_drop(
    IDropTarget *self, IDataObject *data, DWORD keys, POINTL pt, DWORD *effect
) {
    DropTarget *target = (DropTarget *)self;
    target_retain(self);
    if (target_covered(target, pt)) {
        *effect = DROPEFFECT_NONE;
        if (!target->covered) target_end(target);
        target_clear(target);
        target_release(self);
        return S_OK;
    }
    if (data != target->incoming) {
        IDataObject_AddRef(data);
        target_clear(target);
        target->incoming = data;
    }
    target_deliver(target, keys, pt, effect, 2, 1);
    target_clear(target);
    target_release(self);
    return S_OK;
}

static IDropTargetVtbl target_vtable = {
    .QueryInterface = target_query, .AddRef = target_retain, .Release = target_release,
    .DragEnter = target_enter, .DragOver = target_over, .DragLeave = target_leave, .Drop = target_drop,
};

int32_t ui_ole_register(void **out, void *hwnd, VbaUiOleTarget callback, void *context) {
    DropTarget *target = malloc(sizeof(*target));
    if (!target) return 7;
    *target = (DropTarget){
        .iface = {&target_vtable}, .refs = 1, .hwnd = hwnd, .callback = callback, .context = context,
    };
    HRESULT hr = OleInitialize(NULL);
    if (FAILED(hr)) {
        free(target);
        return 425;
    }
    hr = RegisterDragDrop(hwnd, &target->iface);
    if (FAILED(hr)) {
        OleUninitialize();
        free(target);
        return 425;
    }
    *out = target;
    return 0;
}

void ui_ole_revoke(void **registration) {
    DropTarget *target = *registration;
    *registration = NULL;
    if (!target) return;
    target->callback = NULL;
    target_clear(target);
    RevokeDragDrop(target->hwnd);
    target_release(&target->iface);
}

typedef struct {
    IDropSource iface;
    ULONG refs;
    HWND hwnd;
    DWORD button;
    VbaUiOleFeedback feedback;
    void *context;
} DropSource;

static ULONG STDMETHODCALLTYPE source_retain(IDropSource *self) {
    return ++((DropSource *)self)->refs;
}

static ULONG STDMETHODCALLTYPE source_release(IDropSource *self) {
    DropSource *source = (DropSource *)self;
    ULONG refs = --source->refs;
    if (!refs) free(source);
    return refs;
}

static HRESULT STDMETHODCALLTYPE source_query(IDropSource *self, REFIID iid, void **out) {
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IDropSource)) return E_NOINTERFACE;
    source_retain(self);
    *out = self;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE source_continue(IDropSource *self, BOOL escape, DWORD keys) {
    DropSource *source = (DropSource *)self;
    if (escape || !IsWindow(source->hwnd)) return DRAGDROP_S_CANCEL;
    return (keys & source->button) ? S_OK : DRAGDROP_S_DROP;
}

static HRESULT STDMETHODCALLTYPE source_feedback(IDropSource *self, DWORD effect) {
    DropSource *source = (DropSource *)self;
    int use_default = source->feedback(source->context, (int32_t)effect);
    return use_default ? DRAGDROP_S_USEDEFAULTCURSORS : S_OK;
}

static IDropSourceVtbl source_vtable = {
    .QueryInterface = source_query, .AddRef = source_retain, .Release = source_release,
    .QueryContinueDrag = source_continue, .GiveFeedback = source_feedback,
};

int32_t ui_ole_drag(
    int32_t *out, void *hwnd, VbaObject *data, int32_t effects,
    VbaUiOleFeedback feedback, void *context
) {
    HRESULT hr = OleInitialize(NULL);
    if (FAILED(hr)) return 425;
    void *exported;
    int32_t status = ui_ole_export_data(&exported, data);
    if (status) {
        OleUninitialize();
        return status;
    }
    IDataObject *object = exported;
    DropSource *source = malloc(sizeof(*source));
    if (!source) {
        IDataObject_Release(object);
        OleUninitialize();
        return 7;
    }
    *source = (DropSource){
        .iface = {&source_vtable}, .refs = 1, .hwnd = hwnd,
        .button = GetKeyState(VK_RBUTTON) < 0 ? MK_RBUTTON : MK_LBUTTON,
        .feedback = feedback, .context = context,
    };
    DWORD result = DROPEFFECT_NONE;
    hr = DoDragDrop(object, &source->iface, (DWORD)effects, &result);
    source_release(&source->iface);
    IDataObject_Release(object);
    OleUninitialize();
    if (FAILED(hr)) return 425;
    *out = hr == DRAGDROP_S_DROP ? (int32_t)result : DROPEFFECT_NONE;
    return 0;
}
#endif
