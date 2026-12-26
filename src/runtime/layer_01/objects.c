#include "objects.h"

const uint8_t vba_builtin_object_iids[4][16] = {
    {0, 4, 2, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46},
    {0x91, 0x41, 0x89, 0x34, 0x8d, 0x8b, 0x44, 0x4b, 0xa8, 0xce, 0x16, 0x28, 0x78, 0x22, 0x41, 1},
    {0x91, 0x41, 0x89, 0x34, 0x8d, 0x8b, 0x44, 0x4b, 0xa8, 0xce, 0x16, 0x28, 0x78, 0x22, 0x41, 2},
    {0x91, 0x41, 0x89, 0x34, 0x8d, 0x8b, 0x44, 0x4b, 0xa8, 0xce, 0x16, 0x28, 0x78, 0x22, 0x41, 3}
};

/* Used by the generated vba_project_class_type accessor for embedding hosts.
   An embedding DLL looks up a compiled native class by name, associates its
   descriptor with a CLSID, and configures a COM class factory that creates
   instances for external clients. This returns compiler-owned class metadata;
   object creation happens later in the factory. Imported COM types are skipped. */
const VbaObjectType *vbv_class_find(
  const VbaObjectType *const *types, uint64_t count, const uint16_t *name, 
  uint32_t length
) {
  if(!name && length) return NULL;
  for(uint64_t i = 0; i < count; i++) {
    const VbaObjectType * t = types[i];
    if (!t || t->reference || !t->name || t->name_length != length) continue;
    uint32_t j=0;
    for(; j < length; j++ ) {
      uint16_t a = t->name[j], b = name[j];
      if(a >= 'A' && a <= 'Z') a += 'a'-'A';
      if(b >= 'A' && b <= 'Z') b += 'a'-'A';
      if(a != b) break;
    }
    if(j == length) return t;
  }
  return NULL;
}
