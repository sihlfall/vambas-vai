package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/ir"
)

func guidConstant(iid [16]byte) string {
	var bytes []string
	for _, b := range iid {
		bytes = append(bytes, fmt.Sprintf("i8 %d", b))
	}
	return "[16 x i8] [" + strings.Join(bytes, ",") + "]"
}

func comEventThunkName(kind string, id ir.EventID) string {
	return fmt.Sprintf("@vba.com.%s%d.%d", kind, id.Class, id.Column)
}

func (m *module) comEventMetadata(out *strings.Builder, c ir.ClassDefinition, model *preparedClassEvents) string {
	prefix := fmt.Sprintf("@vba.com.events%d", c.ID)
	events, com := c.Events, model.com
	// Argument marshalling is in the synthesized sender and receiver; an event
	// entry carries its DISPID and arity. Its position matches
	// the source's event column, so a raise from C can index it directly.
	var prepared []string
	for i, e := range events {
		id := ir.EventID{Class: c.ID, Column: uint32(i + 1)}
		sender := "null"
		if c.COM == nil {
			sender = comEventThunkName("send", id)
		}
		receiver := comEventThunkName("receive", id)
		prepared = append(prepared, fmt.Sprintf("{i32,i32,ptr,ptr} {i32 %d,i32 %d,ptr %s,ptr %s}", com.dispids[i], len(e.Parameters), sender, receiver))
	}
	var dispatch []string
	for _, i := range com.dispatch {
		dispatch = append(dispatch, fmt.Sprintf("{i32,i32} {i32 %d,i32 %d}", com.dispids[i], i))
	}
	fmt.Fprintf(out, "%s.prepared = private constant [%d x {i32,i32,ptr,ptr}] [%s]\n%s.dispatch = private constant [%d x {i32,i32}] [%s]\n", prefix, len(prepared), strings.Join(prepared, ","), prefix, len(dispatch), strings.Join(dispatch, ","))
	fmt.Fprintf(out, "%s = private constant {i32,ptr,[16 x i8],i32,ptr,ptr} {i32 %d,ptr @vba.class.type%d,%s,i32 %d,ptr %s.prepared,ptr %s.dispatch}\n", prefix, c.COMEvents.Version, c.ID, guidConstant(com.iid), len(events), prefix, prefix)
	return prefix
}
