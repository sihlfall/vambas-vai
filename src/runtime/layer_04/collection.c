#include "../layer_03/enumeration_new.h"
#include "../layer_02/internal.h"
#include "collection_native.h"
#include "internal.h"
#include <stdlib.h>
#include <string.h>

typedef struct VbaCollectionNode VbaCollectionNode;
typedef struct VbaCollectionCursor VbaCollectionCursor;
typedef struct {
    int32_t count;
    VbaCollectionNode *first, *last;
    VbaCollectionCursor *cursors;
} VbaCollection;
struct VbaCollectionNode {
    VbaCollectionNode *previous, *next;
    uint16_t *key;
    int keyed;
    VbaVariant value;
};
struct VbaCollectionCursor {
    VbaEnumerationObject iterator;
    VbaCollection *collection;
    VbaObject *snapshot;
    VbaCollectionNode *next;
    VbaCollectionCursor *previous_cursor, *next_cursor;
    int ended;
};
static VbaCollection *collection_state(VbaObject *self) {
    return vbvrt_native_state(self);
}

static void collection_node_clear(VbaCollectionNode *node) {
    vbv_bstr_free(node->key);
    vbv_variant_clear(&node->value);
    free(node);
}
static void collection_dispose(VbaObject *object) {
    VbaCollection *c = collection_state(object);
    /* New ENUM cursors borrow the Collection. Detach before releasing items:
       their destructors can reenter a loop or dispose another cursor. */
    VbaCollectionCursor *it = c->cursors;
    c->cursors = NULL;
    while (it) {
        VbaCollectionCursor *next = it->next_cursor;
        it->collection = NULL;
        it->next = NULL;
        it->previous_cursor = NULL;
        it->next_cursor = NULL;
        it->ended = 1;
        it = next;
    }
    VbaCollectionNode *node = c->first;
    c->first = c->last = NULL;
    c->count = 0;
    while (node) {
        VbaCollectionNode *next = node->next;
        collection_node_clear(node);
        node = next;
    }
}
/* The portable profile folds ASCII keys independently of Option Compare.
   Other UTF-16 units remain exact. */
static int collection_key_equal(const uint16_t *a, const uint16_t *b) {
    uint32_t n = vbvrt_bstr_len(a);
    if (n != vbvrt_bstr_len(b)) return 0;
    for (uint32_t i = 0; i < n; i++) {
        uint16_t x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
    }
    return 1;
}

static int collection_missing(const VbaVariant *value) {
    VbaVariant v = {0};
    return !vbvrt_borrow(&v, value) && v.vt == V_ERROR &&
        v.value.error == (int32_t)0x80020004;
}

/* An empty collection raises 5 for every index. Otherwise an unknown key raises
   5, a position out of range 9, and anything that is not a number 13:
   llvm/audits/object-values/2026-12-24-vb6-wine-parenthesized-objects. */
static int collection_find(
    VbaCollection *c, const VbaVariant *index, VbaCollectionNode **out,
    const VbaLocale *conversion_locale
) {
    if (!c->count) return 5;
    VbaVariant v = {0};
    int error = vbvrt_borrow(&v, index);
    if (error) return error;
    if (v.vt == V_BSTR) {
        for (VbaCollectionNode *n = c->first; n; n = n->next) {
            if (n->keyed && collection_key_equal(n->key, v.value.pointer)) {
                *out = n;
                return 0;
            }
        }
        return 5;
    }
    int32_t position = 0;
    error = vbv_variant_to(&position, &v, V_I4, conversion_locale);
    if (error == 6 || error == 91 || error == 94) return 13;
    if (error) return error;
    if (position < 1 || position > c->count) return 9;
    VbaCollectionNode *n = c->first;
    for (int32_t i = 1; i < position; i++) n = n->next;
    *out = n;
    return 0;
}

static int collection_add(
    VbaCollection *c, const VbaVariant *item, const VbaVariant *key,
    const VbaVariant *before, const VbaVariant *after, const VbaLocale *conversion_locale
) {
    int has_before = !collection_missing(before);
    int has_after = !collection_missing(after);
    if (has_before && has_after) return 5;
    if (c->count == INT32_MAX) return 6;
    VbaCollectionNode *following = NULL;
    int error = 0;
    if (has_before) {
        error = collection_find(c, before, &following, conversion_locale);
    } else if (has_after) {
        VbaCollectionNode *previous = NULL;
        error = collection_find(c, after, &previous, conversion_locale);
        if (!error) following = previous->next;
    }
    if (error) return error;
    VbaVariant owned_key = {0};
    int keyed = !collection_missing(key);
    if (keyed) {
        VbaVariant text = {0};
        error = vbvrt_borrow(&text, key);
        if (error) return error;
        if (text.vt != V_BSTR) return 13; /* VB6 converts no key. */
        error = vbv_variant_load(&owned_key, &text);
        if (error) return error;
        for (VbaCollectionNode *n = c->first; n; n = n->next) {
            if (n->keyed && collection_key_equal(n->key, owned_key.value.pointer)) {
                vbv_variant_clear(&owned_key);
                return 457;
            }
        }
    }
    VbaCollectionNode *node = malloc(sizeof(*node));
    if (!node) {
        vbv_variant_clear(&owned_key);
        return 7;
    }
    memset(node, 0, sizeof(*node));
    node->keyed = keyed;
    node->key = owned_key.value.pointer;
    error = vbv_variant_load(&node->value, item);
    if (error) {
        collection_node_clear(node);
        return error;
    }
    node->next = following;
    node->previous = following ? following->previous : c->last;
    if (node->previous) node->previous->next = node;
    else c->first = node;
    if (following) following->previous = node;
    else c->last = node;
    for (VbaCollectionCursor *it = c->cursors; it; it = it->next_cursor) {
        if (!it->ended && it->next == following) it->next = node;
    }
    c->count++;
    return 0;
}

