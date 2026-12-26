package checker

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/stdlib"
)

func (c *Checker) checkAssignment(node *ast.Node) {
	assignment := node.AsLetStatement()
	left, right := assignment.LExpression, assignment.RExpression
	to := c.typeOfNode(left)
	operation := c.calls[left]
	resultTarget := operation != nil && (operation.Kind == CallProcedure || operation.Kind == CallPropertyGet)
	if resultTarget && !object(to.Kind) && to.Kind != TypeVariant && to.Kind != TypeError && to.Kind != TypeUnknown {
		c.report(DiagnosticInvalidTarget, left, "A call as an assignment target must return an object or a Variant")
		return
	}
	if symbol := c.symbols[left]; resultTarget && symbol != nil && (symbol.Library == stdlib.Date || symbol.Library == stdlib.Time) {
		c.report(DiagnosticInvalidTarget, left, "Setting the system date or time is not supported")
		return
	}
	if resultTarget && operation.Kind == CallPropertyGet && builtinProperty(operation) {
		c.report(DiagnosticInvalidTarget, left, "The property is read-only")
		return
	}
	// An object in storage and the result of a call pass the assignment on to
	// the default property of the object:
	// llvm/audits/object-values/2026-12-24-vb6-wine-assignment-targets.
	objectStorage := node.Kind == ast.KindLetStatement && object(to.Kind) &&
		(operation == nil || operation.Kind == CallArrayIndex)
	if objectStorage || resultTarget && (object(to.Kind) || to.Kind == TypeVariant) {
		delete(c.calls, left)
		delete(c.resolved, left)
		result := c.application(left, left, to, nil)
		c.appendPrefix(c.calls[left], operation)
		if call := c.calls[left]; call != nil && call.Kind == CallPropertyGet {
			c.report(DiagnosticInvalidTarget, left, "The default property of the target is read-only")
			return
		}
		to = result
	}
	storage := c.storageOf(left)
	if to.Kind == TypeArray {
		symbol := storage.Symbol
		if symbol == nil && storage.Resolution != nil && storage.Resolution.Kind == CallArrayReference {
			symbol = storage.Resolution.Target.Symbol
		}
		if symbol != nil && symbol.ValueDeclaration != nil {
			if dims := declaredDimensions(symbol.ValueDeclaration); dims != nil && len(dims.Nodes) > 0 {
				c.report(DiagnosticInvalidStorage, left, "A fixed-size array cannot be assigned as a whole")
			}
		}
	}
	if !storage.Writable && storage.Kind != StorageDynamic && to.Kind != TypeError && !c.hasBoundStorageError(left) {
		c.report(DiagnosticInvalidStorage, left, "The assignment target is not writable storage")
	}
	if call := c.calls[left]; call != nil && node.Kind == ast.KindLetStatement &&
		(call.Kind == CallDynamic || call.Kind == CallPropertyLet && to.Kind == TypeVariant) {
		if from := c.typeOfNode(right); from.Kind == TypeClass && (right.Kind != ast.KindParenthesizedExpression || c.GetDefaultMember(from) != nil) {
			// A Variant value parameter receives the object itself, and a late-bound
			// receiver decides at run time. A class without a default member is no
			// error here.
			c.conversions[node] = &Conversion{Kind: ConversionSet, From: from, To: to}
			return
		}
	}
	c.checkConversion(node, right, to, node.Kind == ast.KindSetStatement ||
		operation != nil && operation.Kind == CallPropertyLet && object(to.Kind))
}

// builtinProperty reports whether r reads a property of the VB library, such as
// Parent of a control. VB6 rejects an assignment to a read-only one instead of
// passing it on to the result. Item of a Collection is a method.
func builtinProperty(r *CallResolution) bool {
	if r.Signature == nil || r.Signature.Declaration == nil {
		return false
	}
	if ast.PropertyAccessor(r.Signature.Declaration.Symbol, ast.KindSetAccessor) != nil {
		return false // x.Font = y assigns the default property of the font.
	}
	file := ast.SourceFileOf(r.Signature.Declaration)
	return file != nil && file.NativePrefix != "" && file.NativePrefix != "collection"
}

func (c *Checker) hasBoundStorageError(node *ast.Node) bool {
	if c.boundErrors[node] {
		return true
	}
	if node.Kind == ast.KindPropertyAccessExpression {
		return c.boundErrors[node.AsPropertyAccessExpression().Name]
	}
	return false
}

