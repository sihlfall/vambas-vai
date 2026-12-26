package llvm

import "sihlfall.ch/vambas-vai/ir"

type recordProfile struct {
	natural, direct, array, strings bool
}

// All representation decisions depend on declarations and the target, never
// on a current record or array payload. Arrays of records keep Unicode fields.
func (m *module) recordProfile(id ir.RecordID) recordProfile {
	if p, ok := m.recordProfiles[id]; ok {
		return p
	}
	if m.recordProfiles == nil {
		m.recordProfiles = make(map[ir.RecordID]recordProfile)
	}
	p := recordProfile{natural: true, direct: true, array: true}
	for _, f := range m.program.Records[id-1].Fields {
		t := f.Type
		array := ir.Array(t)
		if array {
			t = ir.ElementType(t)
		}
		if array && len(f.Bounds) == 0 {
			tag := m.variantTag(t)
			numeric := tag == 2 || tag == 3 || tag == 4 || tag == 5 || tag == 6 || tag == 7 || tag == 11 || tag == 17
			variant := t.Scalar == ir.Variant
			valid := numeric || variant || (t.Scalar == ir.String || t.Scalar == ir.FixedString)
			p.natural = p.natural && valid
			// VB6/VBA pass dynamic Variant-array fields in place.
			p.direct = p.direct && (numeric || variant)
			p.array = p.array && (numeric || (t.Scalar == ir.String || t.Scalar == ir.FixedString))
			p.strings = p.strings || (t.Scalar == ir.String || t.Scalar == ir.FixedString)
			continue
		}
		if t.Scalar == ir.Record {
			c := m.recordProfile(t.Record)
			p.natural = p.natural && c.natural
			p.direct = p.direct && c.direct
			p.array = p.array && c.array
			p.strings = p.strings || c.strings
			continue
		}
		if array {
			tag := m.variantTag(t)
			numeric := tag == 2 || tag == 3 || tag == 4 || tag == 5 || tag == 6 || tag == 7 || tag == 11 || tag == 17
			p.natural = p.natural && (numeric || (t.Scalar == ir.String || t.Scalar == ir.FixedString) || t.Scalar == ir.Variant)
			// Inline Variant elements retain their native layout.
			p.direct = p.direct && (numeric || t.Scalar == ir.Variant)
			p.array = p.array && (numeric || (t.Scalar == ir.String || t.Scalar == ir.FixedString))
		}
		switch t.Scalar {
		case ir.String, ir.FixedString:
			p.direct = false
			p.strings = true
		case ir.Object, ir.ObjectDeclaredAs, ir.ObjectViewOf, ir.ObjectInstanceOf, ir.Variant:
			p.array = false
		}
	}
	m.recordProfiles[id] = p
	return p
}
