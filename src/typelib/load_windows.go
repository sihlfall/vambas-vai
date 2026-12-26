//go:build windows && amd64

package typelib

import (
	"fmt"
	"math"
	"runtime"
	"strconv"
	"strings"
	"syscall"
	"unicode/utf16"
	"unsafe"
)

// SDK Win64 layouts. These declarations are confined to the extraction process;
// the compiler consumes only validated value snapshots, never COM pointers.
type winGUID struct {
	A    uint32
	B, C uint16
	D    [8]byte
}

func (g winGUID) String() string {
	return fmt.Sprintf("%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", g.A, g.B, g.C, g.D[0], g.D[1], g.D[2], g.D[3], g.D[4], g.D[5], g.D[6], g.D[7])
}

type desc struct {
	Data uintptr // SDK union: pointer for PTR/SAFEARRAY, integer HREFTYPE for USERDEFINED.
	VT   uint16
	_    [6]byte
}

// Read the pointer arm only when VT identifies it. Keeping the union as uintptr
// prevents integer HREFTYPE values from becoming invalid Go GC pointers.
func (d *desc) pointer() unsafe.Pointer { return *(*unsafe.Pointer)(unsafe.Pointer(&d.Data)) }

type element struct {
	Type    desc
	Default unsafe.Pointer
	Flags   uint16
	_       [6]byte
}
type attr struct {
	GUID                                                winGUID
	LCID, Reserved                                      uint32
	Constructor, Destructor                             int32
	Schema                                              uintptr
	Size, Kind                                          uint32
	Funcs, Vars, Impls, Vft, Align, Flags, Major, Minor uint16
	Alias                                               desc
	IDL                                                 [16]byte
}
type function struct {
	ID                              int32
	_                               uint32
	Scodes, Parameters              unsafe.Pointer
	Kind, Invoke, Convention        uint32
	Count, Optional, Offset, Errors int16
	_                               uint32
	Result                          element
	Flags                           uint16
	_                               [6]byte
}
type libattr struct {
	GUID                winGUID
	LCID, Kind          uint32
	Major, Minor, Flags uint16
	_                   uint16
}
type variant struct {
	VT   uint16
	_    [6]byte
	Data uint64
	_    uint64
}
type variable struct {
	ID      int32
	_       uint32
	Schema  uintptr
	Data    uintptr // oInst for a record field, VARIANT pointer for an enum constant.
	Element element
	Flags   uint16
	_       uint16
	Kind    uint32
}

func (v *variable) constant() *variant { return *(**variant)(unsafe.Pointer(&v.Data)) }

type arrayDesc struct {
	Element    desc
	Dimensions uint16
	_          uint16
	Bound      struct {
		Count uint32
		Lower int32
	}
}

var oleaut = syscall.NewLazyDLL("oleaut32.dll")
var ole32 = syscall.NewLazyDLL("ole32.dll")

//go:uintptrescapes
func sdk(p unsafe.Pointer, index int, args ...uintptr) error {
	vtable := (*[22]uintptr)(*(*unsafe.Pointer)(p))
	method := vtable[index]
	a := append([]uintptr{uintptr(p)}, args...)
	result, _, _ := syscall.SyscallN(method, a...)
	if int32(result) < 0 {
		return fmt.Errorf("COM method %d: HRESULT 0x%08x", index, uint32(result))
	}
	return nil
}
func drop(p unsafe.Pointer) {
	if p != nil {
		_ = sdk(p, 2)
	}
}
func bstr(p unsafe.Pointer) string {
	if p == nil {
		return ""
	}
	n, _, _ := oleaut.NewProc("SysStringLen").Call(uintptr(p))
	return string(utf16.Decode(unsafe.Slice((*uint16)(p), int(n))))
}
func freeBSTR(p unsafe.Pointer) {
	if p != nil {
		_, _, _ = oleaut.NewProc("SysFreeString").Call(uintptr(p))
	}
}
func documentation(p unsafe.Pointer, index int, member int32) (string, error) {
	var name unsafe.Pointer
	err := sdk(p, index, uintptr(uint32(member)), uintptr(unsafe.Pointer(&name)), 0, 0, 0)
	defer freeBSTR(name)
	return bstr(name), err
}
func typeAttr(p unsafe.Pointer) (attr, error) {
	var a *attr
	err := sdk(p, 3, uintptr(unsafe.Pointer(&a)))
	if err != nil {
		return attr{}, err
	}
	out := *a
	_ = sdk(p, 19, uintptr(unsafe.Pointer(a)))
	return out, nil
}

