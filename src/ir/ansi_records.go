package ir

// DeclareAnsiRecordFields selects scalar record conversion from declarations.
// The generated conversion sequence supplies the additional foreign storage;
// compatible String-free records continue to borrow their native references.
func DeclareAnsiRecordFields(records []RecordDefinition, id RecordID) bool {
	seen := make(map[RecordID]bool)
	var visit func(RecordID) bool
	visit = func(id RecordID) bool {
		if id == 0 || int(id) > len(records) || seen[id] {
			return false
		}
		seen[id] = true
		for _, field := range records[id-1].Fields {
			t := field.Type
			if Array(t) {
				t = ElementType(t)
			}
			if t.Scalar == String || t.Scalar == FixedString || t.Scalar == Record && visit(t.Record) {
				return true
			}
		}
		return false
	}
	return visit(id)
}
