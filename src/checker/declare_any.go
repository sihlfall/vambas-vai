package checker

import "sihlfall.ch/vambas-vai/ast"

func (c *Checker) bindAnyArgument(r *CallResolution, b *ArgumentBinding) {
	expr := b.Expression
	if expr.Kind == ast.KindPrefixUnaryExpression && expr.AsPrefixUnaryExpression().Operator == ast.KindBYVAL {
		b.ExternalByVal = true
		expr = expr.AsPrefixUnaryExpression().Operand
		b.Expression = expr
	}
	b.ForcedValue = b.ForcedValue || expr.Kind == ast.KindParenthesizedExpression
	from := c.typeOfNode(expr)
	b.Storage = c.storageOf(expr)
	b.Conversion = &Conversion{Kind: ConversionIdentity, From: from, To: from}
	if from.Kind == TypeError {
		b.Mode, r.Valid = ArgumentInvalid, false
		return
	}
	if from.Kind == TypeUnknown {
		b.Mode, r.Deferred = ArgumentDeferred, true
		return
	}
	if dependency := c.calls[expr]; dependency != nil {
		r.Valid = r.Valid && dependency.Valid
		r.Deferred = r.Deferred || dependency.Deferred
	}
	if from.Kind == TypeVoid || from.Kind == TypeProcedure || from.Kind == TypeModule {
		b.Mode = ArgumentInvalid
		c.callError(r, DiagnosticArgumentType, expr, "As Any requires a value or storage argument")
		return
	}
	if b.Parameter.IsAnyArray() != (from.Kind == TypeArray) {
		b.Mode = ArgumentInvalid
		c.callError(r, DiagnosticArgumentType, expr, "An As Any array requires an array declaration and argument; pass an element for a raw buffer")
		return
	}
	if from.Kind == TypeArray && (!b.Parameter.IsByRef() || b.ExternalByVal) {
		b.Mode = ArgumentInvalid
		c.callError(r, DiagnosticArgumentType, expr, "An As Any array must be passed ByRef")
		return
	}
	if from.Kind == TypeStructure && (!b.Parameter.IsByRef() || b.ExternalByVal) {
		b.Mode = ArgumentInvalid
		c.callError(r, DiagnosticArgumentType, expr, "An As Any user-defined type argument must be passed ByRef")
		return
	}
	b.Mode = ArgumentValue
	if b.Parameter.IsByRef() && !b.ExternalByVal {
		b.Mode = ArgumentTemporary
		if !b.ForcedValue && b.Storage != nil && b.Storage.Variable() {
			b.Mode = ArgumentReference
		}
	} else if b.ForcedValue && from.Kind == TypeString {
		// VB6 copies the ANSI buffer back to parenthesized String variables
		// in both declared and call-site ByVal mode.
		if storage := c.storageOf(ast.SkipParentheses(expr)); storage.Addressable && storage.Type.Kind == TypeString {
			b.StringCopyBack = storage
		}
	}
}
