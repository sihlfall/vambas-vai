package ir

// DeclareSourceOrder returns parameter indices in call-site source order.
// An empty order means the arguments were written in declaration order.
func DeclareSourceOrder(x ExternalProcedure, order []int) []int {
	if len(order) != 0 {
		return order
	}
	order = make([]int, len(x.Parameters))
	for i := range order {
		order[i] = i
	}
	return order
}

// DeclareRecordPublicationOrder returns the converted scalar record
// parameters in the order their copyback publishes: reverse call-site source
// order, before Strings and String arrays publish in source order. VB6 x86 and
// Excel x64 measure this for positional and reversed named calls and for every
// three-argument record/String/String-array permutation (25 November
// alias-removal audit).
func DeclareRecordPublicationOrder(x ExternalProcedure, order []int) []int {
	source := DeclareSourceOrder(x, order)
	var records []int
	for j := len(source) - 1; j >= 0; j-- {
		i := source[j]
		if i < 0 || i >= len(x.Parameters) {
			continue
		}
		t, _ := ExternalNativeType(x.Parameters[i].Type)
		if t.Scalar == Record && !x.Parameters[i].Array {
			records = append(records, i)
		}
	}
	return records
}
