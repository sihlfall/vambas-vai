package llvm

import (
	"fmt"
	"runtime"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

type target struct {
	triple, layout string
	pointerBits    int
}

// TargetPointerBits validates an explicit LLVM target. An empty target retains
// the original 64-bit, host-selected output. Explicit targets support x86 Linux,
// MinGW and wasm32; other existing host targets still use the default.
func TargetPointerBits(triple string) (int, error) {
	t, err := resolveTarget(triple, 0)
	return t.pointerBits, err
}

func resolveTarget(triple string, pointerBits int) (target, error) {
	if triple == "" && pointerBits != 32 {
		return target{pointerBits: 64}, nil
	}
	if triple == "" {
		switch runtime.GOOS {
		case "linux":
			triple = "i686-unknown-linux-gnu"
		case "windows":
			triple = "i686-w64-windows-gnu"
		default:
			return target{}, fmt.Errorf("32-bit output requires an explicit Linux or Windows x86 target")
		}
	}
	t := target{triple: triple}
	switch triple {
	case "i386-unknown-linux-gnu", "i686-unknown-linux-gnu", "i686-pc-linux-gnu":
		t.pointerBits = 32
		t.layout = "e-m:e-p:32:32-p270:32:32-p271:32:32-p272:64:64-i128:128-f64:32:64-f80:32-n8:16:32-S128"
	case "i686-w64-windows-gnu":
		t.pointerBits = 32
		t.layout = "e-m:x-p:32:32-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:32-n8:16:32-a:0:32-S32"
	case "x86_64-unknown-linux-gnu", "x86_64-pc-linux-gnu":
		t.pointerBits = 64
		t.layout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
	case "x86_64-w64-windows-gnu":
		t.pointerBits = 64
		t.layout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
	case "wasm32-unknown-unknown", "wasm32-wasi", "wasm32-unknown-wasi",
		"wasm32-wasip1", "wasm32-unknown-wasip1":
		t.pointerBits = 32
		t.layout = "e-m:e-p:32:32-p10:8:8-p20:8:8-i64:64-i128:128-n32:64-S128-ni:1:10:20"
	default:
		return target{}, fmt.Errorf("unsupported LLVM target %q", triple)
	}
	if pointerBits != 0 && pointerBits != t.pointerBits {
		return target{}, fmt.Errorf("LLVM target %s conflicts with the %d-bit source profile", triple, pointerBits)
	}
	return t, nil
}

func (m *module) scalar(t ir.Type) string {
	if t.Scalar == ir.VariantSlotRef {
		size := 72
		if m.target.pointerBits == 32 {
			size = 44
			if m.target.aligned32() {
				size = 48
			}
		}
		return fmt.Sprintf("[%d x i8]", size)
	}
	if t.Scalar == ir.LongPtr && m.target.pointerBits == 32 && ir.SuccessType(t).Form != ir.Reference {
		return "i32"
	}
	return scalar(t)
}

func (f *function) scalar(t ir.Type) string { return f.module.scalar(t) }

// Validate target-dependent constants and conversion effects even in unused code.
func validateTarget32(program *ir.Program) []ir.Diagnostic {
	var ds []ir.Diagnostic
	reject := func(s ir.Source, feature string) {
		ds = append(ds, ir.Diagnostic{Source: s, Message: "32-bit LLVM output: " + feature})
	}
	for _, p := range program.Procedures {
		values := make(map[ir.ValueID]ir.Type)
		for _, s := range p.Statements {
			for _, in := range s.Instructions {
				values[in.ID] = in.Type
			}
		}
		for _, s := range p.Statements {
			for _, in := range s.Instructions {
				if in.Op == ir.OpConvert && in.Type.Scalar == ir.LongPtr && !in.Type.IsResult() && values[in.Args[0]].Scalar == ir.LongLong {
					reject(in.Source, "narrowing LongLong to LongPtr requires lowering with a 32-bit source profile")
				}
				if in.Op == ir.OpConstant && in.Type.Scalar == ir.LongPtr && (in.Integer < -2147483648 || in.Integer > 2147483647) {
					reject(in.Source, "LongPtr constant is outside the signed 32-bit range")
				}
			}
		}
	}
	return ds
}

func (t target) windows() bool { return strings.Contains(t.triple, "windows") }
func (t target) wasm() bool    { return strings.HasPrefix(t.triple, "wasm32-") }
func (t target) wasi() bool    { return t.wasm() && strings.Contains(t.triple, "wasi") }

// Win32 and Wasm give private C metadata eight-byte scalar alignment. VBA
// records keep their separate, four-byte member alignment on 32-bit targets.
func (t target) aligned32() bool {
	return t.pointerBits == 32 && (t.windows() || t.wasm())
}

func (t target) pointerBytes() uint64 {
	if t.pointerBits == 32 {
		return 4
	}
	return 8
}
func (t target) sizeType() string {
	if t.pointerBits == 32 {
		return "i32"
	}
	return "i64"
}

func (t target) variantBytes() uint64 {
	if t.pointerBits == 32 {
		return 16
	}
	return 24
}

// Record fields of eight or more bytes (Double, Currency, Date, LongLong,
// Variant) align at four on every 32-bit target: VB6/VBA x86 cap UDT member
// alignment at four (declare-marshalling 2026-11-20 follow-up audit: an
// embedded Variant at offset 4, record size 40), and SysV i386 does the same
// for its 64-bit scalars. 64-bit targets align them at eight.
func (t target) recordWideAlignment() uint64 {
	if t.pointerBits == 32 {
		return 4
	}
	return 8
}
func (t target) classFieldsIndex() int {
	if t.aligned32() {
		return 7
	}
	return classFieldsIndex
}

// classTypeIndex is the position of the type descriptor in the object header.
func (t target) classTypeIndex() int {
	if t.aligned32() {
		return 1
	}
	return 4
}
func (t target) foreignCC() string {
	if t.wasm() {
		return "ccc"
	}
	if t.pointerBits == 32 {
		return "x86_stdcallcc"
	}
	return "win64cc"
}

func (m *module) foreignArgument(t ir.Type) string {
	typ := m.scalar(t)
	if m.target.pointerBits == 32 {
		if t.Scalar == ir.Byte {
			return typ + " zeroext"
		}
		if t.Scalar == ir.Boolean || t.Scalar == ir.Integer {
			return typ + " signext"
		}
	}
	return typ
}
func (m *module) foreignResult(t ir.Type) string {
	typ := m.scalar(t)
	if m.target.pointerBits == 32 {
		if t.Scalar == ir.Byte {
			return "zeroext " + typ
		}
		if t.Scalar == ir.Boolean || t.Scalar == ir.Integer {
			return "signext " + typ
		}
	}
	return typ
}

func (m *module) variantTag(t ir.Type) int {
	if m.target.pointerBits == 32 {
		if ir.Array(t) {
			return 8192 | m.variantTag(ir.ElementType(t))
		}
		if t.Scalar == ir.LongPtr {
			return 3
		}
	}
	return variantTag(t)
}

func (m *module) variantLiteral(tag int64, payload int64) string {
	if m.target.pointerBits == 32 {
		return fmt.Sprintf("{ i16 %d, i16 0, i16 0, i16 0, i64 %d }", tag, payload)
	}
	return fmt.Sprintf("{ i16 %d, i16 0, i16 0, i16 0, i64 %d, i64 0 }", tag, payload)
}

func (m *module) variantDeclarations() string {
	if m.target.pointerBits != 32 {
		return variantDeclarations
	}
	text := strings.ReplaceAll(variantDeclarations, "%vba.variant = type { i16, i16, i16, i16, i64, i64 }", "%vba.variant = type { i16, i16, i16, i16, i64 }")
	return strings.ReplaceAll(text, "@vbv_rtc_call_by_name(ptr,ptr,ptr,i64,", "@vbv_rtc_call_by_name(ptr,ptr,ptr,i32,")
}

func (m *module) stringRuntime() string {
	if m.target.pointerBits != 32 {
		return stringRuntime
	}
	text := strings.ReplaceAll(stringRuntime, "@malloc(i64)", "@malloc(i32)")
	text = strings.ReplaceAll(text, "call ptr @malloc(i64", "call ptr @vba.str.malloc(i64")
	return text + `define internal ptr @vba.str.malloc(i64 %size) alwaysinline {
entry:
  %overflow = icmp ugt i64 %size, 4294967295
  br i1 %overflow, label %failure, label %allocate
allocate:
  %native.size = trunc i64 %size to i32
  %pointer = call ptr @malloc(i32 %native.size)
  ret ptr %pointer
failure:
  ret ptr null
}
`
}
func (t target) features(text string) string {
	if t.pointerBits != 32 || t.wasm() {
		return text
	}
	lines := strings.Split(text, "\n")
	for i, line := range lines {
		if strings.HasPrefix(line, "define ") && strings.HasSuffix(line, " {") {
			lines[i] = strings.TrimSuffix(line, " {") + ` "target-features"="+sse2" {`
		}
	}
	return strings.Join(lines, "\n")
}

// A constructor keeps the private ABI requirements live with --gc-sections/LTO.
// The 32-bit check also catches clang overriding the module's target triple.
func (t target) runtimeGuard(text string) string {
	if strings.Contains(text, "define internal void @vba.runtime.check()") {
		return text
	}
	var required []string
	if t.pointerBits == 32 && strings.Contains(text, "@vbv_") {
		name := "vbv_runtime_require_i386_abi"
		if t.windows() {
			name = "vbv_runtime_require_win32_abi"
		} else if t.wasm() {
			name = "vbv_runtime_require_wasm32_abi"
		}
		required = append(required, name)
	}
	if strings.Contains(text, "%vba.object.view = type ") {
		required = append(required, "vbv_runtime_require_object_views_v5")
	}
	if len(required) == 0 {
		return text
	}
	var declarations, calls strings.Builder
	for _, name := range required {
		fmt.Fprintf(&declarations, "declare void @%s()\n", name)
		fmt.Fprintf(&calls, "  call void @%s()\n", name)
	}
	return text + fmt.Sprintf(`
%s
@llvm.global_ctors = appending global [1 x { i32, ptr, ptr }] [{ i32, ptr, ptr } { i32 65535, ptr @vba.runtime.check, ptr null }]
define internal void @vba.runtime.check() {
%s  ret void
}
`, declarations.String(), calls.String())
}
