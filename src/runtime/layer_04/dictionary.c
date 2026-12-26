#include "../layer_03/enumeration_new.h"
#include "../layer_02/internal.h"
#include "dictionary_native.h"
#include "../layer_03/com_dispatch.h"
#include "../layer_03/events.h"
#include "../layer_02/declare.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <uchar.h>
#include <limits.h>
#include "dictionary_unicode.h"
#include "../layer_00/uint96.h"

/* Stable nodes have independent hash and insertion-order links. Iterators own
   the Dictionary and register their next node, so mutation never leaves a
   cursor pointing into freed storage. No process-wide compatibility state. */
typedef struct DictionaryEntry DictionaryEntry;
typedef struct DictionaryCursor DictionaryCursor;
typedef struct {
 DictionaryEntry **buckets,*first,*last;
 DictionaryCursor *cursors;
 size_t capacity;
 int32_t count,compare;
} Dictionary;
typedef struct {
#ifdef __SIZEOF_INT128__
 unsigned __int128 coefficient;
#else
 VbaUInt96 coefficient;
#endif
 int32_t power2,power5;
 uint32_t kind,negative;
 uintptr_t identity;
} DictionaryKey;
struct DictionaryEntry {
 DictionaryEntry *previous,*next,*bucket_next;
 VbaVariant key,item;
 DictionaryKey normalized;
 uint64_t hash;
};
struct DictionaryCursor {
 VbaEnumerationObject iterator;
 Dictionary *owner;
 VbaObject *source;
 DictionaryEntry *next;
 DictionaryCursor *previous_cursor,*next_cursor;
 int ended,busy;
};

static Dictionary *dictionary_state(VbaObject *self) {
    return vbvrt_native_state(self);
}

static uint64_t hash_word(uint64_t h,uint64_t n){
 n^=n>>30;n*=UINT64_C(0xbf58476d1ce4e5b9);n^=n>>27;
 n*=UINT64_C(0x94d049bb133111eb);n^=n>>31;
 return (h^n)*UINT64_C(0x100000001b3);
}
static uint32_t folded(uint32_t code){
 size_t lo=0,hi=sizeof(dictionary_folds)/sizeof(*dictionary_folds);
 while(lo<hi){size_t mid=lo+(hi-lo)/2;
  if(code<dictionary_folds[mid].low)hi=mid;
  else if(code>dictionary_folds[mid].high)lo=mid+1;
  else return (code-dictionary_folds[mid].low)%dictionary_folds[mid].step ? code : (uint32_t)((int64_t)code+dictionary_folds[mid].delta);
 }
 return code;
}
static uint32_t string_code(const uint16_t *s,uint32_t length,uint32_t *at,int text){
 uint32_t code=s[(*at)++];
 if(text && code>=0xd800 && code<=0xdbff && *at<length && s[*at]>=0xdc00 && s[*at]<=0xdfff)
  code=0x10000+((code-0xd800)<<10)+(s[(*at)++]-0xdc00);
 return text?folded(code):code;
}
static uint64_t string_hash(const uint16_t *s,int text){
 uint64_t h=UINT64_C(0xcbf29ce484222325);uint32_t length=vbvrt_bstr_len(s),at=0;
 while(at<length)h=hash_word(h,string_code(s,length,&at,text));
 return h;
}
static int string_equal(const uint16_t *a,const uint16_t *b,int text){
 uint32_t al=vbvrt_bstr_len(a),bl=vbvrt_bstr_len(b),ai=0,bi=0;
 while(ai<al && bi<bl)if(string_code(a,al,&ai,text)!=string_code(b,bl,&bi,text))return 0;
 return ai==al && bi==bl;
}
/* Exact canonical rational: coefficient * 2^power2 * 5^power5. This keeps
   64-bit integers and Decimal/Currency keys out of lossy Double conversion. */