func (c *Checker) checkConversion(owner, expression *ast.Node, to *Type, set bool) {
	from := c.typeOfNode(expression)
	defaults := 0
	if !set && owner.Kind == ast.KindLetStatement && to.Kind == TypeVariant {
		from, defaults = c.assignedType(expression)
		if object(from.Kind) && defaults == 0 {
			c.conversions[owner] = &Conversion{Kind: ConversionSet, From: from, To: to}
			return
		}
	} else if !set && !object(to.Kind) && from.Kind == TypeClass {
		from = c.simpleType(expression)
	}
	kind := c.conversionKind(expression, from, to, set)
	c.conversions[owner] = &Conversion{Kind: kind, From: from, To: to, Defaults: defaults}
	if kind == ConversionInvalid && from.Kind != TypeError && to.Kind != TypeError {
		message := fmt.Sprintf("Cannot %s-assign %s to %s", assignmentName(set), from, to)
		if to.Kind == TypeVariant && fixedStringArray(from) {
			message = fixedStringArrayVariantMessage
		} else if recordVariantCoercion(from, to) {
			message = recordVariantMessage
		}
		c.report(DiagnosticTypeMismatch, expression, message)
	}
}

const fixedStringArrayVariantMessage = "An array of fixed-length Strings cannot be assigned or coerced to a Variant"

// VB6 and Excel report this for every project Type, including Public Types in
// standard modules (declare-record-info audit, 2026-11-26). Only type-library
// records can be boxed, and the type-library loader has no record types yet.
const recordVariantMessage = "Only user-defined types defined in public object modules can be coerced to or from a variant or passed to late-bound functions"

func (c *Checker) conversionKind(node *ast.Node, from, to *Type, set bool) ConversionKind {
	// MS-VBAL 5.5.1.1 requires explicit LongLong-to-Double conversion.
	// LongPtr is LongLong on a 64-bit target and Long on a 32-bit target.
	if !set && to.Kind == TypeDouble && (from.Kind == TypeLongLong || from.Kind == TypeLongPtr && c.pointerBits(node) == 64) {
		return ConversionInvalid
	}
	return conversionKind(from, to, set)
}

// recordValue reports a project record or an array of them.
func recordValue(t *Type) bool {
	return t.Kind == TypeStructure || t.Kind == TypeArray && t.ElementType.Kind == TypeStructure
}

func recordVariantCoercion(from, to *Type) bool {
	return recordValue(from) && to.Kind == TypeVariant || from.Kind == TypeVariant && recordValue(to)
}

func fixedStringArray(t *Type) bool {
	return t.Kind == TypeArray && t.ElementType.Kind == TypeString && t.ElementType.StringLength != 0
}

func assignmentName(set bool) string {
	if set {
		return "Set"
	}
	return "Let"
}

func conversionKind(from, to *Type, set bool) ConversionKind {
	f, t := from.Kind, to.Kind
	if f == TypeError || t == TypeError {
		return ConversionInvalid
	}
	if f == TypeUnknown || t == TypeUnknown {
		return ConversionDeferred
	}
	if set {
		if (!object(f) && f != TypeVariant) || (!object(t) && t != TypeVariant) {
			return ConversionInvalid
		}
		return ConversionSet
	}
	if recordVariantCoercion(from, to) {
		return ConversionInvalid
	}
	if f == TypeStructure || t == TypeStructure {
		if f == TypeStructure && t == TypeStructure && from.Symbol == to.Symbol {
			return ConversionIdentity
		}
		return ConversionInvalid
	}
	if f == TypeArray || t == TypeArray {
		if f == TypeArray && t == TypeArray {
			if sameType(from, to) {
				return ConversionIdentity
			}
			return ConversionInvalid
		}
		if f == TypeString && t == TypeArray && to.ElementType.Kind == TypeByte || f == TypeArray && from.ElementType.Kind == TypeByte && t == TypeString {
			return ConversionLet
		}
		if f == TypeVariant || t == TypeVariant {
			if t == TypeVariant && fixedStringArray(from) {
				return ConversionInvalid
			}
			return ConversionLet
		}
		return ConversionInvalid
	}
	if object(f) || object(t) {
		return ConversionDeferred // Let may invoke a default value member.
	}
	if f == TypeVoid || t == TypeVoid || f == TypeModule || t == TypeModule || f == TypeProcedure || t == TypeProcedure {
		return ConversionInvalid
	}
	if f == t {
		return ConversionIdentity
	}
	if scalar(f) && scalar(t) || f == TypeVariant || t == TypeVariant {
		return ConversionLet
	}
	return ConversionInvalid
}
