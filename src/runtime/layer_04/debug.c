#include "debug.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

static VbaDebugSink installed_sink;
static uint64_t column;
static int writing;

static int32_t stderr_write(void *context,const unsigned char *bytes,size_t length,size_t *written) {
    (void)context;
    *written=fwrite(bytes,1,length,stderr);
    return *written!=length||fflush(stderr)?57:0;
}
int32_t debug_set_sink(const VbaDebugSink *sink) {
    if(writing|| (sink&&!sink->write))return 5;
    installed_sink=sink?*sink:(VbaDebugSink){0};column=0;return 0;
}
static int write_debug(const unsigned char *bytes,size_t length) {
    if(writing)return 5;
    VbaDebugSink sink=installed_sink;
    if(!sink.write)sink.write=stderr_write;
    writing=1;size_t at=0;int error=0;
    while(at<length) {
        size_t done=0;error=sink.write(sink.context,bytes+at,length-at,&done);
        if(done>length-at){error=57;break;}
        for(size_t i=0;i<done;i++) {
            unsigned char ch=bytes[at+i];
            if(ch=='\r'||ch=='\n')column=0;
            else if((ch&0xc0)!=0x80&&column<UINT64_MAX)column++;
        }
        at+=done;
        if(error)break;
        if(!done){error=57;break;}
    }
    writing=0;return error;
}
int32_t vbv_debug_print(const VbaVariant *value,int32_t newline, const VbaLocale *conversion_locale) {
    if(writing)return 5;
    if(newline!=0&&newline!=1)return 5;
    unsigned char *bytes=NULL;size_t count=0;
    int error = print_render(&bytes, &count, value, VBA_PRINT_DEBUG, conversion_locale);
    if(error)return error;
    if(newline)bytes[count++]='\n';
    error=write_debug(bytes,count);free(bytes);return error;
}
int32_t vbv_debug_print_control(int32_t amount,int32_t kind) {
    if(writing)return 5;
    if(kind<0||kind>2||amount<INT16_MIN||amount>INT16_MAX)return 5;
    uint64_t spaces=0;int error=0;
    if(kind==0)spaces=14-column%14;
    else if(kind==2)spaces=amount>0?(uint32_t)amount:0;
    else {
        uint64_t target=amount>1?(uint32_t)amount-1:0;
        if(target<=column){error=write_debug((const unsigned char*)"\n",1);if(error)return error;}
        spaces=target-column;
    }
    unsigned char padding[128];memset(padding,' ',sizeof(padding));
    while(spaces&&!error) {
        size_t chunk=spaces>sizeof(padding)?sizeof(padding):(size_t)spaces;
        error=write_debug(padding,chunk);spaces-=chunk;
    }
    return error;
}
