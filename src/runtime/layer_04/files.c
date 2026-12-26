#include "files.h"
#include "internal.h"
#include "../layer_00/numeric_text.h"
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stdio.h>
#include <math.h>
#include "../layer_00/parse_double.h"

/* One table per runtime instance, shared across activations, like intrinsic Err.
   No callbacks occur while a slot is borrowed: Print resolves its value first. */
typedef struct FileLock {int64_t start,length;struct FileLock *next;} FileLock;
typedef struct {
    void *handle;VbaFileIdentity identity;int mode,pending,binary_eof;
    int access,deny;
    int32_t record_length,last_record;int64_t next_record;
    int64_t initial_size;
    uint64_t column; /* Zero-based output column; no configured Width limit. */
    unsigned char *buffer;size_t capacity,read_at,read_count,write_count;
    FileLock *locks;
} FileSlot;
static FileSlot files[512];
static size_t active_locks;
static VbaFileHost installed_host;static int host_installed;
static const VbaFileHost *host(void) {return host_installed?&installed_host:vbvrt_file_default_host();}
const VbaFileHost *file_host(void) {return host();}
static int valid_number(int32_t number) {return number>=1&&number<=511;}
static int file_offset(FileSlot *slot,int64_t *out);
static int flush_output(FileSlot *slot);
int32_t vbv_file_check(int32_t number,int32_t operation) {
    if(!valid_number(number)||!files[number].handle)return 52;
    int mode=files[number].mode;
    switch(operation) {
    case 0:return 0;
    case 1:return mode==VBA_FILE_INPUT&&(files[number].access&1)?0:54;
    case 2:return (mode==VBA_FILE_OUTPUT||mode==VBA_FILE_APPEND)&&(files[number].access&2)?0:54;
    case 3:return mode==VBA_FILE_BINARY||mode==VBA_FILE_RANDOM?0:54;
    case 4:return (mode==VBA_FILE_INPUT||mode==VBA_FILE_BINARY)&&(files[number].access&1)?0:54;
    case 5:return (mode==VBA_FILE_BINARY||mode==VBA_FILE_RANDOM)&&(files[number].access&1)?0:54;
    case 6:return (mode==VBA_FILE_BINARY||mode==VBA_FILE_RANDOM)&&(files[number].access&2)?0:54;
    default:return 5;
    }
}
int32_t file_set_host(const VbaFileHost *next) {
    for(int i=1;i<=511;i++)if(files[i].handle)return 55;
    if(next && (!next->open||!next->read||!next->write||!next->seek||!next->truncate||!next->close||!next->length))return 5;
    filesystem_reset();
    if(next){installed_host=*next;host_installed=1;}else host_installed=0;return 0;
}
int32_t vbv_file_number(int32_t *out,const VbaVariant *value, const VbaLocale *conversion_locale) {
    VbaVariant owner={0};int error=vbvrt_object_operand(&owner,&value, conversion_locale);
    int16_t number=0;
    if(!error){error=vbv_variant_to(&number,value,V_I2, conversion_locale);if(error)error=52;}
    vbv_variant_clear(&owner);if(error)return error;
    if(!valid_number(number))return 52;*out=number;return 0;
}
int32_t vbv_freefile(int16_t *out,const VbaVariant *range, const VbaLocale *conversion_locale) {
    VbaVariant value={0};int error=vbvrt_borrow(&value,range);if(error)return error;
    int16_t selected=0;
    if(value.vt!=V_ERROR||value.value.error!=(int32_t)0x80020004) {error=vbv_variant_to(&selected,range,V_I2, conversion_locale);if(error)return error;}
    if(selected!=0&&selected!=1)return 5;
    int start=selected?256:1,end=selected?511:255;
    for(int i=start;i<=end;i++)if(!files[i].handle){*out=(int16_t)i;return 0;}
    return 67;
}
static int same_file(VbaFileIdentity a,VbaFileIdentity b) {return a.volume==b.volume&&a.high==b.high&&a.low==b.low;}
int file_identity(VbaFileIdentity identity,int64_t *initial_size) {
    for(int i=1;i<=511;i++)if(files[i].handle&&same_file(identity,files[i].identity)) {
        if(initial_size)*initial_size=files[i].initial_size;return 1;
    }
    return 0;
}
static int ranges_overlap(int64_t a,int64_t an,int64_t b,int64_t bn) {
    return (!an||b<a+an)&&(!bn||a<b+bn);
}
static int file_range_check(FileSlot *slot,size_t count,int logical) {
    if(!count||!active_locks)return 0;
    int any=0;
    for(int i=1;i<=511;i++)if(&files[i]!=slot&&files[i].handle&&files[i].locks&&same_file(slot->identity,files[i].identity)){any=1;break;}
    if(!any)return 0;
    const VbaFileHost *h=host();int64_t position=0;
    int error=logical?file_offset(slot,&position):h->seek(h->context,slot->handle,0,1,&position);if(error)return error;
    for(int i=1;i<=511;i++)if(&files[i]!=slot&&files[i].handle&&same_file(slot->identity,files[i].identity))
        for(FileLock *lock=files[i].locks;lock;lock=lock->next)
            if(ranges_overlap(position,(int64_t)count,lock->start,lock->length))return 70;
    return 0;
}
static int io_range_check(FileSlot *slot,size_t count) {return file_range_check(slot,count,0);}
int32_t vbv_file_open_options(const VbaString *path,int32_t number,int32_t mode,int32_t record_length,int32_t access,int32_t deny) {
    if(!valid_number(number))return 52;
    if(mode!=1&&mode!=2&&mode!=4&&mode!=8&&mode!=32)return 5;
    if(files[number].handle)return 55;
    if(mode==VBA_FILE_RANDOM&&(record_length<1||record_length>32767))return 5;
    if(mode!=VBA_FILE_BINARY&&(record_length<0||record_length>32767))return 5;
    int default_access=mode==VBA_FILE_INPUT?1:mode==VBA_FILE_OUTPUT?2:3;
    if(access==0)access=default_access;
    if(access<1||access>3||deny<0||deny>3)return 5;
    if((mode==VBA_FILE_INPUT&&access!=1)||(mode==VBA_FILE_OUTPUT&&access!=2)||(mode==VBA_FILE_APPEND&&!(access&2)))return 54;
    const VbaFileHost *h=host();
    if(!h->open_options&&(access!=default_access||deny))return 70;
    int length=vbvrt_slen(path);if(length<=0)return 52;
    if((size_t)length>SIZE_MAX/sizeof(uint16_t)-1)return 7;
    uint16_t *units=malloc(((size_t)length+1)*sizeof(uint16_t));if(!units)return 7;
    int error=0;
    for(int i=0;i<length;i++) {
        units[i]=vbvrt_unit(path,i);
        if(!units[i]){error=52;break;}
        if(units[i]>=0xd800&&units[i]<=0xdbff) {
            if(i+1>=length){error=52;break;}
            uint16_t low=vbvrt_unit(path,i+1);if(low<0xdc00||low>0xdfff){error=52;break;}units[++i]=low;
        }else if(units[i]>=0xdc00&&units[i]<=0xdfff){error=52;break;}
    }
    units[length]=0;
    FileSlot slot={.mode=mode,.access=access,.deny=deny,.pending=-1,.record_length=record_length,.next_record=1};
    if(!error&&mode!=VBA_FILE_RANDOM&&mode!=VBA_FILE_BINARY&&record_length) {
        slot.capacity=(size_t)record_length;slot.buffer=malloc(slot.capacity);if(!slot.buffer)error=7;
    }
    if(!error)error=h->open_options?h->open_options(h->context,&slot.handle,&slot.identity,units,(uint32_t)length,mode,access,deny):
        h->open(h->context,&slot.handle,&slot.identity,units,(uint32_t)length,mode);
    free(units);if(error){free(slot.buffer);return error;}
    for(int i=1;i<=511;i++)if(files[i].handle&&same_file(files[i].identity,slot.identity)) {
        if(mode==2||mode==8||files[i].mode==2||files[i].mode==8){error=55;break;}
        if((deny&files[i].access)||(files[i].deny&access)){error=70;break;}
    }
    if(!error)error=h->seek(h->context,slot.handle,0,mode==8?2:0,NULL);
    if(!error)error=h->length(h->context,slot.handle,&slot.initial_size);
    if(!error&&slot.initial_size<0)error=57;
    if(!error&&mode==2)error=h->truncate(h->context,slot.handle);
    if(error){h->close(h->context,slot.handle);free(slot.buffer);return error;}
    files[number]=slot;return 0;
}
int32_t vbv_file_close(int32_t number) {
    if(!valid_number(number))return 52;
    FileSlot slot=files[number];if(!slot.handle)return 0;
    files[number]=(FileSlot){0};const VbaFileHost *h=host();int error=flush_output(&slot);
    int closed=h->close(h->context,slot.handle);
    while(slot.locks){FileLock *next=slot.locks->next;free(slot.locks);slot.locks=next;active_locks--;}
    free(slot.buffer);return error?error:closed;
}
int32_t vbv_file_close_all(void) {
    int first=0;for(int i=1;i<=511;i++)if(files[i].handle){int e=vbv_file_close(i);if(!first)first=e;}return first;
}
void vbv_file_reset(void) {(void)vbv_file_close_all();filesystem_reset();}
static int read_byte(FileSlot *slot,int *out) {
    int checked=file_range_check(slot,1,1);if(checked)return checked;
    if(slot->pending>=0){*out=slot->pending;slot->pending=-1;return 0;}
    if(slot->buffer) {
        if(slot->read_at==slot->read_count) {
            slot->read_at=slot->read_count=0;size_t done=0;const VbaFileHost *h=host();
            int error=io_range_check(slot,slot->capacity);if(error)return error;
            error=h->read(h->context,slot->handle,slot->buffer,slot->capacity,&done);
            if(done>slot->capacity)return 57;slot->read_count=done;if(error)return error;
            if(!done){slot->pending=-2;*out=-1;return 0;}
        }
        *out=slot->buffer[slot->read_at++];return 0;
    }
    unsigned char byte=0;size_t done=0;const VbaFileHost *h=host();
    int error=io_range_check(slot,1);if(error)return error;
    error=h->read(h->context,slot->handle,&byte,1,&done);if(error)return error;
    if(done>1)return 57;if(!done)slot->pending=-2;*out=done?byte:-1;return 0;
}
int32_t vbv_eof(int16_t *out,const VbaVariant *number, const VbaLocale *conversion_locale) {
    int32_t n=0;int error=vbv_file_number(&n,number, conversion_locale);if(error)return error;
    FileSlot *slot=&files[n];if(!slot->handle)return 52;
    if(slot->mode==VBA_FILE_BINARY||slot->mode==VBA_FILE_RANDOM){*out=slot->binary_eof?-1:0;return 0;}
    if(slot->mode!=1){*out=-1;return 0;}
    int byte=-1;error=read_byte(slot,&byte);if(error)return error;
    slot->pending=byte<0?-2:byte;*out=byte<0?-1:0;return 0;
}
static const uint16_t cp1252[32]={0x20ac,0x81,0x201a,0x192,0x201e,0x2026,0x2020,0x2021,0x2c6,0x2030,0x160,0x2039,0x152,0x8d,0x17d,0x8f,0x90,0x2018,0x2019,0x201c,0x201d,0x2022,0x2013,0x2014,0x2dc,0x2122,0x161,0x203a,0x153,0x9d,0x17e,0x178};
static int encode_byte(uint16_t unit) {
    if(unit<128||(unit>=160&&unit<=255))return unit;
    for(int i=0;i<32;i++)if(cp1252[i]==unit)return i+128;return -1;
}
static void advance_column(FileSlot *slot,const unsigned char *bytes,size_t count) {
    if(slot->mode!=VBA_FILE_OUTPUT&&slot->mode!=VBA_FILE_APPEND)return;
    for(size_t i=0;i<count;i++)if(bytes[i]=='\r'||bytes[i]=='\n')slot->column=0;else slot->column++;
}
static int write_direct(FileSlot *slot,const unsigned char *bytes,size_t count,size_t *transferred,int columns) {
    const VbaFileHost *h=host();size_t at=0;
    int checked=io_range_check(slot,count);if(checked)return checked;
    while(at<count){size_t done=0;int e=h->write(h->context,slot->handle,bytes+at,count-at,&done);
        if(done>count-at)return 57;
        if(columns)advance_column(slot,bytes+at,done);at+=done;*transferred=at;
        if(e)return e;if(!done)return 57;
    }return 0;
}
static int flush_output(FileSlot *slot) {
    if(!slot->write_count)return 0;
    size_t done=0;int error=write_direct(slot,slot->buffer,slot->write_count,&done,0);
    slot->write_count-=done;if(done&&slot->write_count)memmove(slot->buffer,slot->buffer+done,slot->write_count);
    return error;
}
static int write_bytes(FileSlot *slot,const unsigned char *bytes,size_t count) {
    if(!slot->buffer){size_t done=0;return write_direct(slot,bytes,count,&done,1);}
    int checked=file_range_check(slot,count,1);if(checked)return checked;
    size_t at=0;
    while(at<count) {
        if(slot->write_count==slot->capacity){int error=flush_output(slot);if(error)return error;}
        size_t n=slot->capacity-slot->write_count;if(n>count-at)n=count-at;
        memcpy(slot->buffer+slot->write_count,bytes+at,n);advance_column(slot,bytes+at,n);
        slot->write_count+=n;at+=n;
        if(slot->write_count==slot->capacity){int error=flush_output(slot);if(error)return error;}
    }
    return 0;
}
/* Write # and Print # numbers both use '.' without grouping: Write # by its
   protocol, Print # until named locales supply its punctuation (phase 2).
   Keep both separate from scalar-to-String presentation policy. */
