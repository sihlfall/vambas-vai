package lowering

import (
	"slices"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/checker"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

func (b *procedureBuilder) libraryCall(n *ast.Node, r *checker.CallResolution, signature ir.LibrarySignature) ir.ValueID {
	if signature.Variadic {
		return b.variadicLibraryCall(n, r, signature)
	}
	kind := r.Signature.Declaration.Symbol.Library
	if b.canFoldLocale() && (kind == stdlib.Format || kind == stdlib.FormatString || kind == stdlib.FormatDateTime || numericFormatCall(kind)) {
		if text, code, ok := b.checker.LocaleFormatConstant(n, b.localeTable()); ok {
			if code != 0 {
				return b.localeError(n, code, signature.Result)
			}
			value := b.stringLiteral(n, utf16.Encode([]rune(text)), false)
			return b.coerce(n, value, signature.Result)
		}
	}
	originalResult := signature.Result
	var args []ir.ValueID
	if viewSignature, ok := ir.LookupStringViewLibraryCall(kind); ok && b.hasStringArgument(r) {
		// A statically String input selects the BSTR case of a Variant
		// declaration directly. Coercion of other subtypes stays in the
		// original call, where it can raise or invoke default members.
		value := b.literalConversionInput(b.valueExpression(r.Arguments[0].Expression))
		args = []ir.ValueID{b.coerce(n, value, ir.Type{Scalar: ir.StringView})}
		signature = viewSignature
	} else {
		args = b.prepareLibraryArguments(n, r, signature)
		if args == nil {
			return 0
		}
	}
	result := signature.Result
	result.Form = ir.Result
	id := b.emit(ir.Instruction{Op: ir.OpLibraryCall, Library: kind, Type: result, Args: args, Effects: signature.Effects, Source: source(n)})
	value := b.emit(ir.Instruction{Op: ir.OpTry, Type: signature.Result, Args: []ir.ValueID{id}, OnError: ir.Propagate, Source: source(n)})
	if signature.Result.Scalar == ir.StringView {
		value = b.coerce(n, value, originalResult)
	}
	return value
}

func (b *procedureBuilder) hasStringArgument(r *checker.CallResolution) bool {
	return len(r.Arguments) == 1 && r.Arguments[0].Expression != nil &&
		b.checker.GetTypeAtLocation(r.Arguments[0].Expression).Kind == checker.TypeString
}

func (b *procedureBuilder) prepareLibraryArguments(n *ast.Node, r *checker.CallResolution, signature ir.LibrarySignature) []ir.ValueID {
	args := make([]ir.ValueID, signature.Arity)
	variant := ir.Type{Scalar: ir.Variant}
	arguments := b.libraryOrder(r)
	numeric := numericFormatCall(r.Signature.Declaration.Symbol.Library)
	var retained ir.SlotID
	if numeric {
		// P7 named-order and snapshot-order: only this family evaluates in
		// formal order and consumes addressable module Variant storage late.
		arguments = slices.Clone(arguments)
		slices.SortStableFunc(arguments, func(a, b *checker.ArgumentBinding) int {
			return a.ParameterIndex - b.ParameterIndex
		})
	}
	for _, a := range arguments {
		if numeric && a.ParameterIndex == 0 && a.Expression != nil {
			s := b.checker.GetStorageAtLocation(a.Expression)
			if s != nil && s.Kind == checker.StorageVariable && s.Addressable && s.Symbol != nil &&
				b.globals[s.Symbol] != 0 && s.Type.Kind == checker.TypeVariant {
				retained = b.storage(a.Expression, s)
				continue
			}
		}
		var value ir.ValueID
		if signature.ArrayReference(a.ParameterIndex) {
			switch a.Mode {
			case checker.ArgumentReference:
				value = b.reference(a.Expression, a.Storage)
			case checker.ArgumentTemporary:
				input := b.conversion(a.Expression, b.expression(a.Expression), a.Conversion)
				value = b.argumentTemporary(a.Expression, input, "$library.array")
			default:
				b.unsupported(n, "library array reference binding")
				return nil
			}
		} else if a.Mode == checker.ArgumentMissing {
			value = b.emit(ir.Instruction{Op: ir.OpVariantConstant, Type: variant, Integer: 2, Source: source(n)})
		} else if a.Mode == checker.ArgumentDefault {
			if a.Default.Kind == ast.KindStringLiteral {
				value = b.stringLiteral(n, utf16.Encode([]rune(a.Default.AsStringLiteral().Text)), false)
			} else if v, ok := b.checker.GetNumericLiteralValue(a.Default); ok {
				if a.Parameter.Name == "Compare" && textModule(n) && r.Signature.Declaration.Symbol.Library != stdlib.InStrB {
					v = 1 // vbTextCompare. InStrB compares bytes; its Text mode is not measured.
				}
				if signature.Call == stdlib.TypedCall && signature.ParameterType(a.ParameterIndex).Scalar == ir.Double {
					value = b.emit(ir.Instruction{Op: ir.OpConstant, Type: ir.Type{Scalar: ir.Double}, Float: v, Source: source(n)})
				} else {
					value = b.literal(n, ir.Type{Scalar: ir.Long}, int64(v))
				}
			} else {
				b.unsupported(n, "library default argument")
				return nil
			}
		} else if a.Expression != nil {
			value = b.expression(a.Expression)
			if signature.Call == stdlib.TypedCall {
				if signature.ArrayInput(a.ParameterIndex) {
					if b.types[value].Scalar != ir.ArrayString && b.types[value].Scalar != ir.ArrayVariant {
						value = b.coerce(n, value, variant)
					}
				} else if signature.ParameterType(a.ParameterIndex).Scalar == ir.Variant {
					// Expression preparation may already have resolved a static
					// interface default. Snapshot its resulting value directly.
					value = b.coerce(n, value, variant)
				} else if (a.Parameter.Type.Kind == checker.TypeLong || a.Parameter.Type.Kind == checker.TypeBoolean) && b.types[value].Scalar == ir.String {
					value = b.coerce(n, b.coerce(n, value, variant), signature.ParameterType(a.ParameterIndex))
				} else {
					value = b.conversion(a.Expression, value, a.Conversion)
				}
			} else {
				if a.Parameter.Type.Kind == checker.TypeLong {
					if b.types[value].Scalar == ir.String || b.types[value].Scalar == ir.Boolean {
						value = b.coerce(n, value, variant)
					}
					value = b.coerce(n, value, ir.Type{Scalar: ir.Long})
				}
				if a.Parameter.Type.Kind == checker.TypeInteger {
					// Use checked Let coercion, including numeric text and Boolean,
					// before evaluating the next explicit argument.
					value = b.coerce(n, b.coerce(n, value, variant), ir.Type{Scalar: ir.Integer})
				}
				if a.Parameter.Type.Kind == checker.TypeString || a.Parameter.Type.Kind == checker.TypeDouble {
					value = b.conversion(a.Expression, value, a.Conversion)
				}
			}
		} else {
			b.unsupported(n, "library argument form")
			return nil
		}
		if signature.Call == stdlib.SnapshotCall {
			value = b.coerce(n, value, variant)
		} else if a.Mode == checker.ArgumentDefault {
			value = b.coerce(n, value, signature.ParameterType(a.ParameterIndex))
		}
		args[a.ParameterIndex] = value
	}
	if retained != 0 {
		args[0] = b.load(n, retained)
	}
	return args
}

func numericFormatCall(id stdlib.MemberID) bool {
	return id == stdlib.FormatNumber || id == stdlib.FormatCurrency || id == stdlib.FormatPercent
}
