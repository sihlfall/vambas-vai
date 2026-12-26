package compiler

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/typelib"
)

type ReferenceType = typelib.ReferenceType

const (
	stdoleLibraryGUID = "00020430-0000-0000-c000-000000000046"
	stdFontCLSID      = "0be35203-8f91-11ce-9de3-00aa004bb851"
	stdFontDispatch   = "bef6e003-a874-101a-8bba-00aa00300cab"
)

type referenceProjection struct {
	ReferenceType
	dispatch     bool
	alias        bool
	memberNames  map[string]bool
	resultErrors map[referenceMember]string
}

type referenceMember struct {
	name   string
	getter bool
}

// ReferenceType returns detached metadata for one generated declaration file.
func (p *Program) ReferenceType(file *ast.SourceFile) (ReferenceType, bool) {
	entry, ok := p.references[file.FileName]
	if !ok || entry.alias {
		return ReferenceType{}, false
	}
	t := entry.ReferenceType
	copy := typelib.Clone(typelib.Library{Types: []typelib.Type{{Members: t.Members}, {Members: t.Events}}})
	t.Members = copy.Types[0].Members
	t.Events = copy.Types[1].Members
	return t, true
}

func (p *Program) AllowsImportedNameLookup(file *ast.SourceFile, name string) bool {
	entry, ok := p.references[file.FileName]
	return ok && !entry.memberNames[ast.SymbolNameKey(name)]
}

func (p *Program) ImportedPointerParameter(decl *ast.Node, parameter int) (pointer, vtable bool) {
	file := ast.SourceFileOf(decl)
	if file == nil || !file.ImportedCOM {
		return false, false
	}
	entry := p.references[file.FileName]
	name := ast.DeclarationName(decl).AsIdentifier().Text
	kind := uint16(1)
	switch decl.Kind {
	case ast.KindGetAccessor:
		kind = 2
	case ast.KindLetAccessor:
		kind = 4
	case ast.KindSetAccessor:
		kind = 8
	}
	for _, m := range entry.Members {
		if m.Unsupported == "" && m.Kind == kind && ast.SymbolNameKey(m.Name) == ast.SymbolNameKey(name) {
			return parameter >= 0 && parameter < len(m.Parameters) && m.Parameters[parameter].Type.Pointer, m.VTable != nil
		}
	}
	return false, false
}

func (p *Program) ImportedResultError(declaration *ast.Node) string {
	file := ast.SourceFileOf(declaration)
	if file == nil {
		return ""
	}
	entry, ok := p.references[file.FileName]
	if !ok || len(entry.resultErrors) == 0 {
		return ""
	}
	name := ast.DeclarationName(declaration).AsIdentifier().Text
	return entry.resultErrors[referenceMember{ast.SymbolNameKey(name), declaration.Kind == ast.KindGetAccessor}]
}

func (p *Program) ImportedImplementation(file *ast.SourceFile) ([16]byte, string) {
	entry := p.references[file.FileName]
	iid, _ := typelib.GUIDBytes(entry.IID)
	if iid == ([16]byte{}) || typelib.EqualGUID(entry.IID, "00000000-0000-0000-c000-000000000046") ||
		typelib.EqualGUID(entry.IID, "00020400-0000-0000-c000-000000000046") {
		return iid, "Implements requires an imported interface with a distinct COM IID"
	}
	declarations := 0
	for _, statement := range file.Statements.Nodes {
		if ast.IsProcedureDeclaration(statement) {
			declarations++
		}
	}
	if declarations != len(entry.Members) || len(entry.resultErrors) != 0 {
		return iid, "Implements requires all members of the imported interface to be available"
	}
	if entry.dispatch {
		return iid, ""
	}
	if entry.VTableSlots < 3 || int(entry.VTableSlots)-3 != len(entry.Members) {
		return iid, "Implements requires the complete imported COM vtable layout"
	}
	for _, member := range entry.Members {
		method := member.VTable
		if method == nil || method.Slot < 3 || method.Slot >= entry.VTableSlots || !method.HRESULT {
			return iid, "Unsupported native COM implementation signature for " + member.Name
		}
	}
	return iid, ""
}

type referenceTypeIdentity struct {
	library typelib.LibraryIdentity
	guid    [16]byte
}

func referenceTypeNames(libraries []typelib.Library) map[referenceTypeIdentity]string {
	names := make(map[referenceTypeIdentity]string)
	interfaces := make(map[referenceTypeIdentity]string)
	for _, library := range libraries {
		for _, t := range library.Types {
			if t.Kind != "dispatch" && t.Kind != "coclass" && t.Kind != "interface" {
				continue
			}
			guid, _ := typelib.GUIDBytes(t.GUID) // Libraries have been validated.
			key := referenceTypeIdentity{library.Identity(), guid}
			group := names
			if t.Kind == "interface" {
				group = interfaces
			}
			if _, exists := group[key]; exists {
				group[key] = "" // The identity must identify exactly one projected type.
			} else {
				group[key] = fmt.Sprintf("[%s].[%s]", library.Name, t.Name)
			}
		}
	}
	// Retain the established Automation projection when a dual interface
	// appears in both forms with one IID.
	for key, name := range interfaces {
		if _, exists := names[key]; !exists {
			names[key] = name
		}
	}
	return names
}

