package checker

import "sihlfall.ch/vambas-vai/ast"

// VarPtr and imported untyped pointers observe native storage, including
// records and objects, without a Variant view or default-member invocation.
func (c *Checker) bindPointerArgument(r *CallResolution, b *ArgumentBinding, name string) {
	expr := b.Expression
	b.ForcedValue = b.ForcedValue || expr.Kind == ast.KindParenthesizedExpression
	from := c.typeOfNode(expr)
	b.Storage = c.storageOf(expr)
	b.Conversion = &Conversion{Kind: ConversionIdentity, From: from, To: from}
	if dependency := c.calls[expr]; dependency != nil {
		r.Valid = r.Valid && dependency.Valid
		r.Deferred = r.Deferred || dependency.Deferred
	}
	if from.Kind == TypeError {
		b.Mode, r.Valid = ArgumentInvalid, false
		return
	}
	if from.Kind == TypeUnknown {
		b.Mode, r.Deferred = ArgumentDeferred, true
		return
	}
	if from.Kind == TypeVoid || from.Kind == TypeProcedure || from.Kind == TypeModule || expr.Kind == ast.KindPrefixUnaryExpression && expr.AsPrefixUnaryExpression().Operator == ast.KindBYVAL {
		b.Mode = ArgumentInvalid
		c.callError(r, DiagnosticArgumentType, expr, name+" requires a value or storage argument")
		return
	}
	b.Mode = ArgumentTemporary
	if !b.ForcedValue && b.Storage.Variable() {
		b.Mode = ArgumentReference
	}
}
