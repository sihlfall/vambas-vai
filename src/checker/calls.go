package checker

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/stdlib"
)

func callKind(sig *Signature) CallKind {
	switch sig.Declaration.Kind {
	case ast.KindGetAccessor:
		return CallPropertyGet
	case ast.KindLetAccessor:
		return CallPropertyLet
	case ast.KindSetAccessor:
		return CallPropertySet
	default:
		return CallProcedure
	}
}

func (c *Checker) invocation(site, target, receiver *ast.Node, sig *Signature, args []*ast.Node, rhs *ast.Node, defaultMember *ast.Symbol) *CallResolution {
	if old := c.calls[site]; old != nil {
		return old
	}
	r := &CallResolution{Kind: callKind(sig), Node: site, Target: target, Receiver: receiver,
		Signature: sig, DefaultMember: defaultMember, ResultType: sig.ReturnType, Valid: true}
	c.calls[site], c.resolved[site] = r, sig
	if file := c.owners[sig.Declaration]; file != nil && file.ImportedCOM && c.imported != nil {
		if problem := c.imported.ImportedResultError(sig.Declaration); problem != "" {
			c.callError(r, DiagnosticUnknownType, site, problem)
			r.ResultType = c.intrinsic[TypeError]
			return r
		}
	}
	position := c.prepareLibraryCall(r, args)
	if site.Kind == ast.KindPropertyAccessExpression {
		r.WithTarget = site.AsPropertyAccessExpression().WithTarget
	}
	if target.Kind == ast.KindPropertyAccessExpression {
		access := target.AsPropertyAccessExpression()
		r.WithTarget = access.WithTarget
		if access.ImplicitMe && sig.Declaration.Flags&ast.NodeFlagsDesignerChildGetter != 0 {
			r.Receiver, r.WithTarget = nil, nil
		}
	}
	if sig.Declaration.Kind != ast.KindEventDeclaration && !controlArrayAccessor(sig.Declaration) && !ast.CallableAccessible(sig.Declaration, site, c.owners[site]) {
		r.Valid = false
		if !c.hasBoundStorageError(site) {
			message := "The selected accessor or procedure is private"
			if ast.CallableModifiers(sig.Declaration)&ast.ModifierPrivate == 0 {
				message = "The selected accessor or procedure is internal to its library"
			}
			c.report(DiagnosticMember, site, message)
		}
	}
	parameters := sig.Parameters
	setter := r.Kind == CallPropertyLet || r.Kind == CallPropertySet
	count := len(parameters)
	if setter && count != 0 {
		count-- // The RHS supplies the value parameter, never an index argument.
		r.ResultType = parameters[count].Type
	}
	paramArray := -1
	if count != 0 && parameters[count-1].Modifiers&ast.ParameterParamArray != 0 {
		paramArray, r.ParamArray = count-1, parameters[count-1]
	}
	used := make([]bool, count)
	names := make(map[string]int)
	for i, p := range parameters[:count] {
		names[ast.SymbolNameKey(p.Name)] = i
	}
	packed := 0
	implicitParentheses := implicitParentheses(site)
	if implicitParentheses && (len(args) > 1 || len(args) == 1 && (args[0].Kind == ast.KindNamedArgument || args[0].Kind == ast.KindOmittedExpression)) {
		c.callError(r, DiagnosticInvalidArgument, site, "Implicit procedure calls cannot enclose an argument list in parentheses")
	}
	for sourceIndex, arg := range args {
		binding := &ArgumentBinding{Argument: arg, Expression: arg, ParameterIndex: -1, SourceIndex: sourceIndex, ParamArrayIndex: -1}
		binding.ForcedValue = implicitParentheses && len(args) == 1
		if site.Kind == ast.KindPropertyAccessExpression && site.AsPropertyAccessExpression().OperatorToken.Kind == ast.KindEXCLAMATIONPOINT && arg == site.AsPropertyAccessExpression().Name {
			text := arg.AsIdentifier().Text
			binding.StringValue = &text
		}
		r.Arguments = append(r.Arguments, binding)
		index := position
		if arg.Kind == ast.KindNamedArgument {
			named := arg.AsNamedArgument()
			binding.Expression = named.Expression
			var ok bool
			index, ok = names[ast.SymbolNameKey(named.Name.AsIdentifier().Text)]
			if !ok {
				c.callError(r, DiagnosticUnknownArgument, named.Name, "No parameter has this name")
				binding.Mode = ArgumentInvalid
				continue
			}
			c.symbols[named.Name], c.types[named.Name] = parameters[index].Symbol, parameters[index].Type
			if paramArray >= 0 {
				c.callError(r, DiagnosticInvalidArgument, named.Name, "Calls to a ParamArray procedure must use positional arguments")
			}
		} else {
			position++
			if paramArray >= 0 && index >= paramArray {
				index = paramArray
			}
		}
		if index >= count {
			binding.Mode = ArgumentInvalid
			c.callError(r, DiagnosticArgumentCount, arg, "Too many arguments")
			continue
		}
		binding.Parameter, binding.ParameterIndex = parameters[index], index
		if index == paramArray {
			binding.ParamArrayIndex, packed = packed, packed+1
		} else if used[index] {
			binding.Mode = ArgumentInvalid
			c.callError(r, DiagnosticDuplicateArgument, arg, "More than one argument supplies this parameter")
			continue
		} else {
			used[index] = true
		}
		if binding.Expression.Kind == ast.KindOmittedExpression {
			if index == paramArray {
				binding.Mode = ArgumentMissing
			} else if parameters[index].Modifiers&ast.ParameterOptional != 0 {
				c.defaultArgument(binding)
			} else {
				binding.Mode = ArgumentInvalid
				c.callError(r, DiagnosticArgumentCount, arg, "A required argument cannot be omitted")
			}
			continue
		}
		c.bindArgument(r, binding, false)
	}
	for i, p := range parameters[:count] {
		if used[i] || i == paramArray {
			continue
		}
		binding := &ArgumentBinding{Parameter: p, ParameterIndex: i, SourceIndex: -1, ParamArrayIndex: -1}
		r.Arguments = append(r.Arguments, binding)
		if p.Modifiers&ast.ParameterOptional == 0 {
			binding.Mode = ArgumentInvalid
			c.callError(r, DiagnosticArgumentCount, site, fmt.Sprintf("Argument for %q is required", p.Name))
		} else {
			c.defaultArgument(binding)
		}
	}
	if setter && len(parameters) != 0 && rhs != nil {
		binding := &ArgumentBinding{Argument: rhs, Expression: rhs, Parameter: parameters[count], ParameterIndex: count, SourceIndex: -1, ParamArrayIndex: -1}
		r.Arguments = append(r.Arguments, binding)
		// A setter's RHS is assigned to its value parameter, not aliased to it.
		c.bindArgument(r, binding, true)
	}
	c.finishLibraryCall(r)
	return r
}

