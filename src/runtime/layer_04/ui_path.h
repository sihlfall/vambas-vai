#ifndef VBA_UI_PATH_H
#define VBA_UI_PATH_H
#include "../layer_00/strings.h"

/* The text of paths, as the drive, directory and file list boxes use them. No
   function here looks at the file system. With windows set, paths have drives
   and backslashes; otherwise they begin with a slash. */

/* The length of the path up to part n. Part 0 is the root, such as "C:\". The
   result is -1 after the last part. */
VBA_INTERNAL int32_t ui_path_part(VbaStringView path, int32_t n, int windows);
/* The number of parts below the root. */
VBA_INTERNAL int32_t ui_path_depth(VbaStringView path, int windows);
/* Interprets value from the directory base, which is absolute. The drive "C:"
   alone stands for base too; the caller passes the directory of that drive. */
VBA_INTERNAL int32_t ui_path_resolve(VbaString *out, VbaStringView base, VbaStringView value, int windows);
/* The start of the last part, which can be a file name or a pattern. */
VBA_INTERNAL uint32_t ui_path_name(VbaStringView path, int windows);
VBA_INTERNAL int ui_path_is_drive(VbaStringView path);
VBA_INTERNAL int ui_path_same_drive(VbaStringView left, VbaStringView right);

/* Patterns such as "*.txt;*.bat". Upper and lower case are the same on every
   system. */
VBA_INTERNAL int ui_pattern_valid(VbaStringView patterns, int windows);
VBA_INTERNAL int ui_pattern_matches(VbaStringView patterns, VbaStringView name);
VBA_INTERNAL int ui_pattern_has_wildcard(VbaStringView patterns);
#endif
