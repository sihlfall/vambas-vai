#ifndef VBA_COM_MARSHAL_H
#define VBA_COM_MARSHAL_H
#include "../layer_02/marshal.h"
#include "../layer_02/marshal_new.h"

/* Source-stable CALL/CallByName/SEND ByVal Variant evaluation. On Windows a
   foreign record shares its source payload through a plain SDK header, leaving
   owner Empty. Other values are loaded into owner and out borrows that value.
   owner must start Empty and remain live until out's last use. Clear only owner,
   never out. Failure leaves both outputs untouched. */
int32_t vbv_marshal_com_variant_value(
    VbaBorrowedVariantHeader *out, VbaVariant *owner, const VbaVariant *source
);

/* The same for an argument in parentheses that takes the default value of an
   object. It follows one default member, and the owner holds the value. */
int32_t vbv_marshal_com_variant_default(
    VbaBorrowedVariantHeader *out, VbaVariant *owner, const VbaVariant *source,
    void *error, const VbaLocale *conversion_locale
);
#endif