// implicitParentheses reports whether site is a call such as F (x), where the
// parentheses belong to the argument.
func implicitParentheses(site *ast.Node) bool {
	return site.Kind == ast.KindCallExpression && site.AsCallExpression().HasParentheses && site.Parent != nil &&
		site.Parent.Kind == ast.KindCallStatement && site.Parent.AsCallStatement().CallKeyword == nil
}

func (c *Checker) callError(r *CallResolution, code DiagnosticCode, node *ast.Node, message string) {
	r.Valid = false
	if !c.boundErrors[node] {
		c.report(code, node, message)
	}
}

func (c *Checker) defaultArgument(b *ArgumentBinding) {
	b.Default, b.Mode = b.Parameter.Default, ArgumentDefault
	if b.Default == nil && b.Parameter.Type.Kind == TypeVariant {
		b.Mode = ArgumentMissing
	}
	if b.Default != nil {
		from, to := c.typeOfNode(b.Default), b.Parameter.Type
		b.Conversion = &Conversion{Kind: c.conversionKind(b.Default, from, to, object(to.Kind)), From: from, To: to}
	}
}

func (c *Checker) bindArgument(r *CallResolution, b *ArgumentBinding, valueParameter bool) {
	expr := b.Expression
	forced := b.ForcedValue
	declare := r.Signature.Declaration.Kind == ast.KindDeclareDeclaration
	if symbol := r.Signature.Declaration.Symbol; symbol != nil && symbol.Library == stdlib.VarPtr {
		c.bindPointerArgument(r, b, "VarPtr")
		return
	}
	if declare && b.Parameter.IsAny() {
		c.bindAnyArgument(r, b)
		return
	}
	pointer, vtable := false, false
	if c.imported != nil {
		pointer, vtable = c.imported.ImportedPointerParameter(r.Signature.Declaration, b.ParameterIndex)
	}
	if expr.Kind == ast.KindPrefixUnaryExpression && expr.AsPrefixUnaryExpression().Operator == ast.KindBYVAL {
		// Call-site ByVal is external-procedure syntax. Internal calls must not
		// silently reinterpret it as an ordinary value argument.
		forced, expr = true, expr.AsPrefixUnaryExpression().Operand
		if !declare && !pointer {
			c.callError(r, DiagnosticInvalidArgument, b.Expression, "Call-site ByVal requires an external procedure")
		} else {
			b.ExternalByVal, b.Expression = true, expr
		}
	}
	if pointer && vtable && !valueParameter {
		// VB6 passes storage to a native COM void* unless the caller explicitly
		// passes an address. ByVal String uses its Unicode buffer; ByVal Object
		// still uses the object cell (llvm/audits/vbccr/2026-12-23-vb6-ole-opaque-pointers).
		from := c.typeOfNode(expr)
		if !b.ExternalByVal || from.Kind == TypeString || object(from.Kind) {
			c.bindPointerArgument(r, b, "An imported pointer parameter")
			return
		}
	}
	parenthesized := !b.ExternalByVal && (forced || expr.Kind == ast.KindParenthesizedExpression)
	b.ForcedValue = forced || expr.Kind == ast.KindParenthesizedExpression
	byref := b.Parameter.IsByRef() && !b.ExternalByVal || b.ParamArrayIndex >= 0
	from, to := c.intrinsic[TypeString], b.Parameter.Type
	if b.StringValue != nil {
		from = c.intrinsic[TypeString]
	} else {
		from = c.typeOfNode(expr)
	}
	if expr.Kind == ast.KindPrefixUnaryExpression && expr.AsPrefixUnaryExpression().Operator == ast.KindADDRESSOF && from.Kind != TypeError && to.Kind != TypeError && to.Kind != TypeUnknown && to.Kind != TypeLongPtr && !(to.Kind == TypeLong && c.pointerBits(expr) == 32) {
		b.Mode = ArgumentInvalid
		message := "AddressOf arguments require a LongPtr parameter in the 64-bit profile"
		if c.pointerBits(expr) == 32 {
			message = "AddressOf arguments require a Long or LongPtr parameter in the 32-bit profile"
		}
		c.callError(r, DiagnosticArgumentType, expr, message)
		return
	}
	if b.ParamArrayIndex >= 0 {
		to = c.intrinsic[TypeVariant]
	}
	if parenthesized && !valueParameter && b.StringValue == nil && c.takesArgumentDefault(r, b, from, to) {
		if message := c.parenthesizedObjectError(from, to); message != "" {
			b.Mode = ArgumentInvalid
			c.callError(r, DiagnosticArgumentType, b.Argument, message)
			return
		}
		from = c.argumentDefault(expr)
	}
	if parenthesized && expr.Kind == ast.KindNOTHING { // F (Nothing)
		b.Mode = ArgumentInvalid
		c.callError(r, DiagnosticArgumentType, b.Argument, parenthesizedNothingMessage)
		return
	}
	// A Variant Property Let value parameter receives objects like an
	// ordinary Variant argument. See the VB6 property Let audit.
	set := object(to.Kind) || to.Kind == TypeVariant && object(from.Kind)
	b.Conversion = &Conversion{Kind: c.conversionKind(expr, from, to, set), From: from, To: to}
	if b.StringValue == nil {
		b.Storage = c.storageOf(expr)
	} else {
		b.Storage = &Storage{Node: expr, Kind: StorageValue, Type: from}
	}
	// Parentheses and explicit ByVal retain an addressable String's copyback
	// destination when the DLL receives an ANSI buffer by value.
	if declare && !byref && to.Kind == TypeString && b.ForcedValue && b.StringValue == nil {
		if s := c.storageOf(ast.SkipParentheses(expr)); s.Addressable && s.Type.Kind == TypeString {
			b.StringCopyBack = s
		}
	}
	if dependency := c.calls[expr]; dependency != nil {
		r.Valid = r.Valid && dependency.Valid
		r.Deferred = r.Deferred || dependency.Deferred
	}
	if from.Kind == TypeClass && !object(to.Kind) && to.Kind != TypeVariant && to.Kind != TypeArray {
		from = c.simpleType(expr)
		b.Storage = &Storage{Node: expr, Kind: StorageValue, Type: from}
		b.Conversion = &Conversion{Kind: c.conversionKind(expr, from, to, false), From: from, To: to}
	}
	if from.Kind == TypeError || to.Kind == TypeError {
		b.Mode, r.Valid = ArgumentInvalid, false
		return
	}
	if from.Kind == TypeUnknown || to.Kind == TypeUnknown {
		b.Mode, r.Deferred = ArgumentDeferred, true
		return
	}
	// Reject this before ByRef binding can replace the conversion with an alias.
	if to.Kind == TypeVariant && fixedStringArray(from) {
		if boundsIntrinsic(r) {
			// Bounds intrinsics inspect native arrays without Variant coercion.
			b.Conversion.Kind = ConversionIdentity
		} else {
			b.Mode = ArgumentInvalid
			c.callError(r, DiagnosticArgumentType, b.Argument, fixedStringArrayVariantMessage)
			return
		}
	}
	if to.Kind == TypeArray && !byref {
		b.Mode = ArgumentInvalid
		c.callError(r, DiagnosticByRefType, b.Argument, "A declared array parameter must be ByRef")
		return
	}
	lengthRecord := from.Kind == TypeStructure && r.Signature.Declaration.Symbol != nil && (r.Signature.Declaration.Symbol.Library == stdlib.Len || r.Signature.Declaration.Symbol.Library == stdlib.LenB)
	if to.Kind == TypeStructure && !byref {
		b.Mode = ArgumentInvalid
		c.callError(r, DiagnosticArgumentType, b.Argument, "A user-defined type requires a matching ByRef parameter")
		return
	}
	if lengthRecord {
		b.Mode, b.Conversion.Kind = ArgumentTemporary, ConversionIdentity
		return
	}
	// A Variant ByRef actual for a record formal is a ByRef mismatch below,
	// not a coercion. Bounds intrinsics inspect native arrays directly.
	variantView := from.Kind == TypeVariant && !valueParameter && byref && !forced && b.Storage.Variable() && b.StringValue == nil
	if recordVariantCoercion(from, to) && !variantView {
		if from.Kind != TypeArray || !boundsIntrinsic(r) {
			b.Mode = ArgumentInvalid
			c.callError(r, DiagnosticArgumentType, b.Argument, recordVariantMessage)
			return
		}
		b.Conversion.Kind = ConversionIdentity
	}
	if !valueParameter && byref && !forced && b.Storage.Variable() && b.StringValue == nil {
		switch {
		case from.Kind == TypeString && from.StringLength != 0 && (to.Kind == TypeString || to.Kind == TypeVariant) &&
			r.Signature.Declaration.Kind != ast.KindDeclareDeclaration &&
			(r.Signature.Declaration.Symbol == nil || r.Signature.Declaration.Symbol.Library == stdlib.None):
			// Both String and Variant formals (including ParamArray elements) view
			// an independent dynamic String, copied back only on normal return.
			b.Mode, b.Conversion.Kind = ArgumentCopyBack, ConversionIdentity
			b.CopyBack = &Conversion{Kind: ConversionIdentity, From: to, To: from}
			b.PreserveStorageType = to.Kind == TypeVariant
		case from.Kind == TypeClass && to.Kind == TypeVariant &&
			r.Signature.Declaration.Kind != ast.KindDeclareDeclaration &&
			(r.Signature.Declaration.Symbol == nil || r.Signature.Declaration.Symbol.Library == stdlib.None ||
				r.Signature.Declaration.Symbol.Library == stdlib.CallByName):
			// VBA passes nominal object storage as VT_BYREF|VT_DISPATCH over an
			// Object temporary, copied back only on normal return. The probe
			// byref-variant-element/2026-12-19-vb6-excel shows a checked Set
			// for a scalar variable and an unchecked store for an array element.
			// CallByName's ParamArray is the one library formal that is written.
			b.Mode, b.Conversion.Kind = ArgumentCopyBack, ConversionIdentity
			b.CopyBack = &Conversion{Kind: ConversionSet, From: c.intrinsic[TypeObject], To: from}
			b.PreserveStorageType = true
		case to.Kind == TypeVariant:
			b.Mode, b.PreserveStorageType = ArgumentReference, from.Kind != TypeVariant
			b.Conversion.Kind = ConversionIdentity
		case sameType(from, to):
			b.Mode = ArgumentReference
			b.Conversion.Kind = ConversionIdentity
		case object(from.Kind) && object(to.Kind):
			b.Mode = ArgumentCopyBack
			b.CopyBack = &Conversion{Kind: ConversionSet, From: to, To: from}
		case from.Kind == TypeVariant && object(to.Kind):
			b.Mode = ArgumentInvalid
			c.callError(r, DiagnosticByRefType, b.Argument, "An object ByRef parameter requires object storage; assign the argument to an Object variable first")
		default:
			b.Mode = ArgumentInvalid
			c.callError(r, DiagnosticByRefType, b.Argument, "ByRef argument storage has a different declared type; parenthesize it to allow coercion")
		}
		return
	}
	if to.Kind == TypeArray || from.Kind == TypeArray && to.Kind != TypeVariant && !(to.Kind == TypeString && from.ElementType.Kind == TypeByte) {
		if sameType(from, to) {
			b.Mode = ArgumentTemporary
			return
		}
		b.Mode = ArgumentInvalid
		c.callError(r, DiagnosticArgumentType, b.Argument, "An array parameter requires compatible array storage")
		return
	}
	if b.Conversion.Kind == ConversionInvalid {
		b.Mode = ArgumentInvalid
		c.callError(r, DiagnosticArgumentType, b.Argument, "Argument cannot be converted to the parameter type")
		return
	}
	if b.Conversion.Kind == ConversionDeferred && from.Kind != TypeObject {
		b.Mode, r.Deferred = ArgumentDeferred, true
		return
	}
	b.Mode = ArgumentValue
	if byref {
		b.Mode = ArgumentTemporary
	}
}