#ifdef __SIZEOF_INT128__
static int normalize_key(DictionaryKey *out,const VbaVariant *v){
 DictionaryKey k={0};int64_t integer=0;
 switch(v->vt){
 case V_BSTR:k.kind=1;break;
 case V_UI1:k.coefficient=v->value.byte;goto number;
 case V_I2:integer=v->value.i2;goto integral;
 case V_I4:integer=v->value.i4;goto integral;
 case V_I8:integer=v->value.i8;goto integral;
 case V_CY:integer=v->value.i8;k.power2=k.power5=-4;goto integral;
 case V_DECIMAL:
  k.coefficient=((unsigned __int128)v->decimal.hi<<64)|v->decimal.lo;
  k.power2=k.power5=-(int32_t)v->decimal.scale;k.negative=v->decimal.sign!=0;goto number;
 case V_R4:case V_R8:case V_DATE:{
  double n=v->vt==V_R4?v->value.r4:v->value.r8;if(!isfinite(n))return 5;
  uint64_t bits=0;memcpy(&bits,&n,sizeof(bits));k.negative=(uint32_t)(bits>>63);
  uint32_t exponent=(uint32_t)((bits>>52)&2047);k.coefficient=bits&UINT64_C(0xfffffffffffff);
  if(exponent){k.coefficient|=UINT64_C(1)<<52;k.power2=(int32_t)exponent-1075;}
  else k.power2=-1074;
  goto number;
 }
 case V_DISPATCH:{
  k.kind=3;VbaObject *object=v->value.pointer;
  k.identity=(uintptr_t)vbvrt_object_identity(object);break;
 }
 case V_BOOL:k.kind=4;k.identity=v->value.boolean!=0;break;
 case V_EMPTY:k.kind=5;break;
 case V_NULL:k.kind=6;break;
 case V_ERROR:k.kind=7;k.identity=(uint32_t)v->value.error;break;
 default:return 13;
 }
 *out=k;return 0;
integral:
 k.negative=integer<0;k.coefficient=integer<0?UINT64_C(0)-(uint64_t)integer:(uint64_t)integer;
number:
 k.kind=2;
 if(!k.coefficient){k.negative=0;k.power2=k.power5=0;}
 else {
  while(!(k.coefficient&1)){k.coefficient>>=1;k.power2++;}
  while(k.coefficient%5==0){k.coefficient/=5;k.power5++;}
 }
 *out=k;return 0;
}
#else
static int normalize_key(DictionaryKey *out,const VbaVariant *v){
 DictionaryKey k={0};int64_t integer=0;
 switch(v->vt){
 case V_BSTR:k.kind=1;break;
 case V_UI1:k.coefficient=vbvrt_u96(v->value.byte,0);goto number;
 case V_I2:integer=v->value.i2;goto integral;
 case V_I4:integer=v->value.i4;goto integral;
 case V_I8:integer=v->value.i8;goto integral;
 case V_CY:integer=v->value.i8;k.power2=k.power5=-4;goto integral;
 case V_DECIMAL:
  k.coefficient=vbvrt_u96(v->decimal.lo,v->decimal.hi);
  k.power2=k.power5=-(int32_t)v->decimal.scale;k.negative=v->decimal.sign!=0;goto number;
 case V_R4:case V_R8:case V_DATE:{
  double n=v->vt==V_R4?v->value.r4:v->value.r8;if(!isfinite(n))return 5;
  uint64_t bits=0;memcpy(&bits,&n,sizeof(bits));k.negative=(uint32_t)(bits>>63);
  uint32_t exponent=(uint32_t)((bits>>52)&2047);k.coefficient=vbvrt_u96(bits&UINT64_C(0xfffffffffffff),0);
  if(exponent){vbvrt_u96_bit52(&k.coefficient);k.power2=(int32_t)exponent-1075;}
  else k.power2=-1074;
  goto number;
 }
 case V_DISPATCH:{
  k.kind=3;VbaObject *object=v->value.pointer;
  k.identity=(uintptr_t)vbvrt_object_identity(object);break;
 }
 case V_BOOL:k.kind=4;k.identity=v->value.boolean!=0;break;
 case V_EMPTY:k.kind=5;break;
 case V_NULL:k.kind=6;break;
 case V_ERROR:k.kind=7;k.identity=(uint32_t)v->value.error;break;
 default:return 13;
 }
 *out=k;return 0;
integral:
 k.negative=integer<0;k.coefficient=vbvrt_u96(integer<0?UINT64_C(0)-(uint64_t)integer:(uint64_t)integer,0);
number:
 k.kind=2;
 if(vbvrt_u96_zero(k.coefficient)){k.negative=0;k.power2=k.power5=0;}
 else {
  while(!vbvrt_u96_odd(k.coefficient)){vbvrt_u96_half(&k.coefficient);k.power2++;}
  for(;;){VbaUInt96 divided=k.coefficient;if(vbvrt_u96_div(&divided,5))break;k.coefficient=divided;k.power5++;}
 }
 *out=k;return 0;
}
#endif
#ifdef __SIZEOF_INT128__
static uint64_t key_hash(const DictionaryKey *k,const VbaVariant *key,int compare){
 uint64_t h=hash_word(UINT64_C(0xcbf29ce484222325),k->kind);
 if(k->kind==1)return hash_word(h,string_hash(key->value.pointer,compare==1));
 h=hash_word(h,(uint64_t)k->coefficient);h=hash_word(h,(uint64_t)(k->coefficient>>64));
 h=hash_word(h,(uint32_t)k->power2);h=hash_word(h,(uint32_t)k->power5);
 h=hash_word(h,k->negative);return hash_word(h,k->identity);
}
#else
static uint64_t key_hash(const DictionaryKey *k,const VbaVariant *key,int compare){
 uint64_t h=hash_word(UINT64_C(0xcbf29ce484222325),k->kind);
 if(k->kind==1)return hash_word(h,string_hash(key->value.pointer,compare==1));
 h=hash_word(h,vbvrt_u96_low(k->coefficient));h=hash_word(h,vbvrt_u96_high(k->coefficient));
 h=hash_word(h,(uint32_t)k->power2);h=hash_word(h,(uint32_t)k->power5);
 h=hash_word(h,k->negative);return hash_word(h,k->identity);
}
#endif
#ifdef __SIZEOF_INT128__
static int key_equal(const DictionaryEntry *entry,const DictionaryKey *k,const VbaVariant *key,int compare){
 const DictionaryKey *a=&entry->normalized;
 if(a->kind!=k->kind)return 0;
 if(k->kind==1)return string_equal(entry->key.value.pointer,key->value.pointer,compare==1);
 return a->coefficient==k->coefficient && a->power2==k->power2 && a->power5==k->power5 && a->negative==k->negative && a->identity==k->identity;
}
#else
static int key_equal(const DictionaryEntry *entry,const DictionaryKey *k,const VbaVariant *key,int compare){
 const DictionaryKey *a=&entry->normalized;
 if(a->kind!=k->kind)return 0;
 if(k->kind==1)return string_equal(entry->key.value.pointer,key->value.pointer,compare==1);
 return vbvrt_u96_equal(a->coefficient,k->coefficient) && a->power2==k->power2 && a->power5==k->power5 && a->negative==k->negative && a->identity==k->identity;
}
#endif
static DictionaryEntry *find_entry(Dictionary *d,const DictionaryKey *key,const VbaVariant *value,uint64_t hash){
 if(!d->capacity)return NULL;
 for(DictionaryEntry *n=d->buckets[hash&(d->capacity-1)];n;n=n->bucket_next)
  if(n->hash==hash && key_equal(n,key,value,d->compare))return n;
 return NULL;
}
static int prepare_key(VbaVariant *owned,DictionaryKey *key,const VbaVariant *source){
 VbaVariant value={0};int status=vbvrt_borrow(&value,source);
 if(!status)status=normalize_key(key,&value);
 if(!status)status=vbv_variant_load(owned,&value);
 return status;
}
static void entry_clear(DictionaryEntry *entry){
 VbaErrState saved=vbvrt_err_save();int32_t dll=vbvrt_declare_last_error(),frame[4]={0};void *previous=vbv_invocation_error_push(frame);
 vbv_variant_clear(&entry->key);vbv_variant_clear(&entry->item);free(entry);
 vbv_invocation_error_pop(previous);vbvrt_err_restore(saved);vbvrt_declare_error_restore(dll);
}
static int grow(Dictionary *d){
 if(d->capacity && (size_t)d->count+1<=d->capacity-d->capacity/4)return 0;
 size_t capacity=d->capacity?d->capacity*2:16;
 if(capacity<d->capacity || capacity>SIZE_MAX/sizeof(*d->buckets))return 7;
 DictionaryEntry **buckets=malloc(capacity*sizeof(*buckets));if(!buckets)return 7;
 memset(buckets,0,capacity*sizeof(*buckets));
 for(DictionaryEntry *n=d->first;n;n=n->next){size_t at=n->hash&(capacity-1);n->bucket_next=buckets[at];buckets[at]=n;}
 free(d->buckets);d->buckets=buckets;d->capacity=capacity;return 0;
}
static int insert_entry(Dictionary *d,VbaVariant *key,const DictionaryKey *normalized,uint64_t hash,VbaVariant *item){
 if(d->count==INT32_MAX)return 6;
 DictionaryEntry *entry=malloc(sizeof(*entry));if(!entry)return 7;
 int status=grow(d);if(status){free(entry);return status;}
 *entry=(DictionaryEntry){.key=*key,.item=*item,.normalized=*normalized,.hash=hash,.previous=d->last};
 memset(key,0,sizeof(*key));memset(item,0,sizeof(*item));
 size_t at=hash&(d->capacity-1);entry->bucket_next=d->buckets[at];d->buckets[at]=entry;
 if(d->last)d->last->next=entry;else d->first=entry;d->last=entry;d->count++;
 for(DictionaryCursor *it=d->cursors;it;it=it->next_cursor)if(!it->ended && !it->next)it->next=entry;
 return 0;
}
static void unlink_bucket(Dictionary *d,DictionaryEntry *entry){
 DictionaryEntry **link=d->buckets+(entry->hash&(d->capacity-1));
 while(*link!=entry)link=&(*link)->bucket_next;
 *link=entry->bucket_next;
}
static void remove_entry(Dictionary *d,DictionaryEntry *entry){
 unlink_bucket(d,entry);
 for(DictionaryCursor *it=d->cursors;it;it=it->next_cursor)if(it->next==entry)it->next=entry->next;
 if(entry->previous)entry->previous->next=entry->next;else d->first=entry->next;
 if(entry->next)entry->next->previous=entry->previous;else d->last=entry->previous;
 d->count--;entry_clear(entry);
}
static void remove_all(Dictionary *d){
 DictionaryEntry *entry=d->first;DictionaryEntry **buckets=d->buckets;
 d->first=d->last=NULL;d->buckets=NULL;d->capacity=0;d->count=0;
 for(DictionaryCursor *it=d->cursors;it;it=it->next_cursor){it->next=NULL;it->ended=1;}
 free(buckets);
 /* Publish an empty dictionary before releasing values; reentrant additions
    belong to the new contents and must not be traversed by this cleanup. */
 while(entry){DictionaryEntry *next=entry->next;entry_clear(entry);entry=next;}
}
static void dictionary_dispose(VbaObject *self) {
    remove_all(dictionary_state(self));
}

