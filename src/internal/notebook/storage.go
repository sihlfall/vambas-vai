package notebook

import (
	"fmt"
	"slices"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/ir"
)

type storageTransfer struct {
	From string `json:"from"`
	To   string `json:"to"`
	Kind string `json:"kind,omitempty"`
}

// Match globals by their qualified declaration names. IDs can change when a
// new part adds declarations before other modules in source order.
func compatibleStorage(previous, next *ir.Program) []storageTransfer {
	if previous == nil {
		return nil
	}
	old := make(map[string]ir.Global, len(previous.Globals))
	for _, global := range previous.Globals {
		old[ast.SymbolNameKey(global.Name)] = global
	}
	var transfers []storageTransfer
	records := recordStorage{previous: previous.Records, next: next.Records, matches: make(map[[2]ir.RecordID]bool)}
	for _, global := range next.Globals {
		prior, ok := old[ast.SymbolNameKey(global.Name)]
		if !ok || !records.sameType(prior.Type, global.Type) || prior.Atomic != global.Atomic ||
			!slices.Equal(prior.Bounds, global.Bounds) {
			continue
		}
		from, to := fmt.Sprintf("vba.g%d", prior.ID), fmt.Sprintf("vba.g%d", global.ID)
		kind := ""
		switch {
		case global.Type.Scalar == ir.Variant:
			kind = "variant"
		case global.Type.Scalar == ir.Record:
		case global.Type.Scalar == ir.ArrayRecord && len(global.Bounds) != 0:
			from, to = from+".data", to+".data"
		case ir.Array(global.Type) && movableScalar(ir.ElementType(global.Type)):
			if len(global.Bounds) != 0 {
				from, to = from+".data", to+".data"
			} else {
				kind = "array"
			}
		case movableScalar(global.Type):
		default:
			continue
		}
		transfers = append(transfers, storageTransfer{From: from, To: to, Kind: kind})
	}
	return transfers
}

// Plain records contain inline storage. Match the declared record and field
// shapes recursively, since adding a Type can renumber unrelated records.
type recordStorage struct {
	previous, next []ir.RecordDefinition
	matches        map[[2]ir.RecordID]bool
}

func (r recordStorage) sameType(previous, next ir.Type) bool {
	oldID, newID := previous.Record, next.Record
	previous.Record, next.Record = 0, 0
	if previous != next || (oldID == 0) != (newID == 0) {
		return false
	}
	if oldID == 0 {
		return true
	}
	key := [2]ir.RecordID{oldID, newID}
	if same, ok := r.matches[key]; ok {
		return same
	}
	old, new := r.previous[oldID-1], r.next[newID-1]
	same := old.PlainData && new.PlainData && ast.SymbolNameKey(old.Name) == ast.SymbolNameKey(new.Name) &&
		slices.EqualFunc(old.Fields, new.Fields, func(a, b ir.RecordField) bool {
			return ast.SymbolNameKey(a.Name) == ast.SymbolNameKey(b.Name) && slices.Equal(a.Bounds, b.Bounds) &&
				a.Type.Scalar != ir.LongPtr && a.Type.Scalar != ir.ArrayLongPtr && r.sameType(a.Type, b.Type)
		})
	r.matches[key] = same
	return same
}

func movableScalar(t ir.Type) bool {
	return t.Scalar != ir.Variant && t.Scalar != ir.LongPtr && (ir.ScalarValue(t) || ir.Wide(t))
}