static int collection_remove(
    VbaCollection *c, const VbaVariant *index, const VbaLocale *conversion_locale
) {
    VbaCollectionNode *node = NULL;
    int error = collection_find(c, index, &node, conversion_locale);
    if (error) return error;
    for (VbaCollectionCursor *it = c->cursors; it; it = it->next_cursor) {
        if (it->next == node) it->next = node->next;
    }
    if (node->previous) node->previous->next = node->next;
    else c->first = node->next;
    if (node->next) node->next->previous = node->previous;
    else c->last = node->previous;
    c->count--;
    collection_node_clear(node);
    return 0;
}

static void enumerator_dispose(VbaObject *object) {
    VbaCollectionCursor *it = (VbaCollectionCursor *)object;
    if (it->collection) {
        if (it->previous_cursor) {
            it->previous_cursor->next_cursor = it->next_cursor;
        } else {
            it->collection->cursors = it->next_cursor;
        }
        if (it->next_cursor) it->next_cursor->previous_cursor = it->previous_cursor;
    }
    vbv_object_clear(&it->snapshot);
}

static int32_t collection_enumerator_next(
    int16_t *out, VbaObject *object, VbaVariant *counter, const VbaLocale *conversion_locale
) {
    VbaCollectionCursor *it = (VbaCollectionCursor *)object;
    VbaCollectionNode *node = it->next;
    if (!node) {
        it->ended = 1;
        *out = 0;
        return 0;
    }
    it->next = node->next;
    int error = vbv_variant_store(counter, &node->value, conversion_locale);
    if (error) {
        it->next = node;
        return error;
    }
    *out = -1;
    return 0;
}

/* Cursors borrow their Collection; disposal detaches all cursors before
   releasing nodes. Each acquisition has its own mutation-aware position. */
static int32_t collection_new_enum(VbaObject **out, VbaObject *collection, int snapshot) {
    static const VbaObjectType type = {
        .size = sizeof(VbaCollectionCursor), .dispose = enumerator_dispose
    };
    if (!collection) return 424;
    if (
        !vbvrt_object_native(collection) ||
        collection->type->native != &vbv_native_collection_state
    ) return 438;
    if (collection->flags & 4) return 424;
    VbaObject *object = NULL;
    int error = vbvrt_object_allocate(&object, &type, O_ENUMERATOR);
    if (error) return error;
    VbaCollectionCursor *it = (VbaCollectionCursor *)object;
    it->iterator.next = collection_enumerator_next;
    it->collection = collection_state(collection);
    it->next = it->collection->first;
    it->next_cursor = it->collection->cursors;
    if (it->next_cursor) it->next_cursor->previous_cursor = it;
    it->collection->cursors = it;
    if (snapshot) {
        vbv_object_retain(collection);
        it->snapshot = collection;
    }
    *out = object;
    return 0;
}

const VbaNativeState vbv_native_collection_state = {
    .size = sizeof(VbaCollection), .align = _Alignof(VbaCollection),
    .dispose = collection_dispose
};

int32_t vbv_native_collection_add_method(
    void *error, VbaObject *self, VbaVariant *item,
    VbaVariant *key, VbaVariant *before, VbaVariant *after, const VbaLocale *conversion_locale
) {
    (void)error;
    if (self->flags & 4) return 91;
    return collection_add(collection_state(self), item, key, before, after, conversion_locale);
}

int32_t vbv_native_collection_item_get(
    void *error, VbaVariant *out, VbaObject *self, VbaVariant *index,
    const VbaLocale *conversion_locale
) {
    (void)error;
    if (self->flags & 4) return 91;
    VbaCollectionNode *node = NULL;
    int status = collection_find(collection_state(self), index, &node, conversion_locale);
    if (status) return status;
    return vbv_variant_load(out, &node->value);
}

int32_t vbv_native_collection_remove_method(
    void *error, VbaObject *self, VbaVariant *index, const VbaLocale *conversion_locale
) {
    (void)error;
    if (self->flags & 4) return 91;
    return collection_remove(collection_state(self), index, conversion_locale);
}

int32_t vbv_native_collection_count_get(
    void *error, int32_t *out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    if (self->flags & 4) return 91;
    *out = collection_state(self)->count;
    return 0;
}

int32_t vbv_native_collection__newenum_get(
    void *error, VbaObject **out, VbaObject *self, const VbaLocale *conversion_locale
) {
    (void)conversion_locale;
    (void)error;
    return collection_new_enum(out, self, 0);
}

int32_t vbvrt_collection_snapshot_enum(VbaObject **out, VbaObject *collection) {
    return collection_new_enum(out, collection, 1);
}