static int file_fixed_text(VbaVariant *out, const VbaVariant *value) {
    VbaDecimal decimal;
    switch (value->vt) {
    case V_UI1:
        decimal = vbvrt_decimal_from_byte(value->value.byte);
        break;
    case V_I2:
        decimal = vbvrt_decimal_from_integer(value->value.i2);
        break;
    case V_I4:
        decimal = vbvrt_decimal_from_long(value->value.i4);
        break;
    case V_I8:
        decimal = vbvrt_decimal_from_int64(value->value.i8);
        break;
    case V_CY:
        decimal = vbvrt_decimal_from_currency(value->value.i8);
        break;
    case V_DECIMAL:
        decimal = value->decimal;
        break;
    default:
        return 13;
    }
    VbaString text;
    int error = vbvrt_fixed_to_string(&text, &decimal);
    if (error) return error;
    *out = (VbaVariant) { .vt = V_BSTR, .value.pointer = text.data };
    return 0;
}

int32_t print_text(
    VbaString *out, const VbaVariant *value, VbaPrintMode mode, const VbaLocale *conversion_locale
) {
    /* Own the snapshot before releasing getters. */
    VbaVariant owner={0},v={0},rendered={0};int error=vbvrt_object_operand(&owner,&value, conversion_locale);
    if(!error)error=vbvrt_borrow(&v,value);
    uint16_t local[512];const uint16_t *units=local;uint32_t count=0;char text[256]={0};
    if(!error) {
        switch(v.vt) {
        case V_EMPTY:break;
        case V_BSTR:units=v.value.pointer;count=vbvrt_bstr_len(units);break;
        case V_NULL:strcpy(text,"Null");break;
        case V_BOOL: {
            if (mode == VBA_PRINT_FILE) {
                strcpy(text, v.value.boolean ? "True" : "False");
                break;
            }
            VbaString formatted = {0};
            error = vbv_boolean_to_string(&formatted, v.value.boolean, conversion_locale);
            if (!error) {
                rendered = (VbaVariant) { .vt = V_BSTR, .value.pointer = formatted.data };
                units = formatted.data;
                count = vbvrt_bstr_len(formatted.data);
            }
            break;
        }
        case V_ERROR:snprintf(text,sizeof(text),"Error %ld",(long)vbvrt_error_code(v.value.error));break;
        case V_R4: case V_R8:
        case V_UI1: case V_I2: case V_I4: case V_I8: case V_CY: case V_DECIMAL: {
            if (v.vt == V_R4 || v.vt == V_R8) {
                double number = v.vt == V_R4 ? v.value.r4 : v.value.r8;
                if (!isfinite(number)) {
                    error = 6;
                    break;
                }
                if (number == 0) {
                    if (v.vt == V_R4) v.value.r4 = 0;
                    else v.value.r8 = 0;
                }
            }
            VbaString formatted = {0};
            error = vbv_variant_to(&formatted, &v, V_BSTR, conversion_locale);
            if (error) break;
            rendered = (VbaVariant) { .vt = V_BSTR, .value.pointer = formatted.data };
            uint32_t length = vbvrt_bstr_len(formatted.data);
            if (length > 510) {
                error = 14;
                break;
            }
            if (!length || formatted.data[0] != '-') local[count++] = ' ';
            for (uint32_t i = 0; i < length; i++) local[count++] = formatted.data[i];
            local[count++] = ' ';
            break;
        }
        case V_DATE: {
            VbaString formatted = {0};
            error = vbv_date_to_string(&formatted, v.value.r8, conversion_locale);
            if (error) break;
            rendered = (VbaVariant) { .vt = V_BSTR, .value.pointer = formatted.data };
            count = vbvrt_bstr_len(formatted.data);
            if (count > 510) {
                error = 14;
                break;
            }
            memcpy(local, formatted.data, count * sizeof(*local));
            local[count++] = ' ';
            break;
        }
        default:error=13;break;
        }
    }
    if(!error&&text[0]) {
        for (const char *p = text; *p; p++) {
            local[count++] = (unsigned char)*p;
        }
    }
    if (!error && !count) *out = (VbaString){0};
    else if (!error) error = vbvrt_string_from_view(out, &(VbaStringView){.data = units, .length = count});
    vbv_variant_clear(&rendered);
    vbv_variant_clear(&owner);
    return error;
}

int32_t print_render(
    unsigned char **out, size_t *length, const VbaVariant *value, VbaPrintMode mode,
    const VbaLocale *conversion_locale
) {
    VbaString text = {0};
    int32_t error = print_text(&text, value, mode, conversion_locale);
    if (error) return error;
    const uint16_t *units = text.data;
    uint32_t count = vbvrt_bstr_len(units);
    if(!error&&count>INT32_MAX-2)error=14;
    unsigned char *bytes=NULL;size_t used=0;
    if(!error) {
        int utf8 = mode == VBA_PRINT_DEBUG;
        size_t factor=utf8?3:1;
        if(count>(SIZE_MAX-2)/factor)error=7;
        else {bytes=malloc((size_t)count*factor+2);if(!bytes)error=7;}
        for(uint32_t i=0;i<count&&!error;i++) {
            uint32_t code=units[i];
            if(!utf8){int byte=encode_byte((uint16_t)code);if(byte<0)error=13;else bytes[used++]=(unsigned char)byte;continue;}
            if(code>=0xd800&&code<=0xdbff&&i+1<count&&units[i+1]>=0xdc00&&units[i+1]<=0xdfff)
                code=0x10000+((code-0xd800)<<10)+(units[++i]-0xdc00);
            else if(code>=0xd800&&code<=0xdfff)code=0xfffd;
            if(code<0x80)bytes[used++]=(unsigned char)code;
            else if(code<0x800){bytes[used++]=(unsigned char)(0xc0|(code>>6));bytes[used++]=(unsigned char)(0x80|(code&63));}
            else if(code<0x10000){bytes[used++]=(unsigned char)(0xe0|(code>>12));bytes[used++]=(unsigned char)(0x80|((code>>6)&63));bytes[used++]=(unsigned char)(0x80|(code&63));}
            else {bytes[used++]=(unsigned char)(0xf0|(code>>18));bytes[used++]=(unsigned char)(0x80|((code>>12)&63));bytes[used++]=(unsigned char)(0x80|((code>>6)&63));bytes[used++]=(unsigned char)(0x80|(code&63));}
        }
    }
    vbvrt_string_drop(text);
    if(error){free(bytes);return error;}
    *out=bytes;*length=used;return 0;
}
int32_t vbv_file_print(
    int32_t number, const VbaVariant *value, int32_t newline, const VbaLocale *conversion_locale
) {
    if(!valid_number(number))return 52;if(newline!=0&&newline!=1)return 5;
    /* Resolve callbacks before borrowing a slot: a getter may Close/Reopen it. */
    unsigned char *bytes=NULL;size_t count=0;
    int error = print_render(&bytes, &count, value, VBA_PRINT_FILE, conversion_locale);
    FileSlot *slot=&files[number];
    if(!error)error=vbv_file_check(number,2);
    if(!error){if(newline){bytes[count++]='\r';bytes[count++]='\n';}error=write_bytes(slot,bytes,count);}
    free(bytes);return error;
}
int32_t vbv_file_print_control(int32_t number,int32_t amount,int32_t kind) {
    int error=vbv_file_check(number,2);if(error)return error;
    if(kind<0||kind>2||amount<INT16_MIN||amount>INT16_MAX)return 5;
    FileSlot *slot=&files[number];uint64_t spaces=0;
    if(kind==0)spaces=14-slot->column%14;
    else if(kind==2)spaces=amount>0?(uint32_t)amount:0;
    else {
        uint64_t target=amount>1?(uint32_t)amount-1:0;
        /* Follow pinned MS-VBAL: Tab at the current column starts a new line. */
        if(target<=slot->column){error=write_bytes(slot,(const unsigned char*)"\r\n",2);if(error)return error;}
        spaces=target-slot->column;
    }
    unsigned char padding[128];memset(padding,' ',sizeof(padding));
    while(spaces&&!error){size_t chunk=spaces>sizeof(padding)?sizeof(padding):(size_t)spaces;error=write_bytes(slot,padding,chunk);spaces-=chunk;}
    return error;
}
int32_t vbv_file_line_input(VbaString *out,int32_t number, const VbaLocale *conversion_locale) {
    if(!valid_number(number))return 52;FileSlot *slot=&files[number];
    if(!slot->handle)return 52;if(slot->mode!=1)return 54;
    const VbaFileHost *h=host();int64_t position=0;
    int error=file_offset(slot,&position);if(error)return error;
    size_t capacity=256,count=0;uint16_t *units=malloc(capacity*sizeof(uint16_t));if(!units)return 7;
    for(;;) {
        int byte=-1;error=read_byte(slot,&byte);if(error)break;
        if(byte<0){if(!count)error=62;break;}
        if(byte=='\n')break;
        if(byte=='\r') {
            error=read_byte(slot,&byte);if(!error&&byte!='\n')slot->pending=byte<0?-2:byte;break;
        }
        if(count==capacity) {
            if(capacity==INT32_MAX){error=7;break;}
            size_t next=capacity>INT32_MAX/2?INT32_MAX:capacity*2;
            uint16_t *grown=malloc(next*sizeof(uint16_t));if(!grown){error=7;break;}
            memcpy(grown,units,count*sizeof(uint16_t));free(units);units=grown;capacity=next;
        }
        units[count++]=(uint16_t)(byte>=128&&byte<160?cp1252[byte-128]:byte);
    }
    VbaVariant text={0};
    if(!error){VbaStringView view={(uint32_t)count,units};error=vbv_variant_copy_from_string_view(&text,&view);}
    if(!error)error=vbv_variant_to(out,&text,V_BSTR, conversion_locale);
    vbv_variant_clear(&text);free(units);
    if(error){int rollback=h->seek(h->context,slot->handle,position,0,NULL);if(!rollback){slot->pending=-1;slot->read_at=slot->read_count=0;}}
    return error;
}

