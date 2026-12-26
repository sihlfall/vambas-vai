package preprocessor

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
)

func localeValue(v Value) vbalocale.ValueKind {
	switch v.kind {
	case String:
		return vbalocale.TextValue
	case Boolean:
		return vbalocale.BooleanValue
	case Byte, Integer, Long, LongLong:
		return vbalocale.IntegerValue
	case Single, Double, Currency:
		return vbalocale.NumberValue
	case Date:
		return vbalocale.DateValue
	}
	return vbalocale.OtherValue
}

func conditionalBinaryDependence(op ast.Kind, a, b Value) bool {
	kind := vbalocale.NumericOperator
	switch op {
	case ast.KindIS:
		return false
	case ast.KindAMPERSAND, ast.KindLIKE:
		kind = vbalocale.ConcatOperator
	case ast.KindPLUS:
		kind = vbalocale.AddOperator
	case ast.KindEQ, ast.KindNEQ, ast.KindLT, ast.KindLEQ, ast.KindGT, ast.KindGEQ:
		kind = vbalocale.CompareOperator
	}
	return vbalocale.BinaryDependence(kind, localeValue(a), localeValue(b)) != vbalocale.Independent
}
