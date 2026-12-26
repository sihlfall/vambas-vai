// Package typelib owns immutable, portable COM reference snapshots.
// Windows extraction uses OleAut32; compiler/checker code never calls COM.
package typelib

import (
	"encoding/hex"
	"encoding/json"
	"fmt"
	"io"
	"os"
	"regexp"
	"strings"
)

type Library struct {
	Version      uint32 `json:"version"`
	Name         string `json:"name"`
	GUID         string `json:"guid"`
	Major, Minor uint16
	LCID         uint32
	Types        []Type `json:"types"`
}
type Type struct {
	Name        string     `json:"name"`
	Kind        string     `json:"kind"`                  // dispatch, interface, coclass, enum, record, alias
	VTableSlots uint16     `json:"vtableSlots,omitempty"` // Full native table size, including IUnknown.
	Creatable   bool       `json:"creatable,omitempty"`
	GUID        string     `json:"guid"`
	Interface   string     `json:"interface,omitempty"` // Coclass default interface GUID.
	Source      string     `json:"source,omitempty"`    // Coclass selected/default outgoing dispatch IID.
	Members     []Member   `json:"members,omitempty"`
	Constants   []Constant `json:"constants,omitempty"`
	Record      *Record    `json:"record,omitempty"`
	Alias       *ValueType `json:"alias,omitempty"`
}
type ValueType struct {
	Name          string           `json:"name"` // VBA scalar spelling used for Automation marshalling.
	Array         bool             `json:"array,omitempty"`
	Object        *ObjectReference `json:"object,omitempty"`        // Declared type of an object result.
	Record        bool             `json:"record,omitempty"`        // Name denotes an inline record in the same library.
	Pointer       bool             `json:"pointer,omitempty"`       // A native pointer exposed to VB as LongPtr.
	AutomationTag uint16           `json:"automationTag,omitempty"` // A scalar VARTYPE carried in a Variant.
}

type LibraryIdentity struct {
	GUID  string `json:"guid"`
	Major uint16 `json:"major"`
	Minor uint16 `json:"minor"`
	LCID  uint32 `json:"lcid"`
}

type ObjectReference struct {
	Library     LibraryIdentity `json:"library"`
	GUID        string          `json:"guid,omitempty"` // Interface IID or coclass CLSID.
	Unavailable bool            `json:"unavailable,omitempty"`
}

func (l Library) Identity() LibraryIdentity {
	return LibraryIdentity{GUID: l.GUID, Major: l.Major, Minor: l.Minor, LCID: l.LCID}.Canonical()
}

func (l LibraryIdentity) Canonical() LibraryIdentity {
	l.GUID = strings.ToLower(strings.Trim(l.GUID, "{}"))
	return l
}

type Literal struct {
	Kind string `json:"kind"`
	Text string `json:"text"`
}
type Parameter struct {
	Name                        string    `json:"name"`
	Type                        ValueType `json:"type"`
	ByRef, Optional, ParamArray bool
	Default                     *Literal `json:"default,omitempty"`
	Out                         bool     `json:"out,omitempty"` // Pure output for a native COM argument.
}
type Member struct {
	Name        string        `json:"name"`
	ID          int32         `json:"id"`
	Kind        uint16        `json:"kind"` // INVOKE_FUNC/PROPERTYGET/PROPERTYPUT/PROPERTYPUTREF.
	Result      ValueType     `json:"result"`
	Parameters  []Parameter   `json:"parameters,omitempty"`
	Unsupported string        `json:"unsupported,omitempty"`
	VTable      *VTableMethod `json:"vtable,omitempty"`
}

// VTableMethod uses a slot index and the ABI of the original type library.
// HRESULT methods expose a Sub or a trailing [out, retval] parameter
// as the VB function result.
type VTableMethod struct {
	Slot        uint16 `json:"slot"`
	PointerBits uint8  `json:"pointerBits"`
	HRESULT     bool   `json:"hresult,omitempty"`
}
type Constant struct {
	Name  string `json:"name"`
	Value int32  `json:"value"`
}
type ReferenceType struct {
	IID, CLSID  string
	VTableSlots uint16
	Members     []Member
	SourceIID   string
	Events      []Member
	EventError  string // Whole source interface is unprojectable; ordinary members remain usable.
}

var identifier = regexp.MustCompile(`^[A-Za-z_][A-Za-z_0-9]{0,254}$`)
var guid = regexp.MustCompile(`^\{?[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}\}?$`)