int32_t vbv_file_read_text(
    void *out, int32_t length, int32_t number, int32_t mode,
    const VbaLocale *conversion_locale
) {
    if (mode & ~(VBA_FILE_READ_STRING | VBA_FILE_READ_BYTES)) return 5;
    /* Generated code finishes coercions/default getters before this helper,
       so either argument can close or reopen a file before we borrow its slot. */
    if (length < 0) return 5;
    int error = vbv_file_check(number, 4);
    if (error) return error;
    FileSlot *slot = &files[number];
    const VbaFileHost *h = host();
    int64_t position = 0;
    error = file_offset(slot, &position);
    if (error) return error;
    int byte_count = mode & VBA_FILE_READ_BYTES;
    uint16_t *units = byte_count ?
        vbvrt_bstr_alloc_bytes(NULL, (uint32_t)length)
    :
        vbvrt_bstr_alloc(NULL, (uint32_t)length);
    if (!units) return 14;
    uint32_t at = 0;
    while (at < (uint32_t)length) {
        unsigned char bytes[4096];
        size_t done = 0;
        if (slot->buffer || slot->pending >= 0) {
            int byte = -1;
            error = read_byte(slot, &byte);
            if (error) break;
            if (byte >= 0) {
                bytes[0] = (unsigned char)byte;
                done = 1;
            }
        } else {
            size_t requested = (uint32_t)length - at;
            if (requested > sizeof(bytes)) requested = sizeof(bytes);
            error = io_range_check(slot, requested);
            if (error) break;
            error = h->read(h->context, slot->handle, bytes, requested, &done);
            if (error) break;
            if (done > requested) {
                error = 57;
                break;
            }
        }
        if (!done) {
            slot->pending = -2;
            error = 62;
            break;
        }
        if (byte_count) {
            memcpy((unsigned char *)units + at, bytes, done);
        } else {
            for (size_t i = 0; i < done; i++) {
                unsigned char byte = bytes[i];
                units[at + i] = byte >= 128 && byte < 160 ? cp1252[byte - 128] : byte;
            }
        }
        at += (uint32_t)done;
    }
    VbaVariant result = { .vt = V_BSTR, .value.pointer = units };
    if (!error) {
        if (mode & VBA_FILE_READ_STRING) {
            error = vbv_variant_to(out, &result, V_BSTR, conversion_locale);
        } else {
            *(VbaVariant *)out = result;
            result = (VbaVariant){0};
        }
    }
    vbv_variant_clear(&result);
    if (error) {
        /* Match Line Input's retry policy, including buffered/EOF lookahead. */
        if (!h->seek(h->context, slot->handle, position, 0, NULL)) {
            slot->pending = -1;
            slot->read_at = slot->read_count = 0;
        }
        if (error == 62 && slot->mode == VBA_FILE_BINARY) slot->binary_eof = 1;
    } else if (length) {
        slot->binary_eof = 0;
    }
    return error;
}

/* Logical positions exclude the byte retained by text EOF/CR lookahead. */
static int file_offset(FileSlot *slot,int64_t *out) {
    const VbaFileHost *h=host();int64_t offset=0;
    int error=h->seek(h->context,slot->handle,0,1,&offset);if(error)return error;
    if(slot->pending>=0)offset--;
    offset-=(int64_t)(slot->read_count-slot->read_at);
    offset+=(int64_t)slot->write_count;
    if(offset<0)return 57;*out=offset;return 0;
}
int32_t vbv_seek(int32_t *out,const VbaVariant *number, const VbaLocale *conversion_locale) {
    int32_t n=0;int error=vbv_file_number(&n,number, conversion_locale);if(error)return error;
    error=vbv_file_check(n,0);if(error)return error;
    if(files[n].mode==VBA_FILE_RANDOM) {
        if(files[n].next_record>INT32_MAX)return 6;
        *out=(int32_t)files[n].next_record;return 0;
    }
    int64_t offset=0;error=file_offset(&files[n],&offset);if(error)return error;
    if(offset>=INT32_MAX)return 6;*out=(int32_t)offset+1;return 0;
}
int32_t vbv_lof(int32_t *out,const VbaVariant *number, const VbaLocale *conversion_locale) {
    int32_t n=0;int error=vbv_file_number(&n,number, conversion_locale);if(error)return error;
    error=vbv_file_check(n,0);if(error)return error;
    error=flush_output(&files[n]);if(error)return error;
    const VbaFileHost *h=host();int64_t length=0;
    error=h->length(h->context,files[n].handle,&length);if(error)return error;
    if(length<0)return 57;if(length>INT32_MAX)return 6;*out=(int32_t)length;return 0;
}
int32_t vbv_loc(int32_t *out,const VbaVariant *number, const VbaLocale *conversion_locale) {
    int32_t n=0;int error=vbv_file_number(&n,number, conversion_locale);if(error)return error;
    error=vbv_file_check(n,0);if(error)return error;
    FileSlot *slot=&files[n];
    if(slot->mode==VBA_FILE_RANDOM){*out=slot->last_record;return 0;}
    int64_t offset=0;error=file_offset(slot,&offset);if(error)return error;
    if(slot->mode!=VBA_FILE_BINARY)offset/=128;
    if(offset>INT32_MAX)return 6;*out=(int32_t)offset;return 0;
}
int32_t vbv_fileattr(
    int32_t *out, const VbaVariant *number, const VbaVariant *return_type,
    const VbaLocale *conversion_locale
) {
    int32_t n=0;int error=vbv_file_number(&n,number, conversion_locale);if(error)return error;
    int16_t selected=0;error=vbv_variant_to(&selected,return_type,V_I2, conversion_locale);if(error)return error;
    /* The second argument can invoke a default getter; borrow the slot after it. */
    error=vbv_file_check(n,0);if(error)return error;
    if(selected!=1)return 5;*out=files[n].mode;return 0;
}
int32_t vbv_file_position(int32_t position) {return position>0?0:5;}
int32_t vbv_file_seek(int32_t number,int32_t position) {
    int error=vbv_file_check(number,0);if(error)return error;
    error=vbv_file_position(position);if(error)return error;
    const VbaFileHost *h=host();FileSlot *slot=&files[number];
    error=flush_output(slot);if(error)return error;
    int64_t offset=(int64_t)position-1;
    if(slot->mode==VBA_FILE_RANDOM) {
        offset*=slot->record_length;if(offset>=INT32_MAX)return 6;
    }
    error=h->seek(h->context,slot->handle,offset,0,NULL);
    if(!error){slot->pending=-1;slot->binary_eof=0;slot->next_record=position;slot->column=0;slot->read_at=slot->read_count=0;}return error;
}
int32_t vbv_file_lock(int32_t number,int32_t first,int32_t last,int32_t flags) {
    int error=vbv_file_check(number,0);if(error)return error;
    if(flags<0||flags>3)return 5;
    FileSlot *slot=&files[number];const VbaFileHost *h=host();if(!h->lock)return 70;
    int ranged=(flags&1)&&(slot->mode==VBA_FILE_BINARY||slot->mode==VBA_FILE_RANDOM);
    int64_t start=0,length=0;
    if(ranged) {
        if(first<1||last<first)return 5;
        int64_t scale=slot->mode==VBA_FILE_RANDOM?slot->record_length:1;
        start=((int64_t)first-1)*scale;length=((int64_t)last-first+1)*scale;
    }
    error=flush_output(slot);if(error)return error;
    /* Discard read-ahead at synchronization boundaries without consuming it. */
    if(slot->read_count!=slot->read_at||slot->pending>=0) {
        int64_t position=0;error=file_offset(slot,&position);if(error)return error;
        error=h->seek(h->context,slot->handle,position,0,NULL);if(error)return error;
        slot->read_at=slot->read_count=0;slot->pending=-1;
    }
    if(flags&2) {
        FileLock **link=&slot->locks;int found=0;
        while(*link) {
            FileLock *lock=*link;
            if(!ranged||(lock->start==start&&lock->length==length)) {
                error=h->lock(h->context,slot->handle,lock->start,lock->length,1);if(error)return error;
                *link=lock->next;free(lock);active_locks--;found=1;if(ranged)break;
            }else link=&lock->next;
        }
        return ranged&&!found?70:0;
    }
    for(int i=1;i<=511;i++)if(files[i].handle&&same_file(slot->identity,files[i].identity))
        for(FileLock *lock=files[i].locks;lock;lock=lock->next)
            if(ranges_overlap(start,length,lock->start,lock->length))return 70;
    FileLock *lock=malloc(sizeof(*lock));if(!lock)return 7;
    *lock=(FileLock){start,length,NULL};
    error=h->lock(h->context,slot->handle,start,length,0);
    if(error){free(lock);return error;}
    lock->next=slot->locks;slot->locks=lock;active_locks++;return 0;
}
static int binary_range(FileSlot *slot,int32_t position,size_t count) {
    int64_t offset=0;int error=0;
    if(position<0)return 5;
    if(slot->mode==VBA_FILE_RANDOM) {
        if(count>(size_t)slot->record_length)return 59;
        int64_t record=position?position:slot->next_record;
        offset=(record-1)*slot->record_length;
        return offset>INT32_MAX-slot->record_length?6:0;
    }
    if(position)offset=(int64_t)position-1;else error=file_offset(slot,&offset);
    if(!error&&(offset>INT32_MAX||count>(uint64_t)(INT32_MAX-offset)))error=6;
    return error;
}
static int transfer_bytes(FileSlot *slot,unsigned char *bytes,size_t count,int writing) {
    const VbaFileHost *h=host();int error=0;
    if(writing)error=write_bytes(slot,bytes,count);
    else {
        size_t at=0;
        error=io_range_check(slot,count);if(error)return error;
        while(at<count) {
            size_t done=0;error=h->read(h->context,slot->handle,bytes+at,count-at,&done);
            if(error)break;
            if(done>count-at){error=57;break;}
            if(!done){slot->binary_eof=1;error=62;break;}
            at+=done;
        }
    }
    if(!error)slot->binary_eof=0;return error;
}
/* The caller has checked the complete record range and prepared its buffer. */
static int random_transfer(int32_t number,int32_t position,unsigned char *record,int writing) {
    FileSlot *slot=&files[number];int64_t current=position?position:slot->next_record;
    int error=vbv_file_seek(number,(int32_t)current);
    if(!error)error=transfer_bytes(slot,record,(size_t)slot->record_length,writing);
    if(!error){slot->next_record=current+1;slot->last_record=(int32_t)current;}
    return error;
}
static int binary_transfer(int32_t number,int32_t position,unsigned char *bytes,size_t count,int writing) {
    FileSlot *slot=&files[number];
    if(slot->mode==VBA_FILE_RANDOM) {
        /* One complete physical record per operation. Deterministic zero
           padding is our choice for VBA's unspecified trailing Put bytes.
           Allocate before seeking, and only publish a complete Get payload. */
        size_t size=(size_t)slot->record_length;
        unsigned char *record=malloc(size);if(!record)return 7;
        if(writing){memset(record,0,size);if(count)memcpy(record,bytes,count);}
        int error=random_transfer(number,position,record,writing);
        if(!error&&!writing&&count)memcpy(bytes,record,count);
        free(record);return error;
    }
    int error=position?vbv_file_seek(number,position):0;if(error)return error;
    return transfer_bytes(slot,bytes,count,writing);
}
/* Whole typed Byte arrays use their existing shape and contiguous storage.
   Stage Get so allocation/host failures never expose partially assigned data.
   External cursor progress is retained on read/write errors. No VBA callbacks
   can run while the descriptor is borrowed/locked. */
