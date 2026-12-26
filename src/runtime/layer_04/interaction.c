#include "interaction.h"
#include "internal.h"
#include "ui_host.h"
#include "ui.h"
#include <string.h>
static VbaInteractionHost installed;
int32_t interaction_set_host(const VbaInteractionHost *host) {
    if(host && (!host->msgbox || !host->inputbox || !host->doevents))return 5;
    installed=host?*host:(VbaInteractionHost){0};return 0;
}
static int missing(const VbaVariant *value) {return value->vt==V_ERROR && (uint32_t)value->value.error==UINT32_C(0x80020004);}
static int string(VbaString *out,const VbaVariant *value, const VbaLocale *conversion_locale) {
    int status=vbv_variant_to(out,value,V_BSTR, conversion_locale);if(status)return status;
    for(int i=0;i<vbvrt_slen(out);i++)if(!vbvrt_unit(out,i))return 5;
    return 0;
}
static void clear_dialog(VbaDialog *d) {
    vbvrt_string_drop(d->prompt);vbvrt_string_drop(d->title);
    vbvrt_string_drop(d->initial);vbvrt_string_drop(d->helpfile);
}
static int prepare(
    VbaDialog *d, const VbaVariant *prompt, const VbaVariant *title, const VbaVariant *helpfile,
    const VbaVariant *context, const VbaLocale *conversion_locale
) {
    int status=string(&d->prompt,prompt, conversion_locale);
    if(!status) {
        if(missing(title)) {
            static const uint16_t name[]={'V','a','m','b','a','s'};
            VbaStringView value={6,name};status=vbvrt_string_from_view(&d->title,&value);
        } else status=string(&d->title,title, conversion_locale);
    }
    if(missing(helpfile)!=missing(context))return status?status:5;
    if(!status && !missing(helpfile)) {
        d->has_help=1;status=string(&d->helpfile,helpfile, conversion_locale);
        if(!status)status=vbv_variant_to(&d->help_context,context,V_I4, conversion_locale);
    }
    return status;
}
static int32_t native_msgbox(int16_t *out,const VbaDialog *d,void *error) {
    const VbaUiHost *host=ui_default_host();
    if(!host->msgbox)return 429;
    void *scope=NULL;int32_t status=ui_begin(&scope);if(status)return status;
    status=host->msgbox(out,d);
    int32_t event=ui_end(status?NULL:error,scope);return status?status:event;
}
int32_t vbv_msgbox(
    int16_t *out, const VbaVariant *prompt, const VbaVariant *buttons, const VbaVariant *title,
    const VbaVariant *helpfile, const VbaVariant *context, void *error,
    const VbaLocale *conversion_locale
) {
    VbaDialog d={0};int32_t status=prepare(&d,prompt,title,helpfile,context, conversion_locale);
    if(!status)status=vbv_variant_to(&d.buttons,buttons,V_I4, conversion_locale);
    if(!status && (d.buttons<0 || (d.buttons&~0x19537f) || (d.buttons&15)>5 || (d.buttons&0xf0)>64))status=5;
    int16_t result=0;VbaInteractionHost host=installed;
    if(!status)status=host.msgbox?host.msgbox(host.context,&result,&d,error):native_msgbox(&result,&d,error);
    if(!status && (result<1 || result>7))status=5;
    clear_dialog(&d);if(!status)memcpy(out,&result,sizeof(result));return status;
}
int32_t vbv_inputbox(
    VbaString *out, const VbaVariant *prompt, const VbaVariant *title, const VbaVariant *initial,
    const VbaVariant *x, const VbaVariant *y, const VbaVariant *helpfile, const VbaVariant *context,
    void *error, const VbaLocale *conversion_locale
) {
    VbaDialog d={0};int32_t status=prepare(&d,prompt,title,helpfile,context, conversion_locale);
    if(!status)status=string(&d.initial,initial, conversion_locale);
    d.has_x=!missing(x);d.has_y=!missing(y);
    if(!status && d.has_x)status=vbv_variant_to(&d.x,x,V_I4, conversion_locale);
    if(!status && d.has_y)status=vbv_variant_to(&d.y,y,V_I4, conversion_locale);
    VbaString result={0},trimmed={0};VbaInteractionHost host=installed;
    if(!status) {
        const VbaUiHost *ui=ui_default_host();
        if(host.inputbox)status=host.inputbox(host.context,&result,&d,error);
        else if(!ui->inputbox)status=429;
        else {
            void *scope=NULL;status=ui_begin(&scope);
            if(!status){status=ui->inputbox(&result,&d,conversion_locale);int32_t event=ui_end(status?NULL:error,scope);if(!status)status=event;}
        }
    }
    if(!status) {
        int n=vbvrt_slen(&result);if(n>254)n=254;
        for(int i=0;i<n;i++){uint16_t c=vbvrt_unit(&result,i);if(c==10 || c==13 || !c){n=i;break;}}
        VbaVariant value={.vt=V_BSTR};value.value.pointer=vbvrt_bstr_alloc(NULL,(uint32_t)n);
        if(!value.value.pointer)status=14;
        else {for(int i=0;i<n;i++)((uint16_t*)value.value.pointer)[i]=vbvrt_unit(&result,i);status=vbv_variant_to(&trimmed,&value,V_BSTR, conversion_locale);}
        vbv_variant_clear(&value);
    }
    vbvrt_string_drop(result);clear_dialog(&d);
    if(!status)*out=trimmed;else vbvrt_string_drop(trimmed);return status;
}
int32_t vbv_doevents(int16_t *out,void *error) {
    VbaInteractionHost host=installed;int16_t result=0;
    int32_t status=host.doevents?host.doevents(host.context,&result,error):ui_doevents(error);
    /* VBA host semantics: zero; an embedding VB6 host may return form count. */
    if(!status)memcpy(out,&result,sizeof(result));return status;
}
