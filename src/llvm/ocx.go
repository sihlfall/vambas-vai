package llvm

import (
	"crypto/sha256"
	"fmt"
	"strings"
	"unicode/utf16"

	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/internal/vbalocale"
	"sihlfall.ch/vambas-vai/ir"
)

type OCXOptions struct {
	Classes      []OCXClass
	Major, Minor uint16
}

type OCXClassKind uint32

const (
	OCXAutomation OCXClassKind = iota
	OCXControl
	OCXPropertyPage
)

type OCXClass struct {
	Class                                               ir.ClassID
	Kind                                                OCXClassKind
	Caption                                             string
	Width, Height                                       int32 // Twips.
	PagePrepare, PageSelectionChanged, PageApplyChanges ir.ProcedureID
	PageEditProperty                                    ir.ProcedureID
}

func (o OCXOptions) validate(program *ir.Program, target target, entry ir.ProcedureID) error {
	if !target.windows() || entry != 0 {
		return fmt.Errorf("OCX output requires a Windows DLL target")
	}
	if len(o.Classes) == 0 {
		return fmt.Errorf("Type=Control requires at least one publishable control, property page, or creatable class")
	}
	seen := make(map[string]bool)
	for _, c := range o.Classes {
		if c.Class == 0 || uint64(c.Class) > uint64(len(program.Classes)) || c.Kind > OCXPropertyPage ||
			c.Width < 0 || c.Height < 0 || c.Width > 1<<30 || c.Height > 1<<30 || strings.ContainsRune(c.Caption, 0) {
			return fmt.Errorf("invalid OCX class descriptor")
		}
		if err := c.validatePageCallbacks(program); err != nil {
			return err
		}
		class := program.Classes[c.Class-1]
		progid := program.Name + "." + class.Name
		key := identifiers.Fold(progid)
		if class.COM != nil || seen[key] || strings.ContainsAny(progid, "\x00\\/") ||
			len(utf16.Encode([]rune(progid))) > 255 {
			return fmt.Errorf("invalid or duplicate OCX class %q", progid)
		}
		seen[key] = true
	}
	return nil
}

func (c OCXClass) validatePageCallbacks(program *ir.Program) error {
	for _, callback := range []struct {
		id    ir.ProcedureID
		typ   ir.Scalar
		byRef bool
	}{
		{c.PagePrepare, ir.LongPtr, false},
		{c.PageSelectionChanged, ir.Void, false},
		{c.PageApplyChanges, ir.Void, false},
		{c.PageEditProperty, ir.String, true},
	} {
		if callback.id == 0 {
			continue
		}
		if c.Kind != OCXPropertyPage || c.PagePrepare == 0 || uint64(callback.id) > uint64(len(program.Procedures)) {
			return fmt.Errorf("invalid OCX property page callback")
		}
		proc := program.Procedures[callback.id-1]
		want := 1 // The first parameter is the page instance.
		if callback.typ != ir.Void {
			want = 2
		}
		if proc.Class != c.Class || proc.Receiver == 0 || proc.ReturnType.Scalar != ir.Void || len(proc.Parameters) != want {
			return fmt.Errorf("invalid OCX property page callback %q", proc.Name)
		}
		if want == 2 {
			param := proc.Slots[proc.Parameters[1]-1]
			if param.Type.Scalar != callback.typ || param.ByRef != callback.byRef {
				return fmt.Errorf("invalid OCX property page callback parameter for %q", proc.Name)
			}
		}
	}
	return nil
}