func ValidGUID(s string) bool {
	return guid.MatchString(s) && (strings.HasPrefix(s, "{") == strings.HasSuffix(s, "}")) && strings.ToLower(strings.Trim(s, "{}")) != "00000000-0000-0000-0000-000000000000"
}
func GUIDBytes(s string) ([16]byte, error) {
	var out [16]byte
	if s == "" {
		return out, nil
	}
	if !ValidGUID(s) {
		return out, fmt.Errorf("invalid GUID %q", s)
	}
	b, err := hex.DecodeString(strings.ReplaceAll(strings.Trim(s, "{}"), "-", ""))
	if err != nil {
		return out, err
	}
	copy(out[:], b)
	out[0], out[1], out[2], out[3] = b[3], b[2], b[1], b[0]
	out[4], out[5] = b[5], b[4]
	out[6], out[7] = b[7], b[6]
	return out, nil
}
func EqualGUID(a, b string) bool {
	return strings.EqualFold(strings.Trim(a, "{}"), strings.Trim(b, "{}"))
}
func (l Library) Validate() error {
	if l.Version != 1 || !identifier.MatchString(l.Name) || len(l.Name) > 31 || !ValidGUID(l.GUID) {
		return fmt.Errorf("invalid type-library identity")
	}
	seen := map[string]bool{}
	for _, t := range l.Types {
		key := strings.ToLower(t.Name)
		if !identifier.MatchString(t.Name) || len(t.Name) > 31 || seen[key] {
			return fmt.Errorf("invalid or duplicate reference type %q", t.Name)
		}
		seen[key] = true
		if t.Kind != "record" && t.Record != nil {
			return fmt.Errorf("unexpected record metadata for %s", t.Name)
		}
		if t.Kind != "alias" && t.Alias != nil {
			return fmt.Errorf("unexpected alias metadata for %s", t.Name)
		}
		if t.VTableSlots != 0 && (t.Kind != "interface" || t.VTableSlots < 3 || t.VTableSlots > 4096) {
			return fmt.Errorf("invalid native vtable size for %s", t.Name)
		}
		if t.Kind != "enum" && t.Kind != "record" && t.Kind != "alias" && !ValidGUID(t.GUID) {
			return fmt.Errorf("invalid IID/CLSID for %s", t.Name)
		}
		switch t.Kind {
		case "dispatch":
			members := map[string]bool{}
			ids := map[int32]string{}
			for _, m := range t.Members {
				if m.Unsupported != "" {
					continue
				}
				mk := strings.ToLower(m.Name) + fmt.Sprint(m.Kind)
				if !identifier.MatchString(m.Name) || members[mk] || m.VTable != nil || (m.Kind != 1 && m.Kind != 2 && m.Kind != 4 && m.Kind != 8) || !MemberDISPID(m.ID) && !EventDISPID(m.ID) {
					return fmt.Errorf("invalid member %s.%s", t.Name, m.Name)
				}
				if old, ok := ids[m.ID]; ok && !strings.EqualFold(old, m.Name) {
					return fmt.Errorf("duplicate DISPID in %s", t.Name)
				}
				ids[m.ID] = m.Name
				members[mk] = true
				if !validType(m.Result, true) {
					return fmt.Errorf("unsupported result type in %s.%s", t.Name, m.Name)
				}
				for i, p := range m.Parameters {
					if !identifier.MatchString(p.Name) || !validAutomationParameter(p, i == len(m.Parameters)-1) {
						return fmt.Errorf("unsupported parameter in %s.%s", t.Name, m.Name)
					}
					if p.Default != nil && (!p.Optional || !validLiteral(*p.Default)) {
						return fmt.Errorf("invalid default in %s.%s", t.Name, m.Name)
					}
				}
			}
		case "interface":
			if t.Creatable || t.Interface != "" || t.Source != "" || len(t.Constants) != 0 {
				return fmt.Errorf("invalid vtable-only interface declaration %s", t.Name)
			}
			if err := l.validateVTable(t); err != nil {
				return err
			}
		case "coclass":
			found := false
			for _, candidate := range l.Types {
				if candidate.Kind == "dispatch" && EqualGUID(candidate.GUID, t.Interface) {
					found = true
				}
			}
			if !found {
				return fmt.Errorf("coclass %s has no imported default dispatch interface", t.Name)
			}
			if t.Source != "" {
				if !ValidGUID(t.Source) {
					return fmt.Errorf("invalid outgoing IID for %s", t.Name)
				}
				found = false
				for _, candidate := range l.Types {
					if candidate.Kind != "dispatch" || !EqualGUID(candidate.GUID, t.Source) {
						continue
					}
					found = true
				}
				if !found {
					return fmt.Errorf("coclass %s has no imported outgoing dispatch interface", t.Name)
				}
			}
		case "enum":
			for _, c := range t.Constants {
				if !identifier.MatchString(c.Name) {
					return fmt.Errorf("invalid enum member %q", c.Name)
				}
			}
		case "record":
			if t.Record == nil || t.Creatable || t.Interface != "" || t.Source != "" || len(t.Members) != 0 ||
				t.GUID != "" && !ValidGUID(t.GUID) || t.Record.Unsupported != "" && len(t.Record.Fields) != 0 {
				return fmt.Errorf("invalid record declaration %s", t.Name)
			}
		case "alias":
			if t.Alias == nil || t.Alias.Name == "Void" || t.Alias.Array || t.Alias.AutomationTag != 0 || !validType(*t.Alias, true) ||
				t.Creatable || t.Interface != "" || t.Source != "" || len(t.Members) != 0 || len(t.Constants) != 0 {
				return fmt.Errorf("invalid type alias %s", t.Name)
			}
		default:
			return fmt.Errorf("unsupported reference type kind %q", t.Kind)
		}
	}
	problems := l.recordProblems()
	for _, t := range l.Types {
		if problem := problems[strings.ToLower(t.Name)]; problem != "" && t.Record.Unsupported == "" {
			return fmt.Errorf("record %s: %s", t.Name, problem)
		}
	}
	return nil
}
func validType(t ValueType, void bool) bool {
	if t.Record || t.Pointer {
		return false
	}
	if t.AutomationTag != 0 {
		return ForeignAutomationTag(t.AutomationTag) && t == (ValueType{Name: "Variant", AutomationTag: t.AutomationTag})
	}
	if ref := t.Object; ref != nil {
		return void && t.Name == "Object" && !t.Array &&
			(ref.Unavailable && ref.GUID == "" && ref.Library == (LibraryIdentity{}) ||
				!ref.Unavailable && ValidGUID(ref.GUID) && ValidGUID(ref.Library.GUID))
	}
	if t.Name == "Void" {
		return void && !t.Array
	}
	switch t.Name {
	case "Boolean", "Byte", "Integer", "Long", "LongLong", "Single", "Double", "Currency", "Date", "String", "Variant", "Object":
		return !(t.Array && t.Name == "Object")
	}
	return false
}

