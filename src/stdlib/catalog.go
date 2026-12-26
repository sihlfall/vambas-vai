// Package stdlib describes ambient VBA declarations without depending on the
// syntax tree, checker, IR, or native runtime. Additional families can migrate
// independently while preserving their existing declaration contracts.
package stdlib

import (
	"slices"
	"strings"

	"sihlfall.ch/vambas-vai/identifiers"
)

// MemberID is a declaration identity, not an opcode or an index into the catalog.
// Keep assigned values stable when declarations are reordered or added.
type MemberID uint16

const (
	None               MemberID = 0
	AscW               MemberID = 1
	StrComp            MemberID = 2
	InStr              MemberID = 3
	Left               MemberID = 4
	LeftString         MemberID = 5
	StringRepeat       MemberID = 6
	StringRepeatString MemberID = 7
	Split              MemberID = 8
	IIf                MemberID = 9
	BinaryCompare      MemberID = 10
	Len                MemberID = 11
	LenB               MemberID = 12
	ChrW               MemberID = 13
	Mid                MemberID = 14
	MidString          MemberID = 15
	VarType            MemberID = 16
	IsEmpty            MemberID = 17
	IsNull             MemberID = 18
	CVar               MemberID = 19
	CInt               MemberID = 20
	CLng               MemberID = 21
	CBool              MemberID = 22
	CStr               MemberID = 23
	CSng               MemberID = 24
	CDbl               MemberID = 25
	IsMissing          MemberID = 26
	IsArray            MemberID = 27
	LBound             MemberID = 28
	UBound             MemberID = 29
	ObjectError        MemberID = 30
	NullString         MemberID = 31
	NullChar           MemberID = 32
	CrLf               MemberID = 33
	Cr                 MemberID = 34
	Lf                 MemberID = 35
	Tab                MemberID = 36
	Back               MemberID = 37
	FormFeed           MemberID = 38
	VerticalTab        MemberID = 39
	Err                MemberID = 45
	ErrRaise           MemberID = 46
	ErrClear           MemberID = 47
	ErrNumber          MemberID = 48
	ErrDescription     MemberID = 49
	ErrSource          MemberID = 50
	ErrHelpFile        MemberID = 51
	ErrHelpContext     MemberID = 52
	CreateObject       MemberID = 53
	CByte              MemberID = 54
	CVErr              MemberID = 55
	IsError            MemberID = 56
	ByteType           MemberID = 57
	ErrorType          MemberID = 58
	CDate              MemberID = 59
	CVDate             MemberID = 60
	CCur               MemberID = 61
	CDec               MemberID = 62
	DateType           MemberID = 63
	CurrencyType       MemberID = 64
	DecimalType        MemberID = 65
	// 66..318 are the inventory constants in constant_ids.go.
	Right       MemberID = 319
	RightString MemberID = 320
	LTrim       MemberID = 321
	LTrimString MemberID = 322
	RTrim       MemberID = 323
	RTrimString MemberID = 324
	Trim        MemberID = 325
	TrimString  MemberID = 326
	Space       MemberID = 327
	SpaceString MemberID = 328
	StrReverse  MemberID = 329
	Atn         MemberID = 330
	Cos         MemberID = 331
	Exp         MemberID = 332
	Log         MemberID = 333
	Sin         MemberID = 334
	Sqr         MemberID = 335
	Tan         MemberID = 336
	QBColor     MemberID = 337
	RGB         MemberID = 338
	Abs         MemberID = 339
	Sgn         MemberID = 340
	Int         MemberID = 341
	Fix         MemberID = 342
	IsObject    MemberID = 343
	InStrRev    MemberID = 344
	Replace     MemberID = 345
	IsNumeric   MemberID = 346
	IsDate      MemberID = 347
	Join        MemberID = 348
	Filter      MemberID = 349
	Round       MemberID = 350
	DateSerial  MemberID = 351
	TimeSerial  MemberID = 352
	Year        MemberID = 353
	Month       MemberID = 354
	Day         MemberID = 355
	Hour        MemberID = 356
	Minute      MemberID = 357
	Second      MemberID = 358
	Weekday     MemberID = 359
	DateValue   MemberID = 360
	TimeValue   MemberID = 361
	DatePart    MemberID = 362
	DateAdd     MemberID = 363
	DateDiff    MemberID = 364
	Hex         MemberID = 365
	HexString   MemberID = 366
	Oct         MemberID = 367
	OctString   MemberID = 368
	Str         MemberID = 369
	StrString   MemberID = 370
	Val         MemberID = 371
	TypeName    MemberID = 372
	ChrWString  MemberID = 373
	Error       MemberID = 374
	ErrorString MemberID = 375
	Partition   MemberID = 376
	Choose      MemberID = 377
	Switch      MemberID = 378
	SLN         MemberID = 379
	SYD         MemberID = 380
	DDB         MemberID = 381
	FV          MemberID = 382
	PV          MemberID = 383
	Pmt         MemberID = 384
	NPer        MemberID = 385
	IPmt        MemberID = 386
	PPmt        MemberID = 387
	Rate        MemberID = 388
	NPV         MemberID = 389
	IRR         MemberID = 390
	MIRR        MemberID = 391

	FormatNumber    MemberID = 392
	FormatPercent   MemberID = 393
	FormatCurrency  MemberID = 394
	FreeFile        MemberID = 395
	EOF             MemberID = 396
	Seek            MemberID = 397
	LOF             MemberID = 398
	Loc             MemberID = 399
	FileAttr        MemberID = 400
	FileLen         MemberID = 401
	FileDateTime    MemberID = 402
	GetAttr         MemberID = 403
	CurDir          MemberID = 404
	CurDirString    MemberID = 405
	Dir             MemberID = 406
	ChDir           MemberID = 407
	ChDrive         MemberID = 408
	FileCopy        MemberID = 409
	Kill            MemberID = 410
	MkDir           MemberID = 411
	RmDir           MemberID = 412
	SetAttr         MemberID = 413
	IUnknown        MemberID = 415
	ErrLastDllError MemberID = 416
	CallByName      MemberID = 417
	CLngLng         MemberID = 418
	CLngPtr         MemberID = 419
	Array           MemberID = 420
	Chr             MemberID = 421
	ChrString       MemberID = 422
	Asc             MemberID = 423
	LCase           MemberID = 424
	LCaseString     MemberID = 425
	UCase           MemberID = 426
	UCaseString     MemberID = 427
	Rnd             MemberID = 428
	Now             MemberID = 429
	GetObject       MemberID = 430
	StrPtr          MemberID = 431
	VarPtr          MemberID = 432
	FormatString    MemberID = 433
	InStrB          MemberID = 434
	MidBString      MemberID = 435
	Randomize       MemberID = 436
	AscB            MemberID = 437
	ObjPtr          MemberID = 438
	Command         MemberID = 439
	CommandString   MemberID = 440
	Timer           MemberID = 441
	StrConv         MemberID = 442
	MsgBox          MemberID = 443
	InputBox        MemberID = 444
	InputBoxString  MemberID = 445
	DoEvents        MemberID = 446
	Debug           MemberID = 447
	DebugAssert     MemberID = 448
	// 449..454 are the VB library constants in vb.go.
	Format         MemberID = 455
	FormatDateTime MemberID = 456
	Date           MemberID = 457
	Shell          MemberID = 458
	Environ        MemberID = 527
	EnvironString  MemberID = 528
	DateString     MemberID = 549
	TimeString     MemberID = 550
	Time           MemberID = 551
	AppActivate    MemberID = 613
	Beep           MemberID = 614
	ChrB           MemberID = 615
	ChrBString     MemberID = 616
	MonthName      MemberID = 617
	WeekdayName    MemberID = 618
	LoadResData    MemberID = 623
)