func referenceResultName(result typelib.ValueType, names map[referenceTypeIdentity]string) (string, string) {
	ref := result.Object
	if ref == nil {
		return result.Name, ""
	}
	if ref.Unavailable {
		return result.Name, "The imported member's declared result type could not be loaded"
	}
	guid, _ := typelib.GUIDBytes(ref.GUID)
	if name := names[referenceTypeIdentity{ref.Library.Canonical(), guid}]; name != "" {
		return name, ""
	}
	return result.Name, fmt.Sprintf("The imported member's result type %s is unavailable from type library %s version %d.%d (LCID %d)", ref.GUID, ref.Library.GUID, ref.Library.Major, ref.Library.Minor, ref.Library.LCID)
}

func isStdFont(l typelib.Library, t typelib.Type) bool {
	return t.Kind == "coclass" && l.Major == 2 && l.Minor == 0 &&
		typelib.EqualGUID(l.GUID, stdoleLibraryGUID) && typelib.EqualGUID(t.GUID, stdFontCLSID) &&
		typelib.EqualGUID(t.Interface, stdFontDispatch)
}

func referenceEvents(l typelib.Library, coclass typelib.Type) (string, []typelib.Member) {
	iid := coclass.Source
	// Some stdole 2.0 libraries omit the outgoing interface from StdFont's
	// coclass metadata. Its documented IFontEventsDisp connection point
	// still uses the dispatch contract supplied by the library.
	if iid == "" && isStdFont(l, coclass) {
		iid = "4ef6100a-af88-11d0-9846-00c04fc29993"
	}
	if iid == "" {
		return "", nil
	}
	for _, candidate := range l.Types {
		if candidate.Kind == "dispatch" && typelib.EqualGUID(candidate.GUID, iid) {
			return iid, candidate.Members
		}
	}
	return "", nil
}

