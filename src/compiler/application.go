package compiler

import (
	"strconv"

	"sihlfall.ch/vambas-vai/ast"
)

// ApplicationMetadata supplies the VB6 project's initial title and version.
type ApplicationMetadata struct {
	Title                  string
	Major, Minor, Revision int16
}

// Substitute constants in the unpublished native Application module so the
// ordinary property bodies carry this project's values into semantic IR.
func (p *Program) configureApplication(file *ast.SourceFile) {
	for _, statement := range file.Statements.Nodes {
		if statement.Kind != ast.KindVariableStatement {
			continue
		}
		declarations := statement.AsVariableStatement().DeclarationList.AsVariableDeclarationList()
		for _, node := range declarations.Declarations.Nodes {
			decl := node.AsVariableDeclaration()
			switch decl.Name.AsIdentifier().Text {
			case "AppDefaultTitle":
				decl.Initializer.AsStringLiteral().Text = p.application.Title
			case "AppMajor":
				decl.Initializer.AsNumericLiteral().Text = strconv.Itoa(int(p.application.Major))
			case "AppMinor":
				decl.Initializer.AsNumericLiteral().Text = strconv.Itoa(int(p.application.Minor))
			case "AppRevision":
				decl.Initializer.AsNumericLiteral().Text = strconv.Itoa(int(p.application.Revision))
			}
		}
	}
}