// TypeKind describes a language type, independently of its native layout.
// This initial set covers only the declarations migrated into the catalog.
type TypeKind uint8

const (
	TypeInvalid TypeKind = iota
	TypeVariant
	TypeInteger
	TypeLong
	TypeString
	TypeBoolean
	TypeSingle
	TypeDouble
	TypeObject
	TypeByte
	TypeDate
	TypeCurrency
	TypeVoid // A catalog procedure with no result.
	TypeLongLong
	TypeLongPtr
)

type Type struct {
	Kind  TypeKind
	Array bool
}

type LiteralKind uint8

const (
	NoLiteral LiteralKind = iota
	NumericLiteral
	StringLiteral
	NullStringLiteral // Null string pointer; distinct from an ordinary empty String.
)

// Literal stores declaration data, never an AST node shared between projects.
type Literal struct {
	Kind LiteralKind
	Text string
}

// An Optional Variant with NoLiteral retains Missing rather than an explicit
// Empty value. ByRef is explicit; the zero value describes a ByVal parameter.
type Parameter struct {
	Name       string
	Type       Type
	Optional   bool
	ByRef      bool
	Default    Literal
	ArrayInput bool // Variant formal accepting direct owned String()/Variant() snapshots.
	ParamArray bool // Final Variant() formal; library calls prepare value snapshots.
}

// CallKind selects a semantic argument-preparation contract, not a native ABI.
type CallKind uint8