int32_t vbv_native_dictionary_add_method(
    void *error, VbaObject *self, VbaVariant *input_key, VbaVariant *input_item,
    const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    if (self->flags & 4) return 91;
    Dictionary *d = dictionary_state(self);
    VbaVariant key = {0}, item = {0};
    DictionaryKey normalized = {0};
    int status = prepare_key(&key, &normalized, input_key);
    if (status) return status;
    uint64_t hash = key_hash(&normalized, &key, d->compare);
    if (find_entry(d, &normalized, &key, hash)) {
        vbv_variant_clear(&key);
        return 457;
    }
    status = vbv_variant_load(&item, input_item);
    if (!status) status = insert_entry(d, &key, &normalized, hash, &item);
    vbv_variant_clear(&item);
    vbv_variant_clear(&key);
    return status;
}

int32_t vbv_native_dictionary_exists_method(
    void *error, int16_t *out, VbaObject *self, VbaVariant *input_key,
    const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    if (self->flags & 4) return 91;
    Dictionary *d = dictionary_state(self);
    VbaVariant key = {0};
    DictionaryKey normalized = {0};
    int status = vbvrt_borrow(&key, input_key);
    if (status) return status;
    status = normalize_key(&normalized, &key);
    if (status) return status;
    uint64_t hash = key_hash(&normalized, &key, d->compare);
    *out = find_entry(d, &normalized, &key, hash) ? -1 : 0;
    return 0;
}

