#ifndef VBA_MARSHAL_INTERNAL_H
#define VBA_MARSHAL_INTERNAL_H
#include "marshal.h"

enum {
    MARSHAL_INVALID_ARGUMENT = 5,
    MARSHAL_OVERFLOW = 6,
    MARSHAL_OUT_OF_MEMORY = 7,
    MARSHAL_ARRAY_LOCKED = 10,
    MARSHAL_TYPE_MISMATCH = 13,
    MARSHAL_OUT_OF_STRING_SPACE = 14
};

#ifdef _WIN32
static inline int32_t marshal_status(int32_t status) {
    return status == MARSHAL_OUT_OF_STRING_SPACE ? MARSHAL_OUT_OF_MEMORY : status;
}

#endif
#endif
