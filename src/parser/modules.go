package parser

import (
	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/core"
	"sihlfall.ch/vambas-vai/identifiers"
)

func (p *Parser) parseOptionPrivateModule(pos int, module bool) *ast.Node {
	p.nextToken() // Private
	if p.token != ast.KindIdentifier || !identifiers.Equal(p.tokenValue, "Module") {
		p.parseErrorAtCurrentToken(ast.DiagnosticExpectedToken, "Module expected after Option Private")
		p.recoverStatement()
	} else {
		p.nextToken()
	}
	if !module || p.seenProcedure {
		p.parseErrorAtRange(core.NewTextRange(pos, p.nodePos), ast.DiagnosticInvalidDeclaration, "Option Private Module must appear before procedures at module level")
	}
	if module && p.seenOptionPrivate {
		p.parseErrorAtRange(core.NewTextRange(pos, p.nodePos), ast.DiagnosticInvalidDeclaration, "Duplicate Option Private Module statement")
	}
	if module {
		p.seenOptionPrivate = true
	}
	return p.finishNode(p.factory.NewOptionPrivateModuleStatement(), pos)
}

func (p *Parser) parseAttributeStatement() *ast.Node {
	pos := p.nodePos
	p.nextToken()
	name := p.parseLExpression()
	p.parseExpected(ast.KindEQ)
	valuesPos := p.nodePos
	var values []*ast.Node
	for {
		values = append(values, p.parseExpression())
		if p.token != ast.KindCOMMA {
			break
		}
		p.nextToken()
	}
	return p.finishNode(p.factory.NewAttributeStatement(name, p.newNodeList(values, valuesPos, p.nodePos)), pos)
}

func (p *Parser) setModuleAttributes(file *ast.SourceFile) {
	for _, node := range file.Statements.Nodes {
		if node.Kind == ast.KindDesignerHeader {
			file.ModuleKind = ast.ModuleKindUserForm
			if root := node.AsDesignerHeader().Root; root != nil {
				block := root.AsDesignerBlock()
				file.ModuleName = block.Name
				switch identifiers.Fold(block.TypeName) {
				case "vb.usercontrol", "usercontrol":
					file.ModuleKind = ast.ModuleKindUserControl
				case "vb.propertypage", "propertypage":
					file.ModuleKind = ast.ModuleKindPropertyPage
				}
			}
			continue
		}
		if node.Kind == ast.KindClassHeader {
			file.ModuleKind = ast.ModuleKindClass
			continue
		}
		if node.Kind != ast.KindAttributeStatement {
			continue
		}
		attribute := node.AsAttributeStatement()
		if attribute.Name.Kind != ast.KindIdentifier {
			continue // Procedure/member metadata does not name the module.
		}
		name := identifiers.Fold(attribute.Name.AsIdentifier().Text)
		switch name {
		case "vb_name", "vb_predeclaredid", "vb_creatable", "vb_exposed", "vb_vambas_native", "vb_vambas_progid", "vb_vambas_iid", "vb_vambas_missingargumenterror":
		default:
			continue
		}
		if len(attribute.Values.Nodes) != 1 {
			p.parseErrorAtNode(node, ast.DiagnosticInvalidDeclaration, "Module attribute requires one value")
			continue
		}
		value := attribute.Values.Nodes[0]
		if name == "vb_vambas_missingargumenterror" {
			if value.Kind != ast.KindNumericLiteral || value.AsNumericLiteral().Text != "450" {
				p.parseErrorAtNode(value, ast.DiagnosticInvalidDeclaration, "Native missing argument error requires 450")
			} else {
				file.NativeMissingArgumentError = true
			}
		} else if name == "vb_vambas_native" || name == "vb_vambas_progid" || name == "vb_vambas_iid" {
			if value.Kind != ast.KindStringLiteral || value.AsStringLiteral().Text == "" {
				p.parseErrorAtNode(value, ast.DiagnosticInvalidDeclaration, "Native class attribute requires a nonempty string")
			} else if name == "vb_vambas_native" {
				file.NativePrefix = value.AsStringLiteral().Text
			} else if name == "vb_vambas_iid" {
				file.NativeIID = value.AsStringLiteral().Text
			} else {
				file.NativeProgID = value.AsStringLiteral().Text
			}
		} else if name == "vb_name" {
			if value.Kind != ast.KindStringLiteral || value.AsStringLiteral().Text == "" {
				p.parseErrorAtNode(value, ast.DiagnosticInvalidDeclaration, "VB_Name requires a nonempty string")
			} else {
				file.ModuleName = value.AsStringLiteral().Text
			}
		} else if value.Kind == ast.KindTRUE || value.Kind == ast.KindFALSE {
			set := value.Kind == ast.KindTRUE
			switch name {
			case "vb_creatable":
				file.Creatable = &set
			case "vb_exposed":
				file.Exposed = &set
			default:
				file.PredeclaredID = set
			}
		} else {
			p.parseErrorAtNode(value, ast.DiagnosticInvalidDeclaration, attribute.Name.AsIdentifier().Text+" requires True or False")
		}
	}
}
