package checker

import (
	"fmt"

	"sihlfall.ch/vambas-vai/ast"
)

func (c *Checker) typeOfSymbol(symbol *ast.Symbol) *Type {
	if symbol == nil {
		return c.intrinsic[TypeError] // Binding already diagnosed an unresolved name.
	}
	if c.constants[symbol] == 3 {
		return c.intrinsic[TypeError]
	}
	if t := c.symbolTypes[symbol]; t != nil {
		return t
	}
	if ast.IsConstantSymbol(symbol) && symbol.Flags&ast.SymbolFlagsEnumMember == 0 && c.constants[symbol] == 0 {
		c.resolveConstant(symbol, symbol.ValueDeclaration)
		return c.typeOfSymbol(symbol)
	}
	var t *Type
	decl := symbol.ValueDeclaration
	switch {
	case symbol.Flags&ast.SymbolFlagsEnumMember != 0:
		t = c.intrinsic[TypeLong]
		// Ambient enum declarations are outside source-file traversal. Prepare
		// referenced member values now, keeping published checker queries pure.
		if symbol.Library != 0 {
			c.numericConstant(symbol)
		}
	case symbol.Flags&ast.SymbolFlagsUserDefinedType != 0:
		t = &Type{Kind: TypeStructure, Symbol: symbol}
	case symbol.Flags&ast.SymbolFlagsRegularEnum != 0:
		t = &Type{Kind: TypeModule, Symbol: symbol} // Qualification only, never an enum runtime value.
	case symbol.Flags&ast.SymbolFlagsClass != 0:
		t = &Type{Kind: TypeClass, Symbol: symbol}
	case symbol.Flags&ast.SymbolFlagsValueModule != 0:
		t = &Type{Kind: TypeModule, Symbol: symbol}
	case symbol.Flags&ast.SymbolFlagsFunction != 0:
		t = &Type{Kind: TypeProcedure, Symbol: symbol}
		c.symbolTypes[symbol] = t
		if ast.IsProcedureDeclaration(decl) || decl != nil && decl.Kind == ast.KindDeclareDeclaration {
			t.Signatures = []*Signature{c.signatureOfDeclaration(decl)}
		}
	case symbol.Flags&ast.SymbolFlagsAccessor != 0:
		if getter := ast.PropertyAccessor(symbol, ast.KindGetAccessor); getter != nil {
			t = c.signatureOfDeclaration(getter).ReturnType
		} else {
			// A write-only property's query type is its assignment-value type.
			t = c.intrinsic[TypeUnknown]
			if decl != nil {
				sig := c.signatureOfDeclaration(decl)
				if len(sig.Parameters) != 0 {
					t = sig.Parameters[len(sig.Parameters)-1].Type
				}
			}
		}
	case decl == nil:
		t = c.intrinsic[TypeUnknown]
	case decl.Kind == ast.KindVariableDeclaration || decl.Kind == ast.KindFieldDeclaration:
		d := decl.AsVariableDeclaration()
		t = c.declaredType(d.Name, d.Type, d.Dimensions)
		if ast.IsConstantSymbol(symbol) && d.Type == nil && hintType(d.Name.AsIdentifier().TypeHint) == TypeUnknown {
			t = c.typeOfNode(d.Initializer)
		}
		if ast.IsConstantSymbol(symbol) && (object(t.Kind) || t.Kind == TypeArray || t.Kind == TypeStructure) {
			c.report(DiagnosticInvalidConstantType, d.Name, "Constants require a scalar or Variant type")
			t = c.intrinsic[TypeError]
		}
	case decl.Kind == ast.KindParameter:
		d := decl.AsParameterDeclaration()
		t = c.declaredType(d.Name, d.Type, d.Dimensions)
	case decl.Kind == ast.KindReDimDeclaration:
		d := decl.AsReDimDeclaration()
		t = c.declaredType(d.Expression, d.Type, nil)
		if t.Kind != TypeArray && t.Kind != TypeError {
			t = &Type{Kind: TypeArray, ElementType: t}
		}
	case ast.IsProcedureDeclaration(decl):
		// The Function/Get result is storage, not its procedure symbol.
		t = c.signatureOfDeclaration(decl).ReturnType
	case decl.Kind == ast.KindIdentifier:
		t = c.declaredType(decl, nil, nil)
	default:
		t = c.intrinsic[TypeUnknown]
	}
	c.symbolTypes[symbol] = t
	return t
}

