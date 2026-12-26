package lowering

import (
	"strconv"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/identifiers"
)

// Export settings do not require executable operations for ordinary local
// classes. Host-dependent features must not silently become plain classes.
func (l *lowerer) classHeader(node *ast.Node) {
	header := node.AsClassHeader()
	if value, ok := classHeaderNumber(header.Version); !ok || value != 1 {
		l.unsupported(header.Version, "class export version other than 1.0")
	}
	for _, node := range nodes(header.Properties) {
		property := node.AsClassHeaderProperty()
		name := property.Name.AsIdentifier().Text
		value, ok := classHeaderNumber(property.Value)
		switch identifiers.Fold(name) {
		case "multiuse":
			if !ok || value != -1 && value != 0 {
				l.unsupported(node, "class MultiUse setting other than -1 or 0")
			}
		case "persistable", "databindingbehavior", "datasourcebehavior", "mtstransactionmode":
			if !ok || value != 0 {
				l.unsupported(node, "class export property "+name+" requiring host support")
			}
		default:
			l.unsupported(node, "class export property "+name)
		}
	}
}

func classHeaderNumber(node *ast.Node) (float64, bool) {
	node = ast.SkipParentheses(node)
	if node == nil {
		return 0, false
	}
	negative := false
	if node.Kind == ast.KindPrefixUnaryExpression {
		u := node.AsPrefixUnaryExpression()
		if u.Operator != ast.KindPLUS && u.Operator != ast.KindMINUS {
			return 0, false
		}
		negative = u.Operator == ast.KindMINUS
		node = ast.SkipParentheses(u.Operand)
	}
	if node == nil || node.Kind != ast.KindNumericLiteral {
		return 0, false
	}
	value, err := strconv.ParseFloat(node.AsNumericLiteral().Text, 64)
	if negative {
		value = -value
	}
	return value, err == nil
}
