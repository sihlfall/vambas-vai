// Package compat describes explicitly requested host compatibility profiles.
// Declare profiles match the library, exact export name and complete signature;
// factory profiles select replacements for complete runtime ProgIDs.
package compat

import (
	"flag"
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

type Settings struct {
	Win32Timing         bool
	Win32Memory         bool
	ScriptingDictionary bool
	VBRuntimeCallByName bool
	CurrencyLongLong    bool
}

// RegisterFlags shares the opt-in profiles between the compiler and test runner.
func RegisterFlags(flags *flag.FlagSet) *Settings {
	s := &Settings{}
	flags.Func("compat", "compatibility profile: win32-timing, win32-memory, scripting-dictionary, vb-runtime-callbyname, currency-longlong (repeatable)", func(value string) error {
		switch value {
		case "win32-timing":
			s.Win32Timing = true
			return nil
		case "win32-memory":
			s.Win32Memory = true
			return nil
		case "scripting-dictionary":
			s.ScriptingDictionary = true
			return nil
		case "vb-runtime-callbyname":
			s.VBRuntimeCallByName = true
			return nil
		case "currency-longlong":
			s.CurrencyLongLong = true
			return nil
		default:
			return fmt.Errorf("unknown compatibility profile %q", value)
		}
	})
	return s
}

type Intrinsic uint8

const (
	None Intrinsic = iota
	GetTickCount
	RTCCallByName
	RTCCallByNameResult
	MoveMemory
	ZeroMemory
	AnsiStringLength
	PerformanceCounter
	PerformanceFrequency
	LocalSystemTime
	Sleep
)

// Resolve leaves unrecognized imports alone. A recognized export with an
// incompatible signature is an error, including when the declaration is unused.
func (s Settings) Resolve(x ir.ExternalProcedure, records ...ir.RecordDefinition) (Intrinsic, error) {
	return s.ResolveForTarget(x, 0, records...)
}

// ResolveForTarget accepts legacy declarations only for an explicitly 32-bit
// target. Zero preserves Resolve's strict 64-bit contract.
func (s Settings) ResolveForTarget(x ir.ExternalProcedure, pointerBits int, records ...ir.RecordDefinition) (Intrinsic, error) {
	target := declarationTarget(pointerBits)
	library := strings.TrimSuffix(strings.ToLower(x.Library), ".dll")
	entry := x.Alias
	if entry == "" {
		_, entry, _ = strings.Cut(x.Name, ".")
	}
	if intrinsic, matched, err := s.resolveHost(x, library, entry, records, target); matched {
		return intrinsic, err
	}
	if s.Win32Memory && library == "kernel32" && entry == "RtlMoveMemory" {
		valid := target.ptrSafe(x) && x.IsSub && x.ReturnType == (ir.ExternalType{Type: ir.Type{Scalar: ir.Void}}) && len(x.Parameters) == 3
		for i, p := range x.Parameters {
			validType := p.Type == (ir.ExternalType{Kind: ir.ExternalAny})
			if i == 2 {
				validType = target.pointer(p.Type)
			}
			pointer := i < 2 && target.pointer(p.Type) && !p.ByRef
			valid = valid && (validType && p.ByRef == (i < 2) || pointer) && !p.Array && !p.Optional && !p.ParamArray
		}
		if !valid {
			return None, fmt.Errorf("win32-memory requires %s Sub %s (destination/source As Any ByRef or %s ByVal, ByVal length As %s)", target.declare(), x.Name, target.pointerName(), target.pointerName())
		}
		return MoveMemory, nil
	}
	if s.VBRuntimeCallByName && (library == "vbe7" || library == "msvbvm60") && entry == "rtcCallByName" {
		want := []ir.ExternalParameter{
			{Type: ir.ExternalType{Type: ir.Type{Scalar: ir.Object}}},
			{Type: ir.ExternalType{Kind: ir.ExternalLongPtr}},
			{Type: ir.ExternalType{Type: ir.Type{Scalar: ir.Long}}},
			{Type: ir.ExternalType{Type: ir.Type{Scalar: ir.Variant}}, ByRef: true, Array: true},
			{Type: ir.ExternalType{Type: ir.Type{Scalar: ir.Long}}},
		}
		intrinsic := RTCCallByName
		result := ir.ExternalType{Type: ir.Type{Scalar: ir.Variant}}
		if len(x.Parameters) == 6 {
			want = append([]ir.ExternalParameter{{Type: result, ByRef: true}}, want...)
			result = ir.ExternalType{Type: ir.Type{Scalar: ir.Long}}
			intrinsic = RTCCallByNameResult
		}
		valid := target.ptrSafe(x) && !x.IsSub && x.ReturnType == result && len(x.Parameters) == len(want)
		if valid {
			for i, p := range x.Parameters {
				q := want[i]
				validType := p.Type == q.Type
				if q.Type.Kind == ir.ExternalLongPtr {
					validType = target.pointer(p.Type)
				}
				valid = valid && validType && p.ByRef == q.ByRef && p.Array == q.Array && !p.Optional && !p.ParamArray
			}
		}
		if !valid {
			return None, fmt.Errorf("vb-runtime-callbyname requires %s Function %s (ByVal obj As Object, ByVal name As %s, ByVal kind As Long, ByRef args() As Variant, ByVal lcid As Long) As Variant, or a leading ByRef result As Variant with As Long return", target.declare(), x.Name, target.pointerName())
		}
		return intrinsic, nil
	}
	if !s.Win32Timing || library != "kernel32" || entry != "GetTickCount" {
		return None, nil
	}
	if !target.ptrSafe(x) || x.IsSub || len(x.Parameters) != 0 || x.ReturnType != (ir.ExternalType{Type: ir.Type{Scalar: ir.Long}}) {
		return None, fmt.Errorf("win32-timing requires %s Function %s Lib %q Alias %q () As Long", target.declare(), x.Name, x.Library, entry)
	}
	return GetTickCount, nil
}

type declarationTarget int

func (t declarationTarget) ptrSafe(x ir.ExternalProcedure) bool { return x.PtrSafe || t == 32 }

func (t declarationTarget) pointer(typ ir.ExternalType) bool {
	return typ == (ir.ExternalType{Kind: ir.ExternalLongPtr}) || t == 32 && typ == (ir.ExternalType{Type: ir.Type{Scalar: ir.Long}})
}

func (t declarationTarget) declare() string {
	if t == 32 {
		return "Declare [PtrSafe]"
	}
	return "Declare PtrSafe"
}

func (t declarationTarget) pointerName() string {
	if t == 32 {
		return "Long or LongPtr"
	}
	return "LongPtr"
}