func hintType(kind ast.Kind) TypeKind {
	switch kind {
	case ast.KindPERCENT:
		return TypeInteger
	case ast.KindAMPERSAND:
		return TypeLong
	case ast.KindPOW:
		return TypeLongLong
	case ast.KindEXCLAMATIONPOINT:
		return TypeSingle
	case ast.KindHASH:
		return TypeDouble
	case ast.KindAT:
		return TypeCurrency
	case ast.KindDOLLAR:
		return TypeString
	}
	return TypeUnknown
}

func builtinType(kind ast.Kind) TypeKind {
	switch kind {
	case ast.KindBOOLEAN:
		return TypeBoolean
	case ast.KindBYTE:
		return TypeByte
	case ast.KindINTEGER:
		return TypeInteger
	case ast.KindLONG:
		return TypeLong
	case ast.KindLONGLONG:
		return TypeLongLong
	case ast.KindLONGPTR:
		return TypeLongPtr
	case ast.KindSINGLE:
		return TypeSingle
	case ast.KindDOUBLE:
		return TypeDouble
	case ast.KindCURRENCY:
		return TypeCurrency
	case ast.KindDATE:
		return TypeDate
	case ast.KindSTRING:
		return TypeString
	case ast.KindOBJECT:
		return TypeObject
	case ast.KindVARIANT:
		return TypeVariant
	}
	return TypeUnknown
}

func (c *Checker) declaredType(name, annotation *ast.Node, dimensions *ast.NodeList) *Type {
	t := c.intrinsic[c.defaultType(name)]
	hint := TypeUnknown
	if name != nil {
		hint = hintType(name.AsIdentifier().TypeHint)
	}
	if hint != TypeUnknown {
		t = c.intrinsic[hint]
	}
	if annotation != nil {
		t = c.typeOfAnnotation(annotation)
		base := t
		if base.Kind == TypeArray {
			base = base.ElementType
		}
		if hint != TypeUnknown && base.Kind != TypeError && base.Kind != hint {
			c.report(DiagnosticConflictingType, annotation, "The As type conflicts with the declaration's type character")
			t = c.intrinsic[TypeError]
		}
	}
	if dimensions != nil && t.Kind != TypeArray && t.Kind != TypeError {
		t = &Type{Kind: TypeArray, ElementType: t, Rank: len(dimensions.Nodes)}
	}
	return t
}

func (c *Checker) typeOfAnnotation(node *ast.Node) *Type {
	if t := c.types[node]; t != nil {
		return t
	}
	if node.Kind != ast.KindTypeReference {
		return c.intrinsic[TypeUnknown]
	}
	annotation := node.AsTypeReference()
	t := c.typeFromName(annotation.TypeName)
	if annotation.Length != nil {
		value, constant := c.numericExpression(annotation.Length)
		length, fits := constantLong(value)
		if t.Kind != TypeString || !constant || !fits || float64(length) != value || length < 1 || length > 65535 {
			c.report(DiagnosticInvalidOperand, annotation.Length, "A fixed String length must be an integer constant in 1..65535")
			t = c.intrinsic[TypeError]
		} else {
			t = &Type{Kind: TypeString, StringLength: uint32(length)}
		}
	}
	if annotation.NewKeyword != nil && t.Kind != TypeClass && t.Kind != TypeError {
		c.report(DiagnosticInvalidNew, annotation.NewKeyword, "As New requires a class type")
		t = c.intrinsic[TypeError]
	} else if annotation.NewKeyword != nil && !creatable(t, node) {
		c.report(DiagnosticInvalidNew, annotation.NewKeyword, "New cannot create this class")
		t = c.intrinsic[TypeError]
	}
	if annotation.IsArray && t.Kind != TypeError {
		t = &Type{Kind: TypeArray, ElementType: t}
	}
	c.types[node] = t
	return t
}

// creatable reports whether New may create a class at a site. A library class
// with VB_Creatable = False is for the library itself and for generated members.
func creatable(t *Type, site *ast.Node) bool {
	if t.Kind != TypeClass || t.Symbol == nil || len(t.Symbol.Declarations) == 0 {
		return true
	}
	class := ast.SourceFileOf(t.Symbol.Declarations[0])
	if class == nil || class.ReferenceLibrary == "" || class.Creatable == nil || *class.Creatable {
		return true
	}
	file := ast.SourceFileOf(site)
	return site.Flags&ast.NodeFlagsSynthesized != 0 || file != nil && file.ReferenceLibrary != ""
}

