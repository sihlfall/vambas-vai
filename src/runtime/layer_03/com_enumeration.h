#ifndef VBA_COM_ENUMERATION_H
#define VBA_COM_ENUMERATION_H
#include "../layer_02/external.h"
#include "../layer_02/objects.h"
int32_t com_enum_query(VbaObject *object, const void *iid, void **out);
#endif
