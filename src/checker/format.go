package checker

import (
	"math"
	"math/big"
	"strconv"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/internal/vbaformat"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/stdlib"
)

type formatConstant struct {
	localeConstant
	special ast.Kind
}

// LocaleFormatConstant reports constant formatting cases with a matching Go
// renderer. Unknown values and pictures retain their full runtime call.
func (c *Checker) LocaleFormatConstant(node *ast.Node, table vbalocale.Table) (string, vbalocale.Error, bool) {
	return c.localeFormatConstant(c.calls[node], 0, table)
}

func (c *Checker) localeFormatConstant(r *CallResolution, depth int, table vbalocale.Table) (string, vbalocale.Error, bool) {
	if depth > 64 || r == nil || !r.Valid || r.Signature == nil || r.Signature.Declaration.Symbol == nil {
		return "", 0, false
	}
	id := r.Signature.Declaration.Symbol.Library
	if id == stdlib.FormatNumber || id == stdlib.FormatCurrency || id == stdlib.FormatPercent {
		return c.localeNumericFormatConstant(r, depth, table)
	}
	if id != stdlib.Format && id != stdlib.FormatString && id != stdlib.FormatDateTime {
		return "", 0, false
	}
	var args [4]formatConstant
	for _, a := range r.Arguments {
		node := a.Expression
		if a.Mode == ArgumentDefault {
			node = a.Default
		}
		node = ast.SkipParentheses(node)
		if node == nil {
			return "", 0, false
		}
		switch node.Kind {
		case ast.KindNULL, ast.KindEMPTY, ast.KindNOTHING:
			args[a.ParameterIndex].special = node.Kind
		default:
			value, code, ok := c.localeConstant(node, depth+1, table)
			if !ok || code != 0 {
				return "", 0, false
			}
			args[a.ParameterIndex].localeConstant = value
		}
	}
	value := args[0]
	if id == stdlib.FormatDateTime {
		format, code, ok := formatConstantLong(args[1], table)
		if !ok || code != 0 {
			return "", code, ok
		}
		if format < 0 || format > 4 {
			return "", 5, true
		}
		return formatConstantDate(value, vbalocale.DatePicture(format), table, false)
	}

	var selectors [2]int32
	for i, arg := range args[2:] {
		n, code, ok := formatConstantLong(arg, table)
		if !ok || code != 0 {
			return "", code, ok
		}
		selectors[i] = n
	}
	if selectors[0] < 0 || selectors[0] > 7 || selectors[1] < 0 || selectors[1] > 3 {
		return "", 5, true
	}
	if args[1].special == ast.KindNULL {
		return "", 94, true
	}
	if args[1].special != ast.KindEMPTY && args[1].kind != TypeString {
		return "", 0, false
	}
	picture := args[1].text
	if value.special == ast.KindNULL && !strings.Contains(picture, ";") {
		return "", 0, true
	}
	if value.special == ast.KindNOTHING {
		return "", 91, true
	}
	if picture == "" || strings.EqualFold(picture, "General Number") {
		return c.formatConstantGeneral(value, table)
	}
	if named, ok := vbalocale.NamedDatePicture(picture); ok {
		return formatConstantDate(value, named, table, true)
	}
	if value.kind == TypeString {
		if result, ok := table.FormatSimpleStringPicture(value.text, picture); ok {
			return result, 0, true
		}
	}
	if value.kind == TypeDate {
		// These complete pictures have a direct calendar operation in C.
		switch strings.ToLower(picture) {
		case "w", "ww":
			text, code := table.FormatWeekPicture(value.number, selectors[0], selectors[1], len(picture) == 1)
			return text, code, true
		case "c":
			return formatConstantDate(value, vbalocale.GeneralDatePicture, table, true)
		case "ddddd":
			return formatConstantDate(value, vbalocale.ShortDatePicture, table, true)
		case "dddddd":
			return formatConstantDate(value, vbalocale.LongDatePicture, table, true)
		case "ttttt":
			return formatConstantDate(value, vbalocale.LongTimePicture, table, true)
		}
		return "", 0, false
	}
	magnitude, ok := formatConstantMagnitude(value, table)
	if !ok {
		return "", 0, false
	}
	result, ok := table.FormatSimpleNumberPicture(magnitude, picture)
	return result, 0, ok
}

func (c *Checker) localeNumericFormatConstant(r *CallResolution, depth int, table vbalocale.Table) (string, vbalocale.Error, bool) {
	var args [5]formatConstant
	// Establish purity for the entire call before folding even a known failure.
	for _, a := range r.Arguments {
		node := a.Expression
		if a.Mode == ArgumentDefault {
			node = a.Default
		}
		node = ast.SkipParentheses(node)
		if node == nil {
			return "", 0, false
		}
		switch node.Kind {
		case ast.KindNULL, ast.KindEMPTY, ast.KindNOTHING:
			args[a.ParameterIndex].special = node.Kind
		default:
			value, code, ok := c.localeConstant(node, depth+1, table)
			if !ok || code != 0 {
				return "", 0, false
			}
			args[a.ParameterIndex].localeConstant = value
		}
	}
	var options [4]int32
	for i, arg := range args[1:] {
		n, code, ok := formatConstantLong(arg, table)
		if !ok || code != 0 {
			return "", code, ok
		}
		options[i] = n
	}
	operation := vbalocale.FormatNumber
	switch r.Signature.Declaration.Symbol.Library {
	case stdlib.FormatPercent:
		operation = vbalocale.FormatPercent
	case stdlib.FormatCurrency:
		operation = vbalocale.FormatCurrency
	}
	// Precision normalization above 255 has no agreed general contract yet.
	// Keep those calls dynamic until the targeted reference follow-up.
	if options[0] > 255 {
		return "", 0, false
	}
	// Domain validation precedes Expression consumption at runtime.
	if _, code := table.FormatNumeric(nil, options, operation); code != 0 {
		return "", code, true
	}
	value := args[0]
	if value.special == ast.KindNULL || value.special == ast.KindEMPTY {
		return "", 0, true
	}
	if value.special == ast.KindNOTHING {
		return "", 13, true
	}
	if value.kind == TypeString {
		n, code := table.ParseDouble(value.text)
		if code == vbalocale.TypeMismatch {
			n, code = table.ParseDate(value.text)
		}
		if code == vbalocale.DateNeedsYear {
			return "", 0, false
		}
		if code != 0 {
			return "", code, true
		}
		value = formatConstant{localeConstant: localeConstant{kind: TypeDouble, number: n}}
	}
	if value.kind == TypeDate {
		if !vbalocale.ValidDate(value.number) {
			return "", 6, true
		}
		value.kind = TypeDouble
	}
	magnitude, ok := formatConstantMagnitude(value, table)
	if !ok {
		return "", 0, false
	}
	text, code := table.FormatNumeric(magnitude, options, operation)
	return text, code, true
}

