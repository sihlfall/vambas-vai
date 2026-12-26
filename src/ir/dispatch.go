package ir

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/typelib"
)

// Verify the source-selected IDs before emission constructs immutable groups.
// Accessors may repeat an ID, but distinct exported names may not share one.
func verifyDispatchIDs(program *Program, class ClassDefinition, report func(Source, string, ...any)) {
	byName := make(map[string]int32)
	byID := make(map[int32]string)
	check := func(name string, id *int32, source Source) {
		if id == nil {
			return
		}
		key := ast.SymbolNameKey(name)
		if !typelib.MemberDISPID(*id) {
			report(source, "invalid public member ID")
		}
		if previous, exists := byName[key]; exists && previous != *id {
			report(source, "property accessors have conflicting member IDs")
		}
		if previous, exists := byID[*id]; exists && previous != key {
			report(source, "duplicate public member ID")
		}
		byName[key], byID[*id] = *id, key
	}
	for _, id := range class.Members {
		if id == 0 || int(id) > len(program.Procedures) {
			continue
		}
		p := program.Procedures[id-1]
		if p == nil || p.Invocation == nil {
			continue
		}
		s := p.Invocation
		memberID := s.MemberID
		if s.Default || s.Enumeration {
			expected := int32(0)
			if s.Enumeration {
				expected = -4
			}
			if s.Default && s.Enumeration || memberID != nil && *memberID != expected {
				report(p.Source, "member ID conflicts with default/enumerator selection")
			}
			memberID = &expected
		} else if memberID != nil && (*memberID == 0 || *memberID == -4) {
			report(p.Source, "reserved member ID requires default/enumerator selection")
		}
		check(s.Name, memberID, p.Source)
	}
	for _, field := range class.Fields {
		if field.Public {
			if field.MemberID != nil && *field.MemberID == -4 {
				report(field.Source, "a public field cannot be an enumeration member")
			}
			check(field.Name, field.MemberID, field.Source)
		}
	}
}
