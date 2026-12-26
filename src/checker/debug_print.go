package checker

import "sihlfall.ch/vambas-vai/ast"

func (c *Checker) checkDebugPrint(node *ast.Node) {
	c.checkPrintOutput(node.AsDebugPrintStatement().Output, "Debug.Print")
}

func (c *Checker) checkPrintMethod(node *ast.Node) {
	n := node.AsPrintMethodStatement()
	receiver := n.Receiver
	if receiver == nil && n.WithTarget != nil {
		receiver = n.WithTarget.AsWithStatement().Expression
	}
	if receiver != nil {
		switch c.typeOfNode(receiver).Kind {
		case TypeClass, TypeObject, TypeVariant, TypeError:
		default:
			c.report(DiagnosticTypeMismatch, receiver, "Print requires an object receiver")
		}
	}
	c.checkPrintOutput(n.Output, "Print")
}

func (c *Checker) checkPrintOutput(output *ast.NodeList, name string) {
	for _, item := range output.Nodes {
		switch item.Kind {
		case ast.KindCOMMA, ast.KindSEMICOLON:
			continue
		case ast.KindDebugPrintControl:
			if argument := item.AsDebugPrintControl().Argument; argument != nil {
				c.checkConversion(argument, argument, c.intrinsic[TypeInteger], false)
			}
		default:
			t := c.typeOfNode(item)
			if t.Kind == TypeClass && c.interfaceTargets[t.Symbol] {
				t = c.simpleType(item)
			}
			if !fileScalar(t.Kind) && t.Kind != TypeObject && t.Kind != TypeClass {
				c.report(DiagnosticTypeMismatch, item, name+" requires scalar values")
			}
		}
	}
}
