; A String value and its storage are exactly one BSTR pointer. No private
; length tags, inline characters, buffer owners, or reference counts exist.
%vba.string = type { ptr }
%vba.string.view = type { i32, ptr }

; General compiler helpers also allocate non-String storage.
declare noalias ptr @malloc(i64) allocsize(0) allockind("alloc,uninitialized") "alloc-family"="malloc"
declare void @free(ptr allocptr) allockind("free") "alloc-family"="malloc"
; Match the allocation base, not the interior BSTR character pointer. The
; allocator initializes metadata, so this is not an "uninitialized" allocator.
; Like malloc/free, the calls touch only allocator state (and free its argument),
; never unwind and always return, so they are no barrier to other memory.
declare noalias ptr @vbv_bstr_alloc_storage(i64) allocsize(0) allockind("alloc") "alloc-family"="vbv_bstr_alloc_storage" mustprogress nofree nounwind willreturn memory(inaccessiblemem: readwrite)
declare void @vbv_bstr_free_storage(ptr allocptr) allockind("free") "alloc-family"="vbv_bstr_alloc_storage" mustprogress nounwind willreturn memory(argmem: readwrite, inaccessiblemem: readwrite)

define internal ptr @vba.str.alloc(i32 %bytes) alwaysinline {
entry:
  %wide = zext i32 %bytes to i64
  %size = add i64 %wide, 6
  %storage = call ptr @vbv_bstr_alloc_storage(i64 %size)
  %missing = icmp eq ptr %storage, null
  br i1 %missing, label %failure, label %initialize
initialize:
  ; Reassert the runtime's header/terminator initialization in visible IR.
  store i32 %bytes, ptr %storage, align 1
  %data = getelementptr inbounds i8, ptr %storage, i64 4
  %end = getelementptr inbounds i8, ptr %data, i64 %wide
  store i16 0, ptr %end, align 1
  ret ptr %data
failure:
  ret ptr null
}

define internal ptr @vba.str.data(%vba.string %s) alwaysinline {
  %p = extractvalue %vba.string %s, 0
  ret ptr %p
}
define internal i32 @vba.str.bytes(%vba.string %s) alwaysinline {
entry:
  %p = extractvalue %vba.string %s, 0
  %null = icmp eq ptr %p, null
  br i1 %null, label %empty, label %prefix
empty:
  ret i32 0
prefix:
  %prefix.pointer = getelementptr i8, ptr %p, i64 -4
  %bytes = load i32, ptr %prefix.pointer, align 1
  ret i32 %bytes
}
define internal i32 @vba.str.len(%vba.string %s) alwaysinline {
  %bytes = call i32 @vba.str.bytes(%vba.string %s)
  %units = lshr i32 %bytes, 1
  ret i32 %units
}
define internal {i32,i1} @vba.str.lenb(%vba.string %s) alwaysinline {
  %bytes = call i32 @vba.str.bytes(%vba.string %s)
  %overflow = icmp ugt i32 %bytes, 2147483647
  %r = insertvalue {i32,i1} poison, i32 %bytes, 0
  %result = insertvalue {i32,i1} %r, i1 %overflow, 1
  ret {i32,i1} %result
}
define internal i16 @vba.str.unit(%vba.string %s, i32 %index) alwaysinline {
  %data = extractvalue %vba.string %s, 0
  %p = getelementptr i16, ptr %data, i32 %index
  %unit = load i16, ptr %p, align 1
  ret i16 %unit
}