static int binary_io(int32_t number,int32_t position,VbaArray **location,int writing) {
    int error=vbv_file_check(number,writing?6:5);if(error)return error;
    if(position<0)return 5;
    VbaArray *array=NULL;if(location)memcpy(&array,location,sizeof(array));
    if(!array)return 9;
    if(array->dimensions<1||array->dimensions>60)return 13;
    size_t count=1;
    for(unsigned i=0;i<array->dimensions;i++) {
        if(array->bounds[i].count && count>INT32_MAX/array->bounds[i].count)return 6;
        count*=array->bounds[i].count;
    }
    if(count&&!array->data)return 9;
    error=vbvrt_array_lock(array);if(error)return error;
    unsigned char *staged=NULL;
    error=binary_range(&files[number],position,count);
    if(!error&&!writing&&count){staged=malloc(count);if(!staged)error=7;}
    if(!error)error=binary_transfer(number,position,writing?array->data:staged,count,writing);
    if(!error&&!writing&&count)memcpy(array->data,staged,count);
    free(staged);vbvrt_array_unlock(array);return error;
}
static size_t binary_scalar_size(int32_t tag) {
    switch(tag) {
    case V_UI1:return 1;
    case V_I2:case V_BOOL:return 2;
    case V_I4:case V_R4:return 4;
    case V_R8:case V_CY:case V_DATE:return 8;
    default:return 0;
    }
}
static int binary_scalar_valid(const void *storage,int32_t tag) {
    if(tag==V_R4){float value;memcpy(&value,storage,4);return isfinite(value)?0:6;}
    if(tag==V_R8||tag==V_DATE) {
        double value;memcpy(&value,storage,8);
        return (tag==V_DATE?vbvrt_date_valid(value):isfinite(value))?0:6;
    }
    return 0;
}
static uint64_t binary_scalar_bits(const void *storage,size_t size) {
    if(size==1){uint8_t bits;memcpy(&bits,storage,1);return bits;}
    if(size==2){uint16_t bits;memcpy(&bits,storage,2);return bits;}
    if(size==4){uint32_t bits;memcpy(&bits,storage,4);return bits;}
    uint64_t bits;memcpy(&bits,storage,8);return bits;
}
static void binary_scalar_storage(void *storage,uint64_t bits,size_t size) {
    if(size==1){uint8_t value=(uint8_t)bits;memcpy(storage,&value,1);}
    else if(size==2){uint16_t value=(uint16_t)bits;memcpy(storage,&value,2);}
    else if(size==4){uint32_t value=(uint32_t)bits;memcpy(storage,&value,4);}
    else memcpy(storage,&bits,8);
}
static int binary_scalar_encode(unsigned char *bytes,const void *storage,int32_t tag,size_t size) {
    int error=binary_scalar_valid(storage,tag);if(error)return error;
    uint64_t bits=binary_scalar_bits(storage,size);
    if(tag==V_BOOL)bits=bits?UINT16_MAX:0;
    for(size_t i=0;i<size;i++)bytes[i]=(unsigned char)(bits>>(i*8));
    return 0;
}
static void binary_scalar_decode(void *storage,const unsigned char *bytes,int32_t tag,size_t size) {
    uint64_t bits=0;
    for(size_t i=0;i<size;i++)bits|=(uint64_t)bytes[i]<<(i*8);
    if(tag==V_BOOL)bits=bits?UINT16_MAX:0;
    binary_scalar_storage(storage,bits,size);
}
static int file_string_store(void *storage,const unsigned char *bytes,size_t count,uint16_t *units) {
    for(size_t i=0;i<count;i++)units[i]=(uint16_t)(bytes[i]>=128&&bytes[i]<160?cp1252[bytes[i]-128]:bytes[i]);
    VbaString next={0};VbaStringView view={(uint32_t)count,units};
    int error=vbvrt_string_from_view(&next,&view);if(error)return error;
    VbaString old;memcpy(&old,storage,sizeof(old));memcpy(storage,&next,sizeof(next));vbvrt_string_drop(old);return 0;
}
static int random_string_io(int32_t number,int32_t position,void *storage,int writing) {
    FileSlot *slot=&files[number];size_t size=(size_t)slot->record_length,count=0;
    VbaString text;
    if(writing){memcpy(&text,storage,sizeof(text));count=(size_t)vbvrt_slen(&text);}
    /* The two-byte descriptor must itself fit, including for an empty String.
       Reads use the wire length, independent of the old destination's length. */
    int error=binary_range(slot,position,writing?count+2:2);if(error)return error;
    unsigned char *record=malloc(size);if(!record)return 7;
    uint16_t *units=NULL;
    if(writing) {
        memset(record,0,size);record[0]=(unsigned char)count;record[1]=(unsigned char)(count>>8);
        for(size_t i=0;i<count;i++) {
            int byte=encode_byte(vbvrt_unit(&text,(int)i));
            if(byte<0){error=13;break;}record[i+2]=(unsigned char)byte;
        }
    }else if(size>2) {
        units=malloc((size-2)*sizeof(uint16_t));if(!units)error=7;
    }
    if(!error)error=random_transfer(number,position,record,writing);
    if(!error&&!writing) {
        count=(size_t)record[0]|((size_t)record[1]<<8);
        if(count>size-2)error=59;
        else error=file_string_store(storage,record+2,count,units);
    }
    free(record);free(units);return error;
}
static int file_variant_io(
    int32_t number, int32_t position, void *storage, int writing, const VbaLocale *conversion_locale
);

int32_t vbv_file_put_scalar(
    int32_t number, int32_t position, const void *storage, int32_t tag,
    const VbaLocale *conversion_locale
) {
    int error = vbv_file_check(number, 6);
    if (error) return error;
    if (!storage) return 5;
    if (tag == V_VARIANT) return file_variant_io(number, position, (void *)storage, 1, conversion_locale);
    if (tag == V_BSTR && files[number].mode == VBA_FILE_RANDOM) {
        return random_string_io(number, position, (void *)storage, 1);
    }
    size_t count = binary_scalar_size(tag);
    VbaString text = {0};
    if (tag == V_BSTR) {
        memcpy(&text, storage, sizeof(text));
        count = (size_t)vbvrt_slen(&text);
    } else if (!count) {
        return 5;
    }
    error = binary_range(&files[number], position, count);
    if (error) return error;
    unsigned char local[8], *bytes = local;
    if (tag == V_BSTR) {
        if (count) {
            bytes = malloc(count);
            if (!bytes) return 7;
        }
        for (size_t i = 0; i < count; i++) {
            int byte = encode_byte(vbvrt_unit(&text, (int)i));
            if (byte < 0) {
                error = 13;
                break;
            }
            bytes[i] = (unsigned char)byte;
        }
    } else {
        error = binary_scalar_encode(local, storage, tag, count);
    }
    if (!error) error = binary_transfer(number, position, bytes, count, 1);
    if (bytes != local) free(bytes);
    return error;
}

int32_t vbv_file_get_scalar(
    int32_t number, int32_t position, void *storage, int32_t tag, const VbaLocale *conversion_locale
) {
    int error = vbv_file_check(number, 5);
    if (error) return error;
    if (!storage) return 5;
    if (tag == V_VARIANT) return file_variant_io(number, position, storage, 0, conversion_locale);
    if (tag == V_BSTR && files[number].mode == VBA_FILE_RANDOM) {
        return random_string_io(number, position, storage, 0);
    }
    size_t count = binary_scalar_size(tag);
    VbaString old = {0};
    if (tag == V_BSTR) {
        memcpy(&old, storage, sizeof(old));
        count = (size_t)vbvrt_slen(&old);
    } else if (!count) {
        return 5;
    }
    error = binary_range(&files[number], position, count);
    if (error) return error;
    unsigned char local[8], *bytes = local;
    uint16_t *units = NULL;
    if (tag == V_BSTR && count) {
        if (count > SIZE_MAX / sizeof(uint16_t)) return 7;
        bytes = malloc(count);
        units = malloc(count * sizeof(uint16_t));
        if (!bytes || !units) {
            free(bytes);
            free(units);
            return 7;
        }
    }
    error = binary_transfer(number, position, bytes, count, 0);
    if (!error && tag == V_BSTR && count) {
        error = file_string_store(storage, bytes, count, units);
    } else if (!error && tag != V_BSTR) {
        unsigned char staged[8];
        binary_scalar_decode(staged, local, tag, count);
        error = binary_scalar_valid(staged, tag);
        if (!error) memcpy(storage, staged, count);
    }
    if (bytes != local) free(bytes);
    free(units);
    return error;
}

/* The universal Write # Date: date and time, the date alone at midnight, or
   the time alone on 1899-12-30. It never consults a program locale, and
   vbvrt_date_parse_universal reads every form back. */