var automationNames = map[uint16]string{
	0: "Void", 2: "Integer", 3: "Long", 4: "Single", 5: "Double", 6: "Currency",
	7: "Date", 8: "String", 9: "Object", 11: "Boolean", 12: "Variant", 13: "Object",
	17: "Byte", 24: "Void", 25: "Void",
}

type automationUse uint8

const (
	automationResult automationUse = iota
	automationValue
	automationReference
	automationElement
)

func valueType(info unsafe.Pointer, d desc, depth int, use automationUse) (ValueType, bool, error) {
	if depth > 8 {
		return ValueType{}, false, fmt.Errorf("recursive type description")
	}
	if name, ok := automationNames[d.VT]; ok {
		return ValueType{Name: name}, false, nil
	}
	switch d.VT {
	case 20: // VT_I8
		return ValueType{Name: "LongLong"}, false, nil
	case 22: // VT_INT. VB6 uses the Long representation in IDispatch calls.
		if use != automationElement {
			return ValueType{Name: "Long"}, false, nil
		}
	case 26: // VT_PTR. A pointer to a user-defined interface is ByVal Object.
		inner := *(*desc)(d.pointer())
		if inner.VT == 24 { // VT_VOID
			if use != automationValue {
				return ValueType{}, false, fmt.Errorf("unsupported Automation void pointer storage")
			}
			return ValueType{Name: "LongPtr", Pointer: true}, false, nil
		}
		storage := use
		if use == automationValue {
			storage = automationReference
		}
		t, ref, err := valueType(info, inner, depth+1, storage)
		if inner.VT == 29 && t.Name == "Object" {
			return t, false, err
		}
		if ref {
			return t, false, fmt.Errorf("multiple storage indirections")
		}
		return t, true, err
	case 27: // VT_SAFEARRAY
		t, ref, err := valueType(info, *(*desc)(d.pointer()), depth+1, automationElement)
		if ref || t.Array {
			return t, false, fmt.Errorf("nested array type")
		}
		t.Array = true
		return t, false, err
	case 29: // VT_USERDEFINED, resolving aliases and enum scalar representations.
		var other unsafe.Pointer
		if err := sdk(info, 14, d.Data, uintptr(unsafe.Pointer(&other))); err != nil {
			if use == automationResult {
				return ValueType{Name: "Object", Object: &ObjectReference{Unavailable: true}}, false, nil
			}
			return ValueType{}, false, err
		}
		defer drop(other)
		var a *attr
		if err := sdk(other, 3, uintptr(unsafe.Pointer(&a))); err != nil {
			return ValueType{}, false, err
		}
		defer func() { _ = sdk(other, 19, uintptr(unsafe.Pointer(a))) }()
		switch a.Kind {
		case 0:
			return ValueType{Name: "Long"}, false, nil
		case 3, 4, 5:
			t := ValueType{Name: "Object"}
			if use == automationResult {
				t.Object = objectReference(other, a.GUID)
			}
			return t, false, nil
		case 6:
			return valueType(other, a.Alias, depth+1, use)
		}
	default:
		if ForeignAutomationTag(d.VT) && (use == automationValue || use == automationResult) {
			return ValueType{Name: "Variant", AutomationTag: d.VT}, false, nil
		}
	}
	return ValueType{}, false, fmt.Errorf("unsupported Automation type %d", d.VT)
}

