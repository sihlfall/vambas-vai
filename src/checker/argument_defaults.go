package checker

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/stdlib"
)

// Parentheses around an argument for a Variant or object parameter follow one
// default member of an object. An expression of type Object or of a class always
// does. A Variant does only if the callee is known to take a reference, and for
// a Variant parameter only if it is storage:
// llvm/audits/object-values/2026-12-24-vb6-wine-parentheses.

const parenthesizedNothingMessage = "Nothing has no value and cannot be used in parentheses"

func (c *Checker) takesArgumentDefault(r *CallResolution, b *ArgumentBinding, from, to *Type) bool {
	if to.Kind != TypeVariant && !object(to.Kind) {
		return false // A conversion follows the default members.
	}
	if object(from.Kind) {
		return true
	}
	if from.Kind != TypeVariant {
		return false
	}
	if object(to.Kind) {
		return b.Parameter.IsByRef() && !b.ExternalByVal
	}
	return variantByReference(r, b) && c.variantStorage(b.Expression)
}

// takesObject reports whether node is the value of a Set statement, an operand
// of Is or the object of a With block. Parentheses select one default member
// there, too, if the type of the expression is Object or a class:
// llvm/audits/object-values/2026-12-24-vb6-wine-parenthesized-objects.
func takesObject(node *ast.Node) bool {
	parent := node.Parent
	if parent == nil {
		return false
	}
	switch parent.Kind {
	case ast.KindSetStatement:
		return parent.AsLetStatement().RExpression == node
	case ast.KindBinaryExpression:
		return parent.AsBinaryExpression().OperatorToken.Kind == ast.KindIS
	case ast.KindWithStatement:
		return parent.AsWithStatement().Expression == node
	}
	return false
}

// parenthesizedObjectError reports what makes the default value unusable if the
// default member of a class is known. Without one, the program raises 438.
func (c *Checker) parenthesizedObjectError(from, to *Type) string {
	member := c.GetDefaultMember(from)
	if from.Kind != TypeClass || member == nil {
		return ""
	}
	getter := ast.PropertyAccessor(member, ast.KindGetAccessor)
	if getter == nil && member.ValueDeclaration != nil && member.ValueDeclaration.Kind == ast.KindFunctionDeclaration {
		getter = member.ValueDeclaration
	}
	if getter == nil {
		return ""
	}
	if file := c.owners[getter]; file != nil && file.ReferenceLibrary == "VB" {
		return "" // Such as the Controls of a form, which are late bound in VB6.
	}
	signature := c.signatureOfDeclaration(getter)
	for _, p := range signature.Parameters {
		if p.Modifiers&(ast.ParameterOptional|ast.ParameterParamArray) == 0 {
			return "Parentheses select the default member, which requires an argument"
		}
	}
	value := signature.ReturnType
	if object(to.Kind) && !object(value.Kind) && value.Kind != TypeVariant && value.Kind != TypeUnknown && value.Kind != TypeError {
		return "Parentheses select the default value, which is not an object"
	}
	return ""
}

// argumentDefault marks the argument and returns the type of its value. The
// step runs at run time, where an object without a default member raises 438.
func (c *Checker) argumentDefault(node *ast.Node) *Type {
	t := c.intrinsic[TypeVariant]
	c.argumentDefaults[node] = c.formControls(node)
	if node.Kind == ast.KindParenthesizedExpression {
		c.types[node] = t
		c.storageOf(node).Type = t
	}
	return t
}

// formControls resolves the Controls collection, which parentheses around a form
// select if its class is known.
func (c *Checker) formControls(node *ast.Node) *CallResolution {
	t := c.typeOfNode(node)
	if t.Kind != TypeClass || t.Symbol == nil || t.Symbol.Exports.Lookup("VambasDefault") == nil {
		return nil
	}
	controls := t.Symbol.Exports.Lookup("Controls")
	if controls == nil {
		return nil
	}
	return c.implicitCall(node, c.signatureOfDeclaration(ast.PropertyAccessor(controls, ast.KindGetAccessor)), controls)
}

// variantByReference reports whether the parameter is a ByRef Variant. The
// library functions take references, too, except for CVar.
func variantByReference(r *CallResolution, b *ArgumentBinding) bool {
	if b.ParamArrayIndex >= 0 {
		return true
	}
	if symbol := r.Signature.Declaration.Symbol; symbol != nil && symbol.Library != stdlib.None {
		return symbol.Library != stdlib.CVar
	}
	return b.Parameter.IsByRef()
}

// variantStorage reports whether node names a Variant in memory: a variable, a
// parameter, an array element or a field of a record. A field that is reached
// through an object is the result of a property.
func (c *Checker) variantStorage(node *ast.Node) bool {
	node = ast.SkipParentheses(node)
	s := c.storageOf(node)
	switch s.Kind {
	case StorageArrayElement:
		return true
	case StorageVariable:
		if node.Kind != ast.KindPropertyAccessExpression {
			return true
		}
		receiver := s.Receiver
		if receiver == nil && s.WithTarget != nil {
			receiver = s.WithTarget.AsWithStatement().Expression
		}
		return receiver == nil || !object(c.typeOfNode(receiver).Kind)
	case StorageDynamic:
		// An index applied to a Variant selects an element of its array.
		r := s.Resolution
		return r != nil && r.Prefix == nil && len(r.Arguments) != 0 && r.Target != nil &&
			c.typeOfNode(r.Target).Kind == TypeVariant && c.variantStorage(r.Target)
	}
	return false
}