func referenceSources(l typelib.Library, names map[referenceTypeIdentity]string) ([]SourceFileInput, map[string]referenceProjection) {
	var files []SourceFileInput
	metadata := map[string]referenceProjection{}
	for index, t := range l.Types {
		var body strings.Builder
		kind := ast.ModuleKindClass
		entry := referenceProjection{
			ReferenceType: ReferenceType{IID: t.GUID, Members: t.Members, VTableSlots: t.VTableSlots},
			dispatch:      t.Kind == "dispatch" || t.Kind == "coclass",
		}
		if t.Kind == "coclass" {
			if t.Creatable {
				entry.CLSID = t.GUID
			}
			entry.IID = t.Interface
			entry.SourceIID, entry.Events = referenceEvents(l, t)
			entry.EventError = outgoingError(entry.Events)
			if entry.EventError != "" {
				entry.Events = nil
			}
			for _, i := range l.Types {
				if i.Kind == "dispatch" && typelib.EqualGUID(i.GUID, t.Interface) {
					entry.Members = i.Members
					break
				}
			}
		}
		switch t.Kind {
		case "alias":
			target, problem := referenceResultName(*t.Alias, names)
			if problem != "" {
				continue
			}
			kind = ast.ModuleKindStandard
			entry.alias = true
			fmt.Fprintf(&body, "Public [%s] As %s\n", t.Name, target)
		case "enum":
			kind = ast.ModuleKindStandard
			fmt.Fprintf(&body, "Public Enum [%s]\n", t.Name)
			for _, c := range t.Constants {
				fmt.Fprintf(&body, " [%s] = %d\n", c.Name, c.Value)
			}
			body.WriteString("End Enum\n")
		case "record":
			if t.Record.Unsupported != "" {
				continue
			}
			kind = ast.ModuleKindStandard
			fmt.Fprintf(&body, "Public Type [%s]\n", t.Name)
			for _, field := range t.Record.Fields {
				fmt.Fprintf(&body, " [%s]", field.Name)
				if b := field.Bounds; b != nil {
					fmt.Fprintf(&body, "(%d To %d)", b.Lower, int64(b.Lower)+int64(b.Count)-1)
				}
				if field.IsScalar() {
					fmt.Fprintf(&body, " As %s\n", field.Type)
				} else {
					fmt.Fprintf(&body, " As [%s].[%s]\n", l.Name, field.Type)
				}
			}
			body.WriteString("End Type\n")
		default:
			entry.memberNames = make(map[string]bool, len(entry.Members))
			body.WriteString("Option Explicit\n")
			for _, event := range entry.Events {
				fmt.Fprintf(&body, "Public Event [%s](", event.Name)
				for i, parameter := range event.Parameters {
					if i != 0 {
						body.WriteString(", ")
					}
					mode := "ByVal"
					if parameter.ByRef {
						mode = "ByRef"
					}
					fmt.Fprintf(&body, "%s [%s]", mode, parameter.Name)
					if parameter.Type.Array {
						body.WriteString("()")
					}
					fmt.Fprintf(&body, " As %s", parameter.Type.Name)
				}
				body.WriteString(")\n")
			}
			for _, m := range entry.Members {
				key := ast.SymbolNameKey(m.Name)
				entry.memberNames[key] = true
				if m.Unsupported != "" {
					continue
				}
				paramArray := false
				parameterTypes := make([]string, len(m.Parameters))
				available := true
				for i, p := range m.Parameters {
					paramArray = paramArray || p.ParamArray
					var problem string
					parameterTypes[i], problem = referenceResultName(p.Type, names)
					available = available && problem == ""
				}
				if paramArray || !available {
					continue
				}
				procedure, end := "Function", "Function"
				switch m.Kind {
				case 1:
					if m.Result.Name == "Void" {
						procedure, end = "Sub", "Sub"
					}
				case 2:
					procedure, end = "Property Get", "Property"
				case 4:
					procedure, end = "Property Let", "Property"
				case 8:
					procedure, end = "Property Set", "Property"
				}
				fmt.Fprintf(&body, "Public %s [%s](", procedure, m.Name)
				for i, p := range m.Parameters {
					if i > 0 {
						body.WriteString(", ")
					}
					if p.ParamArray {
						body.WriteString("ParamArray ")
					} else {
						if p.Optional {
							body.WriteString("Optional ")
						}
						if p.ByRef {
							body.WriteString("ByRef ")
						} else {
							body.WriteString("ByVal ")
						}
					}
					fmt.Fprintf(&body, "[%s]", p.Name)
					if p.Type.Array {
						body.WriteString("()")
					}
					if p.Type.Record {
						fmt.Fprintf(&body, " As [%s].[%s]", l.Name, p.Type.Name)
					} else {
						fmt.Fprintf(&body, " As %s", parameterTypes[i])
					}
					if p.Default != nil {
						value := p.Default.Text
						if p.Default.Kind == "string" {
							value = `"` + strings.ReplaceAll(value, `"`, `""`) + `"`
						}
						fmt.Fprintf(&body, " = %s", value)
					}
				}
				body.WriteString(")")
				if m.Result.Name != "Void" {
					name, problem := referenceResultName(m.Result, names)
					if problem != "" {
						if entry.resultErrors == nil {
							entry.resultErrors = make(map[referenceMember]string)
						}
						entry.resultErrors[referenceMember{key, m.Kind == 2}] = problem
					}
					fmt.Fprintf(&body, " As %s", name)
					if m.Result.Array {
						body.WriteString("()")
					}
				}
				body.WriteByte('\n')
				if m.VTable == nil && (m.ID == 0 || m.ID == -4) {
					fmt.Fprintf(&body, "Attribute [%s].VB_UserMemId = %d\n", m.Name, m.ID)
				}
				fmt.Fprintf(&body, "End %s\n", end)
			}
		}
		name := fmt.Sprintf("@references/%s/%s.%s", l.Name, t.Name, map[bool]string{true: "bas", false: "cls"}[kind == ast.ModuleKindStandard])
		moduleName := t.Name
		switch t.Kind {
		case "alias":
			moduleName = fmt.Sprintf("VambasReferenceAlias%d", index)
		case "enum":
			moduleName = fmt.Sprintf("VambasReferenceEnum%d", index)
		case "record":
			moduleName = fmt.Sprintf("VambasReferenceRecord%d", index)
		}
		files = append(files, SourceFileInput{FileName: name, Text: body.String(), ModuleName: moduleName, ModuleKind: kind})
		if kind == ast.ModuleKindClass || entry.alias {
			metadata[name] = entry
		}
	}
	return files, metadata
}

// A selected source interface must be projected completely. Unsupported events
// cannot silently disappear from a WithEvents declaration, but do not prevent
// ordinary method calls on the containing coclass.
func outgoingError(members []typelib.Member) string {
	for _, m := range members {
		if m.Unsupported != "" || m.Kind != 1 || m.Result.Name != "Void" || m.Result.Array || !typelib.EventDISPID(m.ID) || strings.Contains(m.Name, "_") || len(m.Parameters) > 60 {
			return "unsupported outgoing event " + m.Name
		}
		for _, p := range m.Parameters {
			if p.Optional || p.ParamArray {
				return "unsupported optional outgoing parameter in " + m.Name
			}
		}
	}
	return ""
}