static void file_date_text(char text[160], double value) {
    VbaDateFields date = vbvrt_date_fields(value);
    int midnight = !date.hour && !date.minute && !date.second;
    if (!midnight && date.year == 1899 && date.month == 12 && date.day == 30) {
        snprintf(text, 160, "#%02d:%02d:%02d#", date.hour, date.minute, date.second);
    } else if (midnight) {
        snprintf(text, 160, "#%04d-%02d-%02d#", date.year, date.month, date.day);
    } else {
        snprintf(
            text, 160, "#%04d-%02d-%02d %02d:%02d:%02d#",
            date.year, date.month, date.day, date.hour, date.minute, date.second
        );
    }
}
/* The file protocol has fixed precision and punctuation on every host. */
static int file_float_text(char text[160], const VbaVariant *value) {
    double n = value->vt == V_R4 ? value->value.r4 : value->value.r8;
    if (!isfinite(n)) return 6;
    if (n == 0) n = 0;
    vbvrt_float_text(text, n, value->vt == V_R4 ? 9 : 17);
    return 0;
}
int32_t vbv_file_write(
    int32_t number, const VbaVariant *value, int32_t final, const VbaLocale *conversion_locale
) {
    if(!valid_number(number))return 52;if(final!=0&&final!=1)return 5;
    VbaVariant owner={0},v={0},rendered={0};
    int error=vbvrt_object_operand(&owner,&value, conversion_locale);
    if(!error)error=vbvrt_borrow(&v,value);
    uint16_t local[160];const uint16_t *units=local;uint32_t count=0;int quote=0;
    char ascii[160]={0};
    if(!error) {
        switch(v.vt) {
        case V_EMPTY:break;
        case V_BSTR:units=v.value.pointer;count=vbvrt_bstr_len(units);quote=1;break;
        case V_NULL:strcpy(ascii,"#NULL#");break;
        case V_BOOL:strcpy(ascii,v.value.boolean?"#TRUE#":"#FALSE#");break;
        case V_ERROR:snprintf(ascii,sizeof(ascii),"#ERROR %ld#",(long)vbvrt_error_code(v.value.error));break;
        case V_R4:case V_R8:error=file_float_text(ascii,&v);break;
        case V_UI1:case V_I2:case V_I4:case V_I8:case V_CY:case V_DECIMAL:
            /* The shared fixed-point formatter never consults host locale. */
            error = file_fixed_text(&rendered, &v);
            if(!error){units=rendered.value.pointer;count=vbvrt_bstr_len(units);}break;
        case V_DATE:
            if(!vbvrt_date_valid(v.value.r8)){error=6;break;}
            file_date_text(ascii,v.value.r8);
            break;
        default:error=13;break;
        }
    }
    if(ascii[0])for(size_t i=0;ascii[i];i++)local[count++]=(unsigned char)ascii[i];
    if(!error&&count>INT32_MAX-4)error=14;
    unsigned char *bytes=NULL;size_t used=0;
    if(!error) {
        bytes=malloc((size_t)count+4);if(!bytes)error=7;
        if(!error&&quote)bytes[used++]='"';
        for(uint32_t i=0;i<count&&!error;i++){int byte=encode_byte(units[i]);if(byte<0)error=13;else bytes[used++]=(unsigned char)byte;}
        if(!error&&quote)bytes[used++]='"';
        if(!error){if(final){bytes[used++]='\r';bytes[used++]='\n';}else bytes[used++]=',';}
    }
    vbv_variant_clear(&rendered);vbv_variant_clear(&owner);
    if(!error)error=vbv_file_check(number,2); // Reacquire after default callbacks.
    if(!error)error=write_bytes(&files[number],bytes,used);
    free(bytes);return error;
}

static int input_line_end(FileSlot *slot,int byte) {
    if(byte!='\r')return 0;
    int next=-1;int error=read_byte(slot,&next);
    if(!error&&next!='\n')slot->pending=next<0?-2:next;
    return error;
}
static int input_append(uint16_t **units,size_t *count,size_t *capacity,int byte) {
    if(*count==*capacity) {
        if(*capacity>=INT32_MAX)return 7;
        size_t next=*capacity>INT32_MAX/2?INT32_MAX:*capacity*2;
        uint16_t *grown=malloc(next*sizeof(uint16_t));if(!grown)return 7;
        memcpy(grown,*units,*count*sizeof(uint16_t));free(*units);*units=grown;*capacity=next;
    }
    (*units)[(*count)++]=(uint16_t)(byte>=128&&byte<160?cp1252[byte-128]:byte);return 0;
}
static int input_field(FileSlot *slot,uint16_t **units,size_t *count,int *quoted) {
    size_t capacity=128;*units=malloc(capacity*sizeof(uint16_t));if(!*units)return 7;
    int byte=-1,error=0;
    do {error=read_byte(slot,&byte);if(error)return error;}while(byte==' '||byte=='\t');
    if(byte<0)return 62;
    *quoted=byte=='"';
    if(*quoted) {
        for(;;) {
            error=read_byte(slot,&byte);if(error)return error;
            if(byte<0)return 62;
            if(byte=='"')break;
            error=input_append(units,count,&capacity,byte);if(error)return error;
        }
        do {error=read_byte(slot,&byte);if(error)return error;}while(byte==' '||byte=='\t');
        if(byte==','||byte=='\n'||byte=='\r')return input_line_end(slot,byte);
        slot->pending=byte<0?-2:byte;return 0;
    }
    for(;;) {
        if(byte<0||byte==','||byte=='\r'||byte=='\n')break;
        if(byte!='"'){error=input_append(units,count,&capacity,byte);if(error)return error;}
        error=read_byte(slot,&byte);if(error)return error;
    }
    while(*count&&((*units)[*count-1]==' '||(*units)[*count-1]=='\t'))(*count)--;
    return input_line_end(slot,byte);
}
static int input_equal(const uint16_t *units,size_t count,const char *ascii) {
    if(count!=strlen(ascii))return 0;
    for(size_t i=0;i<count;i++){uint16_t c=units[i];if(c>='a'&&c<='z')c-=32;if(c!=(unsigned char)ascii[i])return 0;}
    return 1;
}
static int input_numeric(const uint16_t *units,size_t count) {
    size_t i=0,digits=0;
    if(i<count&&(units[i]=='+'||units[i]=='-'))i++;
    while(i<count&&units[i]>='0'&&units[i]<='9'){i++;digits++;}
    if(i<count&&units[i]=='.'){i++;while(i<count&&units[i]>='0'&&units[i]<='9'){i++;digits++;}}
    if(!digits)return 0;
    if(i<count&&(units[i]=='E'||units[i]=='e'||units[i]=='D'||units[i]=='d')) {
        i++;if(i<count&&(units[i]=='+'||units[i]=='-'))i++;
        size_t start=i;while(i<count&&units[i]>='0'&&units[i]<='9')i++;
        if(i==start)return 0;
    }
    return i==count;
}
static int input_float(VbaVariant *out,const uint16_t *units,size_t count,int tag) {
    if(count>1024)return 13;
    double n;
    int error = vbvrt_parse_double_universal(&n, units, count);
    if (error) return error;
    VbaVariant value = { .vt = V_R8, .value.r8 = n };
    return vbvrt_scalar_convert_number(out, &value, (uint16_t)tag);
}

/* A Variant reads a plain decimal field with one to four significant
   fractional digits as Currency: the Write # fields "1.5" and "1234.5678" come back with vt 6
   in every captured region (2026-12-18). Returns 0 for any other field.
   UNSURE: integral fields, exponents, wider fractions and values outside the
   Currency range stay Double; they have not been measured. */
static int input_variant_currency(
    VbaVariant *out, const uint16_t *units, size_t count
) {
    int point = 0;
    for (size_t i = 0; i < count; i++) {
        uint16_t c = units[i];
        if (c == 'E' || c == 'e' || c == 'D' || c == 'd') return 0;
        if (c == '.') point = 1;
    }
    if (!point || count > 1024) return 0;
    NumericDecimal d = {0};
    int error = vbvrt_numeric_parse_universal(&d, units, (uint32_t)count);
    if (error) return 0;
    while (d.scale > 0) {
        NumericBig rest = d.magnitude;
        if (vbvrt_nb_div_small(&rest, 10)) break;
        d.magnitude = rest;
        d.scale--;
    }
    if (d.scale < 1 || d.scale > 4) return 0;
    int64_t n = 0;
    error = vbvrt_numeric_currency_from_decimal(&n, d);
    if (error) return 0;
    *out = (VbaVariant) { .vt = V_CY, .value.i8 = n };
    return 1;
}

static int input_fixed(
    VbaVariant *out, const uint16_t *units, size_t count, int tag
) {
    if (count > 1024) return 13;
    NumericDecimal d = {0};
    int error = vbvrt_numeric_parse_universal(&d, units, (uint32_t)count);
    if (error) return error;
    int64_t n;
    if (tag == V_CY) {
        error = vbvrt_numeric_currency_from_decimal(&n, d);
    } else {
        uint64_t positive, negative;
        if (tag == V_UI1) {
            positive = UINT8_MAX;
            negative = 0;
        } else if (tag == V_I2) {
            positive = INT16_MAX;
            negative = UINT64_C(32768);
        } else if (tag == V_I4) {
            positive = INT32_MAX;
            negative = UINT64_C(2147483648);
        } else {
            return 13;
        }
        error = vbvrt_numeric_integer_from_decimal(&n, d, positive, negative);
    }
    if (error) return error;
    VbaVariant result = { .vt = (uint16_t)tag };
    if (tag == V_CY) {
        result.value.i8 = n;
    } else if (tag == V_UI1) {
        result.value.byte = (uint8_t)n;
    } else if (tag == V_I2) {
        result.value.i2 = (int16_t)n;
    } else {
        result.value.i4 = (int32_t)n;
    }
    *out = result;
    return 0;
}

static int input_value(VbaVariant *out,const uint16_t *units,size_t count,int quoted,int tag) {
    VbaStringView text={(uint32_t)count,units};
    if(tag==V_BSTR||(quoted&&tag==V_VARIANT))return vbv_variant_copy_from_string_view(out,&text);
    VbaVariant value={0};int error=0,numeric=!quoted&&input_numeric(units,count);
    if(tag==V_BOOL) {
        if(numeric)return 6;
        *out=(VbaVariant){.vt=V_BOOL,.value.boolean=input_equal(units,count,"#TRUE#")&&!quoted?-1:0};return 0;
    }
    if (quoted || !count) {
        return vbvrt_scalar_convert_number(
            out, &value, (uint16_t)(tag == V_VARIANT ? V_EMPTY : tag)
        );
    }
    if(numeric) {
        if(tag==V_DATE)return 6;
        if (tag == V_VARIANT && input_variant_currency(out, units, count)) return 0;
        if(tag==V_VARIANT||tag==V_R4||tag==V_R8)return input_float(out,units,count,tag==V_VARIANT?V_R8:tag);
        return input_fixed(out, units, count, tag);
    }
    if(input_equal(units,count,"#NULL#"))value.vt=V_NULL;
    else if(input_equal(units,count,"#TRUE#")||input_equal(units,count,"#FALSE#"))value=(VbaVariant){.vt=V_BOOL,.value.boolean=input_equal(units,count,"#TRUE#")?-1:0};
    else if(count>=8&&units[0]=='#'&&units[count-1]=='#'&&input_equal(units,7,"#ERROR ")) {
        size_t i=7;int negative=0;if(i<count-1&&(units[i]=='-'||units[i]=='+'))negative=units[i++]=='-';
        uint64_t code=0;size_t start=i;
        for(;i<count-1;i++) {
            if(units[i]<'0'||units[i]>'9')return 13;
            code=code*10+(units[i]-'0');if(code>(uint64_t)INT32_MAX+(unsigned)negative)return 6;
        }
        if(i==start)return 13;value.vt=V_ERROR;value.value.error=(int32_t)(negative?-(int64_t)code:(int64_t)code);
    }else if(count>=2&&units[0]=='#'&&units[count-1]=='#') {
        double date=0;error=vbvrt_date_parse_universal(&date,units+1,(uint32_t)count-2);if(error)return error;
        value=(VbaVariant){.vt=V_DATE,.value.r8=date};
    }else {
        if(tag==V_DATE)return 6;
        if(tag==V_VARIANT)return vbv_variant_copy_from_string_view(out,&text);
        // Nonnumeric input gives numeric zero.
        return vbvrt_scalar_convert_number(out, &value, (uint16_t)tag);
    }
    if(tag==V_DATE&&value.vt!=V_DATE)return 6;
    if(tag==V_VARIANT){*out=value;return 0;}
    return vbvrt_scalar_convert_number(out, &value, (uint16_t)tag);
}
int32_t vbv_file_input(VbaVariant *out,int32_t number,int32_t declared_tag) {
    int error=vbv_file_check(number,4);if(error)return error;
    switch(declared_tag) {
    case V_VARIANT:case V_BSTR:case V_BOOL:case V_UI1:case V_I2:case V_I4:case V_R4:case V_R8:case V_CY:case V_DATE:break;
    default:return 5;
    }
    FileSlot *slot=&files[number];const VbaFileHost *h=host();int64_t position=0;
    error=file_offset(slot,&position);if(error)return error;
    uint16_t *units=NULL;size_t count=0;int quoted=0;VbaVariant value={0};
    error=input_field(slot,&units,&count,&quoted);
    if(!error)error=input_value(&value,units,count,quoted,declared_tag);
    free(units);
    if(error) {
        vbv_variant_clear(&value);
        if(!h->seek(h->context,slot->handle,position,0,NULL)){slot->pending=-1;slot->read_at=slot->read_count=0;}
    }else *out=value;
    return error;
}