func objectReference(info unsafe.Pointer, guid winGUID) *ObjectReference {
	iid := guid.String()
	switch iid {
	case "00000000-0000-0000-c000-000000000046", "00020400-0000-0000-c000-000000000046":
		return nil // IUnknown and IDispatch have no more specific Automation type.
	}
	identity, err := containingLibraryIdentity(info)
	if err != nil || !ValidGUID(identity.GUID) || !ValidGUID(iid) {
		return &ObjectReference{Unavailable: true}
	}
	return &ObjectReference{Library: identity, GUID: iid}
}
func literal(v *variant) (*Literal, error) {
	l := &Literal{Kind: "number"}
	switch v.VT {
	case 2:
		l.Text = strconv.FormatInt(int64(int16(v.Data)), 10)
	case 3:
		l.Text = strconv.FormatInt(int64(int32(v.Data)), 10)
	case 17:
		l.Text = strconv.FormatUint(uint64(uint8(v.Data)), 10)
	case 4:
		l.Text = strconv.FormatFloat(float64(math.Float32frombits(uint32(v.Data))), 'g', -1, 32)
	case 5:
		l.Text = strconv.FormatFloat(math.Float64frombits(v.Data), 'g', -1, 64)
	case 8:
		l.Kind = "string"
		l.Text = bstr(*(*unsafe.Pointer)(unsafe.Pointer(&v.Data)))
	case 11:
		l.Kind = "boolean"
		l.Text = "False"
		if int16(v.Data) != 0 {
			l.Text = "True"
		}
	case 9, 13:
		if v.Data != 0 {
			return nil, fmt.Errorf("non-null default object")
		}
		l.Kind = "nothing"
		l.Text = "Nothing"
	case 10:
		if uint32(v.Data) == 0x80020004 {
			return nil, nil
		}
		fallthrough
	default:
		return nil, fmt.Errorf("unsupported default VARIANT %d", v.VT)
	}
	if !validLiteral(*l) {
		return nil, fmt.Errorf("unsupported default literal")
	}
	return l, nil
}
func member(info unsafe.Pointer, index uint16) (Member, error) {
	var f *function
	if err := sdk(info, 5, uintptr(index), uintptr(unsafe.Pointer(&f))); err != nil {
		return Member{}, err
	}
	defer func() { _ = sdk(info, 20, uintptr(unsafe.Pointer(f))) }()
	m := Member{ID: f.ID, Kind: uint16(f.Invoke)}
	name, err := documentation(info, 12, f.ID)
	if err != nil {
		return m, err
	}
	m.Name = name
	unsupported := func(err error) (Member, error) { m.Unsupported = err.Error(); return m, nil }
	if f.Count < 0 || f.Count > 1024 {
		return unsupported(fmt.Errorf("unsupported parameter count"))
	}
	names, err := parameterNames(info, f.ID, int(f.Count))
	if err != nil {
		return m, err
	}
	m.Result, _, err = valueType(info, f.Result.Type, 0, automationResult)
	if err != nil {
		return unsupported(err)
	}
	for i := 0; i < int(f.Count); i++ {
		e := *(*element)(unsafe.Add(f.Parameters, uintptr(i)*unsafe.Sizeof(element{})))
		use := automationValue
		if e.Flags&8 != 0 {
			use = automationResult
		}
		t, byref, err := valueType(info, e.Type, 0, use)
		if err != nil {
			return unsupported(err)
		}
		if t.Pointer && e.Flags&^uint16(1|16|32) != 0 {
			return unsupported(fmt.Errorf("unsupported Automation pointer parameter flags"))
		}
		if e.Flags&8 != 0 {
			m.Result = t
			continue
		} // PARAMFLAG_FRETVAL on a dual interface.
		if e.Flags&4 != 0 {
			return unsupported(fmt.Errorf("LCID parameter"))
		}
		if e.Flags&2 != 0 && t.AutomationTag != 0 {
			return unsupported(fmt.Errorf("unsupported Automation scalar output storage"))
		}
		p := Parameter{Name: names[i], Type: t, ByRef: byref, Optional: e.Flags&16 != 0, ParamArray: f.Optional == -1 && i == int(f.Count)-1}
		if e.Flags&32 != 0 && e.Default != nil {
			p.Default, err = literal((*variant)(unsafe.Add(e.Default, 8)))
			if err != nil {
				return unsupported(err)
			}
		}
		if p.Type.Array && !p.ByRef && !p.ParamArray {
			return unsupported(fmt.Errorf("ByVal SAFEARRAY parameter"))
		}
		if !validAutomationParameter(p, i == int(f.Count)-1) {
			return unsupported(fmt.Errorf("unsupported Automation parameter %s", p.Name))
		}
		m.Parameters = append(m.Parameters, p)
	}
	if !MemberDISPID(m.ID) && !EventDISPID(m.ID) {
		return unsupported(fmt.Errorf("reserved inherited member"))
	}
	if m.Kind == 4 || m.Kind == 8 {
		m.Result = ValueType{Name: "Void"}
		if len(m.Parameters) > 0 {
			m.Parameters[len(m.Parameters)-1].ByRef = false
		}
	}
	if !identifier.MatchString(m.Name) {
		return unsupported(fmt.Errorf("non-VBA member name"))
	}
	if !validType(m.Result, true) {
		return unsupported(fmt.Errorf("unsupported Automation result type"))
	}
	return m, nil
}
func parameterNames(info unsafe.Pointer, member int32, count int) ([]string, error) {
	names := make([]unsafe.Pointer, count+1)
	defer func() {
		for _, name := range names {
			freeBSTR(name)
		}
	}()
	var got uint32
	if err := sdk(info, 7, uintptr(uint32(member)), uintptr(unsafe.Pointer(&names[0])), uintptr(len(names)), uintptr(unsafe.Pointer(&got))); err != nil {
		return nil, err
	}
	parameters := make([]string, count)
	for i := range parameters {
		parameters[i] = fmt.Sprintf("arg%d", i+1)
		if uint32(i+1) < got && names[i+1] != nil {
			parameters[i] = bstr(names[i+1])
		}
	}
	return parameters, nil
}