func (c *Checker) typeFromName(node *ast.Node) *Type {
	if node == nil {
		return c.intrinsic[TypeError]
	}
	if t := c.types[node]; t != nil {
		return t
	}
	symbol := c.symbols[node]
	if kind := builtinType(node.Kind); kind != TypeUnknown && symbol == nil {
		t := c.intrinsic[kind]
		c.types[node] = t
		return t
	}
	name := typeNameText(node)
	if symbol == nil && node.Kind == ast.KindIdentifier {
		if file := c.owners[node]; file != nil {
			if local := file.Locals.Lookup(name); local != nil && local.Flags&ast.SymbolFlagsType != 0 {
				symbol = local
			}
		}
		if symbol == nil && c.project != nil {
			symbol = c.project.Exports.Lookup(name)
		}
	} else if symbol == nil && node.Kind == ast.KindQualifiedName {
		n := node.AsQualifiedName()
		if n.Left.Kind == ast.KindIdentifier && n.Right.Kind == ast.KindIdentifier {
			if c.project != nil && ast.SymbolNameKey(n.Left.AsIdentifier().Text) == ast.SymbolNameKey(c.project.Name) {
				symbol = c.project.Exports.Lookup(n.Right.AsIdentifier().Text)
				c.symbols[n.Left] = c.project
				c.types[n.Left] = c.typeOfSymbol(c.project)
			}
		}
	}
	t := c.intrinsic[TypeError]
	if symbol != nil && symbol.Flags&ast.SymbolFlagsType != 0 {
		t = c.typeOfSymbol(symbol)
		if symbol.Flags&ast.SymbolFlagsRegularEnum != 0 {
			t = c.intrinsic[TypeLong]
		}
		c.symbols[node] = symbol
		if node.Kind == ast.KindQualifiedName {
			right := node.AsQualifiedName().Right
			c.symbols[right], c.types[right] = symbol, t
		}
	} else if name != "" {
		c.report(DiagnosticUnknownType, node, fmt.Sprintf("Type %q is not defined in this project", name))
	}
	c.types[node] = t
	return t
}

func typeNameText(node *ast.Node) string {
	if node.Kind == ast.KindIdentifier {
		return node.AsIdentifier().Text
	}
	if node.Kind == ast.KindQualifiedName {
		name := node.AsQualifiedName()
		left, right := typeNameText(name.Left), typeNameText(name.Right)
		if left != "" && right != "" {
			return left + "." + right
		}
	}
	return ""
}

func (c *Checker) checkPropertyLetType(node *ast.Node) {
	// Projected COM and native interfaces can have distinct read and write types.
	// A generated control group returns an element but assigns its default value.
	if file := c.owners[node]; file != nil && (file.ImportedCOM || file.NativePrefix != "" || file.DesignerControlArray) {
		return
	}
	getter := ast.PropertyAccessor(node.Symbol, ast.KindGetAccessor)
	if getter == nil {
		return
	}
	parameters := c.signatureOfDeclaration(node).Parameters
	if len(parameters) == 0 {
		return
	}
	value := parameters[len(parameters)-1]
	result := c.signatureOfDeclaration(getter).ReturnType
	// MS-VBAL 5.3.1.7 requires the Let value parameter and Get result to agree.
	if value.Type.Kind == TypeError || result.Kind == TypeError || sameType(value.Type, result) {
		return
	}
	pointerType := c.intrinsic[TypeLongLong]
	if c.pointerBits(node) == 32 {
		pointerType = c.intrinsic[TypeLong]
	}
	resolveLongPtr := func(t *Type) *Type {
		if t.Kind == TypeLongPtr {
			return pointerType
		}
		if t.Kind == TypeArray && t.ElementType.Kind == TypeLongPtr {
			array := *t
			array.ElementType = pointerType
			return &array
		}
		return t
	}
	if !sameType(resolveLongPtr(value.Type), resolveLongPtr(result)) {
		c.report(DiagnosticTypeMismatch, value.Declaration, "The Property Let value type must match the Property Get return type")
	}
}

