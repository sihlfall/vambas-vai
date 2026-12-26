package checker

import (
	"math/big"
	"strconv"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/internal/vbaformat"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/stdlib"
)

func localeKind(t *Type) vbalocale.ValueKind {
	if t == nil {
		return vbalocale.OtherValue
	}
	switch t.Kind {
	case TypeString:
		return vbalocale.TextValue
	case TypeBoolean:
		return vbalocale.BooleanValue
	case TypeByte, TypeInteger, TypeLong, TypeLongLong, TypeLongPtr:
		return vbalocale.IntegerValue
	case TypeSingle, TypeDouble, TypeCurrency:
		return vbalocale.NumberValue
	case TypeDate:
		return vbalocale.DateValue
	case TypeVariant, TypeObject, TypeClass:
		return vbalocale.DynamicValue
	}
	return vbalocale.OtherValue
}

func conversionDependence(v *Conversion, tables []vbalocale.Table) vbalocale.Dependency {
	if v == nil || v.Kind == ConversionInvalid || v.Kind == ConversionSet {
		return vbalocale.Independent
	}
	return vbalocale.ConversionDependence(vbalocale.ConfiguredValue(localeKind(v.From), tables), vbalocale.ConfiguredValue(localeKind(v.To), tables))
}

// LocaleDependence reads completed semantic links. Compiler errors stay separate
// from editor hints, and callers can query an immutable checker concurrently.
func (c *Checker) LocaleDependence(node *ast.Node, tables []vbalocale.Table) vbalocale.Dependency {
	dependency := conversionDependence(c.conversions[node], tables)
	kind := func(n *ast.Node) vbalocale.ValueKind {
		if t := c.valueTypes[n]; t != nil {
			return localeKind(t)
		}
		return localeKind(c.GetTypeAtLocation(n))
	}
	value := func(n *ast.Node) vbalocale.ValueKind {
		return vbalocale.ConfiguredValue(kind(n), tables)
	}
	merge := func(d vbalocale.Dependency) { dependency = vbalocale.Merge(dependency, d) }
	if r := c.calls[node]; r != nil {
		if r.Kind == CallDynamic {
			merge(vbalocale.Possible)
		}
		if r.Signature != nil {
			args := make([]vbalocale.ValueKind, len(r.Signature.Parameters))
			for _, a := range r.Arguments {
				if a.ParameterIndex >= 0 && a.ParameterIndex < len(args) {
					args[a.ParameterIndex] = value(a.Expression)
				}
				merge(conversionDependence(a.Conversion, tables))
				merge(conversionDependence(a.CopyBack, tables))
			}
			if s := r.Signature.Declaration.Symbol; s != nil {
				merge(vbalocale.LibraryDependence(s.Library, args))
			}
		}
	}
	switch node.Kind {
	case ast.KindBinaryExpression:
		n := node.AsBinaryExpression()
		op := vbalocale.NumericOperator
		text := ast.SourceFileOf(node).OptionCompare == ast.CompareText
		switch n.OperatorToken.Kind {
		case ast.KindIS:
			return dependency
		case ast.KindAMPERSAND:
			op = vbalocale.ConcatOperator
		case ast.KindLIKE:
			op = vbalocale.ConcatOperator
			merge(vbalocale.TextComparisonDependence(text, vbalocale.TextValue, vbalocale.TextValue))
		case ast.KindPLUS:
			op = vbalocale.AddOperator
		case ast.KindEQ, ast.KindNEQ, ast.KindLT, ast.KindLEQ, ast.KindGT, ast.KindGEQ:
			op = vbalocale.CompareOperator
			merge(vbalocale.TextComparisonDependence(text, value(n.Left), value(n.Right)))
		}
		merge(vbalocale.BinaryDependence(op, value(n.Left), value(n.Right)))
	case ast.KindPrefixUnaryExpression:
		n := node.AsPrefixUnaryExpression()
		if n.Operator != ast.KindADDRESSOF && n.Operator != ast.KindBYVAL {
			merge(vbalocale.ConversionDependence(value(n.Operand), vbalocale.NumberValue))
		}
	case ast.KindDebugPrintStatement:
		for _, n := range node.AsDebugPrintStatement().Output.Nodes {
			merge(vbalocale.DisplayDependence(value(n)))
		}
	case ast.KindPrintStatement:
		for _, item := range node.AsFileStatement().PrintItems {
			if item.Kind == ast.KindNONE {
				// File Print keeps Boolean names universal, including custom locales.
				merge(vbalocale.DisplayDependence(kind(item.Value)))
			}
		}
	}
	return dependency
}