/* Typed file values share the checked host/cursor boundary above.
   Wire bytes never contain native pointers or native record padding. */
typedef struct {
    int32_t number,position;
    unsigned char *data;
    size_t size,capacity,at;
    int reading,random,started,inplace;
} FileValueWire;
/* Planned Get reads directly into native fields. VB6 fills absent trailing
   bytes with zero; completed fields and partial host transfers remain visible. */
static int file_read_bytes(FileValueWire *w, void *storage, size_t count) {
    FileSlot *slot = &files[w->number];
    if (w->random && count > (size_t)slot->record_length - w->at) return 59;
    int error = io_range_check(slot, count);
    if (error) return error;
    const VbaFileHost *h = host();
    size_t at = 0;
    slot->binary_eof = 0;
    while (at < count) {
        size_t done = 0;
        error = h->read(
            h->context, slot->handle, (unsigned char *)storage + at, count - at, &done
        );
        if (error) break;
        if (done > count - at) {
            error = 57;
            break;
        }
        if (!done) {
            memset((unsigned char *)storage + at, 0, count - at);
            slot->binary_eof = 1;
            at = count;
            break;
        }
        at += done;
    }
    w->at += at;
    return error;
}
static int value_reserve(FileValueWire *w, size_t count) {
    if (count > (size_t)INT32_MAX - w->at) return 6;
    size_t needed = w->at + count;
    if (w->random && needed > (size_t)files[w->number].record_length) return 59;
    if (needed <= w->capacity) return 0;
    size_t capacity = w->capacity ? w->capacity : 64;
    while (capacity < needed) {
        capacity = capacity > (size_t)INT32_MAX / 2 ? (size_t)INT32_MAX : capacity * 2;
    }
    unsigned char *data = malloc(capacity);
    if (!data) return 7;
    if (w->at) memcpy(data, w->data, w->at);
    free(w->data);
    w->data = data;
    w->capacity = capacity;
    return 0;
}

static int value_bytes(FileValueWire *w,void *bytes,size_t count) {
    if(count>(size_t)INT32_MAX-w->at)return 6;
    if (w->inplace) return file_read_bytes(w, bytes, count);
    if(w->reading) {
        if(w->random) {
            if(count>w->size-w->at)return 59;
            if(count)memcpy(bytes,w->data+w->at,count);
        }else {
            FileSlot *slot=&files[w->number];int error=binary_range(slot,w->started?0:w->position,count);
            if(error)return error;
            if(!w->started) {
                error=w->position?vbv_file_seek(w->number,w->position):0;if(error)return error;w->started=1;
            }
            error=transfer_bytes(slot,bytes,count,0);if(error)return error;
        }
    }else {
        int error = value_reserve(w, count);
        if (error) return error;
        if(count)memcpy(w->data+w->at,bytes,count);
    }
    w->at+=count;return 0;
}
static int value_integer(FileValueWire *w,uint64_t *bits,size_t size) {
    unsigned char bytes[8];
    if(!w->reading)for(size_t i=0;i<size;i++)bytes[i]=(unsigned char)(*bits>>(i*8));
    int error=value_bytes(w,bytes,size);if(error)return error;
    if(w->reading){*bits=0;for(size_t i=0;i<size;i++)*bits|=(uint64_t)bytes[i]<<(i*8);}
    return 0;
}
static int value_available(FileValueWire *w,size_t minimum) {
    if(!w->reading)return 0;
    if (w->inplace) {
        return w->random && minimum > (size_t)files[w->number].record_length - w->at ? 59 : 0;
    }
    if(w->random)return minimum>w->size-w->at?59:0;
    FileSlot *slot=&files[w->number];int64_t offset=0,length=0;int error=0;
    if(!w->started&&w->position)offset=(int64_t)w->position-1;else error=file_offset(slot,&offset);
    if(error)return error;
    const VbaFileHost *h=host();error=h->length(h->context,slot->handle,&length);if(error)return error;
    if(length<offset||(uint64_t)(length-offset)<minimum){slot->binary_eof=1;return 62;}
    return 0;
}
static int value_scalar(FileValueWire *w,void *storage,uint32_t tag) {
    /* Len of a UDT includes wide fields even while their file format remains
       outside the executable Get/Put profile. Do not admit I8 wire payloads. */
    size_t size=binary_scalar_size((int32_t)tag);if(!size)return 13;
    unsigned char bytes[8];int error=0;
    if(!w->reading)error=binary_scalar_encode(bytes,storage,(int32_t)tag,size);
    if(!error)error=value_bytes(w,bytes,size);
    if(!error&&w->reading){binary_scalar_decode(storage,bytes,(int32_t)tag,size);error=binary_scalar_valid(storage,(int32_t)tag);}
    return error;
}
/* Fixed inline strings omit their descriptor; BSTR cells are self-delimiting. */
static int value_string(FileValueWire *w, void *storage, uint32_t fixed) {
    VbaString text = {0};
    const uint16_t *units = NULL;
    uint16_t *next = NULL;
    size_t count = fixed;
    if (!w->reading) {
        if (fixed) {
            units = storage;
        } else {
            memcpy(&text, storage, sizeof(text));
            units = text.data;
            count = (size_t)vbvrt_slen(&text);
            if (count > UINT16_MAX) return 6;
        }
    }
    if (!fixed) {
        uint64_t n = count;
        int error = value_integer(w, &n, 2);
        if (error) return error;
        count = (size_t)n;
    }
    int error = value_available(w, count);
    if (error) return error;
    if (w->reading) {
        next = vbvrt_bstr_alloc(NULL, (uint32_t)count);
        if (!next) return 14;
    }
    size_t at = 0;
    unsigned char bytes[1024];
    while (!error && at < count) {
        size_t n = count - at;
        if (n > sizeof(bytes)) n = sizeof(bytes);
        if (!w->reading) {
            for (size_t j = 0; j < n; j++) {
                uint16_t unit;
                memcpy(&unit, (const unsigned char *)units + (at + j) * 2, 2);
                int byte = encode_byte(unit);
                if (byte < 0) {
                    error = 13;
                    break;
                }
                bytes[j] = (unsigned char)byte;
            }
        }
        if (!error) error = value_bytes(w, bytes, n);
        if (!error && w->reading) {
            for (size_t j = 0; j < n; j++) {
                next[at + j] = bytes[j] >= 128 && bytes[j] < 160 ?
                    cp1252[bytes[j] - 128] : bytes[j];
            }
        }
        at += n;
    }
    if (!error && w->reading) {
        if (fixed) {
            memcpy(storage, next, count * 2);
            vbv_bstr_free(next);
        } else {
            uint16_t *old = NULL;
            memcpy(&old, storage, sizeof(old));
            memcpy(storage, &next, sizeof(next));
            vbv_bstr_free(old);
        }
        next = NULL;
    }
    vbv_bstr_free(next);
    return error;
}
static int value_variant(FileValueWire *w,VbaVariant *storage) {
    VbaVariant value={0};int error=0;
    if(!w->reading){error=vbvrt_borrow(&value,storage);if(error)return error;if(value.vt&V_ARRAY)return 13;}
    uint64_t tag=value.vt;error=value_integer(w,&tag,2);if(error)return error;
    if (
        tag != V_EMPTY && tag != V_NULL && tag != V_BSTR &&
        tag != V_ERROR && tag != V_DECIMAL && !binary_scalar_size((int32_t)tag)
    ) return w->inplace ? 458 : 13;
    if(w->reading)value.vt=(uint16_t)tag;
    switch(tag) {
    case V_EMPTY:case V_NULL:break;
    case V_BSTR:error=value_string(w,&value.value.pointer,0);break;
    case V_ERROR: {
        uint64_t code=(uint32_t)value.value.error;error=value_integer(w,&code,4);
        if(!error&&w->reading)value.value.error=(int32_t)(uint32_t)code;break;
    }
    case V_DECIMAL: {
        unsigned char bytes[16];
        if(!w->reading) {
            if(value.decimal.scale>28||(value.decimal.sign&&value.decimal.sign!=128))return 13;
            uint64_t hi=value.decimal.hi,lo=value.decimal.lo;memset(bytes,0,16);bytes[2]=value.decimal.scale;bytes[3]=value.decimal.sign;
            for(int i=0;i<4;i++)bytes[4+i]=(unsigned char)(hi>>(i*8));
            for(int i=0;i<8;i++)bytes[8+i]=(unsigned char)(lo>>(i*8));
        }
        error=value_bytes(w,bytes,16);
        if(!error&&w->reading) {
            if(bytes[0]||bytes[1]||bytes[2]>28||(bytes[3]&&bytes[3]!=128))return 13;
            value.decimal.scale=bytes[2];value.decimal.sign=bytes[3];value.decimal.hi=0;value.decimal.lo=0;
            for(int i=0;i<4;i++)value.decimal.hi|=(uint32_t)bytes[4+i]<<(i*8);
            for(int i=0;i<8;i++)value.decimal.lo|=(uint64_t)bytes[8+i]<<(i*8);
        }
        break;
    }
    default:error=value_scalar(w,&value.value,(uint32_t)tag);break;
    }
    if(!error&&w->reading){vbv_variant_clear(storage);*storage=value;value.vt=V_EMPTY;}
    if(w->reading)vbv_variant_clear(&value);return error;
}