// ForeignAutomationTag reports the scalar types carried as Variant in imported calls.
func ForeignAutomationTag(tag uint16) bool {
	switch tag {
	case 10, 14, 16, 18, 19, 21, 23: // VT_ERROR, DECIMAL, I1, UI2, UI4, UI8, UINT
		return true
	}
	return false
}

func validAutomationParameter(p Parameter, last bool) bool {
	if p.Out {
		return false
	}
	if p.Type.Pointer {
		return p.Type == (ValueType{Name: "LongPtr", Pointer: true}) && !p.ByRef && !p.ParamArray
	}
	if !validType(p.Type, false) || p.ByRef && p.Type.AutomationTag != 0 || p.Type.Array && !p.ByRef && !p.ParamArray {
		return false
	}
	return !p.ParamArray || last && p.Type.Name == "Variant" && p.Type.Array
}
func validLiteral(l Literal) bool {
	switch l.Kind {
	case "string":
		return !strings.ContainsAny(l.Text, "\r\n\x00")
	case "boolean":
		return l.Text == "True" || l.Text == "False"
	case "number":
		return regexp.MustCompile(`^-?[0-9]+(\.[0-9]+)?([Ee][+-]?[0-9]+)?$`).MatchString(l.Text)
	case "nothing":
		return l.Text == "Nothing"
	}
	return false
}

// Clone detaches every nested slice/default from caller-owned input.
func Clone(l Library) Library {
	b, _ := json.Marshal(l)
	var out Library
	_ = json.Unmarshal(b, &out)
	return out
}
func Read(r io.Reader) (Library, error) {
	var l Library
	d := json.NewDecoder(io.LimitReader(r, 32<<20))
	d.DisallowUnknownFields()
	if err := d.Decode(&l); err != nil {
		return l, err
	}
	var extra any
	if err := d.Decode(&extra); err != io.EOF {
		return l, fmt.Errorf("trailing reference snapshot data")
	}
	return l, l.Validate()
}
func Load(path string) (Library, error) {
	if strings.EqualFold(filepathExtension(path), ".json") {
		f, err := os.Open(path)
		if err != nil {
			return Library{}, err
		}
		defer f.Close()
		return Read(f)
	}
	return loadNative(path)
}

// LoadRegistered reads a dependency from the Windows type library registry.
func LoadRegistered(identity LibraryIdentity) (Library, error) {
	library, err := loadRegistered(identity)
	if err == nil && library.Identity() != identity.Canonical() {
		return Library{}, fmt.Errorf("registered type library identity/version mismatch: %s", identity.GUID)
	}
	return library, err
}
func filepathExtension(path string) string {
	if i := strings.LastIndexByte(path, '.'); i >= 0 {
		return path[i:]
	}
	return ""
}
