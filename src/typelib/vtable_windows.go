//go:build windows && amd64

package typelib

import (
	"fmt"
	"unsafe"
)

func extractVTable(info unsafe.Pointer, library LibraryIdentity, iid string, pointerBits uint8, depth int) ([]Member, error) {
	if depth > 32 {
		return nil, fmt.Errorf("recursive COM interface inheritance")
	}
	a, err := typeAttr(info)
	if err != nil {
		return nil, err
	}
	if a.Kind != 3 {
		return nil, nil
	}
	var members []Member
	if a.Impls == 1 {
		var ref uint32
		var base unsafe.Pointer
		if err := sdk(info, 8, 0, uintptr(unsafe.Pointer(&ref))); err != nil {
			return nil, err
		}
		if err := sdk(info, 14, uintptr(ref), uintptr(unsafe.Pointer(&base))); err != nil {
			return nil, err
		}
		defer drop(base)
		owner, err := containingLibraryIdentity(base)
		if err != nil {
			return nil, err
		}
		if owner == library {
			members, err = extractVTable(base, library, iid, pointerBits, depth+1)
			if err != nil {
				return nil, err
			}
		}
	}
	for i := uint16(0); i < a.Funcs; i++ {
		m, err := extractVTableMethod(info, i, library, iid, pointerBits)
		if err != nil {
			return nil, err
		}
		if m.Name != "" {
			members = append(members, m)
		}
	}
	return members, nil
}

func extractVTableMethod(info unsafe.Pointer, index uint16, library LibraryIdentity, iid string, pointerBits uint8) (Member, error) {
	var f *function
	if err := sdk(info, 5, uintptr(index), uintptr(unsafe.Pointer(&f))); err != nil {
		return Member{}, err
	}
	defer func() { _ = sdk(info, 20, uintptr(unsafe.Pointer(f))) }()
	if f.Flags&1 != 0 { // FUNCFLAG_FRESTRICTED
		return Member{}, nil
	}
	name, err := documentation(info, 12, f.ID)
	if err != nil {
		return Member{}, err
	}
	m := Member{Name: name, ID: f.ID, Kind: uint16(f.Invoke)}
	unsupported := func(reason string) (Member, error) {
		m.Unsupported = reason
		return m, nil
	}
	// OleAut32 reports oVft in bytes using the extractor's pointer width,
	// including for SYS_WIN32 libraries loaded from a Win64 process.
	pointerBytes := int16(unsafe.Sizeof(uintptr(0)))
	if (f.Kind != 0 && f.Kind != 1) || f.Convention != 4 || (f.Invoke != 1 && f.Invoke != 2 && f.Invoke != 4) ||
		f.Count < 0 || f.Count > 1024 ||
		f.Optional != 0 || f.Offset < 0 || f.Offset%pointerBytes != 0 || !identifier.MatchString(name) {
		return unsupported("unsupported vtable method declaration")
	}
	slot := uint16(f.Offset / pointerBytes)
	if !knownVTableSlot(iid, name, slot) {
		return unsupported("type library declares a slot incompatible with the standard COM interface")
	}
	m.VTable = &VTableMethod{Slot: slot, PointerBits: pointerBits, HRESULT: f.Result.Type.VT == 25}
	result, pointers, err := vtableValueType(info, f.Result.Type, library, 0)
	if err != nil || pointers != 0 || !vtableScalar(result, true) {
		return unsupported("unsupported vtable result type")
	}
	m.Result = result
	names, err := parameterNames(info, f.ID, int(f.Count))
	if err != nil {
		return m, err
	}
	for i, name := range names {
		e := *(*element)(unsafe.Add(f.Parameters, uintptr(i)*unsafe.Sizeof(element{})))
		t, pointers, err := vtableValueType(info, e.Type, library, 0)
		if err != nil || e.Flags&^uint16(1|2|8) != 0 || !identifier.MatchString(name) {
			return unsupported("unsupported vtable parameter " + name)
		}
		if t.Object != nil {
			if pointers == 0 {
				return unsupported("missing interface pointer " + name)
			}
			pointers--
		}
		if t.Name == "Void" && pointers == 1 {
			t = ValueType{Name: "LongPtr", Pointer: true}
			pointers = 0
		}
		byRef := pointers == 1
		if e.Flags&8 != 0 {
			if !m.VTable.HRESULT || i != len(names)-1 || !byRef || !(vtableScalar(t, false) || vtableObject(t)) {
				return unsupported("unsupported vtable retval " + name)
			}
			m.Result = t
			continue
		}
		if pointers > 1 || e.Flags&2 != 0 && !byRef {
			return unsupported("unsupported vtable parameter " + name)
		}
		p := Parameter{Name: name, Type: t, ByRef: byRef}
		if t.Object != nil || t.Name == "Variant" {
			p.Out = e.Flags == 2
		}
		if !validVTableParameter(p) && !(t.Record && byRef) {
			return unsupported("unsupported vtable parameter " + name)
		}
		m.Parameters = append(m.Parameters, p)
	}
	if !vtableMemberKind(m) {
		return unsupported("unsupported vtable property signature")
	}
	return m, nil
}

func vtableValueType(info unsafe.Pointer, d desc, library LibraryIdentity, depth int) (ValueType, int, error) {
	if depth > 8 {
		return ValueType{}, 0, fmt.Errorf("recursive vtable type description")
	}
	switch d.VT {
	case 19, 22, 23: // VT_UI4, VT_INT, VT_UINT
		return ValueType{Name: "Long"}, 0, nil
	case 20, 21: // VT_I8, VT_UI8
		return ValueType{Name: "LongLong"}, 0, nil
	case 26: // VT_PTR
		t, pointers, err := vtableValueType(info, *(*desc)(d.pointer()), library, depth+1)
		return t, pointers + 1, err
	case 29: // VT_USERDEFINED
		var target unsafe.Pointer
		if err := sdk(info, 14, d.Data, uintptr(unsafe.Pointer(&target))); err != nil {
			return ValueType{}, 0, err
		}
		defer drop(target)
		var a *attr
		if err := sdk(target, 3, uintptr(unsafe.Pointer(&a))); err != nil {
			return ValueType{}, 0, err
		}
		defer func() { _ = sdk(target, 19, uintptr(unsafe.Pointer(a))) }()
		switch a.Kind {
		case 0: // TKIND_ENUM
			return ValueType{Name: "Long"}, 0, nil
		case 1: // TKIND_RECORD
			owner, err := containingLibraryIdentity(target)
			if err != nil || owner != library {
				return ValueType{}, 0, fmt.Errorf("record in another type library")
			}
			name, err := documentation(target, 12, -1)
			return ValueType{Name: name, Record: true}, 0, err
		case 3, 4: // TKIND_INTERFACE, TKIND_DISPATCH
			owner, err := containingLibraryIdentity(target)
			if err != nil {
				return ValueType{}, 0, err
			}
			return ValueType{Name: "Object", Object: &ObjectReference{Library: owner, GUID: a.GUID.String()}}, 0, nil
		case 6: // TKIND_ALIAS
			return vtableValueType(target, a.Alias, library, depth+1)
		}
		return ValueType{}, 0, fmt.Errorf("unsupported user-defined vtable type")
	default:
		if name, ok := automationNames[d.VT]; ok {
			return ValueType{Name: name}, 0, nil
		}
		return ValueType{}, 0, fmt.Errorf("unsupported vtable type descriptor %d", d.VT)
	}
}
