package ir

// CheckSet names error checks that an instruction leaves out. The zero value
// keeps every check VBA performs; each instruction carries its own set, so
// checked and unchecked code can be mixed within a procedure.
type CheckSet uint8

const (
	// FloatingChecks covers typed Single/Double arithmetic, comparisons and
	// conversions between the floating types: overflow, division by zero,
	// NaN operands and signaling NaN reads. Infinities and NaNs propagate
	// instead of raising.
	FloatingChecks CheckSet = 1 << iota
)

// FloatingCheckOperation reports whether an instruction may leave out its
// floating-point checks. Such an instruction cannot raise.
func FloatingCheckOperation(op Op, args []Type, result Type) bool {
	floating := func(t Type) bool {
		return t == (Type{Scalar: Single}) || t == (Type{Scalar: Double})
	}
	plain := SuccessType(result)
	switch op {
	case OpAdd, OpSubtract, OpMultiply, OpDivide:
		return len(args) == 2 && floating(plain)
	case OpNegate:
		return len(args) == 1 && floating(plain)
	case OpConvert:
		return len(args) == 1 && floating(args[0]) && floating(plain)
	case OpFloatAssign:
		target := args[0]
		target.Form = Value
		return len(args) == 2 &&
			args[0].Form == Reference &&
			floating(target) &&
			floating(args[1])
	case OpEqual, OpNotEqual, OpLess, OpLessEqual, OpGreater, OpGreaterEqual:
		return len(args) == 2 && floating(args[0]) && args[1] == args[0]
	}
	return false
}
