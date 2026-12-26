#ifndef VBA_FILES_H
#define VBA_FILES_H
#include "../layer_02/variant.h"
#include "../layer_00/file_host.h"
#include "../layer_02/arrays.h"
enum {VBA_FILE_INPUT=1,VBA_FILE_OUTPUT=2,VBA_FILE_RANDOM=4,VBA_FILE_APPEND=8,VBA_FILE_BINARY=32};
int32_t vbv_file_number(int32_t *out,const VbaVariant *value, const VbaLocale *conversion_locale);
/* operation: 0 any open file, 1 text input, 2 text output, 3 binary/random,
   4 structured Input (Input or Binary), 5 binary/random read, 6 binary/random write. */
int32_t vbv_file_check(int32_t number,int32_t operation);
int32_t vbv_freefile(int16_t *out,const VbaVariant *range, const VbaLocale *conversion_locale);
int32_t vbv_eof(int16_t *out,const VbaVariant *number, const VbaLocale *conversion_locale);
int32_t vbv_seek(int32_t *out,const VbaVariant *number, const VbaLocale *conversion_locale);
int32_t vbv_lof(int32_t *out,const VbaVariant *number, const VbaLocale *conversion_locale);
int32_t vbv_loc(int32_t *out,const VbaVariant *number, const VbaLocale *conversion_locale);
int32_t vbv_fileattr(
    int32_t *out, const VbaVariant *number, const VbaVariant *return_type,
    const VbaLocale *conversion_locale
);
int32_t vbv_file_position(int32_t position);
int32_t vbv_file_seek(int32_t number,int32_t position);
/* position=0 denotes the omitted Get/Put position, never an explicit zero.
   Positions are byte numbers in Binary mode and record numbers in Random. */
/* Typed numerics omit tags; V_VARIANT selects tagged scalar serialization.
   Variable Strings use CP1252: Binary Get uses the existing character count;
   Random uses a two-byte count. Fixed Strings and records use plans below. */
int32_t vbv_file_get_scalar(
    int32_t number, int32_t position, void *storage, int32_t tag, const VbaLocale *conversion_locale
);
int32_t vbv_file_put_scalar(
    int32_t number, int32_t position, const void *storage, int32_t tag,
    const VbaLocale *conversion_locale
);
/* Non-record arrays pack the element VARTYPE in the low word and native inline
   fixed String capacity in the high word. Record arrays use plans below. */
int32_t vbv_file_get_array(
    int32_t number, int32_t position, VbaArray **storage, uint32_t tag
);
int32_t vbv_file_put_array(
    int32_t number, int32_t position, VbaArray *const *storage, uint32_t tag
);
/* Random length=1..32767; the compiler selects 128 when Len is omitted.
   access=0 mode default, otherwise Read=1/Write=2 bits; deny uses the same bits.
   Sequential length=0 retains unbuffered operation; 1..32767 selects buffering. */