func extract(info unsafe.Pointer, identity LibraryIdentity, pointerBits uint8) (Type, error) {
	var a *attr
	if err := sdk(info, 3, uintptr(unsafe.Pointer(&a))); err != nil {
		return Type{}, err
	}
	defer func() { _ = sdk(info, 19, uintptr(unsafe.Pointer(a))) }()
	name, err := documentation(info, 12, -1)
	if err != nil {
		return Type{}, err
	}
	if (a.Kind == 1 || a.Kind == 3) && (len(name) > 31 || !identifier.MatchString(name)) {
		return Type{}, nil
	}
	t := Type{Name: name, GUID: a.GUID.String()}
	switch a.Kind {
	case 6: // TKIND_ALIAS
		target, byref, err := valueType(info, a.Alias, 0, automationResult)
		switch target.AutomationTag {
		case 19, 23: // VT_UI4, VT_UINT. Preserve the established alias spelling.
			target = ValueType{Name: "Long"}
		case 0:
		default:
			return Type{}, nil
		}
		if err != nil || byref || target.Array || target.Name == "Void" ||
			len(name) > 31 || !identifier.MatchString(name) {
			return Type{}, nil
		}
		t.Kind = "alias"
		t.GUID = ""
		t.Alias = &target
	case 1: // TKIND_RECORD
		t.Kind = "record"
		if !ValidGUID(t.GUID) {
			t.GUID = ""
		}
		t.Record, err = extractRecord(info, *a, identity)
		if err != nil {
			return t, err
		}
	case 3: // TKIND_INTERFACE
		if !ValidGUID(t.GUID) {
			return Type{}, nil
		}
		t.Kind = "interface"
		if pointerBits != 0 {
			// cbSizeVft uses the library's target width. FUNCDESC.oVft
			// uses the querying process's width when read through ITypeInfo.
			pointerBytes := uint16(pointerBits / 8)
			if a.Vft%pointerBytes == 0 {
				t.VTableSlots = a.Vft / pointerBytes
			}
			t.Members, err = extractVTable(info, identity, t.GUID, pointerBits, 0)
			if err != nil {
				return t, err
			}
		}
	case 4:
		t.Kind = "dispatch"
		for i := uint16(0); i < a.Funcs; i++ {
			m, err := member(info, i)
			if err != nil {
				return t, err
			}
			if m.ID >= 0x60000000 && m.ID <= 0x60000002 || m.ID >= 0x60010000 && m.ID <= 0x60010003 {
				continue
			} // IUnknown/IDispatch base entries.
			t.Members = append(t.Members, m)
		}
		for i := uint16(0); i < a.Vars; i++ {
			var v *variable
			if err := sdk(info, 6, uintptr(i), uintptr(unsafe.Pointer(&v))); err != nil {
				return t, err
			}
			vn, err := documentation(info, 12, v.ID)
			if err == nil && v.Kind == 3 {
				vt, _, problem := valueType(info, v.Element.Type, 0, automationResult)
				get := Member{Name: vn, ID: v.ID, Kind: 2, Result: vt}
				if problem != nil {
					get.Unsupported = problem.Error()
				}
				t.Members = append(t.Members, get)
				if v.Flags&1 == 0 {
					putType := vt
					putType.Object = nil
					put := Member{Name: vn, ID: v.ID, Kind: 4, Result: ValueType{Name: "Void"}, Parameters: []Parameter{{Name: "value", Type: putType}}, Unsupported: get.Unsupported}
					if vt.Name == "Object" {
						put.Kind = 8
					}
					t.Members = append(t.Members, put)
				}
			}
			_ = sdk(info, 21, uintptr(unsafe.Pointer(v)))
			if err != nil {
				return t, err
			}
		}
	case 5:
		t.Kind = "coclass"
		t.Creatable = a.Flags&2 != 0
		for i := uint16(0); i < a.Impls; i++ {
			var flags int32
			if err := sdk(info, 9, uintptr(i), uintptr(unsafe.Pointer(&flags))); err != nil {
				return t, err
			}
			var ref uint32
			var target unsafe.Pointer
			if err := sdk(info, 8, uintptr(i), uintptr(unsafe.Pointer(&ref))); err != nil {
				return t, err
			}
			if err := sdk(info, 14, uintptr(ref), uintptr(unsafe.Pointer(&target))); err != nil {
				return t, err
			}
			targetAttr, err := typeAttr(target)
			drop(target)
			if err != nil {
				return t, err
			}
			if targetAttr.Kind == 4 {
				if flags&2 != 0 {
					if t.Source == "" || flags&1 != 0 {
						t.Source = targetAttr.GUID.String()
					}
				} else if t.Interface == "" || flags&1 != 0 {
					t.Interface = targetAttr.GUID.String()
				}
			}
		}
	case 0:
		t.Kind = "enum"
		for i := uint16(0); i < a.Vars; i++ {
			var v *variable
			if err := sdk(info, 6, uintptr(i), uintptr(unsafe.Pointer(&v))); err != nil {
				return t, err
			}
			vn, err := documentation(info, 12, v.ID)
			if err == nil && v.Kind == 2 && v.Data != 0 {
				value := v.constant()
				if value.VT == 3 {
					t.Constants = append(t.Constants, Constant{Name: vn, Value: int32(value.Data)})
				} else {
					err = fmt.Errorf("enum %s has a non-Long value", name)
				}
			}
			_ = sdk(info, 21, uintptr(unsafe.Pointer(v)))
			if err != nil {
				return t, err
			}
		}
	}
	return t, nil
}

