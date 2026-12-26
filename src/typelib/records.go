package typelib

import (
	"fmt"
	"strings"
)

// Record describes an inline UDT layout. Only records representable by the
// compiler's ordinary VBA layout are projected.
type Record struct {
	Size        uint32        `json:"size"`
	Alignment   uint16        `json:"alignment"`
	Fields      []RecordField `json:"fields,omitempty"`
	Unsupported string        `json:"unsupported,omitempty"`
}

type RecordField struct {
	Name   string      `json:"name"`
	Type   string      `json:"type"` // VBA scalar or name of a record in the same library.
	Offset uint32      `json:"offset"`
	Bounds *ArrayBound `json:"bounds,omitempty"`
}

func (f RecordField) IsScalar() bool { return recordScalarSize(f.Type) != 0 }

type ArrayBound struct {
	Lower int32  `json:"lower"`
	Count uint32 `json:"count"`
}

// These scalars have the same inline layout in the supported target profiles.
func recordScalarSize(name string) uint32 {
	switch name {
	case "Byte":
		return 1
	case "Boolean", "Integer":
		return 2
	case "Long", "Single":
		return 4
	}
	return 0
}

func (l Library) recordProblems() map[string]string {
	records := make(map[string]*Record)
	for _, t := range l.Types {
		if t.Kind == "record" {
			records[strings.ToLower(t.Name)] = t.Record
		}
	}
	problems := make(map[string]string)
	active := make(map[string]bool)
	var check func(string) string
	check = func(name string) string {
		if problem, done := problems[name]; done {
			return problem
		}
		if active[name] {
			return "recursive inline record"
		}
		record := records[name]
		if record == nil {
			return "record is unavailable"
		}
		active[name] = true
		problem := record.layoutProblem(func(field string) (uint32, uint32, string) {
			if size := recordScalarSize(field); size != 0 {
				return size, size, ""
			}
			key := strings.ToLower(field)
			if problem := check(key); problem != "" {
				return 0, 0, fmt.Sprintf("nested record %s is unavailable or unsupported", field)
			}
			nested := records[key]
			return nested.Size, uint32(nested.Alignment), ""
		})
		delete(active, name)
		problems[name] = problem
		return problem
	}
	for name := range records {
		check(name)
	}
	return problems
}

func (r Record) layoutProblem(fieldLayout func(string) (uint32, uint32, string)) string {
	if r.Unsupported != "" {
		return r.Unsupported
	}
	if len(r.Fields) == 0 {
		return "empty record"
	}
	var end uint64
	alignment := uint32(1)
	names := make(map[string]bool)
	for _, field := range r.Fields {
		key := strings.ToLower(field.Name)
		if !identifier.MatchString(field.Name) || names[key] {
			return fmt.Sprintf("invalid or duplicate field %q", field.Name)
		}
		names[key] = true
		size, align, problem := fieldLayout(field.Type)
		if problem != "" {
			return fmt.Sprintf("field %s: %s", field.Name, problem)
		}
		offset := alignRecord(end, align)
		if offset != uint64(field.Offset) {
			return fmt.Sprintf("field %s has incompatible offset %d (expected %d)", field.Name, field.Offset, offset)
		}
		count := uint32(1)
		if b := field.Bounds; b != nil {
			if b.Count == 0 || int64(b.Lower)+int64(b.Count)-1 > 2147483647 {
				return fmt.Sprintf("field %s has invalid array bounds", field.Name)
			}
			count = b.Count
		}
		end = offset + uint64(size)*uint64(count)
		if end > 2147483647 {
			return "record is too large"
		}
		alignment = max(alignment, align)
	}
	if uint32(r.Alignment) != alignment || uint64(r.Size) != alignRecord(end, alignment) {
		return "record size or alignment differs from the VBA layout"
	}
	return ""
}

func alignRecord(size uint64, alignment uint32) uint64 {
	n := uint64(alignment)
	return (size + n - 1) / n * n
}
