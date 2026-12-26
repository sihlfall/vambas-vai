#ifndef VBA_INTERACTION_H
#define VBA_INTERACTION_H
#include "../layer_02/variant.h"
#include "dialog.h"
typedef struct {
    void *context;
    int32_t (*msgbox)(void *,int16_t *,const VbaDialog *,void *error);
    int32_t (*inputbox)(void *,VbaString *,const VbaDialog *,void *error);
    int32_t (*doevents)(void *,int16_t *,void *error);
} VbaInteractionHost;
/* Copies the interface. NULL restores native Forms UI; all callbacks required.
   Install before running VBA code. The host must keep its context alive. */
int32_t interaction_set_host(const VbaInteractionHost *host);
int32_t vbv_msgbox(
    int16_t *out, const VbaVariant *prompt, const VbaVariant *buttons, const VbaVariant *title,
    const VbaVariant *helpfile, const VbaVariant *context, void *error,
    const VbaLocale *conversion_locale
);
int32_t vbv_inputbox(
    VbaString *out, const VbaVariant *prompt, const VbaVariant *title, const VbaVariant *initial,
    const VbaVariant *x, const VbaVariant *y, const VbaVariant *helpfile, const VbaVariant *context,
    void *error, const VbaLocale *conversion_locale
);
int32_t vbv_doevents(int16_t *out,void *error);
#endif
