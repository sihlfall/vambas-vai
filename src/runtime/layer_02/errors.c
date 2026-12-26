#include "errors.h"
#include "internal.h"
#include "declare.h"
#include <string.h>

/* Intrinsic Err state is independent of each activation's handler policy.
   It is private runtime state; no object/COM pointer is stored in VARIANT. */
#include <uchar.h>
#include <stdlib.h>
static _Thread_local VbaErrState current_err;
static _Thread_local int raise_committed;
static _Thread_local int32_t described; /* A status whose text the next capture keeps. */
#define ERR_TEXT(s) VBA_STATIC_STRING(s)
static VbaString err_message(int32_t number_value) {
 switch(number_value) {
 /* VB6's texts for the properties of controls. */
 case 380:return ERR_TEXT("Invalid property value");
 case 381:return ERR_TEXT("Invalid property array index");
 case 382:return ERR_TEXT("Set not supported at runtime");
 case 383:return ERR_TEXT("Set not supported (read-only property)");
 case 385:return ERR_TEXT("Must specify index when using property array");
 case 393:return ERR_TEXT("Property Get can't be executed at run time");
 case 394:return ERR_TEXT("Property Get can't be executed on write-only property");
 case 387:return ERR_TEXT("Set not permitted");case 398:return ERR_TEXT("Client Site not available");case 425:return ERR_TEXT("Invalid object use");
 case 424:return ERR_TEXT("Object required");
 case 430:return ERR_TEXT("Class does not support Automation or does not support expected interface");
 case 440:return ERR_TEXT("Automation error");
 case 445:return ERR_TEXT("Object doesn't support this action");
 case 446:return ERR_TEXT("Object doesn't support named arguments");
 case 447:return ERR_TEXT("Object doesn't support current locale setting");
 case 449:return ERR_TEXT("Argument not optional");
 case 450:return ERR_TEXT("Wrong number of arguments or invalid property assignment");
 case 451:return ERR_TEXT("Property let procedure not defined and property get procedure did not return an object");
 case 458:return ERR_TEXT("Variable uses an Automation type not supported in Visual Basic");
 case 457:return ERR_TEXT("This key is already associated with an element of this collection");
 case 448:return ERR_TEXT("Named argument not found");
 case 438:return ERR_TEXT("Object doesn't support this property or method");
 case 429:return ERR_TEXT("ActiveX component can't create object");
 case 432:return ERR_TEXT("File name or class name not found during Automation operation");
 case 48:return ERR_TEXT("Error in loading DLL");
 case 453:return ERR_TEXT("Specified DLL function not found");
 case 460:return ERR_TEXT("Invalid Clipboard format");
 case 461:return ERR_TEXT("Specified format doesn't match format of data");
 case 481:return ERR_TEXT("Invalid picture");
 case 3:return ERR_TEXT("Return without GoSub");
 case 5:return ERR_TEXT("Invalid procedure call or argument");case 6:return ERR_TEXT("Overflow");
 case 7:return ERR_TEXT("Out of memory");case 9:return ERR_TEXT("Subscript out of range");
 case 10:return ERR_TEXT("This array is fixed or temporarily locked");case 11:return ERR_TEXT("Division by zero");
 case 13:return ERR_TEXT("Type mismatch");case 14:return ERR_TEXT("Out of string space");
 case 20:return ERR_TEXT("Resume without error");case 91:return ERR_TEXT("Object variable or With block variable not set");
 case 52:return ERR_TEXT("Bad file name or number");case 53:return ERR_TEXT("File not found");
 case 54:return ERR_TEXT("Bad file mode");case 55:return ERR_TEXT("File already open");
 case 57:return ERR_TEXT("Device I/O error");case 58:return ERR_TEXT("File already exists");case 59:return ERR_TEXT("Bad record length");case 61:return ERR_TEXT("Disk full");
 case 62:return ERR_TEXT("Input past end of file");case 67:return ERR_TEXT("Too many files");
 case 68:return ERR_TEXT("Device unavailable");
 case 70:return ERR_TEXT("Permission denied");case 75:return ERR_TEXT("Path/File access error");case 76:return ERR_TEXT("Path not found");
 case 92:return ERR_TEXT("For loop not initialized");case 93:return ERR_TEXT("Invalid pattern string");case 94:return ERR_TEXT("Invalid use of Null");
 default:return ERR_TEXT("Application-defined or object-defined error");
 }
}
typedef struct {uint32_t references;VbaString source,description,help_file;} ErrStrings;
static int err_own(VbaErrState *value) {
 ErrStrings *strings=malloc(sizeof(*strings));if(!strings)return 7;
 *strings=(ErrStrings){1,value->source,value->description,value->help_file};value->strings=strings;return 0;
}
static void err_drop_values(VbaErrState *value) {
 vbvrt_string_drop(value->source);vbvrt_string_drop(value->description);vbvrt_string_drop(value->help_file);
}
void vbv_err_clear(void) {
 described=0;
 int32_t last=current_err.last_raised;
 ErrStrings *strings=current_err.strings;
 if(strings && !--strings->references){vbvrt_string_drop(strings->source);vbvrt_string_drop(strings->description);vbvrt_string_drop(strings->help_file);free(strings);}
 memset(&current_err,0,sizeof(current_err));current_err.last_raised=last;
}
void vbv_err_reset(void){vbv_err_clear();current_err.last_raised=0;}
void vbv_err_capture(int32_t code,const VbaString *source) {
 if(described && described==code && current_err.number==code) {
  described=0;if(source)current_err.source=*source;return;
 }
 vbv_err_clear();current_err.number=code;current_err.last_raised=code;current_err.description=err_message(code);
 if(source) current_err.source=*source; /* Compiler-owned immutable literal. */
}
static int err_missing(const VbaVariant *value) {VbaVariant v={0};return !vbvrt_borrow(&v,value) && v.vt==V_ERROR && v.value.error==(int32_t)0x80020004;}
int32_t vbv_err_raise(
    const VbaVariant *number_value, const VbaVariant *source, const VbaVariant *description,
    const VbaVariant *help_file, const VbaVariant *help_context, const VbaString *origin,
    const VbaLocale *conversion_locale
) {
 raise_committed=0;
 VbaErrState next={0};int e=vbv_variant_to(&next.number,number_value,V_I4, conversion_locale);if(e)return e;
 if(!next.number || next.number>65535)return 5;
 if(err_missing(source)) e=vbvrt_string_copy_construct(&next.source,vbvrt_slen(&current_err.source)?&current_err.source:origin);
 else e=vbv_variant_to(&next.source,source,V_BSTR, conversion_locale);
 if(!e) {if(err_missing(description)) {VbaString d=vbvrt_slen(&current_err.description)?current_err.description:err_message(next.number);e=vbvrt_string_copy_construct(&next.description,&d);} else e=vbv_variant_to(&next.description,description,V_BSTR, conversion_locale);}
 if(!e) {if(err_missing(help_file)) e=vbvrt_string_copy_construct(&next.help_file,&current_err.help_file);else e=vbv_variant_to(&next.help_file,help_file,V_BSTR, conversion_locale);}
 if(!e) {if(err_missing(help_context)) next.help_context=current_err.help_context;else e=vbv_variant_to(&next.help_context,help_context,V_I4, conversion_locale);}
 if(e){vbvrt_string_drop(next.source);vbvrt_string_drop(next.description);vbvrt_string_drop(next.help_file);return e;}
 e=err_own(&next);if(e){err_drop_values(&next);return e;}
 next.last_raised=next.number;vbv_err_clear();current_err=next;raise_committed=1;return next.number;
}
int32_t vbv_err_get(void *out,int32_t property) {
 switch(property) {
 case 0:memcpy(out,&current_err.number,4);return 0;
 case 1:return vbvrt_string_copy_construct(out,&current_err.description);
 case 2:return vbvrt_string_copy_construct(out,&current_err.source);
 case 3:return vbvrt_string_copy_construct(out,&current_err.help_file);
 case 4:memcpy(out,&current_err.help_context,4);return 0;
 case 5:{int32_t error=vbvrt_declare_last_error();memcpy(out,&error,4);return 0;}
 default:return 5;
 }
}
int32_t vbv_err_set(int32_t property,const VbaVariant *value, const VbaLocale *conversion_locale) {
 if(property==0 || property==4){int32_t n=0;int e=vbv_variant_to(&n,value,V_I4, conversion_locale);if(e)return e;if(property==0){if(n>65535)return 5;current_err.number=n;}else current_err.help_context=n;return 0;}
 VbaString converted={0};int e=vbv_variant_to(&converted,value,V_BSTR, conversion_locale);if(e)return e;
 if(property<1 || property>3){vbvrt_string_drop(converted);return 5;}
 VbaErrState next=current_err;next.strings=NULL;next.source=(VbaString){0};next.description=(VbaString){0};next.help_file=(VbaString){0};
 if(property==2)next.source=converted;else e=vbvrt_string_copy_construct(&next.source,&current_err.source);
 if(property==1)next.description=converted;else if(!e)e=vbvrt_string_copy_construct(&next.description,&current_err.description);
 if(property==3)next.help_file=converted;else if(!e)e=vbvrt_string_copy_construct(&next.help_file,&current_err.help_file);
 if(!e)e=err_own(&next);
 if(e){err_drop_values(&next);return e;}
 vbv_err_clear();current_err=next;return 0;
}
static int32_t error_number(VbaString *out,int32_t number) {
 if(number>65535)return 6;
 VbaString text=number?err_message(number):ERR_TEXT("");
 return vbvrt_string_copy_construct(out,&text);
}
int32_t vbv_error_value(
    VbaString *out, int64_t integral, double floating, int32_t tag,
    const VbaLocale *conversion_locale
) {
    VbaVariant value={.vt=(uint16_t)tag};
    switch(tag) {
    case V_BOOL:value.value.boolean=(int16_t)integral;break;
    case V_UI1:value.value.byte=(uint8_t)integral;break;
    case V_I2:value.value.i2=(int16_t)integral;break;
    case V_I4:value.value.i4=(int32_t)integral;break;
    case V_CY:value.value.i8=integral;break;
    case V_R4:value.value.r4=(float)floating;break;
    case V_R8:case V_DATE:value.value.r8=floating;break;
    default:return 13;
    }
    int32_t number=0;int error=vbv_variant_to(&number,&value,V_I4, conversion_locale);
    return error?error:error_number(out,number);
}

