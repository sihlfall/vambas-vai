package llvm

import (
	"fmt"
	"sihlfall.ch/vambas-vai/ir"
	"strings"
)

func (f *function) fileOperation(in ir.Instruction, args []operand) {
	callee := ""
	var values []string
	switch in.Op {
	case ir.OpFileName:
		callee = "vbv_file_name"
		values = []string{"ptr " + f.memory[in.Args[0]], "ptr " + f.memory[in.Args[1]]}
	case ir.OpFilePosition:
		callee = "vbv_file_position"
		values = []string{"i32 " + args[0].text}
	case ir.OpFileSeek:
		callee = "vbv_file_seek"
		values = []string{"i32 " + args[0].text, "i32 " + args[1].text}
	case ir.OpFileGet, ir.OpFilePut:
		callee = "vbv_file_get"
		if in.Op == ir.OpFilePut {
			callee = "vbv_file_put"
		}
		values = []string{"i32 " + args[0].text, "i32 " + args[1].text, "ptr " + args[2].text}
		if args[2].typ.Scalar == ir.Record || args[2].typ.Scalar == ir.FixedString {
			callee = "vbv_file_get_read_plan"
			if in.Op == ir.OpFilePut {
				callee = "vbv_file_put_plan"
			}
			values = append(values, "ptr "+f.module.filePlan(args[2].typ))
		} else if args[2].typ.Scalar == ir.ArrayRecord {
			values = append(values, "ptr "+f.module.filePlan(ir.ElementType(args[2].typ)))
			if in.Op == ir.OpFilePut {
				callee = "vbv_file_put_array_plan"
			} else {
				callee = "vbv_file_get_array_read_plan"
				retire := "null"
				if !f.module.program.Records[args[2].typ.Record-1].PlainData {
					retire = f.module.recordRetirement(args[2].typ.Record)
				}
				values = append(values, "ptr "+f.module.arrayOperations(args[2].typ), "ptr "+retire)
			}
		} else if ir.Array(args[2].typ) {
			callee += "_array"
			tag := f.module.variantTag(ir.ElementType(args[2].typ)) | int(in.Integer)<<16
			values = append(values, fmt.Sprintf("i32 %d", int32(tag)))
		} else {
			callee += "_scalar"
			values = append(values, fmt.Sprintf("i32 %d", f.module.variantTag(args[2].typ)))
		}
	case ir.OpFileCheck:
		callee = "vbv_file_check"
		values = []string{"i32 " + args[0].text, "i32 " + args[1].text}
	case ir.OpFileNumber:
		callee = "vbv_file_number"
		values = []string{fmt.Sprintf("ptr %%call%d", in.ID), "ptr " + f.memory[in.Args[0]]}
	case ir.OpFileOpen:
		callee = "vbv_file_open_options"
		values = []string{"ptr " + f.memory[in.Args[0]], "i32 " + args[1].text, "i32 " + args[2].text, "i32 " + args[3].text, "i32 " + args[4].text, "i32 " + args[5].text}
	case ir.OpFileLock:
		callee = "vbv_file_lock"
		values = []string{"i32 " + args[0].text, "i32 " + args[1].text, "i32 " + args[2].text, "i32 " + args[3].text}
	case ir.OpFileClose:
		callee = "vbv_file_close"
		values = []string{"i32 " + args[0].text}
	case ir.OpFileCloseAll:
		callee = "vbv_file_close_all"
	case ir.OpFilePrint, ir.OpFileWrite:
		callee = "vbv_file_print"
		if in.Op == ir.OpFileWrite {
			callee = "vbv_file_write"
		}
		values = []string{"i32 " + args[0].text, "ptr " + f.memory[in.Args[1]], "i32 " + args[2].text}
	case ir.OpFilePrintControl:
		callee = "vbv_file_print_control"
		values = []string{"i32 " + args[0].text, "i32 " + args[1].text, "i32 " + args[2].text}
	case ir.OpFileInput:
		callee = "vbv_file_input"
		values = []string{fmt.Sprintf("ptr %%call%d", in.ID), "i32 " + args[0].text, "i32 " + args[1].text}
	case ir.OpFileReadText:
		callee = "vbv_file_read_text"
		mode := 2 * in.Integer
		if in.Type.Scalar == ir.String {
			mode++
		}
		values = []string{fmt.Sprintf("ptr %%call%d", in.ID), "i32 " + args[0].text, "i32 " + args[1].text, fmt.Sprintf("i32 %d", mode)}
	case ir.OpFileLineInput:
		callee = "vbv_file_line_input"
		values = []string{fmt.Sprintf("ptr %%call%d", in.ID), "i32 " + args[0].text}
	}
	switch callee {
	case "vbv_file_number", "vbv_file_print", "vbv_file_write",
		"vbv_file_read_text", "vbv_file_line_input",
		"vbv_file_get_scalar", "vbv_file_put_scalar":
		values = append(values, f.locale(in))
	}
	f.line("%s = call i32 @%s(%s)", valueName(in.ID), callee, strings.Join(values, ", "))
	f.pending(in)
}
