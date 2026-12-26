package typelib

import (
	"fmt"
	"strings"
)

func vtableScalar(t ValueType, allowVoid bool) bool {
	if t.Array || t.Record || t.Pointer || t.Object != nil || t.AutomationTag != 0 {
		return false
	}
	switch t.Name {
	case "Byte", "Integer", "Long", "LongLong", "Single", "Double", "Boolean":
		return true
	case "Void":
		return allowVoid
	}
	return false
}

func (l Library) validateVTable(t Type) error {
	slots := make(map[uint16]bool)
	names := make(map[string]bool)
	var bits uint8
	for _, m := range t.Members {
		if m.Unsupported != "" {
			continue
		}
		v := m.VTable
		name := strings.ToLower(m.Name) + fmt.Sprint(m.Kind)
		if v == nil || (v.PointerBits != 32 && v.PointerBits != 64) ||
			v.Slot >= 4096 || t.VTableSlots != 0 && v.Slot >= t.VTableSlots || slots[v.Slot] || names[name] ||
			bits != 0 && bits != v.PointerBits || !vtableMemberKind(m) ||
			!identifier.MatchString(m.Name) || !knownVTableSlot(t.GUID, m.Name, v.Slot) {
			return fmt.Errorf("invalid vtable method %s.%s", t.Name, m.Name)
		}
		slots[v.Slot], names[name], bits = true, true, v.PointerBits
		parameters := make(map[string]bool)
		for _, p := range m.Parameters {
			name := strings.ToLower(p.Name)
			if !identifier.MatchString(p.Name) || parameters[name] || p.Optional || p.ParamArray || p.Default != nil ||
				!validVTableParameter(p) && !l.vtableRecord(p) {
				return fmt.Errorf("invalid vtable parameter %s.%s.%s", t.Name, m.Name, p.Name)
			}
			parameters[name] = true
		}
	}
	return nil
}

func vtableMemberKind(m Member) bool {
	objectResult := m.VTable != nil && m.VTable.HRESULT && vtableObject(m.Result)
	switch m.Kind {
	case 1: // INVOKE_FUNC
		return vtableScalar(m.Result, true) || objectResult
	case 2: // INVOKE_PROPERTYGET
		return vtableScalar(m.Result, false) || objectResult
	case 4: // INVOKE_PROPERTYPUT
		return m.Result.Name == "Void" && vtableScalar(m.Result, true) &&
			len(m.Parameters) != 0 && !m.Parameters[len(m.Parameters)-1].ByRef
	}
	return false
}

func vtableObject(t ValueType) bool {
	return t.Name == "Object" && t.Object != nil && !t.Object.Unavailable && validType(t, true)
}

func validVTableParameter(p Parameter) bool {
	if vtableScalar(p.Type, false) {
		return !p.Out
	}
	if vtableObject(p.Type) {
		return p.Out == p.ByRef
	}
	if p.Type == (ValueType{Name: "Variant"}) {
		return p.Out && p.ByRef
	}
	return p.Type == (ValueType{Name: "LongPtr", Pointer: true}) && !p.ByRef && !p.Out
}

func knownVTableSlot(iid, name string, slot uint16) bool {
	if slot < 3 {
		return strings.EqualFold(name, [...]string{"QueryInterface", "AddRef", "Release"}[slot])
	}
	var methods []string
	switch {
	case EqualGUID(iid, "00020400-0000-0000-c000-000000000046"):
		methods = []string{"GetTypeInfoCount", "GetTypeInfo", "GetIDsOfNames", "Invoke"}
	case EqualGUID(iid, "00020404-0000-0000-c000-000000000046"):
		methods = []string{"Next", "Skip", "Reset", "Clone"}
	default:
		return true
	}
	i := int(slot) - 3
	return i < len(methods) && strings.EqualFold(methods[i], name)
}

func (l Library) vtableRecord(p Parameter) bool {
	if !p.ByRef || p.Out || !p.Type.Record || p.Type.Array || p.Type.Pointer || p.Type.Object != nil || p.Type.AutomationTag != 0 {
		return false
	}
	for _, entry := range l.Types {
		if entry.Record != nil && entry.Record.Unsupported == "" && strings.EqualFold(entry.Name, p.Type.Name) {
			return true
		}
	}
	return false
}