func extractRecord(info unsafe.Pointer, a attr, identity LibraryIdentity) (*Record, error) {
	record := &Record{Size: a.Size, Alignment: a.Align}
	for i := uint16(0); i < a.Vars; i++ {
		field, problem, err := extractRecordField(info, i, identity)
		if err != nil {
			return nil, err
		}
		if problem != "" {
			record.Unsupported = problem
			record.Fields = nil
			break
		}
		record.Fields = append(record.Fields, field)
	}
	return record, nil
}

func extractRecordField(info unsafe.Pointer, index uint16, identity LibraryIdentity) (RecordField, string, error) {
	var v *variable
	if err := sdk(info, 6, uintptr(index), uintptr(unsafe.Pointer(&v))); err != nil {
		return RecordField{}, "", err
	}
	defer func() { _ = sdk(info, 21, uintptr(unsafe.Pointer(v))) }()
	name, err := documentation(info, 12, v.ID)
	if err != nil {
		return RecordField{}, "", err
	}
	if v.Kind != 0 { // VAR_PERINSTANCE
		return RecordField{}, fmt.Sprintf("field %s is not an inline instance field", name), nil
	}
	field := RecordField{Name: name, Offset: uint32(v.Data)}
	field.Type, field.Bounds, err = recordFieldType(info, v.Element.Type, identity, 0)
	if err != nil {
		return RecordField{}, fmt.Sprintf("field %s: %v", name, err), nil
	}
	return field, "", nil
}