func (c *Checker) signatureOfDeclaration(node *ast.Node) *Signature {
	if sig := c.signatures[node]; sig != nil {
		return sig
	}
	sig := &Signature{Declaration: node, ReturnType: c.intrinsic[TypeVoid]}
	c.signatures[node] = sig
	var parameters *ast.NodeList
	switch node.Kind {
	case ast.KindDeclareDeclaration:
		d := node.AsDeclareDeclaration()
		parameters = d.Parameters
		if d.Keyword.Kind == ast.KindFUNCTION {
			sig.ReturnType = c.declaredType(d.Name, d.Type, nil)
		}
	case ast.KindEventDeclaration:
		parameters = node.AsEventDeclaration().Parameters
	default:
		fn := node.AsFunctionDeclaration()
		parameters = fn.Parameters
		if node.Kind == ast.KindFunctionDeclaration || node.Kind == ast.KindGetAccessor {
			sig.ReturnType = c.declaredType(fn.Name(), fn.Type, nil)
			if control := ast.DesignerControlType(node.Symbol); control != nil && node.Kind == ast.KindGetAccessor {
				t := *sig.ReturnType
				t.HostedControl = c.typeOfSymbol(control.Symbol)
				sig.ReturnType = &t
			}
		}
	}
	if parameters != nil {
		for _, node := range parameters.Nodes {
			t := c.typeOfSymbol(node.Symbol)
			if node.Symbol == nil {
				d := node.AsParameterDeclaration()
				if d.Type != nil && d.Type.AsTypeReference().TypeName.Kind == ast.KindANY {
					t = c.intrinsic[TypeUnknown] // External Any is an ABI placeholder.
				} else {
					t = c.declaredType(d.Name, d.Type, d.Dimensions)
				}
				c.types[node], c.types[d.Name] = t, t
			}
			parameter := &Parameter{Declaration: node, Symbol: node.Symbol, Type: t}
			if name := ast.DeclarationName(node); name != nil {
				parameter.Name = name.AsIdentifier().Text
			}
			if node.Kind == ast.KindParameter {
				d := node.AsParameterDeclaration()
				parameter.Modifiers, parameter.Default = d.Modifiers, d.Initializer
			}
			// The RHS of a setter is assigned to its value parameter, never aliased,
			// so it is treated as ByVal. Arrays are the exception: they can only be
			// declared ByRef, and the RHS binding passes them as a temporary copy.
			if (sig.Declaration.Kind == ast.KindLetAccessor || sig.Declaration.Kind == ast.KindSetAccessor) && node == parameters.Nodes[len(parameters.Nodes)-1] && t.Kind != TypeArray {
				parameter.Modifiers = parameter.Modifiers&^ast.ParameterByRef | ast.ParameterByVal
			}
			sig.Parameters = append(sig.Parameters, parameter)
		}
	}
	return sig
}

func (c *Checker) visitConstants(node *ast.Node) {
	if node.Kind == ast.KindAttributeStatement || node.Kind == ast.KindClassHeader || node.Kind == ast.KindDesignerHeader {
		return
	}
	if (node.Kind == ast.KindVariableDeclaration || node.Kind == ast.KindEnumMember) && ast.IsConstantSymbol(node.Symbol) {
		c.resolveConstant(node.Symbol, node)
	}
	node.ForEachChild(func(child *ast.Node) bool { c.visitConstants(child); return false })
}

func (c *Checker) resolveConstant(symbol *ast.Symbol, use *ast.Node) bool {
	if symbol.Flags&ast.SymbolFlagsEnumMember != 0 {
		_, ok := c.numericConstant(symbol)
		return ok
	}
	switch c.constants[symbol] {
	case 1:
		c.report(DiagnosticCircularConstant, use, fmt.Sprintf("Constant %q depends on itself", symbol.Name))
		c.constants[symbol] = 3
		return false
	case 2:
		return true
	case 3:
		return false
	}
	c.constants[symbol] = 1
	valid := true
	var visit func(*ast.Node) bool
	visit = func(node *ast.Node) bool {
		if target := c.symbols[node]; ast.IsConstantSymbol(target) {
			if !c.resolveConstant(target, node) {
				valid = false
			}
		}
		return node.ForEachChild(visit)
	}
	decl := symbol.ValueDeclaration.AsVariableDeclaration()
	if decl.Initializer != nil {
		visit(decl.Initializer)
	}
	if !valid {
		c.constants[symbol] = 3
		c.symbolTypes[symbol] = c.intrinsic[TypeError]
		return false
	}
	// State remains "resolving" during inference; references to dependencies
	// have already completed, and cycle errors were handled above.
	t := c.typeOfSymbol(symbol)
	kind := t.Kind
	if kind == TypeVariant {
		switch valueKind := c.constantValueType(decl.Initializer).Kind; valueKind {
		case TypeDate, TypeCurrency:
			kind = valueKind
		}
	}
	if kind == TypeBoolean || kind == TypeByte || kind == TypeInteger || kind == TypeLong || kind == TypeLongLong || kind == TypeLongPtr || kind == TypeSingle || kind == TypeDouble || kind == TypeDate || kind == TypeCurrency {
		if _, ok := c.numericConstant(symbol); !ok {
			c.report(DiagnosticConstantValue, use, "Constant requires a constant expression within its declared type's range")
			c.constants[symbol] = 3
			return false
		}
	} else if t.StringLength != 0 {
		text, ok := c.fixedStringConstant(decl.Initializer, int(t.StringLength))
		if !ok {
			c.report(DiagnosticConstantValue, use, "Fixed-length String constant requires a constant expression coercible to String")
			c.constants[symbol] = 3
			return false
		}
		c.fixedStringValues[symbol] = text
	}
	c.constants[symbol] = 2
	return true
}