int32_t vbv_error_text(
    void *out, const VbaVariant *number, int32_t dollar, const VbaLocale *conversion_locale
) {
 if(dollar!=0 && dollar!=1)return 5;
 int32_t code=current_err.last_raised;int error=0;
 if(!err_missing(number))error=vbv_variant_to(&code,number,V_I4, conversion_locale);
 VbaString text={0};if(!error)error=error_number(&text,code);
 if(!error){if(dollar){*(VbaString*)out=text;text=(VbaString){0};}else error=vbv_variant_copy_from_string(out,&text);}
 vbvrt_string_drop(text);return error;
}
#undef ERR_TEXT

void vbv_err_raise_failure(int32_t code,const VbaString *source){if(!raise_committed)vbv_err_capture(code,source);}

VbaString vbvrt_err_description(int32_t code) {
 return current_err.number==code ? current_err.description : err_message(code);
}

VbaErrState vbvrt_err_save(void) {
 VbaErrState saved=current_err;
 if(saved.strings)++((ErrStrings*)saved.strings)->references;
 return saved;
}

void vbvrt_err_restore(VbaErrState saved) {
 vbv_err_clear();current_err=saved;
}

int32_t vbvrt_err_describe(int32_t code, const uint16_t *text, uint32_t length) {
    VbaErrState next = {.number = code, .last_raised = code};
    next.description.data = vbvrt_bstr_alloc(text, length);
    if (!next.description.data) return 7;
    int32_t status = vbvrt_err_commit(&next);
    if (status) {
        vbvrt_string_drop(next.description);
        return status;
    }
    described = code;
    return code;
}

int32_t vbvrt_err_commit(VbaErrState *next) {
    int error = err_own(next);
    if (error) return error;
    vbv_err_clear();
    current_err = *next;
    *next = (VbaErrState){0};
    return 0;
}