define internal void @vba.str.drop(%vba.string %s) alwaysinline {
entry:
  %p = extractvalue %vba.string %s, 0
  %null = icmp eq ptr %p, null
  br i1 %null, label %done, label %release
release:
  %storage = getelementptr inbounds i8, ptr %p, i64 -4
  call void @vbv_bstr_free_storage(ptr %storage)
  br label %done
done:
  ret void
}
define internal void @vba.str.clear(ptr %slot) alwaysinline {
  %old = load %vba.string, ptr %slot, align 1
  store %vba.string zeroinitializer, ptr %slot, align 1
  call void @vba.str.drop(%vba.string %old)
  ret void
}
define internal i32 @vba.str.from.view(ptr %output, %vba.string.view %source) alwaysinline {
entry:
  %n = extractvalue %vba.string.view %source, 0
  %source.data = extractvalue %vba.string.view %source, 1
  ; Unsigned unit counts above INT32_MAX cannot form a BSTR, as in the runtime.
  %large = icmp slt i32 %n, 0
  br i1 %large, label %failure, label %allocate
allocate:
  %bytes = shl i32 %n, 1
  %data = call ptr @vba.str.alloc(i32 %bytes)
  %failed = icmp eq ptr %data, null
  br i1 %failed, label %failure, label %initialize
initialize:
  %wide.bytes = zext i32 %bytes to i64
  call void @llvm.memcpy.p0.p0.i64(ptr align 1 %data, ptr align 1 %source.data, i64 %wide.bytes, i1 false)
  %value = insertvalue %vba.string zeroinitializer, ptr %data, 0
  store %vba.string %value, ptr %output, align 1
  ret i32 0
failure:
  ret i32 14
}
define internal i32 @vba.str.from.literal(ptr %output, %vba.string.view %source) alwaysinline {
  %status = call i32 @vba.str.from.view(ptr %output, %vba.string.view %source)
  ret i32 %status
}
define internal i32 @vba.str.copy(ptr %output, %vba.string %source) alwaysinline {
entry:
  %old = extractvalue %vba.string %source, 0
  %null = icmp eq ptr %old, null
  br i1 %null, label %empty, label %allocate
empty:
  store %vba.string zeroinitializer, ptr %output, align 1
  ret i32 0
allocate:
  %bytes = call i32 @vba.str.bytes(%vba.string %source)
  %data = call ptr @vba.str.alloc(i32 %bytes)
  %failed = icmp eq ptr %data, null
  br i1 %failed, label %failure, label %initialize
initialize:
  %wide.bytes = zext i32 %bytes to i64
  call void @llvm.memcpy.p0.p0.i64(ptr align 1 %data, ptr align 1 %old, i64 %wide.bytes, i1 false)
  %value = insertvalue %vba.string zeroinitializer, ptr %data, 0
  store %vba.string %value, ptr %output, align 1
  ret i32 0
failure:
  ret i32 14
}
define internal i32 @vba.str.assign(ptr %slot, %vba.string %value) alwaysinline {
entry:
  %next = alloca %vba.string
  %status = call i32 @vba.str.copy(ptr %next, %vba.string %value)
  %failed = icmp ne i32 %status, 0
  br i1 %failed, label %failure, label %publish
publish:
  %copy = load %vba.string, ptr %next, align 1
  %old = load %vba.string, ptr %slot, align 1
  store %vba.string %copy, ptr %slot, align 1
  call void @vba.str.drop(%vba.string %old)
  ret i32 0
failure:
  ret i32 %status
}
; Strings with an odd number of bytes join without a gap.
define internal i32 @vba.str.concat(ptr %output, %vba.string %a, %vba.string %b) {
entry:
  %na = call i32 @vba.str.bytes(%vba.string %a)
  %nb = call i32 @vba.str.bytes(%vba.string %b)
  %wa = zext i32 %na to i64
  %wb = zext i32 %nb to i64
  %sum = add i64 %wa, %wb
  %large = icmp ugt i64 %sum, 4294967294
  br i1 %large, label %failure, label %allocate
allocate:
  %bytes = trunc i64 %sum to i32
  %data = call ptr @vba.str.alloc(i32 %bytes)
  %missing = icmp eq ptr %data, null
  br i1 %missing, label %failure, label %initialize
initialize:
  %a.data = extractvalue %vba.string %a, 0
  %b.data = extractvalue %vba.string %b, 0
  %b.destination = getelementptr i8, ptr %data, i64 %wa
  call void @llvm.memcpy.p0.p0.i64(ptr align 1 %data, ptr align 1 %a.data, i64 %wa, i1 false)
  call void @llvm.memcpy.p0.p0.i64(ptr align 1 %b.destination, ptr align 1 %b.data, i64 %wb, i1 false)
  %value = insertvalue %vba.string zeroinitializer, ptr %data, 0
  store %vba.string %value, ptr %output, align 1
  ret i32 0
failure:
  ret i32 14
}
define internal i32 @vba.str.chrw(ptr %output, i32 %code) {
entry:
  %low = icmp slt i32 %code, -32768
  %high = icmp sgt i32 %code, 65535
  %bad = or i1 %low, %high
  br i1 %bad, label %invalid, label %allocate
allocate:
  %data = call ptr @vba.str.alloc(i32 2)
  %missing = icmp eq ptr %data, null
  br i1 %missing, label %failure, label %done
done:
  %unit = trunc i32 %code to i16
  store i16 %unit, ptr %data, align 1
  %value = insertvalue %vba.string zeroinitializer, ptr %data, 0
  store %vba.string %value, ptr %output, align 1
  ret i32 0
invalid:
  ret i32 5
failure:
  ret i32 14
}
