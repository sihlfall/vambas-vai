#include "vb_propertypage_native.h"
#include "ui.h"
#include "../layer_00/strings.h"
#include "../layer_03/events.h"
#include "../layer_03/com_call.h"
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include "../layer_03/ocx.h"
#else
typedef struct VbaOcxPage VbaOcxPage;
#endif

static void page_dispose(VbaObject *self) {
#ifdef _WIN32
    VbaOcxPage **state = vbvrt_native_state(self);
    vbvrt_ocx_page_release(*state);
#else
    (void)self;
#endif
}

const VbaNativeState vbv_native_vb_propertypage_state = {
    .size = sizeof(VbaOcxPage *), .align = _Alignof(VbaOcxPage *), .dispose = page_dispose
};

int32_t vbv_native_vb_propertypage_vambasattach_method(
    void *error, VbaObject *self, intptr_t context, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
#ifdef _WIN32
    VbaOcxPage **state = vbvrt_native_state(self);
    if (*state || !context) return 5;
    *state = (VbaOcxPage *)context;
    vbvrt_ocx_page_retain(*state);
    return 0;
#else
    (void)self;
    (void)context;
    return 453;
#endif
}

int32_t vbv_native_vb_propertypage_hwnd_get(
    void *error, intptr_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
#ifdef _WIN32
    VbaOcxPage **state = vbvrt_native_state(self);
    *out = (intptr_t)vbvrt_ocx_page_window(*state);
#else
    (void)self;
    *out = 0;
#endif
    return 0;
}

int32_t vbv_native_vb_propertypage_scalemode_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
#ifdef _WIN32
    VbaOcxPage **state = vbvrt_native_state(self);
    if (!vbvrt_ocx_page_window(*state)) return 91;
    *out = vbvrt_ocx_page_scale_mode(*state);
    return 0;
#else
    (void)self;
    (void)out;
    return 453;
#endif
}

int32_t vbv_native_vb_propertypage_scalemode_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
#ifdef _WIN32
    VbaOcxPage **state = vbvrt_native_state(self);
    if (!vbvrt_ocx_page_window(*state)) return 91;
    if (value != 1 && value != 3) return 380;
    vbvrt_ocx_page_set_scale_mode(*state, value);
    return 0;
#else
    (void)self;
    (void)value;
    return 453;
#endif
}

static int32_t page_scale_dimension(float *out, VbaObject *self, int vertical) {
#ifdef _WIN32
    VbaOcxPage **state = vbvrt_native_state(self);
    HWND window = vbvrt_ocx_page_window(*state);
    if (!window) return 91;
    RECT client;
    if (!GetClientRect(window, &client)) return 5;
    float units = vbvrt_ocx_page_scale_mode(*state) == 3 ? 1 : 15;
    *out = (vertical ? client.bottom : client.right) * units;
    return 0;
#else
    (void)out;
    (void)self;
    (void)vertical;
    return 453;
#endif
}

int32_t vbv_native_vb_propertypage_scalewidth_get(
    void *error, float *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return page_scale_dimension(out, self, 0);
}

int32_t vbv_native_vb_propertypage_scaleheight_get(
    void *error, float *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
    return page_scale_dimension(out, self, 1);
}

int32_t vbv_native_vb_propertypage_changed_get(
    void *error, int16_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
#ifdef _WIN32
    VbaOcxPage **state = vbvrt_native_state(self);
    *out = -vbvrt_ocx_page_dirty(*state);
#else
    (void)self;
    *out = 0;
#endif
    return 0;
}

int32_t vbv_native_vb_propertypage_changed_let(
    void *error, VbaObject *self, int16_t value, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
#ifdef _WIN32
    VbaOcxPage **state = vbvrt_native_state(self);
    if (!vbvrt_ocx_page_window(*state)) return 91;
    vbvrt_ocx_page_set_dirty(*state, value);
    return 0;
#else
    (void)self;
    (void)value;
    return 453;
#endif
}

int32_t vbv_native_vb_propertypage_validatecontrols_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
#ifdef _WIN32
    VbaOcxPage **state = vbvrt_native_state(self);
    return vbvrt_ocx_page_validate(*state);
#else
    (void)self;
    return 453;
#endif
}

int32_t vbv_native_vb_propertypage_refresh_method(
    void *error, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
#ifdef _WIN32
    VbaOcxPage **state = vbvrt_native_state(self);
    HWND window = vbvrt_ocx_page_window(*state);
    if (!window) return 91;
    return RedrawWindow(window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN) ? 0 : 5;
#else
    (void)self;
    return 453;
#endif
}

int32_t vbv_native_vb_propertypage_vambascount_method(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
#ifdef _WIN32
    VbaOcxPage **state = vbvrt_native_state(self);
    *out = vbvrt_ocx_page_count(*state);
#else
    (void)self;
    *out = 0;
#endif
    return 0;
}

int32_t vbv_native_vb_propertypage_vambasitem_method(
    void *error, VbaObject **out, VbaObject *self, int32_t index, const VbaLocale *locale
) {
    (void)error;
    (void)locale;
#ifdef _WIN32
    VbaOcxPage **state = vbvrt_native_state(self);
    return vbvrt_ocx_page_item(out, *state, index);
#else
    (void)out;
    (void)self;
    (void)index;
    return 381;
#endif
}