func boundsIntrinsic(r *CallResolution) bool {
	symbol := r.Signature.Declaration.Symbol
	return symbol != nil && (symbol.Library == stdlib.LBound || symbol.Library == stdlib.UBound)
}

func sameType(a, b *Type) bool {
	if a.Kind != b.Kind {
		return false
	}
	if a.Kind == TypeClass || a.Kind == TypeStructure {
		return a.Symbol == b.Symbol
	}
	if a.Kind == TypeArray {
		return a.ElementType.StringLength == b.ElementType.StringLength && sameType(a.ElementType, b.ElementType) && (a.Rank == 0 || b.Rank == 0 || a.Rank == b.Rank)
	}
	return true
}

func (c *Checker) indexCall(node, target *ast.Node, t *Type, args []*ast.Node) *Type {
	r := &CallResolution{Kind: CallArrayIndex, Node: node, Target: target, Receiver: target, ResultType: t.ElementType, Valid: true}
	if target.Kind == ast.KindPropertyAccessExpression {
		r.WithTarget = target.AsPropertyAccessExpression().WithTarget
	}
	c.calls[node] = r
	if len(args) == 0 {
		// a() denotes the whole array, not an element at zero indices.
		r.Kind = CallArrayReference
		r.ResultType = t
		return t
	}
	if t.Rank != 0 && len(args) != t.Rank {
		c.callError(r, DiagnosticArgumentCount, node, "The number of indices does not match the array rank")
	}
	for i, arg := range args {
		binding := &ArgumentBinding{Argument: arg, Expression: arg, ParameterIndex: -1, SourceIndex: i, ParamArrayIndex: -1, Mode: ArgumentValue}
		r.Arguments = append(r.Arguments, binding)
		if arg.Kind == ast.KindNamedArgument || arg.Kind == ast.KindOmittedExpression {
			binding.Mode = ArgumentInvalid
			c.callError(r, DiagnosticInvalidArgument, arg, "Array indices must be positional and cannot be omitted")
			continue
		}
		from, to := c.simpleType(arg), c.intrinsic[TypeLong]
		kind := conversionKind(from, to, false)
		binding.Conversion = &Conversion{Kind: kind, From: from, To: to}
		if kind == ConversionInvalid {
			binding.Mode, r.Valid = ArgumentInvalid, false
			if from.Kind != TypeError {
				c.callError(r, DiagnosticArgumentType, arg, "Array index must be convertible to Long")
			}
		} else if kind == ConversionDeferred && from.Kind != TypeObject {
			binding.Mode, r.Deferred = ArgumentDeferred, true
		}
	}
	return r.ResultType
}