const (
	SpecializedCall CallKind = iota
	SnapshotCall             // Prepared Variant values in formal order; exact declared result.
	TypedCall                // Declared scalars, snapshots, and supported array references; scalars remain unboxed.
	VariadicCall             // Declared fixed scalars followed by Variant value snapshots.
)

type Function struct {
	ID         MemberID
	Module     string
	Name       string
	Result     Type // TypeVoid denotes a Sub procedure.
	Parameters []Parameter
	Section    string // Section in the pinned MS-VBAL revision used by the inventory.
	Call       CallKind
	// Language built-ins are tracked separately from the section 6 library
	// inventory. They have no procedural Module or section 6 Section.
	LanguageBuiltin bool
}

type Constant struct {
	ID      MemberID
	Owner   string // The defining enum or procedural module.
	Name    string
	Type    Type
	Value   Literal
	Section string
}

type Module struct {
	Name    string
	Section string
}

type Enum struct {
	Name    string
	Section string
}

// Enums returns fresh descriptors for the predefined enum namespaces/types.
// Members remain in Constants, with their defining enum recorded as Owner.
func Enums() []Enum { return slices.Clone(enums[:]) }

// MemberKind preserves the current synthetic declaration forms.
// Err state uses writable variables and a read-only LastDllError getter.
// These forms do not imply that every inventory property/accessor is supported.
type MemberKind uint8

const (
	SubMember MemberKind = iota
	GetMember
	VariableMember
)

type ClassMember struct {
	ID         MemberID
	Name       string
	Kind       MemberKind
	Type       Type // Result or variable type; unused for SubMember.
	Parameters []Parameter
	Section    string
}

type Class struct {
	ID                MemberID
	Name              string
	Section           string
	Members           []ClassMember
	DefaultMember     MemberID
	EnumerationMember MemberID
	// Singleton retains Err's existing namespace/value declaration model rather
	// than introducing construction or a source-visible instance type.
	Singleton bool
}

// Classes returns independent class, member, and parameter descriptors.
func Classes() []Class {
	result := slices.Clone(classes[:])
	for i := range result {
		result[i].Members = slices.Clone(result[i].Members)
		for j := range result[i].Members {
			result[i].Members[j].Parameters = slices.Clone(result[i].Members[j].Parameters)
		}
	}
	return result
}

// Modules returns independent procedural-module descriptors. Enum owners and
// language built-ins are deliberately separate from procedural modules.
func Modules() []Module { return slices.Clone(modules[:]) }

// Functions returns independent callable descriptors, including Sub procedures
// (TypeVoid results) and their parameter slices.
// Callers may adapt them without changing the catalog seen by other Programs.
func Functions() []Function {
	result := append([]Function(nil), stringFunctions[:]...)
	result = append(result, interactionFunctions[:]...)
	result = append(result, conversionFunctions[:]...)
	result = append(result, informationFunctions[:]...)
	result = append(result, mathFunctions[:]...)
	result = append(result, dateTimeFunctions[:]...)
	result = append(result, financialFunctions[:]...)
	result = append(result, fileSystemFunctions[:]...)
	result = append(result, languageFunctions[:]...)
	for i := range result {
		result[i].Parameters = slices.Clone(result[i].Parameters)
	}
	return result
}

var stringIntrinsicNames = func() map[string]bool {
	names := make(map[string]bool)
	for _, function := range Functions() {
		if strings.HasSuffix(function.Name, "$") && function.Result.Kind == TypeString {
			names[identifiers.Fold(function.Name)] = true
		}
	}
	return names
}()

// IsStringIntrinsicName reports whether name is a cataloged $-suffixed intrinsic.
func IsStringIntrinsicName(name string) bool {
	return stringIntrinsicNames[identifiers.Fold(name)]
}

// VB6 can resolve an unqualified call with arguments past a parameterless
// scalar property named Left. The other tested String intrinsics keep the
// ordinary declaration selected by lexical lookup.
func VB6ScalarGetterFallback(id MemberID) bool {
	return id == Left || id == LeftString
}

func Constants() []Constant {
	result := slices.Clone(constants[:])
	return append(result, inventoryConstants[:]...)
}

func variant(name string) Parameter {
	return Parameter{Name: name, Type: Type{Kind: TypeVariant}}
}

func long(name string) Parameter {
	return Parameter{Name: name, Type: Type{Kind: TypeLong}}
}

func optional(name string, value Literal) Parameter {
	return Parameter{Name: name, Type: Type{Kind: TypeVariant}, Optional: true, Default: value}
}

func number(text string) Literal { return Literal{Kind: NumericLiteral, Text: text} }
func text(value string) Literal  { return Literal{Kind: StringLiteral, Text: value} }