func recordFieldType(info unsafe.Pointer, d desc, identity LibraryIdentity, depth int) (string, *ArrayBound, error) {
	if depth > 8 {
		return "", nil, fmt.Errorf("recursive field type")
	}
	switch d.VT {
	case 17: // VT_UI1
		return "Byte", nil, nil
	case 2, 18: // VT_I2, VT_UI2
		return "Integer", nil, nil
	case 3, 19, 22, 23: // VT_I4, VT_UI4, VT_INT, VT_UINT
		return "Long", nil, nil
	case 4: // VT_R4
		return "Single", nil, nil
	case 11: // VT_BOOL
		return "Boolean", nil, nil
	case 28: // VT_CARRAY
		array := (*arrayDesc)(d.pointer())
		if array.Dimensions != 1 {
			return "", nil, fmt.Errorf("only one-dimensional inline arrays are supported")
		}
		name, bounds, err := recordFieldType(info, array.Element, identity, depth+1)
		if err != nil {
			return "", nil, err
		}
		if bounds != nil {
			return "", nil, fmt.Errorf("nested inline array")
		}
		return name, &ArrayBound{Lower: array.Bound.Lower, Count: array.Bound.Count}, nil
	case 29: // VT_USERDEFINED
		var target unsafe.Pointer
		if err := sdk(info, 14, d.Data, uintptr(unsafe.Pointer(&target))); err != nil {
			return "", nil, err
		}
		defer drop(target)
		var a *attr
		if err := sdk(target, 3, uintptr(unsafe.Pointer(&a))); err != nil {
			return "", nil, err
		}
		defer func() { _ = sdk(target, 19, uintptr(unsafe.Pointer(a))) }()
		switch a.Kind {
		case 0: // TKIND_ENUM
			return "Long", nil, nil
		case 1: // TKIND_RECORD
			owner, err := containingLibraryIdentity(target)
			if err != nil {
				return "", nil, err
			}
			if owner != identity {
				return "", nil, fmt.Errorf("record in another type library")
			}
			name, err := documentation(target, 12, -1)
			if recordScalarSize(name) != 0 {
				return "", nil, fmt.Errorf("record name %s conflicts with a scalar type", name)
			}
			return name, nil, err
		case 6: // TKIND_ALIAS
			return recordFieldType(target, a.Alias, identity, depth+1)
		}
	}
	return "", nil, fmt.Errorf("unsupported record field VARTYPE %d", d.VT)
}

func loadNative(path string) (Library, error) {
	name, err := syscall.UTF16PtrFromString(path)
	if err != nil {
		return Library{}, err
	}
	return loadLibrary(func(lib *unsafe.Pointer) error {
		hr, _, _ := oleaut.NewProc("LoadTypeLibEx").Call(uintptr(unsafe.Pointer(name)), 2, uintptr(unsafe.Pointer(lib)))
		if int32(hr) < 0 {
			return fmt.Errorf("%s: LoadTypeLibEx HRESULT 0x%08x", path, uint32(hr))
		}
		return nil
	})
}

