package checker

import "sihlfall.ch/vambas-vai/ast"

type defaultTypeRules struct {
	letters   [26]TypeKind
	universal TypeKind
}

func (c *Checker) checkDefTypeOptional(node *ast.Node) {
	d := node.AsParameterDeclaration()
	if d.Modifiers&ast.ParameterOptional != 0 && d.Initializer == nil && d.Type == nil && d.Name.AsIdentifier().TypeHint == ast.KindNONE && c.defaultType(d.Name) != TypeVariant && c.typeOfNode(node).Kind != TypeVariant {
		c.report(DiagnosticInvalidArgument, node, "An Optional parameter implicitly typed by DefType requires a default value")
	}
}

func (c *Checker) collectDefaultTypes() {
	c.defaultTypes = make(map[*ast.SourceFile]*defaultTypeRules)
	for _, file := range c.files {
		rules := &defaultTypeRules{}
		c.defaultTypes[file] = rules
		for _, node := range file.Statements.Nodes {
			if node.Kind != ast.KindDefTypeStatement {
				continue
			}
			d := node.AsDefTypeStatement()
			kind := map[ast.Kind]TypeKind{
				ast.KindDEFBOOL: TypeBoolean, ast.KindDEFBYTE: TypeByte, ast.KindDEFINT: TypeInteger,
				ast.KindDEFLNG: TypeLong, ast.KindDEFLNGLNG: TypeLongLong, ast.KindDEFLNGPTR: TypeLongPtr,
				ast.KindDEFCUR: TypeCurrency, ast.KindDEFSNG: TypeSingle, ast.KindDEFDBL: TypeDouble,
				ast.KindDEFDATE: TypeDate, ast.KindDEFSTR: TypeString, ast.KindDEFOBJ: TypeObject, ast.KindDEFVAR: TypeVariant,
			}[d.Keyword.Kind]
			for _, rangeNode := range d.Ranges.Nodes {
				low, high, universal, valid := rangeNode.AsLetterRange().Bounds()
				if !valid || rangeNode.Flags&ast.NodeFlagsThisNodeHasError != 0 {
					continue
				}
				for i := low; i <= high; i++ {
					rules.letters[i] = kind
				}
				if universal {
					rules.universal = kind
				}
			}
		}
	}
}

func (c *Checker) defaultType(name *ast.Node) TypeKind {
	if name == nil || name.Kind != ast.KindIdentifier || name.AsIdentifier().Text == "" {
		return TypeVariant
	}
	// UDT fields have their own declaration rules; ParamArray always has
	// Variant elements regardless of its name or a module's directives.
	if parent := name.Parent; parent != nil {
		if parent.Kind == ast.KindFieldDeclaration || parent.Kind == ast.KindParameter && parent.AsParameterDeclaration().Modifiers&ast.ParameterParamArray != 0 {
			return TypeVariant
		}
	}
	rules := c.defaultTypes[c.owners[name]]
	if rules == nil {
		return TypeVariant
	}
	letter := name.AsIdentifier().Text[0]
	if letter >= 'a' && letter <= 'z' {
		letter -= 'a' - 'A'
	}
	if letter >= 'A' && letter <= 'Z' && rules.letters[letter-'A'] != TypeUnknown {
		return rules.letters[letter-'A']
	}
	if rules.universal != TypeUnknown {
		return rules.universal
	}
	return TypeVariant
}
