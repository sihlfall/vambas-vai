package compat

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ir"
)

func (s Settings) resolveHost(x ir.ExternalProcedure, library, entry string, records []ir.RecordDefinition, target declarationTarget) (Intrinsic, bool, error) {
	if library != "kernel32" {
		return None, false, nil
	}
	value := func(s ir.Scalar) ir.ExternalType { return ir.ExternalType{Type: ir.Type{Scalar: s}} }
	valid := target.ptrSafe(x)
	for _, p := range x.Parameters {
		valid = valid && !p.Array && !p.Optional && !p.ParamArray
	}
	var intrinsic Intrinsic
	var signature, profile string
	// Record names and field names are immaterial; native field widths/order
	// must match exactly, without fixed strings, arrays or managed children.
	record := func(t ir.ExternalType, fields int, scalar ir.Scalar) bool {
		if t.Kind != ir.ExternalValue || t.Class != 0 || t.Type.Scalar != ir.Record || t.Type != (ir.Type{Scalar: ir.Record, Record: t.Type.Record}) || t.Type.Record == 0 || int(t.Type.Record) > len(records) {
			return false
		}
		r := records[t.Type.Record-1]
		if len(r.Fields) != fields {
			return false
		}
		for _, f := range r.Fields {
			if f.Type != (ir.Type{Scalar: scalar}) || len(f.Bounds) != 0 {
				return false
			}
		}
		return true
	}
	switch {
	case s.Win32Memory && entry == "RtlZeroMemory":
		intrinsic, profile, signature = ZeroMemory, "win32-memory", fmt.Sprintf("Sub (ByRef destination As Any or ByVal destination As %s, ByVal length As %s)", target.pointerName(), target.pointerName())
		valid = valid && x.IsSub && x.ReturnType == value(ir.Void) && len(x.Parameters) == 2
		if len(x.Parameters) == 2 {
			a, b := x.Parameters[0], x.Parameters[1]
			valid = valid && (a.Type == (ir.ExternalType{Kind: ir.ExternalAny}) && a.ByRef || target.pointer(a.Type) && !a.ByRef) && target.pointer(b.Type) && !b.ByRef
		}
	case s.Win32Memory && entry == "lstrlenA":
		intrinsic, profile, signature = AnsiStringLength, "win32-memory", fmt.Sprintf("Function (ByVal address As %s) As Long", target.pointerName())
		valid = valid && !x.IsSub && x.ReturnType == value(ir.Long) && len(x.Parameters) == 1
		if len(x.Parameters) == 1 {
			valid = valid && target.pointer(x.Parameters[0].Type) && !x.Parameters[0].ByRef
		}
	case s.Win32Timing && (entry == "QueryPerformanceCounter" || entry == "QueryPerformanceFrequency"):
		intrinsic, profile, signature = PerformanceCounter, "win32-timing", "Function (ByRef value As Currency, LongLong, or a two-Long record) As Long"
		if entry == "QueryPerformanceFrequency" {
			intrinsic = PerformanceFrequency
		}
		valid = valid && !x.IsSub && x.ReturnType == value(ir.Long) && len(x.Parameters) == 1
		if len(x.Parameters) == 1 {
			p := x.Parameters[0]
			valid = valid && p.ByRef && (p.Type == value(ir.Currency) || p.Type == (ir.ExternalType{Kind: ir.ExternalLongLong}) || record(p.Type, 2, ir.Long))
		}
	case s.Win32Timing && entry == "GetLocalTime":
		intrinsic, profile, signature = LocalSystemTime, "win32-timing", "Sub (ByRef value As an eight-Integer SYSTEMTIME record)"
		valid = valid && x.IsSub && x.ReturnType == value(ir.Void) && len(x.Parameters) == 1
		if len(x.Parameters) == 1 {
			valid = valid && x.Parameters[0].ByRef && record(x.Parameters[0].Type, 8, ir.Integer)
		}
	case s.Win32Timing && entry == "Sleep":
		intrinsic, profile, signature = Sleep, "win32-timing", "Sub (ByVal milliseconds As Long)"
		valid = valid && x.IsSub && x.ReturnType == value(ir.Void) && len(x.Parameters) == 1
		if len(x.Parameters) == 1 {
			valid = valid && !x.Parameters[0].ByRef && x.Parameters[0].Type == value(ir.Long)
		}
	default:
		return None, false, nil
	}
	if !valid {
		return None, true, fmt.Errorf("%s requires %s %s for %s", profile, target.declare(), signature, entry)
	}
	return intrinsic, true, nil
}