func loadRegistered(identity LibraryIdentity) (Library, error) {
	guid, err := GUIDBytes(identity.GUID)
	if err != nil || identity.GUID == "" {
		return Library{}, fmt.Errorf("invalid registered type library GUID %q", identity.GUID)
	}
	return loadLibrary(func(lib *unsafe.Pointer) error {
		hr, _, _ := oleaut.NewProc("LoadRegTypeLib").Call(uintptr(unsafe.Pointer(&guid)), uintptr(identity.Major), uintptr(identity.Minor), uintptr(identity.LCID), uintptr(unsafe.Pointer(lib)))
		if int32(hr) < 0 {
			return fmt.Errorf("%s: LoadRegTypeLib HRESULT 0x%08x", identity.GUID, uint32(hr))
		}
		return nil
	})
}

func libraryIdentity(lib unsafe.Pointer) (LibraryIdentity, error) {
	identity, _, err := libraryAttributes(lib)
	return identity, err
}

func libraryAttributes(lib unsafe.Pointer) (LibraryIdentity, uint8, error) {
	var a *libattr
	if err := sdk(lib, 7, uintptr(unsafe.Pointer(&a))); err != nil {
		return LibraryIdentity{}, 0, err
	}
	identity := LibraryIdentity{GUID: a.GUID.String(), Major: a.Major, Minor: a.Minor, LCID: a.LCID}
	var bits uint8
	switch a.Kind {
	case 1: // SYS_WIN32
		bits = 32
	case 3: // SYS_WIN64
		bits = 64
	}
	_ = sdk(lib, 12, uintptr(unsafe.Pointer(a)))
	return identity, bits, nil
}

func containingLibraryIdentity(info unsafe.Pointer) (LibraryIdentity, error) {
	var lib unsafe.Pointer
	var index uint32
	if err := sdk(info, 18, uintptr(unsafe.Pointer(&lib)), uintptr(unsafe.Pointer(&index))); err != nil {
		return LibraryIdentity{}, err
	}
	defer drop(lib)
	return libraryIdentity(lib)
}

func loadLibrary(open func(*unsafe.Pointer) error) (Library, error) {
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	init, _, _ := ole32.NewProc("CoInitializeEx").Call(0, 2)
	if int32(init) < 0 {
		return Library{}, fmt.Errorf("COM initialization: 0x%08x", uint32(init))
	}
	defer func() { _, _, _ = ole32.NewProc("CoUninitialize").Call() }()
	var lib unsafe.Pointer
	if err := open(&lib); err != nil {
		return Library{}, err
	}
	defer drop(lib)
	identity, pointerBits, err := libraryAttributes(lib)
	if err != nil {
		return Library{}, err
	}
	l := Library{Version: 1, GUID: identity.GUID, Major: identity.Major, Minor: identity.Minor, LCID: identity.LCID}
	l.Name, err = documentation(lib, 9, -1)
	if err != nil {
		return l, err
	}
	vtable := (*[22]uintptr)(*(*unsafe.Pointer)(lib))
	count, _, _ := syscall.SyscallN(vtable[3], uintptr(lib))
	for i := uintptr(0); i < count; i++ {
		var info unsafe.Pointer
		if err := sdk(lib, 4, i, uintptr(unsafe.Pointer(&info))); err != nil {
			return l, err
		}
		t, err := extract(info, identity, pointerBits)
		drop(info)
		if err != nil {
			return l, err
		}
		if t.Kind != "" && !(t.Kind == "coclass" && t.Interface == "") {
			l.Types = append(l.Types, t)
		}
	}
	problems := l.recordProblems()
	for _, t := range l.Types {
		if t.Record != nil {
			t.Record.Unsupported = problems[strings.ToLower(t.Name)]
			if t.Record.Unsupported != "" {
				t.Record.Fields = nil
			}
		}
	}
	for i := range l.Types {
		t := &l.Types[i]
		if t.Kind == "interface" {
			for j := range t.Members {
				m := &t.Members[j]
				for _, p := range m.Parameters {
					if p.Type.Record && !l.vtableRecord(p) {
						m.Unsupported = "unavailable native record " + p.Type.Name
						break
					}
				}
			}
		}
	}
	return l, l.Validate()
}
