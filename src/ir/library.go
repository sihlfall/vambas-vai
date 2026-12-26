package ir

import "sihlfall.ch/vambas-vai/stdlib"

// LibrarySignature describes prepared operands independently of the native ABI.
// SnapshotCall prepares Variants; TypedCall retains declared scalars, Variant
// and array snapshots; VariadicCall retains fixed scalars and Variant snapshots.
// Parameter types are private so returned signatures remain immutable values.
type LibrarySignature struct {
	Name        string
	Arity       int // Exact count, or fixed operand count for variadic calls.
	Variadic    bool
	Result      Type
	Effects     Effects // Base effects; default-member and termination effects add to these.
	Call        stdlib.CallKind
	parameters  []Type
	arrayInputs []bool
	// A borrowed result aliases argument zero of these slice overloads.
	borrowedResult bool
}

// BorrowedResultArgument identifies the backing input of a StringView result.
// Only content-only, nonmutating runtime helpers may declare this contract.
func (s LibrarySignature) BorrowedResultArgument() (int, bool) { return 0, s.borrowedResult }

func (s LibrarySignature) ArrayInput(index int) bool {
	return index >= 0 && index < len(s.arrayInputs) && s.arrayInputs[index]
}

// ArrayReference retains the descriptor slot, so changes by later arguments
// remain visible. Library helpers borrow and validate the array without writes.
func (s LibrarySignature) ArrayReference(index int) bool {
	t := s.ParameterType(index)
	return t.Form == Reference && Array(t)
}
func (s LibrarySignature) AcceptsArgument(index int, t Type) bool {
	if index < 0 || !s.Variadic && index >= s.Arity {
		return false
	}
	if s.ArrayInput(index) && (SameType(t, Type{Scalar: ArrayString}) || t == (Type{Scalar: ArrayVariant})) {
		return true
	}
	return compatibleValueType(t, s.ParameterType(index))
}

// LookupStringViewLibraryCall describes side-effect-free, unary overloads for
// known String inputs. Source declarations and Variant contracts are unchanged.
func LookupStringViewLibraryCall(id stdlib.MemberID) (LibrarySignature, bool) {
	s, ok := LookupLibraryCall(id)
	if !ok || s.Arity != 1 || s.Variadic || s.Effects & ^(MayRaise|ManagesLifetime) != 0 {
		return LibrarySignature{}, false
	}
	switch id {
	case stdlib.Trim, stdlib.TrimString, stdlib.LTrim, stdlib.LTrimString, stdlib.RTrim, stdlib.RTrimString,
		stdlib.LCase, stdlib.LCaseString, stdlib.UCase, stdlib.UCaseString, stdlib.Asc, stdlib.AscW, stdlib.StrReverse:
	default:
		return LibrarySignature{}, false
	}
	s.parameters = []Type{{Scalar: StringView}}
	s.Call = stdlib.TypedCall
	switch id {
	case stdlib.Trim, stdlib.TrimString, stdlib.LTrim, stdlib.LTrimString, stdlib.RTrim, stdlib.RTrimString:
		s.Result = Type{Scalar: StringView}
		s.Effects = MayRaise
		s.borrowedResult = true
	}
	return s, true
}

// LookupPreparedLibraryCall selects an overload using explicit operand types.
func LookupPreparedLibraryCall(id stdlib.MemberID, args []Type) (LibrarySignature, bool) {
	for _, t := range args {
		if t.Scalar == StringView {
			return LookupStringViewLibraryCall(id)
		}
	}
	return LookupLibraryCall(id)
}

// StringViewArguments lists the borrowed operands in their conversion order.
func StringViewArguments(in Instruction) []int {
	if in.Op == OpAnsiEncode {
		return []int{0}
	}
	if in.Op == OpMidAssign {
		return []int{3}
	}
	if in.Op == OpConvert && (in.Type.Scalar == String || in.Type.Scalar == Variant || in.Type.Scalar == FixedString || in.Type.Scalar == Currency) {
		return []int{0}
	}
	if in.Op >= OpEqual && in.Op <= OpGreaterEqual {
		return []int{0, 1}
	}
	if in.Op == OpLibraryCall {
		if _, ok := LookupStringViewLibraryCall(in.Library); ok {
			return []int{0}
		}
	}
	return nil
}

