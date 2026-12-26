package llvm

import (
	"fmt"
	"strings"

	"sihlfall.ch/vambas-vai/internal/vbaformat"
	"sihlfall.ch/vambas-vai/ir"
	"sihlfall.ch/vambas-vai/stdlib"
)

// Native names and trailing ABI selectors belong to the backend. Declarations,
// prepared operand counts, result types, and effects come from the IR contract.
type libraryABI struct {
	errorContext bool
	fixtures     bool
	projectTypes bool
	name         string
	trailing     []int32
	arrayName    string
	arrayTags    bool
	dialect      bool
	locale       bool // Final conversion-locale argument, after other ABI operands.
}

var libraryABIs = map[stdlib.MemberID]libraryABI{
	stdlib.LoadResData:        {name: "vbv_load_res_data", locale: true},
	stdlib.Command:            {name: "vbv_command", trailing: []int32{0}, locale: true},
	stdlib.CommandString:      {name: "vbv_command", trailing: []int32{1}, locale: true},
	stdlib.Environ:            {name: "vbv_environ", trailing: []int32{0}, locale: true},
	stdlib.EnvironString:      {name: "vbv_environ", trailing: []int32{1}, locale: true},
	stdlib.Timer:              {name: "vbv_timer"},
	stdlib.StrConv:            {name: "vbv_strconv", locale: true},
	stdlib.MsgBox:             {name: "vbv_msgbox", errorContext: true, locale: true},
	stdlib.InputBox:           {name: "vbv_inputbox", errorContext: true, locale: true},
	stdlib.InputBoxString:     {name: "vbv_inputbox", errorContext: true, locale: true},
	stdlib.DoEvents:           {name: "vbv_doevents", errorContext: true},
	stdlib.Shell:              {name: "vbv_shell", locale: true},
	stdlib.AppActivate:        {name: "vbv_appactivate", locale: true},
	stdlib.Beep:               {name: "vbv_beep"},
	stdlib.Format:             {name: "vbv_format_pattern", trailing: []int32{1}, errorContext: true, dialect: true, locale: true},
	stdlib.FormatString:       {name: "vbv_format_pattern", trailing: []int32{0}, errorContext: true, dialect: true, locale: true},
	stdlib.FormatDateTime:     {name: "vbv_format_datetime", errorContext: true, locale: true},
	stdlib.InStrB:             {name: "vbv_instrb", locale: true},
	stdlib.MidBString:         {name: "vbv_midb", locale: true},
	stdlib.Randomize:          {name: "vbv_randomize", locale: true},
	stdlib.AscB:               {name: "vbv_ascb", locale: true},
	stdlib.CreateObject:       {name: "vbv_create_object_server"},
	stdlib.GetObject:          {name: "vbv_get_object", locale: true},
	stdlib.Rnd:                {name: "vbv_rnd", locale: true},
	stdlib.Array:              {name: "vbv_array_literal"},
	stdlib.Chr:                {name: "vbv_chr", trailing: []int32{0}, locale: true},
	stdlib.ChrString:          {name: "vbv_chr", trailing: []int32{1}, locale: true},
	stdlib.ChrB:               {name: "vbv_chrb", trailing: []int32{0}, locale: true},
	stdlib.ChrBString:         {name: "vbv_chrb", trailing: []int32{1}, locale: true},
	stdlib.MonthName:          {name: "vbv_month_name", locale: true},
	stdlib.WeekdayName:        {name: "vbv_weekday_name", locale: true},
	stdlib.LCase:              {name: "vbv_case", trailing: []int32{0, 0}, locale: true},
	stdlib.LCaseString:        {name: "vbv_case", trailing: []int32{0, 1}, locale: true},
	stdlib.UCase:              {name: "vbv_case", trailing: []int32{1, 0}, locale: true},
	stdlib.UCaseString:        {name: "vbv_case", trailing: []int32{1, 1}, locale: true},
	stdlib.FileLen:            {name: "vbv_filelen", locale: true},
	stdlib.FileDateTime:       {name: "vbv_filedatetime", locale: true},
	stdlib.GetAttr:            {name: "vbv_getattr", locale: true},
	stdlib.CurDir:             {name: "vbv_curdir", trailing: []int32{0}, locale: true},
	stdlib.CurDirString:       {name: "vbv_curdir", trailing: []int32{1}, locale: true},
	stdlib.Dir:                {name: "vbv_dir", locale: true},
	stdlib.ChDir:              {name: "vbv_chdir", locale: true},
	stdlib.ChDrive:            {name: "vbv_chdrive", locale: true},
	stdlib.FileCopy:           {name: "vbv_filecopy", locale: true},
	stdlib.Kill:               {name: "vbv_kill", locale: true},
	stdlib.MkDir:              {name: "vbv_mkdir", locale: true},
	stdlib.RmDir:              {name: "vbv_rmdir", locale: true},
	stdlib.SetAttr:            {name: "vbv_setattr", locale: true},
	stdlib.FreeFile:           {name: "vbv_freefile", locale: true},
	stdlib.EOF:                {name: "vbv_eof", locale: true},
	stdlib.Seek:               {name: "vbv_seek", locale: true},
	stdlib.LOF:                {name: "vbv_lof", locale: true},
	stdlib.Loc:                {name: "vbv_loc", locale: true},
	stdlib.FileAttr:           {name: "vbv_fileattr", locale: true},
	stdlib.FormatNumber:       {name: "vbv_format_numeric", trailing: []int32{0}, errorContext: true, dialect: true, locale: true},
	stdlib.FormatPercent:      {name: "vbv_format_numeric", trailing: []int32{1}, errorContext: true, dialect: true, locale: true},
	stdlib.FormatCurrency:     {name: "vbv_format_numeric", trailing: []int32{2}, errorContext: true, dialect: true, locale: true},
	stdlib.Rate:               {name: "vbv_rate", locale: true},
	stdlib.NPV:                {name: "vbv_npv_with_tag", arrayTags: true},
	stdlib.IRR:                {name: "vbv_irr_with_tag", arrayTags: true, locale: true},
	stdlib.MIRR:               {name: "vbv_mirr_with_tag", arrayTags: true},
	stdlib.FV:                 {name: "vbv_fv", locale: true},
	stdlib.PV:                 {name: "vbv_pv", locale: true},
	stdlib.Pmt:                {name: "vbv_pmt", locale: true},
	stdlib.NPer:               {name: "vbv_nper", locale: true},
	stdlib.IPmt:               {name: "vbv_ipmt", locale: true},
	stdlib.PPmt:               {name: "vbv_ppmt", locale: true},
	stdlib.SLN:                {name: "vbv_sln"},
	stdlib.SYD:                {name: "vbv_syd"},
	stdlib.DDB:                {name: "vbv_ddb", locale: true},
	stdlib.TypeName:           {name: "vbv_typename_with_types", projectTypes: true},
	stdlib.Error:              {name: "vbv_error_text", trailing: []int32{0}, locale: true},
	stdlib.ErrorString:        {name: "vbv_error_text", trailing: []int32{1}, locale: true},
	stdlib.Partition:          {name: "vbv_partition", locale: true},
	stdlib.Choose:             {name: "vbv_choose"},
	stdlib.Switch:             {name: "vbv_switch", locale: true},
	stdlib.CDate:              {name: "vbv_convert_explicit", trailing: []int32{7}, locale: true},
	stdlib.CCur:               {name: "vbv_convert_explicit", trailing: []int32{6}, locale: true},
	stdlib.CVDate:             {name: "vbv_cvdate", locale: true},
	stdlib.CDec:               {name: "vbv_cdec", locale: true},
	stdlib.CByte:              {name: "vbv_convert_explicit", trailing: []int32{17}, locale: true},
	stdlib.CInt:               {name: "vbv_convert_explicit", trailing: []int32{2}, locale: true},
	stdlib.CLng:               {name: "vbv_convert_explicit", trailing: []int32{3}, locale: true},
	stdlib.CBool:              {name: "vbv_convert_explicit", trailing: []int32{11}, locale: true},
	stdlib.CStr:               {name: "vbv_convert_explicit", trailing: []int32{8}, locale: true},
	stdlib.CSng:               {name: "vbv_convert_explicit", trailing: []int32{4}, locale: true},
	stdlib.CDbl:               {name: "vbv_convert_explicit", trailing: []int32{5}, locale: true},
	stdlib.CVErr:              {name: "vbv_cverr", locale: true},
	stdlib.IsError:            {name: "vbv_iserror", locale: true},
	stdlib.AscW:               {name: "vbv_ascw", locale: true},
	stdlib.Asc:                {name: "vbv_asc", locale: true},
	stdlib.StrComp:            {name: "vbv_strcomp", locale: true},
	stdlib.InStr:              {name: "vbv_instr", locale: true},
	stdlib.Left:               {name: "vbv_left", trailing: []int32{0}, locale: true},
	stdlib.LeftString:         {name: "vbv_left", trailing: []int32{1}, locale: true},
	stdlib.Mid:                {name: "vbv_mid", trailing: []int32{0}, locale: true},
	stdlib.MidString:          {name: "vbv_mid", trailing: []int32{1}, locale: true},
	stdlib.StringRepeat:       {name: "vbv_string_repeat", trailing: []int32{0}, locale: true},
	stdlib.StringRepeatString: {name: "vbv_string_repeat", trailing: []int32{1}, locale: true},
	stdlib.Split:              {name: "vbv_split", locale: true},
	stdlib.IIf:                {name: "vbv_iif", locale: true},
	stdlib.Right:              {name: "vbv_right", trailing: []int32{0}, locale: true},
	stdlib.RightString:        {name: "vbv_right", trailing: []int32{1}, locale: true},
	stdlib.LTrim:              {name: "vbv_trim", trailing: []int32{1, 0}, locale: true},
	stdlib.LTrimString:        {name: "vbv_trim", trailing: []int32{1, 1}, locale: true},
	stdlib.RTrim:              {name: "vbv_trim", trailing: []int32{2, 0}, locale: true},
	stdlib.RTrimString:        {name: "vbv_trim", trailing: []int32{2, 1}, locale: true},
	stdlib.Trim:               {name: "vbv_trim", trailing: []int32{3, 0}, locale: true},
	stdlib.TrimString:         {name: "vbv_trim", trailing: []int32{3, 1}, locale: true},
	stdlib.Space:              {name: "vbv_space", trailing: []int32{0}, locale: true},
	stdlib.SpaceString:        {name: "vbv_space", trailing: []int32{1}, locale: true},
	stdlib.StrReverse:         {name: "vbv_strreverse", locale: true},
	// Selectors are the VbaMathOperation ABI in runtime/layer_04/stdlib_math.h.
	stdlib.Atn:     {name: "vbv_math_unary", trailing: []int32{1}, locale: true},
	stdlib.Cos:     {name: "vbv_math_unary", trailing: []int32{2}, locale: true},
	stdlib.Exp:     {name: "vbv_math_unary", trailing: []int32{3}, locale: true},
	stdlib.Log:     {name: "vbv_math_unary", trailing: []int32{4}, locale: true},
	stdlib.Sin:     {name: "vbv_math_unary", trailing: []int32{5}, locale: true},
	stdlib.Sqr:     {name: "vbv_math_unary", trailing: []int32{6}, locale: true},
	stdlib.Tan:     {name: "vbv_math_unary", trailing: []int32{7}, locale: true},
	stdlib.QBColor: {name: "vbv_qbcolor", locale: true},
	stdlib.RGB:     {name: "vbv_rgb", locale: true},
	// Selectors are VbaNumericOperation, independently of catalog IDs.
	stdlib.Abs:        {name: "vbv_numeric_unary", trailing: []int32{1}, locale: true},
	stdlib.Sgn:        {name: "vbv_numeric_unary", trailing: []int32{2}, locale: true},
	stdlib.Int:        {name: "vbv_numeric_unary", trailing: []int32{3}, locale: true},
	stdlib.Fix:        {name: "vbv_numeric_unary", trailing: []int32{4}, locale: true},
	stdlib.IsObject:   {name: "vbv_isobject"},
	stdlib.InStrRev:   {name: "vbv_instrrev", locale: true},
	stdlib.Replace:    {name: "vbv_replace", locale: true},
	stdlib.IsNumeric:  {name: "vbv_isnumeric", locale: true},
	stdlib.IsDate:     {name: "vbv_isdate", locale: true},
	stdlib.Join:       {name: "vbv_join", arrayName: "vbv_join_array_with_tag", locale: true},
	stdlib.Filter:     {name: "vbv_filter", arrayName: "vbv_filter_array_with_tag", locale: true},
	stdlib.Round:      {name: "vbv_round", locale: true},
	stdlib.DateSerial: {name: "vbv_dateserial", locale: true},
	stdlib.Date:       {name: "vbv_date"},
	stdlib.DateString: {name: "vbv_date_string", locale: true},
	stdlib.Now:        {name: "vbv_now"},
	stdlib.Time:       {name: "vbv_time"},
	stdlib.TimeString: {name: "vbv_time_string", locale: true},
	stdlib.TimeSerial: {name: "vbv_timeserial", locale: true},
	// Selectors are VbaDateComponent, independent of catalog IDs.
	stdlib.Year:      {name: "vbv_date_component", trailing: []int32{1}, locale: true},
	stdlib.Month:     {name: "vbv_date_component", trailing: []int32{2}, locale: true},
	stdlib.Day:       {name: "vbv_date_component", trailing: []int32{3}, locale: true},
	stdlib.Hour:      {name: "vbv_date_component", trailing: []int32{4}, locale: true},
	stdlib.Minute:    {name: "vbv_date_component", trailing: []int32{5}, locale: true},
	stdlib.Second:    {name: "vbv_date_component", trailing: []int32{6}, locale: true},
	stdlib.Weekday:   {name: "vbv_weekday", locale: true},
	stdlib.DateValue: {name: "vbv_datetime_text", trailing: []int32{0}, locale: true},
	stdlib.TimeValue: {name: "vbv_datetime_text", trailing: []int32{1}, locale: true},
	stdlib.DatePart:  {name: "vbv_datepart_dialect", dialect: true, locale: true},
	stdlib.DateAdd:   {name: "vbv_dateadd", locale: true},
	stdlib.DateDiff:  {name: "vbv_datediff", locale: true},
	stdlib.Hex:       {name: "vbv_numeric_text", trailing: []int32{1, 0}, locale: true},
	stdlib.HexString: {name: "vbv_numeric_text", trailing: []int32{1, 1}, locale: true},
	stdlib.Oct:       {name: "vbv_numeric_text", trailing: []int32{2, 0}, locale: true},
	stdlib.OctString: {name: "vbv_numeric_text", trailing: []int32{2, 1}, locale: true},
	stdlib.Str:       {name: "vbv_numeric_text", trailing: []int32{3, 0}, locale: true},
	stdlib.StrString: {name: "vbv_numeric_text", trailing: []int32{3, 1}, locale: true},
	stdlib.Val:       {name: "vbv_val", locale: true},
}