/* Non-record arrays decode into independent storage before publication. */
static int value_array(
    FileValueWire *w, VbaArray **storage, VbaArray *shape, uint32_t tag, int descriptor
) {
    uint32_t fixed = tag >> 16, base = tag & UINT16_MAX;
    if (base != V_BSTR && base != V_VARIANT && !binary_scalar_size((int32_t)base)) return 13;
    if (fixed && base != V_BSTR) return 13;
    VbaArray *array = *storage;
    int rank = array ? array->dimensions : 0;
    uint64_t bits = (uint64_t)rank;
    int error = 0;
    if (descriptor) {
        error = value_integer(w, &bits, 2);
        if (error) return error;
        rank = (int)bits;
    } else if (w->reading) {
        rank = shape ? shape->dimensions : 0;
    }
    if (rank > 60 || rank < 0) return 9;
    if (!rank) return descriptor ? 0 : 9;
    VbaArrayBound bounds[60];
    size_t count = 1;
    for (int i = 0; i < rank; i++) {
        VbaArray *source = w->reading ? shape : array;
        VbaArrayBound bound = {0};
        if (source && source->dimensions == rank) bound = source->bounds[rank - i - 1];
        uint64_t n = bound.count, lower = (uint32_t)bound.lower;
        if (descriptor) {
            error = value_integer(w, &n, 4);
            if (error) return error;
            error = value_integer(w, &lower, 4);
            if (error) return error;
        }
        bounds[i] = (VbaArrayBound){(uint32_t)n, (int32_t)(uint32_t)lower};
        if (n && (int64_t)bounds[i].lower + (int64_t)n - 1 > INT32_MAX) return 9;
        if (n && count > (size_t)INT32_MAX / n) return 6;
        count *= (size_t)n;
    }
    size_t minimum = fixed ? fixed :
        base == V_BSTR || base == V_VARIANT ? 2 : binary_scalar_size((int32_t)base);
    if (minimum && count > (size_t)INT32_MAX / minimum) return 6;
    error = value_available(w, count * minimum);
    if (error) return error;
    if (w->reading) {
        VbaArray *next = NULL;
        if (fixed) {
            error = vbvrt_fixed_string_array_create(&next, fixed, rank, bounds);
        } else {
            error = vbvrt_array_create(&next, (uint16_t)base, rank, bounds);
        }
        if (error) return error;
        if (!descriptor && shape && (shape->features & A_FIXED)) next->features |= A_FIXED;
        *storage = next;
        array = next;
    } else if (!array || array->dimensions != rank) {
        return 13;
    }
    for (size_t i = 0; i < count; i++) {
        void *cell = (unsigned char *)array->data + i * array->element_size;
        if (base == V_BSTR) {
            error = value_string(w, cell, fixed);
        } else if (base == V_VARIANT) {
            error = value_variant(w, cell);
        } else {
            error = value_scalar(w, cell, base);
        }
        if (error) return error;
    }
    return 0;
}

/* Fixed arrays and Binary transfers retain their descriptor/data addresses,
   including live element aliases. Check ownership before publishing staged data. */
static int value_prepare_array(VbaArray *next, VbaArray *old, uint32_t tag, int inplace) {
    uint16_t element = (uint16_t)tag;
    if (!old) return 0;
    if (!(old->features & A_FIXED) && !inplace) {
        if (old->locks) return 10;
        if ((old->features & A_RECORD) || !vbvrt_array_element_size(element)) return 13;
        return 0;
    }
    if (!next || next->dimensions != old->dimensions) return 13;
    if (next->element_size != old->element_size) return 13;
    for (unsigned i = 0; i < old->dimensions; i++) {
        if (
            next->bounds[i].lower != old->bounds[i].lower ||
            next->bounds[i].count != old->bounds[i].count
        ) return 9;
    }
    if (element == V_VARIANT) {
        size_t count = vbvrt_array_count(old);
        for (size_t i = 0; i < count; i++) {
            const VbaVariant *value = (const VbaVariant *)old->data + i;
            if (value->vt & V_BYREF) return 13;
            int error = vbvrt_variant_replaceable(value);
            if (error) return error;
        }
    }
    return 0;
}

static void value_swap(void *a, void *b, size_t size) {
    for (size_t i = 0; i < size; i++) {
        unsigned char value = ((unsigned char *)a)[i];
        ((unsigned char *)a)[i] = ((unsigned char *)b)[i];
        ((unsigned char *)b)[i] = value;
    }
}

static void value_publish_array(
    VbaArray **next, VbaArray **storage, uint32_t tag, int inplace
) {
    VbaArray *old = *storage;
    if (!old || (!(old->features & A_FIXED) && !inplace)) {
        value_swap(next, storage, sizeof(*storage));
        return;
    }
    size_t bytes = vbvrt_array_count(old) * old->element_size;
    if (tag >> 16) {
        if (bytes) memcpy(old->data, (*next)->data, bytes);
    } else {
        value_swap((*next)->data, old->data, bytes);
    }
}

static int file_staged_begin(
    FileValueWire *w, int32_t number, int32_t position, int writing
) {
    *w = (FileValueWire){
        .number = number, .position = position, .reading = !writing
    };
    int error = vbv_file_check(number, writing ? 6 : 5);
    if (error) return error;
    if (position < 0) return 5;
    w->random = files[number].mode == VBA_FILE_RANDOM;
    if (writing) return 0;
    error = binary_range(&files[number], position, 0);
    if (error) return error;
    if (w->random) {
        w->size = (size_t)files[number].record_length;
        w->data = malloc(w->size);
        if (!w->data) return 7;
        error = random_transfer(number, position, w->data, 0);
    }
    return error;
}

static int file_staged_finish(FileValueWire *w, int error) {
    if (!error && w->reading && !w->random && !w->started) {
        error = binary_range(&files[w->number], w->position, 0);
        if (!error) error = binary_transfer(w->number, w->position, NULL, 0, 0);
    }
    if (!error && !w->reading) {
        error = binary_range(&files[w->number], w->position, w->at);
        if (!error) error = binary_transfer(w->number, w->position, w->data, w->at, 1);
    }
    free(w->data);
    return error;
}

static int file_variant_io(
    int32_t number, int32_t position, void *storage, int writing, const VbaLocale *conversion_locale
) {
    FileValueWire wire;
    int error = file_staged_begin(&wire, number, position, writing);
    VbaVariant next = {0};
    if (!error) error = value_variant(&wire, writing ? storage : &next);
    error = file_staged_finish(&wire, error);
    if (!error && !writing) error = vbv_variant_store(storage, &next, conversion_locale);
    vbv_variant_clear(&next);
    return error;
}

static int file_array_io(
    int32_t number, int32_t position, VbaArray **storage, uint32_t tag, int writing
) {
    int error = vbv_file_check(number, writing ? 6 : 5);
    if (error) return error;
    if (!storage || position < 0) return 5;
    VbaArray *old = *storage;
    /* Raw Byte arrays retain their range/error/cursor contract. Random dynamic
       arrays carry a descriptor and may allocate on Get. */
    if (
        tag == V_UI1 &&
        (files[number].mode != VBA_FILE_RANDOM || (old && (old->features & A_FIXED)))
    ) {
        return binary_io(number, position, storage, writing);
    }
    FileValueWire wire;
    error = file_staged_begin(&wire, number, position, writing);
    VbaArray *next = NULL;
    if (!error) {
        int descriptor = wire.random && (!old || !(old->features & A_FIXED));
        error = value_array(&wire, writing ? storage : &next, old, tag, descriptor);
    }
    error = file_staged_finish(&wire, error);
    if (!error && !writing) {
        error = value_prepare_array(next, old, tag, !wire.random);
        if (!error) value_publish_array(&next, storage, tag, !wire.random);
    }
    if (tag >> 16) {
        vbvrt_fixed_string_array_destroy(next);
    } else {
        vbvrt_array_destroy_automation(next, (uint16_t)tag);
    }
    return error;
}

int32_t vbv_file_get_array(int32_t number, int32_t position, VbaArray **storage, uint32_t tag) {
    return file_array_io(number, position, storage, tag, 0);
}

int32_t vbv_file_put_array(
    int32_t number, int32_t position, VbaArray *const *storage, uint32_t tag
) {
    return file_array_io(number, position, (VbaArray **)storage, tag, 1);
}

static int file_value_plan(
    FileValueWire *w, void *storage, const VbaFilePlan *plan, unsigned depth
);

static int file_read_array(
    FileValueWire *w, VbaArray **storage, const VbaFilePlan *element,
    const VbaArrayOperations *operations, unsigned depth
) {
    if (!element || !operations || !operations->storage) return 13;
    uint64_t rank = 0;
    int error = value_integer(w, &rank, 2);
    if (error) return error;
    if (rank > 60) return 9;
    if (!rank) {
        *storage = NULL;
        return 0;
    }
    VbaArrayBound bounds[60], reversed[60];
    size_t count = 1;
    for (unsigned i = 0; i < rank; i++) {
        uint64_t n = 0, lower = 0;
        error = value_integer(w, &n, 4);
        if (error) return error;
        error = value_integer(w, &lower, 4);
        if (error) return error;
        int32_t first = (int32_t)(uint32_t)lower;
        if (n && (int64_t)first + (int64_t)n - 1 > INT32_MAX) return 9;
        if (n && count > (size_t)INT32_MAX / n) return 6;
        count *= (size_t)n;
        bounds[i] = (VbaArrayBound){(uint32_t)n, first};
        reversed[rank - i - 1] = bounds[i];
    }
    VbaArrayAllocation allocation = *operations->storage;
    if (element->size != allocation.element_size) return 13;
    if (!allocation.element_size || count > SIZE_MAX / allocation.element_size) return 7;
    allocation.bounds = bounds;
    allocation.descriptor_bounds = reversed;
    allocation.bounds_bytes = (size_t)rank * sizeof(VbaArrayBound);
    allocation.header_bytes = allocation.prefix + sizeof(VbaArray) +
        ((size_t)rank - 1) * sizeof(VbaArrayBound);
    allocation.count = count;
    allocation.bytes = count * allocation.element_size;
    VbaArray *array = NULL;
    error = vbvrt_array_allocate_ordinary(&array, (int32_t)rank, &allocation);
    if (error) return error;
    *storage = array;
    error = vbvrt_array_lock(array);
    if (error) return error;
    for (size_t i = 0; i < count; i++) {
        error = file_value_plan(
            w, (unsigned char *)array->data + i * array->element_size, element, depth + 1
        );
        if (error) break;
    }
    vbvrt_array_unlock(array);
    return error;
}

static int file_write_array(
    FileValueWire *w, VbaArray *array, const VbaFilePlan *element,
    int descriptor, unsigned depth
) {
    if (!element || depth > 256) return 13;
    unsigned rank = array ? array->dimensions : 0;
    if (rank > 60) return 9;
    if (descriptor) {
        uint64_t bits = rank;
        int error = value_integer(w, &bits, 2);
        if (error) return error;
    }
    if (!rank) return descriptor ? 0 : 9;
    if (array->element_size != element->size) return 13;
    size_t count = 1;
    for (unsigned i = 0; i < rank; i++) {
        VbaArrayBound bound = array->bounds[rank - i - 1];
        uint64_t n = bound.count, lower = (uint32_t)bound.lower;
        if (n && (int64_t)bound.lower + (int64_t)n - 1 > INT32_MAX) return 9;
        if (n && count > (size_t)INT32_MAX / n) return 6;
        count *= (size_t)n;
        if (descriptor) {
            int error = value_integer(w, &n, 4);
            if (error) return error;
            error = value_integer(w, &lower, 4);
            if (error) return error;
        }
    }
    int error = vbvrt_array_lock(array);
    if (error) return error;
    for (size_t i = 0; i < count; i++) {
        error = file_value_plan(
            w, (unsigned char *)array->data + i * array->element_size, element, depth + 1
        );
        if (error) break;
    }
    vbvrt_array_unlock(array);
    return error;
}