// LocaleMutationDeclare follows aliases as well as direct declarations, without
// confusing calls or ordinary user procedures with imported Windows functions.
func LocaleMutationDeclare(node *ast.Node) bool {
	if node.Kind != ast.KindDeclareDeclaration {
		return false
	}
	d := node.AsDeclareDeclaration()
	name := d.Name.AsIdentifier().Text
	if d.Alias != nil {
		name = d.Alias.AsStringLiteral().Text
	}
	switch strings.ToLower(name) {
	case "setlocaleinfo", "setlocaleinfoa", "setlocaleinfow", "setlocaleinfoex", "setthreadlocale":
		return true
	}
	return false
}

type localeConstant struct {
	kind    TypeKind
	text    string
	number  float64
	decimal *vbalocale.DecimalValue
}

// LocaleConstant returns the display of a pure conversion under the supplied fixed locale, or its VB
// error. It never evaluates calls with side effects or guesses dynamic values.
func (c *Checker) LocaleConstant(node *ast.Node, tables ...vbalocale.Table) (string, vbalocale.Error, bool) {
	table := vbalocale.ISOTable()
	if len(tables) != 0 {
		table = tables[0]
	}
	v, error, ok := c.localeConstant(node, 0, table)
	if !ok || error != 0 {
		return "", error, ok
	}
	if v.decimal != nil {
		return table.FormatFixed(*v.decimal), 0, true
	}
	switch v.kind {
	case TypeString:
		return strconv.Quote(v.text), 0, true
	case TypeDate:
		text, e := vbalocale.FormatDate(v.number)
		return "#" + text + "#", e, true
	case TypeBoolean:
		return table.FormatBoolean(int16(v.number)), 0, true
	}
	return strconv.FormatFloat(v.number, 'g', -1, 64), 0, true
}

// LocaleWeekConstant recognizes DatePart calls whose Date literal, interval and
// Long selectors can be evaluated without executing argument preparation.
func (c *Checker) LocaleWeekConstant(node *ast.Node, table vbalocale.Table) (int16, vbalocale.Error, bool) {
	return c.localeWeekConstant(node, 0, table)
}

func (c *Checker) localeWeekConstant(node *ast.Node, depth int, table vbalocale.Table) (int16, vbalocale.Error, bool) {
	r := c.calls[node]
	if depth > 64 || r == nil || !r.Valid || r.Signature == nil || r.ResultType.Kind != TypeInteger {
		return 0, 0, false
	}
	symbol := r.Signature.Declaration.Symbol
	if symbol == nil || symbol.Library != stdlib.DatePart {
		return 0, 0, false
	}
	var date float64
	var interval string
	selectors := [2]int32{1, 1}
	for _, a := range r.Arguments {
		if a.Mode == ArgumentDefault {
			continue
		}
		arg := ast.SkipParentheses(a.Expression)
		switch a.ParameterIndex {
		case 0:
			var ok bool
			interval, ok = c.constantStringValue(arg)
			if !ok || !(strings.EqualFold(interval, "w") || strings.EqualFold(interval, "ww")) {
				return 0, 0, false
			}
		case 1:
			var ok bool
			date, ok = c.GetDateLiteralValue(arg)
			if !ok {
				return 0, 0, false
			}
		case 2, 3:
			v, code, ok := c.localeConstant(arg, depth+1, table)
			if !ok || code != 0 {
				return 0, 0, false
			}
			switch v.kind {
			case TypeBoolean, TypeByte, TypeInteger, TypeLong:
				n, ok := constantLong(v.number)
				if !ok {
					return 0, 0, false
				}
				selectors[a.ParameterIndex-2] = n
			default:
				return 0, 0, false
			}
		}
	}
	n, e := table.WeekPart(date, selectors[0], selectors[1], len(interval) == 1, c.FormattingDialect() == vbaformat.Vb6)
	return n, e, true
}