var stringViewLibraryABIs = map[stdlib.MemberID]libraryABI{
	stdlib.Trim:        {name: "vbv_trim_slice", trailing: []int32{3}},
	stdlib.TrimString:  {name: "vbv_trim_slice", trailing: []int32{3}},
	stdlib.LTrim:       {name: "vbv_trim_slice", trailing: []int32{1}},
	stdlib.LTrimString: {name: "vbv_trim_slice", trailing: []int32{1}},
	stdlib.RTrim:       {name: "vbv_trim_slice", trailing: []int32{2}},
	stdlib.RTrimString: {name: "vbv_trim_slice", trailing: []int32{2}},
	stdlib.LCase:       {name: "vbv_case_view", trailing: []int32{0, 0}, locale: true},
	stdlib.LCaseString: {name: "vbv_case_view", trailing: []int32{0, 1}, locale: true},
	stdlib.UCase:       {name: "vbv_case_view", trailing: []int32{1, 0}, locale: true},
	stdlib.UCaseString: {name: "vbv_case_view", trailing: []int32{1, 1}, locale: true},
	stdlib.Asc:         {name: "vbv_asc_view"},
	stdlib.AscW:        {name: "vbv_ascw_view"},
	stdlib.StrReverse:  {name: "vbv_strreverse_view"},
}