int32_t vbv_native_dictionary_item_get(
    void *error, VbaVariant *out, VbaObject *self, VbaVariant *input_key,
    const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    if (self->flags & 4) return 91;
    Dictionary *d = dictionary_state(self);
    VbaVariant key = {0}, empty = {0};
    DictionaryKey normalized = {0};
    int status = prepare_key(&key, &normalized, input_key);
    if (status) return status;
    uint64_t hash = key_hash(&normalized, &key, d->compare);
    DictionaryEntry *entry = find_entry(d, &normalized, &key, hash);
    if (entry) {
        status = vbv_variant_load(out, &entry->item);
    } else {
        status = insert_entry(d, &key, &normalized, hash, &empty);
    }
    vbv_variant_clear(&key);
    return status;
}

static int32_t item_store(
    void *error, VbaObject *self, VbaVariant *input_key,
    VbaVariant *input_item, int set, const VbaLocale *conversion_locale
) {
    if (self->flags & 4) return 91;
    Dictionary *d = dictionary_state(self);
    VbaVariant key = {0}, item = {0};
    DictionaryKey normalized = {0};
    int status = prepare_key(&key, &normalized, input_key);
    if (status) return status;
    if (set) {
        status = vbv_variant_load(&item, input_item);
        if (!status && item.vt != V_DISPATCH) status = 13;
    } else {
        status = vbv_object_value_at(&item, input_item, 0, error, conversion_locale);
    }
    if (!status) {
        uint64_t hash = key_hash(&normalized, &key, d->compare);
        DictionaryEntry *entry = find_entry(d, &normalized, &key, hash);
        if (!entry) {
            status = insert_entry(d, &key, &normalized, hash, &item);
        } else {
            status = vbvrt_variant_replaceable(&entry->item);
            if (!status) {
                VbaVariant old = entry->item;
                entry->item = item;
                memset(&item, 0, sizeof(item));
                vbv_variant_clear(&old);
            }
        }
    }
    vbv_variant_clear(&item);
    vbv_variant_clear(&key);
    return status;
}

