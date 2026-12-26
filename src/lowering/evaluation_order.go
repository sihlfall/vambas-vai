package lowering

import (
	"cmp"
	"math"
	"slices"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

// The evaluation order follows VB6 P-code, which is also the order of VBA:
// llvm/audits/object-values/2026-12-24-vb6-wine-assignment-targets.
//
//   - The arguments of a call precede its receiver, o.F(1).G(2) included.
//   - An assignment starts with the right-hand side. It follows the arguments
//     if the target has two or more of them or is late-bound.
//   - The indices of F()(i) = x precede the right-hand side, and F follows it.
//   - Named arguments follow the parameters, unless the call is late-bound.
//   - The calls in all arguments but the last one come first. The arguments
//     follow from right to left, so that f(n, Change()) passes the new n.
//   - Floating-point operators start with the right operand, or with the only
//     operand that contains a call.
//   - Operators read a Variant variable after the other operand.

// runsCode reports whether the evaluation of n can run code of the program or
// of another component. Without such code, the order is not observable.
func (b *procedureBuilder) runsCode(n *ast.Node) bool {
	if n == nil {
		return false
	}
	if n.Kind == ast.KindNewExpression || len(b.checker.GetValueResolutions(n)) != 0 {
		return true
	}
	if _, ok := b.checker.GetArgumentDefault(n); ok {
		return true
	}
	if r := b.checker.GetCallResolution(n); r != nil && r.Kind != checker.CallArrayIndex && r.Kind != checker.CallArrayReference {
		if r.Signature == nil || r.Signature.Declaration == nil || r.Signature.Declaration.Symbol == nil {
			return true
		}
		library := r.Signature.Declaration.Symbol.Library
		if library == stdlib.None || library == stdlib.CallByName {
			return true
		}
		if slices.ContainsFunc(r.Arguments, func(arg *checker.ArgumentBinding) bool { return b.mayHoldObject(arg.Expression) }) {
			return true
		}
	}
	// An operator reads the default members of its operands.
	if n.Kind == ast.KindPrefixUnaryExpression && b.mayHoldObject(n.AsPrefixUnaryExpression().Operand) {
		return true
	}
	if n.Kind == ast.KindBinaryExpression {
		e := n.AsBinaryExpression()
		if e.OperatorToken.Kind != ast.KindIS && (b.mayHoldObject(e.Left) || b.mayHoldObject(e.Right)) {
			return true
		}
	}
	return n.ForEachChild(b.runsCode)
}

// codeAround reports whether the statement of n can run code outside n.
func (b *procedureBuilder) codeAround(n *ast.Node) bool {
	for parent := n.Parent; parent != nil; n, parent = parent, parent.Parent {
		switch parent.Kind {
		case ast.KindBinaryExpression, ast.KindPrefixUnaryExpression, ast.KindParenthesizedExpression, ast.KindCallExpression,
			ast.KindNamedArgument, ast.KindPropertyAccessExpression, ast.KindLetStatement, ast.KindSetStatement, ast.KindCallStatement:
		default:
			return false
		}
		if parent.ForEachChild(func(child *ast.Node) bool { return child != n && b.runsCode(child) }) {
			return true
		}
	}
	return false
}

func (b *procedureBuilder) mayHoldObject(n *ast.Node) bool {
	if n == nil {
		return false
	}
	kind := b.checker.GetTypeAtLocation(n).Kind
	return kind == checker.TypeVariant || kind == checker.TypeObject || kind == checker.TypeClass
}

// evaluateIndices evaluates the calls in the indices of the target F()(i) ahead
// of the assigned value. Other targets are evaluated after it.
func (b *procedureBuilder) evaluateIndices(target *checker.CallResolution, value *ast.Node) {
	if target == nil || target.Kind != checker.CallArrayIndex || !b.runsCode(value) {
		return
	}
	if target.Prefix == nil {
		call := b.checker.GetCallResolution(ast.SkipParentheses(target.Target))
		if call == nil || call.Kind != checker.CallProcedure && call.Kind != checker.CallPropertyGet {
			return
		}
	}
	for _, arg := range target.Arguments {
		b.evaluateCalls(arg)
	}
}

func (b *procedureBuilder) argumentsRunCode(r *checker.CallResolution) bool {
	return slices.ContainsFunc(r.Arguments, func(arg *checker.ArgumentBinding) bool {
		return b.runsCode(arg.Expression)
	})
}

// receiverLast reports whether the receiver of r must be evaluated after the
// arguments. Otherwise both orders are the same.
func (b *procedureBuilder) receiverLast(r *checker.CallResolution) bool {
	return len(r.Arguments) != 0 && (r.Prefix != nil || b.runsCode(r.Receiver) || b.argumentsRunCode(r))
}

// argumentOrder returns the indices of the arguments of r in the order of their
// evaluation.
func argumentOrder(r *checker.CallResolution) []int {
	order := make([]int, len(r.Arguments))
	named := false
	for i, arg := range r.Arguments {
		order[i] = i
		named = named || arg.Argument != nil && arg.Argument.Kind == ast.KindNamedArgument
	}
	if named && r.ParamArray == nil {
		slices.SortStableFunc(order, func(i, j int) int {
			return cmp.Compare(r.Arguments[i].ParameterIndex, r.Arguments[j].ParameterIndex)
		})
	}
	return order
}

// argumentCalls returns the calls in n in the order of their evaluation, without
// the calls in their own arguments. Conversions and tests that VB6 compiles in
// place, such as CLng and Len, are no calls.
func (b *procedureBuilder) argumentCalls(n *ast.Node) []*ast.Node {
	if n == nil {
		return nil
	}
	if r, ok := b.checker.GetArgumentDefault(n); r != nil || ok && b.objectOperand(n) || len(b.checker.GetValueResolutions(n)) != 0 || n.Kind == ast.KindNewExpression {
		return []*ast.Node{n}
	}
	if r := b.checker.GetCallResolution(n); r != nil {
		inPlace := r.Kind == checker.CallArrayIndex && r.Prefix == nil && len(b.argumentCalls(r.Target)) == 0
		if r.Signature != nil && r.Signature.Declaration != nil && r.Signature.Declaration.Symbol != nil {
			inPlace = inPlace || inPlaceFunction(r.Signature.Declaration.Symbol.Library)
		}
		if !inPlace {
			return []*ast.Node{n}
		}
		var calls []*ast.Node
		for _, arg := range r.Arguments {
			if r.Kind != checker.CallArrayIndex && arg.Expression != nil && b.objectOperand(arg.Expression) {
				return []*ast.Node{n}
			}
			calls = append(calls, b.argumentCalls(arg.Expression)...)
		}
		return calls
	}
	switch n.Kind {
	case ast.KindPropertyAccessExpression:
		if b.fieldOfObject(n) {
			return []*ast.Node{n}
		}
		if symbol := b.checker.GetSymbolAtLocation(n); symbol != nil {
			if _, ok := errorField(symbol.Library); ok {
				return []*ast.Node{n}
			}
		}
		return b.argumentCalls(n.AsPropertyAccessExpression().Expression)
	case ast.KindBinaryExpression:
		e := n.AsBinaryExpression()
		left, right := b.argumentCalls(e.Left), b.argumentCalls(e.Right)
		if b.rightOperandFirst(e) {
			return append(right, left...)
		}
		return append(left, right...)
	}
	var calls []*ast.Node
	n.ForEachChild(func(child *ast.Node) bool {
		calls = append(calls, b.argumentCalls(child)...)
		return false
	})
	return calls
}

func (b *procedureBuilder) objectOperand(n *ast.Node) bool {
	kind := b.checker.GetTypeAtLocation(ast.SkipParentheses(n)).Kind
	return kind == checker.TypeObject || kind == checker.TypeClass
}

// readsDefault reports whether arg passes the default value of an object
// variable. A Variant that holds an object is converted with the argument.
func (b *procedureBuilder) readsDefault(arg *checker.ArgumentBinding) bool {
	return arg.Expression != nil && arg.Conversion != nil && arg.Conversion.Kind == checker.ConversionLet &&
		b.objectOperand(arg.Expression) && arg.Conversion.To.Kind != checker.TypeVariant
}

func inPlaceFunction(id stdlib.MemberID) bool {
	switch id {
	case stdlib.CBool, stdlib.CByte, stdlib.CInt, stdlib.CLng, stdlib.CLngLng, stdlib.CLngPtr, stdlib.CSng,
		stdlib.CDbl, stdlib.CCur, stdlib.CDate, stdlib.CStr, stdlib.CVar, stdlib.CVErr,
		stdlib.Abs, stdlib.Fix, stdlib.Int, stdlib.Sgn, stdlib.Len, stdlib.LenB,
		stdlib.LBound, stdlib.UBound, stdlib.InStr, stdlib.StrComp:
		return true
	}
	return false
}

// evaluateCalls evaluates the calls in the argument arg ahead of the rest.
func (b *procedureBuilder) evaluateCalls(arg *checker.ArgumentBinding) {
	if b.readsDefault(arg) && len(b.argumentCalls(arg.Expression)) == 0 {
		b.evaluateDefault(arg)
		return
	}
	for _, n := range b.argumentCalls(arg.Expression) {
		if n == arg.Expression {
			if arg.Mode == checker.ArgumentReference || arg.Mode == checker.ArgumentCopyBack {
				return // Storage in an object.
			}
			if arg.Mode == checker.ArgumentTemporary && !arg.ForcedValue && b.variantElement(arg.Storage) {
				setEarly(&b.earlyReferences, n, b.reference(n, arg.Storage))
				return
			}
		}
		setEarly(&b.earlyValues, n, b.valueExpression(n))
	}
}

func (b *procedureBuilder) evaluateDefault(arg *checker.ArgumentBinding) {
	value := b.coerce(arg.Expression, b.valueExpression(arg.Expression), ir.Type{Scalar: ir.Variant})
	setEarly(&b.earlyValues, arg.Expression, b.objectValue(arg.Expression, value, 1))
}

func setEarly(values *map[*ast.Node]ir.ValueID, n *ast.Node, value ir.ValueID) {
	if *values == nil {
		*values = make(map[*ast.Node]ir.ValueID)
	}
	(*values)[n] = value
}

// earlyValue returns the value of n if evaluateCalls has evaluated it.
func (b *procedureBuilder) earlyValue(n *ast.Node) (ir.ValueID, bool) {
	value, ok := b.earlyValues[n]
	delete(b.earlyValues, n)
	return value, ok
}

// variableArgument reports whether the time of the evaluation of arg matters:
// it is neither a constant nor a call nor the address of a variable.
func (b *procedureBuilder) variableArgument(arg *checker.ArgumentBinding) bool {
	n := arg.Expression
	if n == nil {
		return false
	}
	for n.Kind == ast.KindParenthesizedExpression {
		n = n.AsParenthesizedExpression().Inner
	}
	if calls := b.argumentCalls(n); len(calls) == 1 && calls[0] == n {
		return false
	}
	storage := b.checker.GetStorageAtLocation(n)
	if storage != nil && storage.Kind == checker.StorageVariable && arg.Mode == checker.ArgumentReference {
		return false
	}
	_, number := b.checker.GetNumericLiteralValue(n)
	return !number && n.Kind != ast.KindStringLiteral && !(n.Kind == ast.KindIdentifier && (storage == nil || storage.Kind == checker.StorageValue))
}

// failingConstant reports whether the conversion of the constant arg can raise
// an error, as "bad" and Null do for a number.
func (b *procedureBuilder) failingConstant(arg *checker.ArgumentBinding) bool {
	if arg.Conversion == nil || arg.Conversion.To.Kind == checker.TypeVariant {
		return false
	}
	from, to := arg.Conversion.From.Kind, arg.Conversion.To.Kind
	if value, ok := b.checker.GetNumericLiteralValue(ast.SkipParentheses(arg.Expression)); ok {
		switch to {
		case checker.TypeByte:
			return value > math.MaxUint8
		case checker.TypeInteger:
			return value > math.MaxInt16
		case checker.TypeLong:
			return value > math.MaxInt32
		}
		return false
	}
	return from == checker.TypeVariant || from == checker.TypeString && to != checker.TypeString
}

// mayFail reports whether the evaluation of arg can raise an error.
func (b *procedureBuilder) mayFail(arg *checker.ArgumentBinding) bool {
	if arg.Expression == nil {
		return false
	}
	if !b.variableArgument(arg) && len(b.argumentCalls(arg.Expression)) == 0 {
		return b.failingConstant(arg)
	}
	storage := b.checker.GetStorageAtLocation(arg.Expression)
	if storage == nil || storage.Kind != checker.StorageVariable || len(b.argumentCalls(arg.Expression)) != 0 {
		return true
	}
	return arg.Conversion != nil && arg.Conversion.Kind != checker.ConversionIdentity && arg.Conversion.Kind != checker.ConversionSet &&
		arg.Conversion.From.Kind != arg.Conversion.To.Kind && arg.Conversion.To.Kind != checker.TypeVariant
}

// orderMatters reports whether a program can notice the order of the
// arguments: one changes what another one reads, or two of them can fail.
func (b *procedureBuilder) orderMatters(r *checker.CallResolution, order []int) bool {
	variable, fail, calls := false, 0, 0
	for i, index := range order {
		arg := r.Arguments[index]
		if arg.Expression == nil {
			continue
		}
		isVariable := b.variableArgument(arg)
		runs := b.runsCode(arg.Expression)
		if runs && (variable || isVariable && i < len(order)-1) {
			return true
		}
		variable = variable || isVariable
		if b.mayFail(arg) {
			fail++
			if len(b.argumentCalls(arg.Expression)) != 0 && !isVariable {
				calls++
			}
		}
	}
	return fail > 1 && calls < fail
}

// callArguments evaluates the calls in the arguments of r and returns the
// indices of the arguments in the order of their evaluation. A ParamArray of a
// procedure in a standard module counts as one argument.
func (b *procedureBuilder) callArguments(r *checker.CallResolution, class bool) []int {
	order := argumentOrder(r)
	if !b.orderMatters(r, order) {
		return order
	}
	last := len(order) - 1
	for last > 0 && !class && r.Arguments[order[last]].ParamArrayIndex > 0 {
		last--
	}
	for _, i := range order[:last] {
		b.evaluateCalls(r.Arguments[i])
	}
	result := slices.Clone(order[last:])
	for i := last - 1; i >= 0; i-- {
		result = append(result, order[i])
	}
	return result
}

// evaluateLibraryCalls does the same for a built-in function, whose lowering
// decides on the order of the remaining evaluation.
func (b *procedureBuilder) evaluateLibraryCalls(r *checker.CallResolution) {
	library := r.Signature.Declaration.Symbol.Library
	if inPlaceFunction(library) || library == stdlib.CallByName || library == stdlib.DebugAssert {
		return
	}
	var order []int
	for i, arg := range r.Arguments {
		if arg.ParamArrayIndex >= 0 {
			break
		}
		order = append(order, i)
	}
	if len(order) != len(r.Arguments) || !b.orderMatters(r, order) {
		return
	}
	last := len(order) - 1
	for _, i := range order[:last] {
		// Functions such as Left$ take a String in VB6 and a Variant in the catalog.
		arg := r.Arguments[i]
		if arg.Expression != nil && b.objectOperand(arg.Expression) && strings.HasSuffix(r.Signature.Declaration.Symbol.Name, "$") {
			b.evaluateDefault(arg)
		} else {
			b.evaluateCalls(arg)
		}
	}
	arg := r.Arguments[last]
	if arg.Expression != nil && b.runsCode(arg.Expression) && arg.Mode != checker.ArgumentReference && arg.Mode != checker.ArgumentCopyBack {
		setEarly(&b.earlyValues, arg.Expression, b.valueExpression(arg.Expression))
	}
}

// libraryOrder returns the arguments of a built-in function in the order of
// their evaluation after evaluateLibraryCalls.
func (b *procedureBuilder) libraryOrder(r *checker.CallResolution) []*checker.ArgumentBinding {
	order := argumentOrder(r)
	if len(order) < 2 || inPlaceFunction(r.Signature.Declaration.Symbol.Library) || !b.orderMatters(r, order) {
		return r.Arguments
	}
	arguments := slices.Clone(r.Arguments)
	slices.Reverse(arguments)
	return arguments
}

// variantVariable returns the storage of n if it is a Variant variable whose
// evaluation runs no code.
func (b *procedureBuilder) variantVariable(n *ast.Node) *checker.Storage {
	s := b.checker.GetStorageAtLocation(n)
	if s == nil || !s.Addressable || s.Type.Kind != checker.TypeVariant || s.Kind == checker.StorageDynamic || len(b.argumentCalls(n)) != 0 {
		return nil
	}
	return s
}

// libraryArguments returns a call of a built-in function with its arguments in
// the order of their evaluation.
func libraryArguments(r *checker.CallResolution) *checker.CallResolution {
	if r == nil || r.Signature == nil || r.Signature.Declaration == nil || r.Signature.Declaration.Symbol == nil ||
		r.Signature.Declaration.Symbol.Library == stdlib.None {
		return r
	}
	ordered := *r
	ordered.Arguments = nil
	for _, i := range argumentOrder(r) {
		ordered.Arguments = append(ordered.Arguments, r.Arguments[i])
	}
	return &ordered
}

// setterArguments counts the written arguments of a property assignment
// without the assigned value.
func setterArguments(r *checker.CallResolution) int {
	n := 0
	for _, arg := range r.Arguments {
		if arg.SourceIndex >= 0 || arg.StringValue != nil {
			n++
		}
	}
	return n
}

func (b *procedureBuilder) rightOperandFirst(e *ast.BinaryExpression) bool {
	left, right := b.checker.GetTypeAtLocation(e.Left).Kind, b.checker.GetTypeAtLocation(e.Right).Kind
	return rightOperandFirst(e.OperatorToken.Kind, left, right) &&
		(len(b.argumentCalls(e.Right)) != 0 || len(b.argumentCalls(e.Left)) == 0)
}

// rightOperandFirst reports whether the operator evaluates its right operand
// before the left one: floating-point operands do, strings that become numbers
// included. Currency is no floating-point type, with exceptions.
func rightOperandFirst(operator ast.Kind, left, right checker.TypeKind) bool {
	if left == checker.TypeVariant || right == checker.TypeVariant ||
		left == checker.TypeObject || right == checker.TypeObject || left == checker.TypeClass || right == checker.TypeClass {
		return false
	}
	floating := func(t checker.TypeKind) bool {
		return t == checker.TypeSingle || t == checker.TypeDouble || t == checker.TypeDate
	}
	text := func(t checker.TypeKind) bool { return t == checker.TypeString }
	either := floating(left) || floating(right) || text(left) || text(right)
	currency := left == checker.TypeCurrency || right == checker.TypeCurrency
	switch operator {
	case ast.KindDIV, ast.KindPOW:
		return true
	case ast.KindMULT:
		if right == checker.TypeCurrency && (left == checker.TypeByte || left == checker.TypeInteger) {
			return true
		}
		return either
	case ast.KindPLUS, ast.KindMINUS:
		if currency {
			return left == checker.TypeDate || right == checker.TypeDate
		}
		return either && (operator == ast.KindMINUS || !text(left) || !text(right))
	case ast.KindEQ, ast.KindNEQ, ast.KindLT, ast.KindLEQ, ast.KindGT, ast.KindGEQ:
		if left == checker.TypeCurrency {
			return right == checker.TypeDate
		}
		if right == checker.TypeCurrency {
			return floating(left) || left == checker.TypeByte || left == checker.TypeInteger || left == checker.TypeLong
		}
		numeric := func(t checker.TypeKind) bool { return !text(t) && t != checker.TypeBoolean }
		return floating(left) || floating(right) || text(left) && numeric(right) || text(right) && numeric(left)
	}
	return false
}

// evaluateSetter returns the value that a property assignment passes.
func (b *procedureBuilder) evaluateSetter(r *checker.CallResolution) ir.ValueID {
	arg := r.Arguments[len(r.Arguments)-1]
	var value ir.ValueID
	if arg.Conversion != nil && arg.Conversion.Kind == checker.ConversionSet {
		value = b.objectExpression(arg.Expression)
	} else {
		value = b.expression(arg.Expression)
	}
	value = b.conversion(arg.Expression, value, arg.Conversion)
	if r.Kind == checker.CallPropertyLet && b.types[value] == (ir.Type{Scalar: ir.Variant}) {
		levels := b.checker.ParenthesisDefaults(arg.Expression)
		if b.fieldOfObject(r.Target) {
			levels++ // c.F = x, as in dynamicInvoke.
		}
		if levels != 0 {
			value = b.objectValue(arg.Expression, value, levels)
		}
	}
	if arg.Mode == checker.ArgumentTemporary {
		value = b.argumentTemporary(arg.Expression, value, "$setter.value")
	}
	return value
}