func (abi libraryABI) declaration(signature ir.LibrarySignature) string {
	return abi.declarationForTarget(signature, &module{})
}

func (abi libraryABI) declarationForTarget(signature ir.LibrarySignature, m *module) string {
	var types []string
	if signature.Result.Scalar != ir.Void {
		types = append(types, "ptr")
	}
	for i := 0; i < signature.Arity; i++ {
		t := signature.ParameterType(i)
		if ir.Managed(t) || t.Scalar == ir.StringView {
			types = append(types, "ptr")
		} else {
			types = append(types, m.scalar(t))
		}
		if abi.arrayTags && (ir.Array(t) || signature.ArrayInput(i)) {
			types = append(types, "i16")
		}
	}
	for range abi.trailing {
		types = append(types, "i32")
	}
	if abi.errorContext {
		types = append(types, "ptr")
	}
	if abi.fixtures {
		types = append(types, "ptr", "ptr")
	}
	if abi.projectTypes {
		types = append(types, "ptr", "i64")
	}
	if signature.Variadic {
		types = append(types, "i32", "ptr")
	}
	if abi.dialect {
		types = append(types, "i32")
	}
	if abi.locale {
		types = append(types, "ptr")
	}
	return fmt.Sprintf("declare i32 @%s(%s)", abi.name, strings.Join(types, ", "))
}

