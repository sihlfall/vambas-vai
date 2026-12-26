package ir

import (
	"fmt"
	"strings"
)

// Format renders a verified program for inspection. This is a debug format, not
// a serialization format, native ABI, or input to LLVM.
func Format(program *Program) string {
	var out strings.Builder
	fmt.Fprintf(&out, "program %s\n", program.Name)
	fmt.Fprintf(&out, "formatting_dialect %s\n", program.FormattingDialect)
	if program.Locale.Kind != LocaleUnspecified {
		fmt.Fprintf(&out, "locale %s\n", program.Locale)
	}
	if len(program.SystemLocaleFrom) > 0 {
		fmt.Fprintf(&out, "system_locale_from %s\n", strings.Join(program.SystemLocaleFrom, ","))
	}
	if program.CurrencyLongLongCompatible {
		out.WriteString("compat currency-longlong\n")
	}
	if program.PointerBits != 0 {
		fmt.Fprintf(&out, "pointer_bits %d\n", program.PointerBits)
	}

	for _, binding := range program.ObjectFixtures {
		fmt.Fprintf(&out, "object_fixture %q -> @%d manifest=%q\n", binding.ProgID, binding.Factory, binding.Manifest)
	}
	for _, option := range program.CompareOptions {
		fmt.Fprintf(&out, "option_compare %q %s\n", option.Source.FileName, option.Mode)
	}
	for _, external := range program.Externals {
		kind := "Function"
		if external.IsSub {
			kind = "Sub"
		}
		fmt.Fprintf(&out, "declare @x%d %s %s lib=%q alias=%q ptrsafe=%t public=%t class=@c%d -> %s\n", external.ID, kind, external.Name, external.Library, external.Alias, external.PtrSafe, external.Public, external.Class, external.ReturnType)
		if external.AnyOrigin != 0 {
			fmt.Fprintf(&out, "  specializes @x%d", external.AnyOrigin)
			for i, binding := range external.AnyBindings {
				if binding.Type == (ExternalType{}) && binding.ByVal {
					fmt.Fprintf(&out, " byval[%d]", i)
				} else if binding != (ExternalArgument{}) {
					fmt.Fprintf(&out, " any[%d]=%s byval=%t", i, binding.Type, binding.ByVal)
				}
			}
			out.WriteByte('\n')
		}
		for _, param := range external.Parameters {
			fmt.Fprintf(&out, "  arg %q %s byref=%t array=%t optional=%t paramarray=%t\n", param.Name, param.Type, param.ByRef, param.Array, param.Optional, param.ParamArray)
			if c := param.Default; c != nil {
				fmt.Fprintf(&out, "    default %s integer=%d float=%g units=%v", c.Type, c.Integer, c.Float, c.Units)
				if c.NullString {
					out.WriteString(" null-string")
				}
				out.WriteByte('\n')
			}
		}
	}
	for _, c := range program.Classes {
		fmt.Fprintf(&out, "class @c%d %s members=%v\n", c.ID, c.Name, c.Members)
		if c.NativePrefix != "" {
			fmt.Fprintf(&out, "  native_state=%s\n", c.NativePrefix)
		}
		if c.NativeIID != ([16]byte{}) {
			fmt.Fprintf(&out, "  native_iid=%x\n", c.NativeIID)
		}
		for _, iface := range c.Interfaces {
			fmt.Fprintf(&out, "  implements @c%d %v\n", iface.Class, iface.Methods)
		}
		for _, h := range c.EventHandlers {
			fmt.Fprintf(&out, "  handler .%d %s -> @%d", h.Field, h.Event, h.Procedure)
			if h.ControlIndex != nil {
				fmt.Fprintf(&out, " index=%d", *h.ControlIndex)
			}
			out.WriteByte('\n')
		}
		if c.Initialize != 0 || c.Terminate != 0 {
			fmt.Fprintf(&out, "  initialize=@%d terminate=@%d\n", c.Initialize, c.Terminate)
		}
		for i, f := range c.Fields {
			fmt.Fprintf(&out, "  .%d %s : %s bounds=%v\n", i, f.Name, f.Type, f.Bounds)
			fmt.Fprintf(&out, "    public=%t class=@c%d builtin=%d autoclass=@c%d autonew=%d\n", f.Public, f.Class, f.Builtin, f.AutoClass, f.AutoNew)
			if f.WithEvents {
				out.WriteString("    withevents\n")
			}
		}
	}
	for _, c := range program.Classes {
		for i, event := range c.Events {
			fmt.Fprintf(&out, "event %s %s\n", EventID{Class: c.ID, Column: uint32(i + 1)}, event.Name)
			for _, param := range event.Parameters {
				fmt.Fprintf(&out, "  arg %q %s byref=%t class=@c%d builtin=%d\n", param.Name, param.Type, param.ByRef, param.Class, param.Builtin)
			}
		}
	}
	for _, r := range program.Records {
		fmt.Fprintf(&out, "udt @%d %s plain_data=%t\n", r.ID, r.Name, r.PlainData)
		if r.ANSIOf != 0 {
			fmt.Fprintf(&out, "  ansi_of=@%d\n", r.ANSIOf)
		}
		if r.ByteWidth != 0 {
			fmt.Fprintf(&out, "  byte_width=%d\n", r.ByteWidth)
		}
		for i, f := range r.Fields {
			fmt.Fprintf(&out, "  .%d %s : %s bounds=%v\n", i, f.Name, f.Type, f.Bounds)
		}
	}
	for _, g := range program.Globals {
		fmt.Fprintf(&out, "global @g%d %s : %s bounds=%v\n", g.ID, g.Name, g.Type, g.Bounds)
		if g.Atomic {
			fmt.Fprintf(&out, "global @g%d atomic=seq_cst\n", g.ID)
		}
	}
	for _, g := range program.Globals {
		if g.AutoClass != 0 {
			fmt.Fprintf(&out, "global @g%d autoclass=@c%d\n", g.ID, g.AutoClass)
		}
		if g.AutoNew != 0 {
			fmt.Fprintf(&out, "global @g%d autonew=%d\n", g.ID, g.AutoNew)
		}
	}
	for _, p := range program.Procedures {
		fmt.Fprintf(&out, "proc @%d %s -> %s effects=%d result=$%d\n", p.ID, p.Name, p.ReturnType, p.Effects, p.ResultSlot)
		if p.NativeSymbol != "" {
			fmt.Fprintf(&out, "  native_call=%s\n", p.NativeSymbol)
		}
		if c := p.RecordConversion; c != nil {
			fmt.Fprintf(&out, "  record_conversion=%s native=@%d\n", c.Mode, c.Record)
		}
		if p.COMPublic != nil {
			fmt.Fprintf(&out, "  com_public=@c%d member=@p%d field=%d kind=%d owned=%v exit=s%d\n", p.COMPublic.Class, p.COMPublic.Member, p.COMPublic.Field, p.COMPublic.Kind, p.COMPublic.Owned, p.COMPublic.Exit)
		}
		if p.COMReceiver != nil {
			fmt.Fprintf(&out, "  com_receiver=%s owned=%v exit=s%d\n", p.COMReceiver.Event, p.COMReceiver.Owned, p.COMReceiver.Exit)
		}
		if !p.Sender.IsZero() {
			fmt.Fprintf(&out, "  sender=%s\n", p.Sender)
		}
		if p.Class != 0 {
			fmt.Fprintf(&out, "  class=@c%d receiver=$%d\n", p.Class, p.Receiver)
		}
		if signature := p.Invocation; signature != nil {
			fmt.Fprintf(&out, "  invoke %q kind=%d default=%t enumeration=%t\n", signature.Name, signature.Kind, signature.Default, signature.Enumeration)
			if signature.MethodGet || signature.MissingArgumentError {
				fmt.Fprintf(&out, "    native_method_get=%t native_missing_argument_450=%t\n", signature.MethodGet, signature.MissingArgumentError)
			}
			for _, a := range signature.Parameters {
				fmt.Fprintf(&out, "    arg %q %s byref=%t optional=%t paramarray=%t class=@c%d builtin=%d default=@%d\n", a.Name, a.Type, a.ByRef, a.Optional, a.ParamArray, a.Class, a.Builtin, a.Default)
			}
		}
		for _, s := range p.Slots {
			mode := "zero"
			if s.Kind == Parameter {
				mode = "byval"
				if s.ByRef {
					mode = "byref"
				}
			}
			if s.Kind == GlobalAlias {
				mode = fmt.Sprintf("global @g%d", s.Global)
			}
			if s.Kind == LoopState {
				mode = "loop_state zero"
			}
			if s.ParamArray {
				mode += " paramarray"
			}
			if s.AutoNew != 0 {
				mode += fmt.Sprintf(" autonew=%d", s.AutoNew)
			}
			if s.AutoClass != 0 {
				mode += fmt.Sprintf(" autoclass=@c%d", s.AutoClass)
			}
			if len(s.Bounds) != 0 {
				mode += fmt.Sprintf(" bounds=%v", s.Bounds)
			}
			fmt.Fprintf(&out, "  $%d %s : %s %s\n", s.ID, s.Name, s.Type, mode)
		}
		for _, scope := range p.Scopes {
			fmt.Fprintf(&out, "  scope %d parent=%d cleanup=%v keep-on-error=%t\n", scope.ID, scope.Parent, scope.Cleanup, scope.KeepOnError)
		}
		for _, s := range p.Statements {
			fmt.Fprintf(&out, "  S%d retry=S%d next=S%d %s:%d..%d\n", s.ID, s.Retry, s.Next, s.Source.FileName, s.Source.Range.Pos(), s.Source.Range.End())
			if s.ErrorMode != 0 {
				fmt.Fprintf(&out, "    on_error mode=%d handler=S%d\n", s.ErrorMode, s.Handler)
			}
			if s.Scope != 0 {
				fmt.Fprintf(&out, "    scope %d\n", s.Scope)
			}
			for _, in := range s.Instructions {
				out.WriteString("    ")
				if in.ID != 0 {
					fmt.Fprintf(&out, "%%%d = ", in.ID)
				}
				fmt.Fprint(&out, in.Op)
				if in.Op == OpErrorResult {
					fmt.Fprintf(&out, " %d", in.Integer)
				}
				if in.Op == OpArrayAllocateLike {
					fmt.Fprintf(&out, " vartype=%d", in.Integer)
				}
				if (in.Op == OpPrepareRecord || in.Op == OpRetireReference) && in.Integer == CopyPreserving {
					out.WriteString(" copy_preserving")
				}
				if g := in.Graphics; g != nil {
					fmt.Fprintf(&out, " %s receiver=%t points=%d step_start=%t step_end=%t optional=%d box=%d", g.Kind, g.Receiver, g.Points, g.StepStart, g.StepEnd, g.Optional, g.Box)
				}
				if !in.Event.IsZero() {
					fmt.Fprintf(&out, " %s", in.Event)
				}
				if in.External != 0 {
					fmt.Fprintf(&out, " @x%d", in.External)
				}
				if in.Op == OpLibraryCall || in.Op == OpScalarLibrary {
					fmt.Fprintf(&out, " member=%d", in.Library)
					if signature, ok := LookupLibraryCall(in.Library); ok {
						fmt.Fprintf(&out, " %q", signature.Name)
						if signature.Variadic {
							fmt.Fprintf(&out, " fixed=%d tail=%d", signature.Arity, len(in.Args)-signature.Arity)
						}
					}
				}
				if in.Op == OpTestAssert {
					fmt.Fprintf(&out, " method=%d names=%q", in.Integer, in.Names)
				}
				if in.Op == OpRadixView {
					fmt.Fprintf(&out, " base=%d", in.Integer)
				}
				if in.Op == OpFileReadText && in.Integer == 1 {
					out.WriteString(" bytes")
				}
				if in.Op == OpCallArgument {
					fmt.Fprintf(&out, " vartype=%d", in.Integer)
				} else if CallOperation(in.Op) {
					fmt.Fprintf(&out, " member=%q kind=%d names=%q", in.Member, in.Invocation, in.Names)
				}
				if (in.Op == OpVariantRef || in.Op == OpTypeOf) && in.Integer != 0 {
					fmt.Fprintf(&out, " builtin=%d", in.Integer)
				}
				if CallValueDefault(in) {
					out.WriteString(" default=1")
				}
				if in.Class != 0 {
					fmt.Fprintf(&out, " @c%d", in.Class)
				}
				if in.Op == OpFieldRef || in.Op == OpClassFieldRef || in.Op == OpEventStore {
					fmt.Fprintf(&out, " .%d", in.Field)
				}
				if in.Op == OpDecimalConstant {
					fmt.Fprintf(&out, " %08x:%08x:%08x scale_sign=%04x", in.Decimal[2], in.Decimal[1], in.Decimal[0], in.Decimal[3])
				}
				if in.Op == OpConstant {
					if Floating(in.Type) || in.Type.Scalar == Date {
						fmt.Fprintf(&out, " %g", in.Float)
					} else {
						fmt.Fprintf(&out, " %d", in.Integer)
					}
				}
				if in.Op == OpStringLiteral {
					fmt.Fprintf(&out, " %v", in.Units)
				}
				if in.Slot != 0 {
					fmt.Fprintf(&out, " $%d", in.Slot)
				}
				if in.Callee != 0 {
					fmt.Fprintf(&out, " @%d", in.Callee)
				}
				if len(in.ExternalOrder) != 0 {
					fmt.Fprintf(&out, " order=%v", in.ExternalOrder)
				}
				for i, arg := range in.Args {
					if in.MovesArg(i) {
						out.WriteString(" move")
					}
					fmt.Fprintf(&out, " %%%d", arg)
				}
				fmt.Fprintf(&out, " : %s", in.Type)
				if in.TextCompare {
					out.WriteString(" compare=text")
				}
				if in.Locale.Kind != LocaleUnspecified {
					fmt.Fprintf(&out, " locale=%s", in.Locale)
				}
				if in.Unchecked&FloatingChecks != 0 {
					out.WriteString(" unchecked=floating")
				}
				if in.OnError == Propagate || in.OnError == PropagateOutOfMemory {
					out.WriteString(" success=next error=propagate")
					if in.OnError == PropagateOutOfMemory {
						out.WriteString(" string_allocation=7")
					}
				}
				if in.Ownership == Owned {
					out.WriteString(" owned")
				}
				if ConditionalConsumeOperand(in.Op) >= 0 {
					out.WriteString(" rhs=consume_if_reported")
				}
				out.WriteByte('\n')
			}
			if len(s.Cleanup) != 0 {
				fmt.Fprintf(&out, "    cleanup %v (reverse acquisition order, also on failure)\n", s.Cleanup)
			}
			if s.End == Halt {
				out.WriteString("    halt\n")
			} else if s.End == Gosub {
				fmt.Fprintf(&out, "    gosub S%d return=S%d\n", s.Target, s.Next)
			} else if s.End == GosubReturn {
				fmt.Fprintf(&out, "    gosub_return %%%d\n", s.ReturnAddress)
			} else if s.End == Resume {
				fmt.Fprintf(&out, "    resume mode=%d target=S%d\n", s.ResumeMode, s.Target)
			} else if s.End == Return {
				if s.ExplicitExit {
					out.WriteString("    exit\n")
				}
				if p.ResultSlot == 0 {
					out.WriteString("    return Ok(Void)\n")
				} else {
					fmt.Fprintf(&out, "    return Ok(load $%d)\n", p.ResultSlot)
				}
			} else if s.End == Jump {
				fmt.Fprintf(&out, "    jump S%d\n", s.Target)
			} else if s.End == Branch {
				fmt.Fprintf(&out, "    branch %%%d true=S%d false=S%d\n", s.Condition, s.Target, s.FalseTarget)
			} else if s.End == Switch {
				fmt.Fprintf(&out, "    switch %%%d default=S%d", s.Selector, s.Target)
				for _, item := range s.Cases {
					fmt.Fprintf(&out, " %d:S%d", item.Value, item.Target)
				}
				out.WriteByte('\n')
			} else {
				fmt.Fprintf(&out, "    continue S%d\n", s.Next)
			}
		}
	}
	return out.String()
}
