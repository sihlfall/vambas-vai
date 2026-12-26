package llvm

import "strings"

// Select the explicit runtime ABI at the module boundary, including declarations
// and calls emitted by class/interface adapters. The symbols have identical
// signatures; no mutable runtime policy is shared between compiled modules.
func compatibleCurrencyImports(text string) string {
	names := []string{
		"vbv_convert_explicit",
		"vbv_variant_to",
		"vbv_variant_to_at",
		"vbv_variant_store",
		"vbv_let_byref_variant_from_longlong",
		"vbv_let_byref_variant_from_variant",
		"vbv_variant_add",
		"vbv_variant_integer_divide",
		"vbv_variant_modulo",
		"vbv_variant_bitwise_and",
		"vbv_variant_bitwise_or",
		"vbv_variant_bitwise_xor",
		"vbv_variant_bitwise_eqv",
		"vbv_variant_bitwise_imp",
		"vbv_variant_compare",
		"vbv_numeric_text",
		"vbv_numeric_text_value",
	}
	var replacements []string
	for _, name := range names {
		replacements = append(replacements, "@"+name+"(", "@"+name+"_compatible(")
	}
	return strings.NewReplacer(replacements...).Replace(text)
}