func (f *function) libraryInstruction(in ir.Instruction) {
	abi := libraryABIs[in.Library] // Emit checks availability before generating output.
	if in.Library == stdlib.TypeName && f.module.program.FormattingDialect == vbaformat.Vb6 {
		abi.name = "vbv_typename_vb6"
	}

	if len(f.module.program.ObjectFixtures) > 0 && (in.Library == stdlib.CreateObject || in.Library == stdlib.GetObject) {
		abi = libraryABIs[in.Library]
		abi.name += "_fixtures"
		abi.fixtures = true
	}
	argTypes := make([]ir.Type, len(in.Args))
	for i, id := range in.Args {
		argTypes[i] = f.values[id].typ
		if argTypes[i].Scalar == ir.StringView {
			abi = stringViewLibraryABIs[in.Library]
		}
	}
	signature, _ := ir.LookupPreparedLibraryCall(in.Library, argTypes)
	for i, id := range in.Args {
		if signature.ArrayInput(i) && ir.Array(f.values[id].typ) {
			abi.name = abi.arrayName
			abi.arrayTags = true
		}
	}
	f.module.intrinsics[abi.name] = abi.declarationForTarget(signature, f.module)
	var params []string
	if signature.Result.Scalar != ir.Void {
		params = append(params, fmt.Sprintf("ptr %%call%d", in.ID))
	}
	fixed := in.Args
	if signature.Variadic {
		fixed = fixed[:signature.Arity]
	}
	for i, id := range fixed {
		value := f.values[id]
		if ir.Array(value.typ) {
			params = append(params, "ptr "+value.text)
		} else if ir.Managed(value.typ) || value.typ.Scalar == ir.StringView {
			params = append(params, "ptr "+f.memory[id])
		} else {
			params = append(params, f.scalar(value.typ)+" "+value.text)
		}
		if abi.arrayTags && (ir.Array(signature.ParameterType(i)) || signature.ArrayInput(i)) {
			params = append(params, fmt.Sprintf("i16 %d", f.module.arrayStorageTag(value.typ)))
		}
	}
	for _, value := range abi.trailing {
		params = append(params, fmt.Sprintf("i32 %d", value))
	}
	if abi.errorContext {
		params = append(params, "ptr %error")
	}
	if abi.fixtures {
		params = append(params, "ptr @vba.object.fixture.context", "ptr %error")
	}
	if abi.projectTypes {
		pointer := "null"
		if len(f.module.program.Classes) > 0 {
			pointer = "@vba.project.classes"
		}
		params = append(params, "ptr "+pointer, fmt.Sprintf("i64 %d", len(f.module.program.Classes)))
	}
	if signature.Variadic {
		count := len(in.Args) - signature.Arity
		for i, id := range in.Args[signature.Arity:] {
			f.line("%%library.arg%d.%d = getelementptr [%d x ptr], ptr %%library.args%d, i32 0, i32 %d", in.ID, i, count, in.ID, i)
			f.line("store ptr %s, ptr %%library.arg%d.%d", f.memory[id], in.ID, i)
		}
		params = append(params, fmt.Sprintf("i32 %d", count), fmt.Sprintf("ptr %%library.args%d", in.ID))
	}
	if abi.dialect {
		params = append(params, fmt.Sprintf("i32 %d", f.module.program.FormattingDialect))
	}
	if abi.locale {
		params = append(params, f.locale(in))
	}
	f.line("%s = call i32 @%s(%s)", valueName(in.ID), abi.name, strings.Join(params, ", "))
	f.pending(in)
}