int32_t vbv_file_open_options(const VbaString *path,int32_t number,int32_t mode,int32_t length,int32_t access,int32_t deny);
/* flags: bit 0 explicit range, bit 1 Unlock; zero locks the whole file. */
int32_t vbv_file_lock(int32_t number,int32_t first,int32_t last,int32_t flags);
int32_t vbv_filelen(int32_t *out,const VbaVariant *path, const VbaLocale *conversion_locale);
int32_t vbv_filedatetime(VbaVariant *out,const VbaVariant *path, const VbaLocale *conversion_locale);
int32_t vbv_getattr(int32_t *out,const VbaVariant *path, const VbaLocale *conversion_locale);
int32_t vbv_curdir(
    void *out, const VbaVariant *drive, int32_t string_result, const VbaLocale *conversion_locale
);
int32_t vbv_dir(
    VbaString *out, const VbaVariant *path, const VbaVariant *attributes,
    const VbaLocale *conversion_locale
);
int32_t vbv_chdir(const VbaVariant *path, const VbaLocale *conversion_locale);
int32_t vbv_chdrive(const VbaVariant *drive, const VbaLocale *conversion_locale);
int32_t vbv_mkdir(const VbaVariant *path, const VbaLocale *conversion_locale);
int32_t vbv_rmdir(const VbaVariant *path, const VbaLocale *conversion_locale);
int32_t vbv_setattr(
    const VbaVariant *path, const VbaVariant *attributes, const VbaLocale *conversion_locale
);
int32_t vbv_filecopy(
    const VbaVariant *source, const VbaVariant *destination, const VbaLocale *conversion_locale
);
int32_t vbv_kill(const VbaVariant *path, const VbaLocale *conversion_locale);
int32_t vbv_file_name(const VbaString *source,const VbaString *destination);
int32_t vbv_file_close(int32_t number);
int32_t vbv_file_close_all(void);
int32_t vbv_file_print(
    int32_t number, const VbaVariant *value, int32_t newline, const VbaLocale *conversion_locale
);
/* kind=0 next 14-column zone, 1 absolute Tab, 2 Spc; amount is Integer-prepared. */
int32_t vbv_file_print_control(int32_t number,int32_t amount,int32_t kind);
/* final=0 appends a comma, final=1 appends CRLF. */
int32_t vbv_file_write(
    int32_t number, const VbaVariant *value, int32_t final, const VbaLocale *conversion_locale
);
/* Fresh Variant result prepared for declared_tag; no destination is borrowed. */
int32_t vbv_file_input(VbaVariant *out,int32_t number,int32_t declared_tag);
/* Fixed-length Input and InputB. Input decodes CP1252 and InputB preserves raw bytes. */
enum { VBA_FILE_READ_STRING = 1, VBA_FILE_READ_BYTES = 2 };
int32_t vbv_file_read_text(
    void *out, int32_t count, int32_t number, int32_t mode,
    const VbaLocale *conversion_locale
);
int32_t vbv_file_line_input(VbaString *out,int32_t number, const VbaLocale *conversion_locale);
void vbv_file_reset(void);
/* Shared compiler-owned Get/Put plans flatten static nested records. Counts
   describe contiguous scalar/String runs; REPEAT/END keep fixed arrays compact.
   A REPEAT tag of 1 marks a packed scalar body eligible for one bulk transfer.
   Dynamic arrays alone refer to another plan and compiled storage operations.
   Scalar record callers retire managed owners before entering this reader. */
enum {
    VBA_FILE_PLAN_SCALAR = 1, VBA_FILE_PLAN_STRING, VBA_FILE_PLAN_FIXED_STRING,
    VBA_FILE_PLAN_VARIANT, VBA_FILE_PLAN_ARRAY, VBA_FILE_PLAN_REPEAT,
    VBA_FILE_PLAN_END
};
typedef struct VbaFilePlan VbaFilePlan;
typedef struct {
    uint64_t offset, count, stride;
    uint32_t kind, tag, end, reserved;
    const VbaFilePlan *element;
    const VbaArrayOperations *operations;
} VbaFilePlanEntry;
struct VbaFilePlan {
    uint64_t size;
    uint32_t count, reserved;
    const VbaFilePlanEntry *entries;
};
_Static_assert(sizeof(VbaFilePlanEntry) == VBA_ABI_LAYOUT(56, 48, 48) &&
    offsetof(VbaFilePlanEntry, element) == 40, "file plan entry layout");
_Static_assert(sizeof(VbaFilePlan) == VBA_ABI_LAYOUT(24, 24, 20) &&
    offsetof(VbaFilePlan, entries) == 16, "file plan layout");
int32_t vbv_file_get_read_plan(
    int32_t number, int32_t position, void *storage, const VbaFilePlan *plan
);
int32_t vbv_file_get_array_read_plan(
    int32_t number, int32_t position, VbaArray **storage,
    const VbaFilePlan *element, const VbaArrayOperations *operations,
    int32_t (*retire)(void *record)
);
/* Encode completely before positioning/writing. Source storage is borrowed
   and unchanged, including Boolean normalization and fixed-String conversion. */
int32_t vbv_file_put_plan(
    int32_t number, int32_t position, const void *storage, const VbaFilePlan *plan
);
int32_t vbv_file_put_array_plan(
    int32_t number, int32_t position, VbaArray *const *storage,
    const VbaFilePlan *element
);
#endif