func (c *Checker) localeConstant(node *ast.Node, depth int, table vbalocale.Table) (localeConstant, vbalocale.Error, bool) {
	none := localeConstant{}
	if node == nil || depth > 64 {
		return none, 0, false
	}
	node = ast.SkipParentheses(node)
	if text, ok := c.constantStringValue(node); ok {
		return localeConstant{kind: TypeString, text: text}, 0, true
	}
	if number, ok := c.GetDateLiteralValue(node); ok {
		return localeConstant{kind: TypeDate, number: number}, 0, true
	}
	if number, ok := c.GetNumericLiteralValue(node); ok {
		return localeConstant{kind: c.GetTypeAtLocation(node).Kind, number: number}, 0, true
	}
	if node.Kind == ast.KindTRUE {
		return localeConstant{kind: TypeBoolean, number: -1}, 0, true
	}
	if node.Kind == ast.KindFALSE {
		return localeConstant{kind: TypeBoolean}, 0, true
	}
	if number, ok := c.GetNumericConstantValue(c.symbols[node]); ok {
		return localeConstant{kind: c.GetTypeAtLocation(node).Kind, number: number}, 0, true
	}
	if node.Kind == ast.KindPrefixUnaryExpression {
		n := node.AsPrefixUnaryExpression()
		if n.Operator == ast.KindPLUS || n.Operator == ast.KindMINUS {
			value, code, ok := c.localeConstant(n.Operand, depth+1, table)
			if !ok || code != 0 {
				return none, code, ok
			}
			if value.decimal != nil {
				decimal := *value.decimal
				decimal.Coefficient = new(big.Int).Set(decimal.Coefficient)
				if n.Operator == ast.KindMINUS {
					decimal.Coefficient.Neg(decimal.Coefficient)
				}
				if value.kind == TypeCurrency && !decimal.Coefficient.IsInt64() {
					return none, vbalocale.Overflow, true
				}
				value.decimal = &decimal
				return value, 0, true
			}
			switch value.kind {
			case TypeBoolean, TypeByte, TypeInteger, TypeLong, TypeSingle, TypeDouble:
				if n.Operator == ast.KindMINUS {
					value.number = -value.number
				}
				value.kind = c.GetTypeAtLocation(node).Kind
				// Unary arithmetic keeps the runtime's checked scalar width.
				// In particular, negating a Long minimum cannot become a
				// successful arbitrary-precision formatting magnitude.
				switch value.kind {
				case TypeByte:
					if value.number < 0 || value.number > 255 {
						return none, vbalocale.Overflow, true
					}
				case TypeInteger:
					if value.number < -32768 || value.number > 32767 {
						return none, vbalocale.Overflow, true
					}
				case TypeLong:
					if value.number < -2147483648 || value.number > 2147483647 {
						return none, vbalocale.Overflow, true
					}
				}
				return value, 0, true
			}
		}
		return none, 0, false
	}
	r := c.calls[node]
	if r == nil || !r.Valid || r.Signature == nil || r.Signature.Declaration.Symbol == nil {
		return none, 0, false
	}
	id := r.Signature.Declaration.Symbol.Library
	if id == stdlib.Format || id == stdlib.FormatString || id == stdlib.FormatDateTime ||
		id == stdlib.FormatNumber || id == stdlib.FormatCurrency || id == stdlib.FormatPercent {
		text, code, ok := c.localeFormatConstant(r, depth+1, table)
		return localeConstant{kind: TypeString, text: text}, code, ok
	}
	if id == stdlib.DatePart {
		value, code, ok := c.localeWeekConstant(node, depth+1, table)
		return localeConstant{kind: TypeInteger, number: float64(value)}, code, ok
	}
	if len(r.Arguments) != 1 {
		return none, 0, false
	}
	v, error, ok := c.localeConstant(r.Arguments[0].Expression, depth+1, table)
	if !ok || error != 0 {
		return none, error, ok
	}
	out := localeConstant{kind: c.GetTypeAtLocation(node).Kind}
	if id == stdlib.CVDate {
		out.kind = TypeDate
	}
	switch id {
	case stdlib.CStr:
		if v.kind == TypeString {
			return v, 0, true
		}
		if v.decimal != nil {
			out.text = table.FormatFixed(*v.decimal)
			return out, 0, true
		}
		switch v.kind {
		case TypeDate:
			out.text, error = table.FormatDate(v.number)
		case TypeBoolean:
			out.text = table.FormatBoolean(int16(v.number))
		case TypeByte, TypeInteger, TypeLong:
			out.text = vbalocale.FormatInteger(int64(v.number))
		case TypeSingle, TypeDouble:
			out.text, error = table.FormatFloat(v.number, v.kind == TypeSingle)
		default:
			return none, 0, false
		}
	case stdlib.CDate, stdlib.CVDate:
		if v.kind == TypeString {
			out.number, error = table.ConvertDate(v.text)
		} else {
			out.number = v.number
			if !vbalocale.ValidDate(out.number) {
				error = vbalocale.Overflow
			}
		}
	case stdlib.DateValue, stdlib.TimeValue:
		if v.kind != TypeString {
			return none, 0, false
		}
		out.kind = TypeDate
		out.number, error = table.ParseDatePart(v.text, id == stdlib.TimeValue)
	case stdlib.IsDate, stdlib.IsNumeric:
		if v.kind != TypeString {
			return none, 0, false
		}
		if id == stdlib.IsDate {
			_, error = table.ParseDate(v.text)
		} else {
			_, error = table.ParseDouble(v.text)
		}
		if error == vbalocale.DateNeedsYear {
			return none, 0, false
		}
		out.kind = TypeBoolean
		if error == 0 {
			out.number = -1
		}
		error = 0
	case stdlib.CDbl, stdlib.CSng, stdlib.CInt, stdlib.CLng, stdlib.CByte, stdlib.CBool, stdlib.CCur, stdlib.CDec:
		if v.kind != TypeString {
			return none, 0, false
		}
		switch id {
		case stdlib.CDec:
			var d vbalocale.DecimalValue
			d, error = table.ParseDecimal(v.text)
			if error == 0 {
				out.decimal = &d
				scale := new(big.Int).Exp(big.NewInt(10), big.NewInt(int64(d.Scale)), nil)
				out.number, _ = new(big.Rat).SetFrac(d.Coefficient, scale).Float64()
			}
		case stdlib.CCur:
			var n int64
			n, error = table.ParseCurrency(v.text)
			out.number = float64(n) / 10000
			out.decimal = &vbalocale.DecimalValue{Coefficient: big.NewInt(n), Scale: 4}
		case stdlib.CDbl:
			out.number, error = table.ParseDouble(v.text)
		case stdlib.CSng:
			var n float32
			n, error = table.ParseSingle(v.text)
			out.number = float64(n)
		case stdlib.CBool:
			var n int16
			n, error = table.ParseBoolean(v.text)
			out.number = float64(n)
		default:
			bits, unsigned := 32, false
			if id == stdlib.CInt {
				bits = 16
			}
			if id == stdlib.CByte {
				bits, unsigned = 8, true
			}
			var n int64
			n, error = table.ParseInteger(v.text, bits, unsigned)
			out.number = float64(n)
		}
	default:
		return none, 0, false
	}
	if error == vbalocale.DateNeedsYear {
		return none, 0, false
	}
	return out, error, true
}