func formatConstantLong(value formatConstant, table vbalocale.Table) (int32, vbalocale.Error, bool) {
	switch value.special {
	case ast.KindEMPTY:
		return 0, 0, true
	case ast.KindNULL:
		return 0, 94, true
	}
	if value.kind == TypeString {
		n, code := table.ParseInteger(value.text, 32, false)
		return int32(n), code, true
	}
	switch value.kind {
	case TypeBoolean, TypeByte, TypeInteger, TypeLong, TypeSingle, TypeDouble:
		n, ok := constantLong(formatConstantFloat(value))
		if !ok {
			return 0, vbalocale.Overflow, true
		}
		return n, 0, true
	}
	return 0, 0, false
}

func formatConstantDate(value formatConstant, picture vbalocale.DatePicture, table vbalocale.Table, keepText bool) (string, vbalocale.Error, bool) {
	switch value.special {
	case ast.KindNULL:
		return "", 0, true
	case ast.KindNOTHING:
		return "", vbalocale.TypeMismatch, true
	}
	var n float64
	var code vbalocale.Error
	switch value.kind {
	case TypeString:
		n, code = table.ConvertDate(value.text)
		if keepText && code == vbalocale.TypeMismatch {
			return value.text, 0, true
		}
	case TypeDate, TypeBoolean, TypeByte, TypeInteger, TypeLong, TypeSingle, TypeDouble:
		n = formatConstantFloat(value)
	default:
		if value.special != ast.KindEMPTY {
			return "", 0, false
		}
	}
	if code != 0 {
		return "", code, code != vbalocale.DateNeedsYear
	}
	text, code := table.FormatDatePicture(n, picture)
	return text, code, true
}

func formatConstantFloat(value formatConstant) float64 {
	if value.kind == TypeSingle {
		return float64(float32(value.number))
	}
	return value.number
}

func (c *Checker) formatConstantGeneral(value formatConstant, table vbalocale.Table) (string, vbalocale.Error, bool) {
	if value.special == ast.KindEMPTY || value.special == ast.KindNULL {
		return "", 0, true
	}
	switch value.kind {
	case TypeDate:
		return formatConstantDate(value, vbalocale.GeneralDatePicture, table, true)
	case TypeBoolean:
		return table.FormatBoolean(int16(value.number)), 0, true
	case TypeByte, TypeInteger, TypeLong:
		return strconv.FormatInt(int64(value.number), 10), 0, true
	case TypeString:
		n, code := table.ParseDouble(value.text)
		if code != 0 {
			date, dateCode := table.ParseDate(value.text)
			if dateCode == vbalocale.DateNeedsYear {
				return "", 0, false
			}
			if dateCode == 0 {
				text, code := table.FormatDatePicture(date, vbalocale.GeneralDatePicture)
				return text, code, true
			}
			return value.text, 0, true
		}
		value = formatConstant{localeConstant: localeConstant{kind: TypeDouble, number: n}}
	case TypeSingle, TypeDouble:
	default:
		if value.decimal != nil {
			return table.FormatFixed(*value.decimal), 0, true
		}
		return "", 0, false
	}
	n := formatConstantFloat(value)
	if n == 0 && c.FormattingDialect() == vbaformat.Vb6 {
		n = 0
	}
	if math.IsNaN(n) || math.IsInf(n, 0) {
		return "", 0, false
	}
	text, code := table.FormatFloat(n, value.kind == TypeSingle)
	return text, code, true
}

func formatConstantMagnitude(value formatConstant, table vbalocale.Table) (*big.Rat, bool) {
	if value.decimal != nil {
		scale := new(big.Int).Exp(big.NewInt(10), big.NewInt(int64(value.decimal.Scale)), nil)
		return new(big.Rat).SetFrac(value.decimal.Coefficient, scale), true
	}
	if value.special == ast.KindEMPTY {
		return new(big.Rat), true
	}
	switch value.kind {
	case TypeBoolean, TypeByte, TypeInteger, TypeLong:
		return new(big.Rat).SetInt64(int64(value.number)), true
	case TypeSingle, TypeDouble:
		return table.FormatFloatMagnitude(value.number, value.kind == TypeSingle)
	case TypeString:
		if n, code := table.ParseDouble(value.text); code == 0 {
			return table.FormatFloatMagnitude(n, false)
		}
	}
	return nil, false
}
