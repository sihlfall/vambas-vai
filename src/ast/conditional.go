package ast

import "sihlfall.ch/vambas-vai/core"

// Conditional compilation metadata is not ordinary syntax and is not traversed
// by ForEachChild. Scalar values are immutable; the evaluator supplies them.
type ConditionalValueKind uint8

const (
	ConditionalEmpty ConditionalValueKind = iota
	ConditionalBoolean
	ConditionalInteger
	ConditionalLong
	ConditionalLongLong
	ConditionalSingle
	ConditionalDouble
	ConditionalString
	ConditionalNull
	ConditionalByte
	ConditionalCurrency
	ConditionalDate
	ConditionalNothing
)

type ConditionalValue interface {
	Kind() ConditionalValueKind
	IsVariant() bool
	Int64() (int64, bool)
	Float64() (float64, bool)
	Text() (string, bool)
	String() string
}

type ConditionalDirectiveKind uint8

const (
	ConditionalConstDirective ConditionalDirectiveKind = iota
	ConditionalIfDirective
	ConditionalElseIfDirective
	ConditionalElseDirective
	ConditionalEndIfDirective
	ConditionalUnknownDirective
)

type ConditionalDirective struct {
	References                 []ConditionalReference
	Kind                       ConditionalDirectiveKind
	Range                      core.TextRange
	Name                       string
	NameRange, ExpressionRange core.TextRange
	Parent, Group              int              // Directive indices; -1 means no enclosing/owning group.
	Value                      ConditionalValue // Nil for directives with no evaluated expression.
	Evaluated, Selected        bool
	LocaleDependent            bool // An evaluated coercion used the #If locale.
}

type ConditionalBinding struct {
	Origin string // "built-in", "project", or "module".
	Name   string
	Range  core.TextRange
	Value  ConditionalValue
}

type ConditionalReference struct {
	Name        string
	Range       core.TextRange
	Value       ConditionalValue
	Origin      string
	Declaration core.TextRange // Undefined for built-ins, project, or missing names.
}

type ConditionalCompilation struct {
	Locale            string
	DateReferenceYear int
	Environment       map[string]ConditionalBinding
	HasErrors         bool
	Profile           string
	Directives        []ConditionalDirective
	ExcludedRanges    []core.TextRange
	Bindings          map[string]ConditionalBinding
}