func (m *module) ocxExports(options *OCXOptions, cleanup bool) string {
	var out strings.Builder
	out.WriteString("%vba.ocx.factory = type { i32, [16 x i8], ptr }\n")
	out.WriteString("%vba.ocx.class = type { %vba.ocx.factory, ptr, ptr, i32, i32, i32, ptr, ptr, ptr, ptr }\n")
	out.WriteString("%vba.ocx.interface = type { ptr, [16 x i8], ptr, i32, ptr }\n")
	out.WriteString("%vba.ocx.coclass = type { ptr, ptr }\n")
	out.WriteString("%vba.ocx.library = type { i32, [16 x i8], i16, i16, i32, ptr, i32, ptr, i32, ptr }\n")
	n := len(options.Classes)
	var classes, interfaces, coclasses []string
	m.ocxIIDs = make(map[ir.ClassID][16]byte)
	var emitInterface func(ir.ClassID)
	emitInterface = func(id ir.ClassID) {
		if _, seen := m.ocxIIDs[id]; seen {
			return
		}
		class := m.program.Classes[id-1]
		if class.COM != nil {
			return // Its interface is provided by the imported type library.
		}
		m.ocxIIDs[id] = ocxID("interface", m.program.Name+"."+class.Name)
		name := m.localeWide("_" + class.Name)
		interfaces = append(interfaces, fmt.Sprintf("%%vba.ocx.interface { ptr %s, %s, ptr %s, i32 0, ptr null }",
			classPointer(id), guidConstant(m.classIID(class)), name))
		for _, iface := range class.Interfaces {
			emitInterface(iface.Class)
		}
	}
	for i, c := range options.Classes {
		class := m.program.Classes[c.Class-1]
		progid := m.program.Name + "." + class.Name
		if class.COMEvents != nil && class.COMEvents.IID == ([16]byte{}) {
			m.classEvents[class.ID-1].com.iid = ocxID("events", progid)
		}
		entry := func(id ir.ProcedureID) string {
			if id == 0 {
				return "null"
			}
			return procedureEntryName(m.program.Procedures[id-1])
		}
		classes = append(classes, fmt.Sprintf("%%vba.ocx.class { %%vba.ocx.factory { i32 1, %s, ptr %s }, ptr %s, ptr %s, i32 %d, i32 %d, i32 %d, ptr %s, ptr %s, ptr %s, ptr %s }",
			guidConstant(ocxID("class", progid)), classPointer(c.Class), m.localeWide(progid), m.localeWide(c.Caption), c.Kind, c.Width, c.Height,
			entry(c.PagePrepare), entry(c.PageSelectionChanged), entry(c.PageApplyChanges), entry(c.PageEditProperty)))
		coclasses = append(coclasses, fmt.Sprintf("%%vba.ocx.coclass { ptr %s, ptr getelementptr ([%d x %%vba.ocx.class], ptr @vba.ocx.classes, i32 0, i32 %d, i32 0) }",
			m.localeWide(class.Name), n, i))
		emitInterface(c.Class)
	}
	fmt.Fprintf(&out, "@vba.ocx.classes = private constant [%d x %%vba.ocx.class] [%s]\n", n, strings.Join(classes, ", "))
	fmt.Fprintf(&out, "@vba.ocx.coclasses = private constant [%d x %%vba.ocx.coclass] [%s]\n", n, strings.Join(coclasses, ", "))
	fmt.Fprintf(&out, "@vba.ocx.interfaces = private constant [%d x %%vba.ocx.interface] [%s]\n", len(interfaces), strings.Join(interfaces, ", "))
	fmt.Fprintf(&out, "@vba.ocx.library = private constant %%vba.ocx.library { i32 2, %s, i16 %d, i16 %d, i32 0, ptr %s, i32 %d, ptr @vba.ocx.interfaces, i32 %d, ptr @vba.ocx.coclasses }\n",
		guidConstant(ocxID("library", m.program.Name)), options.Major, options.Minor, m.localeWide(m.program.Name), len(interfaces), n)
	_, chain, _ := (vbalocale.Settings{SystemLocaleFrom: strings.Join(m.program.SystemLocaleFrom, ","), Tables: m.program.Locales}).Resolve()
	locale := m.cstring(strings.Join(chain, ","))
	count := fmt.Sprintf("%s %d", m.target.sizeType(), len(classes))
	cc := m.target.foreignCC()
	clear := "null"
	if cleanup {
		clear = "@vba.project.clear"
	}
	fmt.Fprintf(&out, `declare i32 @vbv_ocx_get_class_object_v3(ptr, %s, ptr, ptr, ptr, ptr, ptr)
declare i32 @vbv_ocx_can_unload(ptr, %s, ptr, ptr)
declare i32 @vbv_ocx_register(ptr, %s, i32)
define dllexport %s i32 @DllGetClassObject(ptr %%clsid, ptr %%iid, ptr %%out) {
  %%hr = call i32 @vbv_ocx_get_class_object_v3(ptr @vba.ocx.classes, %s, ptr %%clsid, ptr %%iid, ptr %%out, ptr %s, ptr @vba.ocx.library)
  ret i32 %%hr
}
define dllexport %s i32 @DllCanUnloadNow() {
  %%hr = call i32 @vbv_ocx_can_unload(ptr @vba.ocx.classes, %s, ptr @vba.ocx.library, ptr %s)
  ret i32 %%hr
}
define dllexport %s i32 @DllRegisterServer() {
  %%hr = call i32 @vbv_ocx_register(ptr @vba.ocx.classes, %s, i32 1)
  ret i32 %%hr
}
define dllexport %s i32 @DllUnregisterServer() {
  %%hr = call i32 @vbv_ocx_register(ptr @vba.ocx.classes, %s, i32 0)
  ret i32 %%hr
}
`, m.target.sizeType(), m.target.sizeType(), m.target.sizeType(), cc, count, locale, cc, count, clear, cc, count, cc, count)
	return out.String()
}

func ocxID(kind, name string) [16]byte {
	hash := sha256.Sum256([]byte("vambas.ocx." + kind + ".v1\x00" + identifiers.Fold(name)))
	id := [16]byte(hash[:16])
	id[7] = id[7]&0x0f | 0x80 // Version 8 UUID, in the Windows GUID byte order.
	id[8] = id[8]&0x3f | 0x80
	return id
}
