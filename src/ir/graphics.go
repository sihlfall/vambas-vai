package ir

import "fmt"

type GraphicsKind uint8

const (
	GraphicsLine GraphicsKind = iota
	GraphicsPSet
	GraphicsCircle
	GraphicsScale
)

func (k GraphicsKind) String() string {
	switch k {
	case GraphicsLine:
		return "Line"
	case GraphicsPSet:
		return "PSet"
	case GraphicsCircle:
		return "Circle"
	case GraphicsScale:
		return "Scale"
	default:
		return "Invalid"
	}
}

type GraphicsBox uint8

const (
	GraphicsNoBox GraphicsBox = iota
	GraphicsBoxOutline
	GraphicsBoxFilled
)

type GraphicsOptional uint8

const (
	GraphicsColor GraphicsOptional = 1 << iota
	GraphicsStartAngle
	GraphicsEndAngle
	GraphicsAspect
)

// GraphicsOperation describes a host drawing operation without prescribing an
// API or surface layout. Args are the optional Object receiver, coordinate pairs
// in source order (Single, Single), Circle radius (Single), then present optional
// arguments in bit order (Long color; Single start/end angle and aspect).
// A missing receiver selects the default drawing surface. Line has one endpoint
// or two points; PSet/Circle have one point; Scale has two points or resets with
// zero. StepStart is relative positioning on the first point except that a Line
// with only its endpoint uses StepEnd. StepEnd is the second point's Step flag.
type GraphicsOperation struct {
	Kind               GraphicsKind
	Receiver           bool
	Points             uint8
	StepStart, StepEnd bool
	Optional           GraphicsOptional
	Box                GraphicsBox
}

const GraphicsEffects = MayRaise | CallsExternal | WritesStorage | ManagesLifetime

// OperandTypes validates the operation's static shape and defines its signature.
func (g GraphicsOperation) OperandTypes() ([]Type, error) {
	valid := g.Box <= GraphicsBoxFilled
	allowed := GraphicsColor
	switch g.Kind {
	case GraphicsLine:
		valid = valid && (g.Points == 1 || g.Points == 2) && (!g.StepStart || g.Points == 2)
	case GraphicsPSet, GraphicsCircle:
		if g.Kind == GraphicsCircle {
			allowed |= GraphicsStartAngle | GraphicsEndAngle | GraphicsAspect
		}
		valid = valid && g.Points == 1 && !g.StepEnd && g.Box == GraphicsNoBox
	case GraphicsScale:
		valid = valid && (g.Points == 0 || g.Points == 2) && !g.StepStart && !g.StepEnd && g.Optional == 0 && g.Box == GraphicsNoBox
	default:
		valid = false
	}
	if !valid || g.Optional&^allowed != 0 {
		return nil, fmt.Errorf("invalid graphics operation shape")
	}
	var types []Type
	if g.Receiver {
		types = append(types, Type{Scalar: Object})
	}
	for range g.Points * 2 {
		types = append(types, Type{Scalar: Single})
	}
	if g.Kind == GraphicsCircle {
		types = append(types, Type{Scalar: Single})
	}
	for bit := GraphicsColor; bit <= GraphicsAspect; bit <<= 1 {
		if g.Optional&bit != 0 {
			kind := Single
			if bit == GraphicsColor {
				kind = Long
			}
			types = append(types, Type{Scalar: kind})
		}
	}
	return types, nil
}