int32_t vbv_native_dictionary_item_let(
    void *error, VbaObject *self, VbaVariant *key, VbaVariant *item,
    const VbaLocale *conversion_locale
) {
    return item_store(error, self, key, item, 0, conversion_locale);
}

int32_t vbv_native_dictionary_item_set(
    void *error, VbaObject *self, VbaVariant *key, VbaVariant *item,
    const VbaLocale *conversion_locale
) {
    return item_store(error, self, key, item, 1, conversion_locale);
}

int32_t vbv_native_dictionary_key_let(
    void *error, VbaObject *self, VbaVariant *input_key, VbaVariant *input_item,
    const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    if (self->flags & 4) return 91;
    Dictionary *d = dictionary_state(self);
    VbaVariant key = {0}, replacement = {0};
    DictionaryKey normalized = {0}, next = {0};
    int status = prepare_key(&key, &normalized, input_key);
    if (status) return status;
    status = prepare_key(&replacement, &next, input_item);
    if (!status) {
        uint64_t hash = key_hash(&normalized, &key, d->compare);
        uint64_t new_hash = key_hash(&next, &replacement, d->compare);
        DictionaryEntry *entry = find_entry(d, &normalized, &key, hash);
        if (!entry) {
            status = 5;
        } else if (find_entry(d, &next, &replacement, new_hash)) {
            status = 457;
        } else {
            unlink_bucket(d, entry);
            VbaVariant old = entry->key;
            entry->key = replacement;
            memset(&replacement, 0, sizeof(replacement));
            entry->normalized = next;
            entry->hash = new_hash;
            size_t at = new_hash & (d->capacity - 1);
            entry->bucket_next = d->buckets[at];
            d->buckets[at] = entry;
            vbv_variant_clear(&old);
        }
    }
    vbv_variant_clear(&replacement);
    vbv_variant_clear(&key);
    return status;
}

int32_t vbv_native_dictionary_count_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    if (self->flags & 4) return 91;
    *out = dictionary_state(self)->count;
    return 0;
}

int32_t vbv_native_dictionary_remove_method(
    void *error, VbaObject *self, VbaVariant *input_key, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    if (self->flags & 4) return 91;
    Dictionary *d = dictionary_state(self);
    VbaVariant key = {0};
    DictionaryKey normalized = {0};
    int status = vbvrt_borrow(&key, input_key);
    if (status) return status;
    status = normalize_key(&normalized, &key);
    if (status) return status;
    uint64_t hash = key_hash(&normalized, &key, d->compare);
    DictionaryEntry *entry = find_entry(d, &normalized, &key, hash);
    if (!entry) return 32811;
    status = vbvrt_variant_replaceable(&entry->item);
    if (status) return status;
    remove_entry(d, entry);
    return 0;
}

int32_t vbv_native_dictionary_removeall_method(
    void *error, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    if (self->flags & 4) return 91;
    Dictionary *d = dictionary_state(self);
    for (DictionaryEntry *entry = d->first; entry; entry = entry->next) {
        int status = vbvrt_variant_replaceable(&entry->item);
        if (status) return status;
    }
    remove_all(d);
    return 0;
}