func (s LibrarySignature) AcceptsArity(count int) bool {
	return count == s.Arity || s.Variadic && count >= s.Arity
}

// ParameterType returns a prepared operand's type without exposing catalog slices.
func (s LibrarySignature) ParameterType(index int) Type {
	if s.Variadic && index >= s.Arity {
		return Type{Scalar: Variant}
	}
	if index < 0 || index >= len(s.parameters) {
		return Type{}
	}
	return s.parameters[index]
}

var librarySignatures = makeLibrarySignatures()

// LookupLibraryCall returns an immutable value and rejects specialized or
// unavailable declarations, constants, and unknown IDs.
func LookupLibraryCall(id stdlib.MemberID) (LibrarySignature, bool) {
	signature, ok := librarySignatures[id]
	return signature, ok
}

func makeLibrarySignatures() map[stdlib.MemberID]LibrarySignature {
	result := make(map[stdlib.MemberID]LibrarySignature)
	for _, fn := range stdlib.Functions() {
		if fn.Call != stdlib.SnapshotCall && fn.Call != stdlib.TypedCall && fn.Call != stdlib.VariadicCall {
			continue
		}
		// Snapshot calls box Variant and pre-coerced scalar values. Typed calls
		// retain declared scalars, supported array references/snapshots, and defaults.
		valid := true
		parameters := make([]Type, len(fn.Parameters))
		arrayInputs := make([]bool, len(fn.Parameters))
		arrayReference := false
		for i, p := range fn.Parameters {
			if fn.Call == stdlib.TypedCall && p.ByRef && p.Type == (stdlib.Type{Kind: stdlib.TypeDouble, Array: true}) && !p.Optional && !p.ArrayInput && !p.ParamArray && p.Default.Kind == stdlib.NoLiteral {
				parameters[i] = Type{Scalar: ArrayDouble, Form: Reference}
				arrayReference = true
				continue
			}
			if fn.Call == stdlib.VariadicCall {
				if p.ParamArray {
					valid = valid && i == len(fn.Parameters)-1 && p.Type == (stdlib.Type{Kind: stdlib.TypeVariant, Array: true}) && !p.Optional && !p.ByRef && !p.ArrayInput && p.Default.Kind == stdlib.NoLiteral
					continue
				}
				parameters[i] = Type{Scalar: map[stdlib.TypeKind]Scalar{stdlib.TypeSingle: Single, stdlib.TypeLong: Long, stdlib.TypeDouble: Double}[p.Type.Kind]}
				valid = valid && parameters[i].Scalar != Invalid && !p.Type.Array && !p.ByRef && !p.Optional && !p.ArrayInput
				continue
			}
			supported := p.Type.Kind == stdlib.TypeVariant || p.Type.Kind == stdlib.TypeInteger || p.Type.Kind == stdlib.TypeLong || p.Type.Kind == stdlib.TypeDouble || p.Type.Kind == stdlib.TypeString
			parameters[i] = Type{Scalar: Variant}
			if fn.Call == stdlib.TypedCall {
				supported = p.Type.Kind == stdlib.TypeString || p.Type.Kind == stdlib.TypeLong || p.Type.Kind == stdlib.TypeBoolean || p.Type.Kind == stdlib.TypeDouble || p.Type.Kind == stdlib.TypeVariant
				parameters[i] = Type{Scalar: Long}
				arrayInputs[i] = p.ArrayInput
				if p.Type.Kind == stdlib.TypeVariant {
					parameters[i] = Type{Scalar: Variant}
				}
				if p.Type.Kind == stdlib.TypeBoolean {
					parameters[i] = Type{Scalar: Boolean}
				}
				if p.Type.Kind == stdlib.TypeString {
					parameters[i] = Type{Scalar: String}
				}
				if p.Type.Kind == stdlib.TypeDouble {
					parameters[i] = Type{Scalar: Double}
				}
				if p.Optional && ((p.Type.Kind == stdlib.TypeLong || p.Type.Kind == stdlib.TypeBoolean || p.Type.Kind == stdlib.TypeDouble) && p.Default.Kind != stdlib.NumericLiteral || p.Type.Kind == stdlib.TypeString && p.Default.Kind != stdlib.StringLiteral) {
					supported = false
				}
			}
			missing := p.Optional && p.Type.Kind == stdlib.TypeVariant && p.Default.Kind == stdlib.NoLiteral
			if p.ByRef || p.ParamArray || p.Type.Array || !supported || p.Optional && p.Default.Kind != stdlib.NumericLiteral && p.Default.Kind != stdlib.StringLiteral && !missing {
				valid = false
				break
			}
		}
		scalar := map[stdlib.TypeKind]Scalar{
			stdlib.TypeVoid: Void,
			stdlib.TypeByte: Byte,
			stdlib.TypeDate: Date, stdlib.TypeCurrency: Currency,
			stdlib.TypeVariant: Variant, stdlib.TypeInteger: Integer, stdlib.TypeLong: Long,
			stdlib.TypeString: String, stdlib.TypeBoolean: Boolean,
			stdlib.TypeSingle: Single, stdlib.TypeDouble: Double,
			stdlib.TypeObject: Object,
		}[fn.Result.Kind]
		if !valid || scalar == Invalid {
			continue
		}
		t := Type{Scalar: scalar}
		if fn.Result.Array {
			t = ArrayOf(t)
		}
		effects := MayRaise
		if fn.ID == stdlib.CreateObject || fn.ID == stdlib.GetObject || fn.ID == stdlib.TypeName {
			effects |= ExternalCallEffects // Activation or object metadata lookup can reenter project code.
		}
		switch fn.ID {
		case stdlib.Date, stdlib.DateString, stdlib.Now, stdlib.Time, stdlib.TimeString, stdlib.Timer:
			effects |= ReadsClock
		case stdlib.Format, stdlib.FormatString, stdlib.FormatDateTime:
			// A Format-family Date coercion can resolve an omitted year from the clock.
			effects |= ReadsClock
		}
		if fn.ID == stdlib.MsgBox || fn.ID == stdlib.InputBox || fn.ID == stdlib.InputBoxString || fn.ID == stdlib.DoEvents || fn.ID == stdlib.AppActivate {
			effects |= ExternalCallEffects
		}
		if fn.ID == stdlib.Command || fn.ID == stdlib.CommandString || fn.ID == stdlib.Environ || fn.ID == stdlib.EnvironString {
			effects |= CallsExternal
		}
		if fn.ID == stdlib.Shell || fn.ID == stdlib.LoadResData {
			effects |= CallsExternal | ManagesLifetime
		}
		if fn.ID == stdlib.Beep {
			effects |= CallsExternal | WritesStorage
		}
		if fn.ID == stdlib.Rnd || fn.ID == stdlib.Randomize {
			effects |= ReadsRandomState | WritesRandomState
		}
		if fn.ID == stdlib.Randomize {
			effects |= ReadsClock
		}
		if fn.ID >= stdlib.FileLen && fn.ID <= stdlib.SetAttr {
			effects |= ReadsFileState | CallsExternal | ManagesLifetime
			if fn.ID >= stdlib.Dir {
				effects |= WritesFileState
			}
		}
		if fn.ID == stdlib.FreeFile {
			effects |= ReadsFileState | ManagesLifetime
		}
		if fn.ID == stdlib.EOF || fn.ID == stdlib.Seek || fn.ID == stdlib.LOF || fn.ID == stdlib.Loc || fn.ID == stdlib.FileAttr {
			effects |= ReadsFileState | CallsExternal
		}
		if Managed(t) || arrayReference {
			effects |= ManagesLifetime
		}
		if fn.ID == stdlib.Error || fn.ID == stdlib.ErrorString {
			effects |= ReadsAmbientErr
		}
		arity := len(fn.Parameters)
		variadic := fn.Call == stdlib.VariadicCall
		if variadic {
			if arity == 0 || !fn.Parameters[arity-1].ParamArray {
				continue
			}
			arity--
			parameters = parameters[:arity]
		}
		name := "VBA." + fn.Module + "." + fn.Name
		if fn.LanguageBuiltin {
			name = "VBA." + fn.Name
		}
		if fn.ID == stdlib.Array {
			// Array's source signature has only a ParamArray. Its prepared
			// contract also carries the caller's effective Option Base.
			parameters = append([]Type{{Scalar: Long}}, parameters...)
			arity++
		}
		result[fn.ID] = LibrarySignature{Name: name, Arity: arity, Variadic: variadic, Result: t, Effects: effects, Call: fn.Call, parameters: parameters, arrayInputs: arrayInputs}
	}
	return result
}
