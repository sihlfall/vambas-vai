#include "../layer_02/external.h"
#include "../layer_03/com_event_sources.h"

const VbaNativeState vbv_native_vb_usercontrol_state = {.align = 1};

int32_t vbv_native_vb_usercontrol_vambasnotifypropertychanged_method(
    void *error, VbaObject *self, VbaObject *owner, const VbaString *name, const VbaLocale *locale
) {
    (void)error;
    (void)self;
    (void)locale;
#ifdef _WIN32
    return com_source_property_changed(owner, name);
#else
    (void)owner;
    (void)name;
    return 0;
#endif
}