static int32_t snapshot(VbaVariant *out, Dictionary *d, int items) {
    VbaArrayBound bound = {(uint32_t)d->count, 0};
    VbaArray *array = NULL;
    int status = vbvrt_array_create(&array, V_VARIANT, 1, &bound);
    if (status) return status;
    VbaVariant *values = array->data;
    size_t i = 0;
    for (DictionaryEntry *n = d->first; !status && n; n = n->next) {
        status = vbv_variant_load(values + i++, items ? &n->item : &n->key);
    }
    if (status) {
        array->locks++;
        for (uint32_t j = 0; j < bound.count; j++) vbv_variant_clear(&values[j]);
        if (bound.count) memset(array->data, 0, (size_t)bound.count * array->element_size);
        if (!--array->locks) {
            (void)vbvrt_array_release_automation_layout_storage(array);
        }
        return status;
    }
    *out = (VbaVariant){.vt = V_ARRAY | V_VARIANT, .value.pointer = array};
    return 0;
}
int32_t vbv_native_dictionary_keys_method(
    void *error, VbaVariant *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    if (self->flags & 4) return 91;
    return snapshot(out, dictionary_state(self), 0);
}

int32_t vbv_native_dictionary_items_method(
    void *error, VbaVariant *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    if (self->flags & 4) return 91;
    return snapshot(out, dictionary_state(self), 1);
}

int32_t vbv_native_dictionary_comparemode_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    if (self->flags & 4) return 91;
    *out = dictionary_state(self)->compare;
    return 0;
}

int32_t vbv_native_dictionary_comparemode_let(
    void *error, VbaObject *self, VbaVariant *input_compare, const VbaLocale *conversion_locale
) {
    (void)error;
    if (self->flags & 4) return 91;
    Dictionary *d = dictionary_state(self);
    int32_t mode = 0;
    int status = vbv_variant_to(&mode, input_compare, V_I4, conversion_locale);
    if (status) return status;
    if (d->count || mode < -1 || mode > 1) return 5;
    d->compare = mode;
    return 0;
}

static void cursor_dispose(VbaObject *object) {
    DictionaryCursor *it = (DictionaryCursor *)object;
    Dictionary *d = it->owner;
    it->owner = NULL;
    if (!d) return;
    if (it->previous_cursor) {
        it->previous_cursor->next_cursor = it->next_cursor;
    } else {
        d->cursors = it->next_cursor;
    }
    if (it->next_cursor) it->next_cursor->previous_cursor = it->previous_cursor;
    VbaObject *owner = it->source;
    it->source = NULL;
    vbv_object_clear(&owner);
}

static int32_t cursor_next(
    int16_t *out, VbaObject *object, VbaVariant *counter, const VbaLocale *conversion_locale
) {
    DictionaryCursor *it = (DictionaryCursor *)object;
    if (it->busy) return 5;
    DictionaryEntry *entry = it->next;
    if (!entry) {
        it->ended = 1;
        *out = 0;
        return 0;
    }
    if (counter->vt == (V_BYREF | V_DISPATCH) && entry->key.vt != V_DISPATCH) return 13;
    it->busy = 1;
    it->next = entry->next;
    VbaErrState saved = vbvrt_err_save();
    int32_t dll = vbvrt_declare_last_error(), frame[4] = {0};
    void *previous = vbv_invocation_error_push(frame);
    int status = vbv_variant_store(counter, &entry->key, conversion_locale);
    if (status) it->next = entry;
    else *out = -1;
    vbv_invocation_error_pop(previous);
    vbvrt_err_restore(saved);
    vbvrt_declare_error_restore(dll);
    it->busy = 0;
    return status;
}

int32_t vbv_native_dictionary__newenum_get(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    if (self->flags & 4) return 91;
    Dictionary *d = dictionary_state(self);
    static const VbaObjectType type = {
        .size = sizeof(DictionaryCursor), .dispose = cursor_dispose
    };
    VbaObject *owned = NULL;
    int status = vbvrt_object_allocate(&owned, &type, O_ENUMERATOR);
    if (status) return status;
    DictionaryCursor *it = (DictionaryCursor *)owned;
    it->iterator.next = cursor_next;
    it->owner = d;
    it->source = self;
    it->next = d->first;
    vbv_object_retain(self);
    it->next_cursor = d->cursors;
    if (it->next_cursor) it->next_cursor->previous_cursor = it;
    d->cursors = it;
    *out = owned;
    return 0;
}

const VbaNativeState vbv_native_dictionary_state = {
    .size = sizeof(Dictionary), .align = _Alignof(Dictionary),
    .dispose = dictionary_dispose
};