static int file_convert_scalars(void *storage, uint32_t tag, size_t count) {
    size_t size = binary_scalar_size((int32_t)tag);
    if (!size) return 13;
    for (size_t i = 0; i < count; i++) {
        unsigned char *cell = (unsigned char *)storage + i * size;
        binary_scalar_decode(cell, cell, (int32_t)tag, size);
        int error = binary_scalar_valid(cell, (int32_t)tag);
        if (error) return error;
    }
    return 0;
}

static int file_read_scalars(FileValueWire *w, void *storage, uint32_t tag, size_t count) {
    size_t size = binary_scalar_size((int32_t)tag);
    if (!size) return 13;
    if (count > (size_t)INT32_MAX / size) return 6;
    int error = value_bytes(w, storage, count * size);
    if (error) return error;
    return file_convert_scalars(storage, tag, count);
}

static int file_write_scalars(
    FileValueWire *w, const void *storage, uint32_t tag, size_t count
) {
    size_t size = binary_scalar_size((int32_t)tag);
    if (!size) return 13;
    if (count > (size_t)INT32_MAX / size) return 6;
    int error = value_reserve(w, count * size);
    if (error) return error;
    for (size_t i = 0; i < count; i++) {
        const void *cell = (const unsigned char *)storage + i * size;
        error = binary_scalar_encode(w->data + w->at + i * size, cell, (int32_t)tag, size);
        if (error) return error;
    }
    w->at += count * size;
    return 0;
}

static int file_plan_packed(
    FileValueWire *w, void *storage, const VbaFilePlan *plan, uint32_t begin
) {
    const VbaFilePlanEntry *run = &plan->entries[begin];
    uint64_t size = 0;
    for (uint32_t i = begin + 1; i < run->end; i++) {
        const VbaFilePlanEntry *e = &plan->entries[i];
        if (e->kind != VBA_FILE_PLAN_SCALAR || e->offset != size) return 13;
        if (!e->stride || e->stride != binary_scalar_size((int32_t)e->tag)) return 13;
        if (size > run->stride || e->count > (run->stride - size) / e->stride) return 13;
        size += e->count * e->stride;
    }
    if (size != run->stride) return 13;
    if (size && run->count > INT32_MAX / size) return 6;
    int error = w->reading ?
        value_bytes(w, storage, (size_t)(run->count * size)) :
        value_reserve(w, (size_t)(run->count * size));
    if (error) return error;
    for (size_t i = 0; i < run->count; i++) {
        for (uint32_t j = begin + 1; j < run->end; j++) {
            const VbaFilePlanEntry *e = &plan->entries[j];
            void *field = (unsigned char *)storage + i * size + e->offset;
            error = w->reading ?
                file_convert_scalars(field, e->tag, (size_t)e->count) :
                file_write_scalars(w, field, e->tag, (size_t)e->count);
            if (error) return error;
        }
    }
    return 0;
}

/* CP1252 file characters occupy half the native inline UTF-16 storage. Read
   the whole run into its first half, then expand backward without allocation. */
static int file_read_fixed_string(FileValueWire *w, void *storage, size_t count) {
    int error = value_bytes(w, storage, count);
    if (error) return error;
    unsigned char *bytes = storage;
    for (size_t i = count; i; i--) {
        unsigned char byte = bytes[i - 1];
        uint16_t unit = byte >= 128 && byte < 160 ? cp1252[byte - 128] : byte;
        memcpy(bytes + (i - 1) * 2, &unit, sizeof(unit));
    }
    return 0;
}

static int file_write_fixed_string(FileValueWire *w, const void *storage, size_t count) {
    int error = value_reserve(w, count);
    if (error) return error;
    for (size_t i = 0; i < count; i++) {
        uint16_t unit;
        memcpy(&unit, (const unsigned char *)storage + i * 2, sizeof(unit));
        int byte = encode_byte(unit);
        if (byte < 0) return 13;
        w->data[w->at + i] = (unsigned char)byte;
    }
    w->at += count;
    return 0;
}

/* Static record nesting is absent from the table. A small explicit loop stack
   implements fixed record-array runs; C recursion occurs only at dynamic arrays. */
static int file_value_plan(
    FileValueWire *w, void *storage, const VbaFilePlan *plan, unsigned depth
) {
    if (!plan || !plan->entries || plan->size > SIZE_MAX || depth > 256) return 13;
    struct {
        unsigned char *base;
        uint64_t size, remaining, stride;
        uint32_t begin;
    } loops[256];
    unsigned nesting = 0;
    unsigned char *base = storage;
    uint64_t size = plan->size;
    for (uint32_t pc = 0; pc < plan->count; pc++) {
        const VbaFilePlanEntry *entry = &plan->entries[pc];
        if (entry->kind == VBA_FILE_PLAN_END) {
            if (!nesting) return 13;
            if (--loops[nesting - 1].remaining) {
                base += loops[nesting - 1].stride;
                pc = loops[nesting - 1].begin - 1;
            } else {
                nesting--;
                base = loops[nesting].base;
                size = loops[nesting].size;
            }
            continue;
        }
        uint64_t count = entry->count, stride = entry->stride;
        if (entry->offset > size || count > SIZE_MAX) return 13;
        void *field = base + entry->offset;
        if (entry->kind == VBA_FILE_PLAN_ARRAY) {
            if (sizeof(VbaArray *) > size - entry->offset) return 13;
        } else if (count && (!stride || count > (size - entry->offset) / stride)) {
            return 13;
        }
        int error = 0;
        switch (entry->kind) {
        case VBA_FILE_PLAN_SCALAR:
            if (stride != binary_scalar_size((int32_t)entry->tag)) return 13;
            error = w->reading ?
                file_read_scalars(w, field, entry->tag, (size_t)count) :
                file_write_scalars(w, field, entry->tag, (size_t)count);
            break;
        case VBA_FILE_PLAN_STRING:
            if (stride != sizeof(void *)) return 13;
            for (size_t i = 0; !error && i < count; i++) {
                error = value_string(w, (unsigned char *)field + i * stride, 0);
            }
            break;
        case VBA_FILE_PLAN_FIXED_STRING:
            if (stride != 2) return 13;
            error = w->reading ?
                file_read_fixed_string(w, field, (size_t)count) :
                file_write_fixed_string(w, field, (size_t)count);
            break;
        case VBA_FILE_PLAN_VARIANT:
            if (stride != sizeof(VbaVariant)) return 13;
            for (size_t i = 0; !error && i < count; i++) {
                error = value_variant(w, (VbaVariant *)((unsigned char *)field + i * stride));
            }
            break;
        case VBA_FILE_PLAN_ARRAY:
            if (w->reading) {
                error = file_read_array(w, field, entry->element, entry->operations, depth);
            } else {
                VbaArray *array = NULL;
                memcpy(&array, field, sizeof(array));
                error = file_write_array(w, array, entry->element, 1, depth);
            }
            break;
        case VBA_FILE_PLAN_REPEAT:
            if (entry->end <= pc || entry->end >= plan->count || nesting == 256) return 13;
            if (plan->entries[entry->end].kind != VBA_FILE_PLAN_END) return 13;
            if (entry->tag == 1) {
                error = file_plan_packed(w, field, plan, pc);
                pc = entry->end;
                break;
            }
            if (!count) {
                pc = entry->end;
                break;
            }
            loops[nesting].base = base;
            loops[nesting].size = size;
            loops[nesting].remaining = count;
            loops[nesting].stride = stride;
            loops[nesting].begin = pc + 1;
            nesting++;
            base = field;
            size = stride;
            break;
        default:
            return 13;
        }
        if (error) return error;
    }
    return nesting ? 13 : 0;
}

static int file_read_begin(FileValueWire *w, int32_t number, int32_t position) {
    int error = vbv_file_check(number, 5);
    if (error) return error;
    error = binary_range(&files[number], position, 0);
    if (error) return error;
    *w = (FileValueWire){.number = number, .reading = 1, .inplace = 1, .started = 1,
        .random = files[number].mode == VBA_FILE_RANDOM};
    if (position || w->random) {
        int32_t next = position ? position : (int32_t)files[number].next_record;
        error = vbv_file_seek(number, next);
        if (error) return error;
    }
    return 0;
}

static void file_read_finish(const FileValueWire *w) {
    if (w->random) {
        FileSlot *slot = &files[w->number];
        slot->last_record = (int32_t)slot->next_record;
        slot->next_record++;
    }
}

int32_t vbv_file_get_read_plan(
    int32_t number, int32_t position, void *storage, const VbaFilePlan *plan
) {
    if (!storage) return 5;
    FileValueWire wire;
    int error = file_read_begin(&wire, number, position);
    if (error) return error;
    error = file_value_plan(&wire, storage, plan, 0);
    if (error) return error;
    file_read_finish(&wire);
    return 0;
}

int32_t vbv_file_get_array_read_plan(
    int32_t number, int32_t position, VbaArray **storage,
    const VbaFilePlan *element, const VbaArrayOperations *operations,
    int32_t (*retire)(void *record)
) {
    if (!storage || !element || !operations) return 5;
    FileValueWire wire;
    int error = file_read_begin(&wire, number, position);
    if (error) return error;
    VbaArray *array = *storage;
    if (wire.random && (!array || !(array->features & A_FIXED))) {
        int32_t status = 0;
        error = vbv_array_retire_compiled(&status, storage, operations);
        if (error) return error;
        if (status) return 10;
        error = file_read_array(&wire, storage, element, operations, 0);
    } else {
        if (!array) return 9;
        if (array->element_size != element->size) return 13;
        error = vbvrt_array_lock(array);
        if (error) return error;
        size_t count = vbvrt_array_count(array);
        for (size_t i = 0; !error && i < count; i++) {
            void *cell = (unsigned char *)array->data + i * array->element_size;
            if (retire) error = retire(cell);
            if (!error) error = file_value_plan(&wire, cell, element, 0);
        }
        vbvrt_array_unlock(array);
    }
    if (error) return error;
    file_read_finish(&wire);
    return 0;
}

static int file_write_begin(FileValueWire *w, int32_t number, int32_t position) {
    int error = vbv_file_check(number, 6);
    if (error) return error;
    if (position < 0) return 5;
    *w = (FileValueWire){.number = number, .position = position,
        .random = files[number].mode == VBA_FILE_RANDOM};
    return 0;
}

static int file_write_finish(FileValueWire *w, int error) {
    if (!error) error = binary_range(&files[w->number], w->position, w->at);
    if (!error) error = binary_transfer(w->number, w->position, w->data, w->at, 1);
    free(w->data);
    return error;
}

int32_t vbv_file_put_plan(
    int32_t number, int32_t position, const void *storage, const VbaFilePlan *plan
) {
    if (!storage) return 5;
    FileValueWire wire;
    int error = file_write_begin(&wire, number, position);
    if (error) return error;
    error = file_value_plan(&wire, (void *)storage, plan, 0);
    return file_write_finish(&wire, error);
}

int32_t vbv_file_put_array_plan(
    int32_t number, int32_t position, VbaArray *const *storage,
    const VbaFilePlan *element
) {
    if (!storage) return 5;
    FileValueWire wire;
    int error = file_write_begin(&wire, number, position);
    if (error) return error;
    VbaArray *array = *storage;
    int descriptor = wire.random && (!array || !(array->features & A_FIXED));
    error = file_write_array(&wire, array, element, descriptor, 0);
    return file_write_finish(&wire, error);
}
