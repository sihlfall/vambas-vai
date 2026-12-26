package binder

import (
	"fmt"
	"strings"
	"unicode/utf8"

	"sihlfall.ch/vambas-vai/ast"
	"sihlfall.ch/vambas-vai/identifiers"
	"sihlfall.ch/vambas-vai/stdlib"
)

type projectScope struct {
	symbol         *ast.Symbol
	globals        map[string][]*ast.Symbol
	enumAliases    map[*ast.SourceFile]map[string][]*ast.Symbol
	intrinsics     ast.SymbolTable
	references     map[string][]*ast.Symbol
	referenceTypes map[*ast.Symbol]ast.SymbolTable
}

// BindProject binds fresh, exclusively owned trees in two phases: declare every
// module, then bind bodies against the completed project scope. Callers must not
// publish the trees until this returns. compiler.NewProgram provides this lifecycle.
// Already-bound or repeated trees are rejected before any file is modified.
func BindProject(name string, files []*ast.SourceFile) (*ast.Symbol, error) {
	seen := make(map[*ast.SourceFile]bool)
	for _, file := range files {
		if file == nil || file.IsBound() || seen[file] {
			return nil, fmt.Errorf("project binding requires distinct, fresh source files")
		}
		seen[file] = true
	}
	project := &projectScope{
		symbol:         &ast.Symbol{Flags: ast.SymbolFlagsValueModule, Name: name, Exports: make(ast.SymbolTable)},
		globals:        make(map[string][]*ast.Symbol),
		enumAliases:    make(map[*ast.SourceFile]map[string][]*ast.Symbol),
		intrinsics:     newIntrinsicScope(),
		references:     make(map[string][]*ast.Symbol),
		referenceTypes: make(map[*ast.Symbol]ast.SymbolTable),
	}
	binders := make([]*Binder, 0, len(files))
	defer func() {
		for _, b := range binders {
			putBinder(b)
		}
	}()
	for _, file := range files {
		b := getBinder()
		binders = append(binders, b)
		b.project = project
		b.initializeSourceFile(file)
		project.enumAliases[file] = b.enumAliases
		owner := project.symbol
		if file.ReferenceLibrary != "" {
			key := ast.SymbolNameKey(file.ReferenceLibrary)
			owner = project.symbol.Exports[key]
			if owner == nil {
				// Source-backed library modules extend any ambient library root.
				// The intrinsic scope is freshly owned by this project.
				owner = project.intrinsics.Lookup(file.ReferenceLibrary)
				if owner == nil || owner.Flags&ast.SymbolFlagsValueModule == 0 || owner.Parent != nil || owner.ValueDeclaration != nil {
					owner = &ast.Symbol{Flags: ast.SymbolFlagsValueModule, Name: file.ReferenceLibrary, Parent: project.symbol, Exports: make(ast.SymbolTable)}
				}
				project.symbol.Exports[key] = owner
			}
			if owner.ValueDeclaration != nil {
				b.report(ast.BindingDuplicateModule, file.AsNode(), owner.ValueDeclaration, "Reference library conflicts with a project module")
				continue
			}
		}
		file.Symbol.Parent = owner
		validName := validModuleName(file.ModuleName)
		if file.ReferenceLibrary != "" && strings.HasPrefix(file.ModuleName, "_") {
			validName = validModuleName("R"+strings.TrimLeft(file.ModuleName, "_")) && len(file.ModuleName) <= 31
		}
		if !validName || file.ModuleKind > ast.ModuleKindPropertyPage {
			b.report(ast.BindingInvalidModule, moduleNameNode(file), nil, "A module requires a valid kind and an identifier of at most 31 characters")
		}
		if file.ReferenceLibrary == "" && identifiers.Equal(file.ModuleName, name) {
			b.report(ast.BindingInvalidModule, moduleNameNode(file), nil, "A module cannot have the same name as its project")
		}
		key := ast.SymbolNameKey(file.ModuleName)
		publishModule := file.ReferenceLibrary == "" || file.ModuleKind.IsClass()
		if publishModule {
			if previous := owner.Exports[key]; referenceClassAndProperty(file.Symbol, previous) {
				project.rememberReferenceType(owner, key, file.Symbol)
			} else if previous != nil {
				var related *ast.Node
				if f := ast.SourceFileOf(previous.ValueDeclaration); f != nil {
					related = moduleNameNode(f)
				}
				b.report(ast.BindingDuplicateModule, moduleNameNode(file), related, fmt.Sprintf("Duplicate module name %q", file.ModuleName))
			} else {
				owner.Exports[key] = file.Symbol
			}
		}
		if file.ReferenceLibrary != "" && publishModule && !file.QualifiedReferenceOnly {
			project.references[key] = append(project.references[key], file.Symbol)
		}
		publish := func(key string, symbol *ast.Symbol) {
			if file.ReferenceLibrary != "" {
				if !file.QualifiedReferenceOnly || symbol.Flags&ast.SymbolFlagsReferenceAlias == 0 {
					project.references[key] = append(project.references[key], symbol)
				}
				if previous := owner.Exports[key]; referenceClassAndProperty(previous, symbol) {
					project.rememberReferenceType(owner, key, previous)
				}
				owner.Exports[key] = symbol
			} else {
				project.globals[key] = append(project.globals[key], symbol)
			}
		}
		for key, symbol := range file.Symbol.Exports {
			if !file.ModuleKind.IsClass() || symbol.Flags&(ast.SymbolFlagsRegularEnum|ast.SymbolFlagsEnumMember|ast.SymbolFlagsUserDefinedType) != 0 {
				publish(key, symbol)
			}
		}
		// A class property can occupy the instance export with the same name
		// as a public enum. Publish the enum in project scope as usual.
		for key, symbol := range file.ShadowedEnums {
			if symbol.ValueDeclaration.AsEnumDeclaration().Modifiers&ast.ModifierPrivate == 0 {
				publish(key, symbol)
			}
		}
		for key, aliases := range b.enumAliases {
			for _, member := range aliases {
				if member != file.Symbol.Exports[key] && member.Parent.ValueDeclaration.AsEnumDeclaration().Modifiers&ast.ModifierPrivate == 0 {
					if file.ReferenceLibrary != "" {
						project.references[key] = append(project.references[key], member)
					} else {
						project.globals[key] = append(project.globals[key], member)
					}
				}
			}
		}
	}
	for _, b := range binders {
		b.file.BindOnce(func() {
			b.bind(b.file.AsNode())
			b.finishSourceFile()
		})
	}
	return project.symbol, nil
}

func moduleNameNode(file *ast.SourceFile) *ast.Node {
	var result *ast.Node
	if file.Statements != nil {
		for _, node := range file.Statements.Nodes {
			if node.Kind == ast.KindAttributeStatement {
				a := node.AsAttributeStatement()
				if a.Name.Kind == ast.KindIdentifier && ast.SymbolNameKey(a.Name.AsIdentifier().Text) == "vb_name" && len(a.Values.Nodes) != 0 {
					result = a.Values.Nodes[0]
				}
			}
		}
	}
	if result != nil {
		return result
	}
	return file.AsNode()
}

func validModuleName(name string) bool {
	if len(name) == 0 || !utf8.ValidString(name) || utf8.RuneCountInString(name) > 31 {
		return false
	}
	for i, ch := range name {
		if i == 0 && identifiers.IsStart(ch) || i > 0 && identifiers.IsContinue(ch) {
			continue
		}
		return false
	}
	return true
}

// Fixture dependencies retain qualified module access and their own shared
// globals, while application code keeps its original unqualified name lookup.
func (b *Binder) projectGlobals(name string) []*ast.Symbol {
	candidates := b.project.globals[ast.SymbolNameKey(name)]
	var visible []*ast.Symbol
	for _, symbol := range candidates {
		file := ast.SourceFileOf(symbol.ValueDeclaration)
		if file == nil || file.Fixture == b.file.Fixture {
			visible = append(visible, symbol)
		}
	}
	return visible
}

// firstReference selects the symbols of the first library that defines a name.
// The libraries of the language come before the references of the project, which
// have the order of the project file:
// llvm/audits/references/2026-12-24-vb6-wine-priority.
func firstReference(candidates []*ast.Symbol) []*ast.Symbol {
	if len(candidates) < 2 {
		return candidates
	}
	first := ast.SourceFileOf(candidates[0].ValueDeclaration)
	for _, candidate := range candidates[1:] {
		if file := ast.SourceFileOf(candidate.ValueDeclaration); first.ImportedCOM && !file.ImportedCOM {
			first = file
		}
	}
	var symbols []*ast.Symbol
	for _, candidate := range candidates {
		if ast.SourceFileOf(candidate.ValueDeclaration).ReferenceLibrary == first.ReferenceLibrary {
			symbols = append(symbols, candidate)
		}
	}
	return symbols
}

// Printer is both a VB6 class name and a global property. The class has no
// implicit instance, so a value reference selects the property.
func referenceClassAndProperty(class, property *ast.Symbol) bool {
	if class == nil || class.Flags&ast.SymbolFlagsClass == 0 ||
		property == nil || property.Flags&ast.SymbolFlagsGetAccessor == 0 {
		return false
	}
	classFile := ast.SourceFileOf(class.ValueDeclaration)
	propertyFile := ast.SourceFileOf(property.ValueDeclaration)
	return classFile != nil && !classFile.PredeclaredID && classFile.ReferenceLibrary != "" &&
		propertyFile != nil && propertyFile.ReferenceLibrary == classFile.ReferenceLibrary
}

func (p *projectScope) rememberReferenceType(owner *ast.Symbol, key string, class *ast.Symbol) {
	if p.referenceTypes[owner] == nil {
		p.referenceTypes[owner] = make(ast.SymbolTable)
	}
	p.referenceTypes[owner][key] = class
}

// The Boolean distinguishes an ambiguous reference from an absent name. An
// ambiguity must not introduce an implicit local when Option Explicit is absent.
func (b *Binder) lookupProjectName(name string, node *ast.Node) (*ast.Symbol, bool) {
	key := ast.SymbolNameKey(name)
	module := b.project.symbol.Exports[key]
	if isNamespaceQualifier(node) && module != nil && module.Flags&ast.SymbolFlagsValueModule != 0 {
		// MS-VBAL 5.6.10 puts the enclosing project's procedural modules
		// before members exported by its other modules.
		return module, false
	}
	if candidates := b.projectGlobals(name); len(candidates) != 0 {
		if len(candidates) > 1 {
			b.report(ast.BindingAmbiguousName, node, candidates[0].ValueDeclaration, fmt.Sprintf("Project name %q is ambiguous; qualify it with its module", name))
			return nil, true
		}
		return candidates[0], false
	}
	if module != nil {
		return module, false
	}
	if key == ast.SymbolNameKey(b.project.symbol.Name) {
		return b.project.symbol, false
	}
	if candidates := firstReference(b.project.references[key]); len(candidates) > 0 {
		if len(candidates) == 2 {
			if referenceClassAndProperty(candidates[0], candidates[1]) {
				return candidates[1], false
			}
			if referenceClassAndProperty(candidates[1], candidates[0]) {
				return candidates[0], false
			}
		}
		if len(candidates) > 1 {
			b.report(ast.BindingAmbiguousName, node, candidates[0].ValueDeclaration, "Reference name is ambiguous; qualify it with its library")
			return nil, true
		}
		if b.hiddenByIntrinsic(candidates[0], name) {
			return nil, false
		}
		return candidates[0], false
	}
	return nil, false
}

// A class name has no value, so Timer in an expression is VBA's function even
// though VB also has a class of that name.
func (b *Binder) hiddenByIntrinsic(symbol *ast.Symbol, name string) bool {
	if symbol.Flags&ast.SymbolFlagsClass == 0 {
		return false
	}
	if file := ast.SourceFileOf(symbol.ValueDeclaration); file == nil || file.PredeclaredID {
		return false
	}
	intrinsic := b.intrinsics.Lookup(name)
	return intrinsic != nil && intrinsic.Flags&(ast.SymbolFlagsType|ast.SymbolFlagsValueModule) == 0
}

func isNamespaceQualifier(node *ast.Node) bool {
	return node.Parent != nil && node.Parent.Kind == ast.KindPropertyAccessExpression && node.Parent.AsPropertyAccessExpression().Expression == node && node.Parent.AsPropertyAccessExpression().OperatorToken.Kind == ast.KindDOT
}

func (b *Binder) bindBareInvocation(node *ast.Node) {
	if node.Symbol != nil && node.Symbol.Flags&(ast.SymbolFlagsFunction|ast.SymbolFlagsGetAccessor) != 0 && !isAssignmentReference(node) && invocationForCallee(node) == nil && !isAddressOfOperand(node) && b.currentFlow != nil && b.currentFlow != b.unreachableFlow {
		b.currentFlow = b.newFlowNodeEx(ast.FlowFlagsCall, node, b.currentFlow)
	}
}

func (b *Binder) bindPropertyAccess(node *ast.Node) {
	expression := node.AsPropertyAccessExpression()
	receiver := expression.Expression
	if receiver != nil {
		b.bind(receiver)
	} else if b.withTarget != nil {
		expression.WithTarget = b.withTarget
		receiver = b.withTarget.AsWithStatement().Expression
	} else if expression.Name.AsIdentifier().Text != "" {
		b.report(ast.BindingWithBlockExpected, node, nil, "An omitted member receiver requires an enclosing With block")
	}
	b.bind(expression.OperatorToken)
	expression.Name.FlowNode = b.currentFlow
	if expression.OperatorToken.Kind != ast.KindDOT || expression.Name.AsIdentifier().Text == "" {
		return // Bang/default-member lookup needs type checking.
	}
	if owner := b.receiverSymbol(receiver); owner != nil && !ast.IsVBControl(owner) {
		node.Symbol = b.userControlChild(receiver, owner, expression.Name.AsIdentifier().Text)
		expression.ImplicitMe = node.Symbol != nil
		if node.Symbol == nil {
			node.Symbol = b.lookupMember(owner, expression.Name)
		}
		expression.Name.Symbol = node.Symbol
		if node.Symbol != nil {
			b.checkValueReference(node, node.Symbol)
			b.bindBareInvocation(node)
		}
	}
}

// The UserControl qualifier exposes the built-in members followed by the
// designer children of the current .ctl. The children live on Me.
func (b *Binder) userControlChild(receiver *ast.Node, base *ast.Symbol, name string) *ast.Symbol {
	if receiver == nil || receiver.Kind != ast.KindIdentifier {
		return nil
	}
	site := ast.PropertyAccessor(receiver.Symbol, ast.KindGetAccessor)
	if site == nil || site.Flags&ast.NodeFlagsUserControlSiteGetter == 0 || base.Exports.Lookup(name) != nil {
		return nil
	}
	symbol := ast.SourceFileOf(site).Locals.Lookup(name)
	if child := ast.PropertyAccessor(symbol, ast.KindGetAccessor); child != nil && child.Flags&ast.NodeFlagsDesignerChildGetter != 0 {
		return symbol
	}
	return nil
}

func (b *Binder) lookupMember(owner *ast.Symbol, name *ast.Node) *ast.Symbol {
	text := name.AsIdentifier().Text
	if b.isAmbientContainer(owner) {
		if symbol := owner.Exports.Lookup(text); symbol != nil {
			return symbol
		}
	} else if owner.Flags&(ast.SymbolFlagsUserDefinedType|ast.SymbolFlagsRegularEnum) != 0 {
		if symbol := owner.Members.Lookup(text); symbol != nil {
			return symbol
		}
	} else if b.project != nil && owner == b.project.symbol {
		if symbol := owner.Exports.Lookup(text); symbol != nil {
			return symbol
		}
		// VBA also permits project-qualified public standard-module members.
		if candidates := b.projectGlobals(text); len(candidates) == 1 {
			return candidates[0]
		} else if len(candidates) > 1 {
			b.report(ast.BindingAmbiguousName, name, candidates[0].ValueDeclaration, fmt.Sprintf("Project member %q is ambiguous", text))
			return nil
		}
	} else if owner.Flags&ast.SymbolFlagsValueModule != 0 && owner.ValueDeclaration == nil {
		if symbol := owner.Exports.Lookup(text); symbol != nil {
			return symbol
		}
	} else if file := ast.SourceFileOf(owner.ValueDeclaration); file != nil {
		if symbol, ambiguous := b.moduleValue(file, text, name, true); ambiguous {
			return nil
		} else if symbol != nil {
			if owner.Flags&ast.SymbolFlagsClass != 0 && symbol.Flags&(ast.SymbolFlagsRegularEnum|ast.SymbolFlagsEnumMember|ast.SymbolFlagsUserDefinedType) != 0 {
				b.report(ast.BindingMemberNotFound, name, nil, "Types and enum constants are not class instance members")
				return nil
			}
			return symbol
		}
		if file == b.file {
			if symbol := file.Locals.Lookup(text); symbol != nil {
				return symbol
			}
		} else {
			if symbol := owner.Exports.Lookup(text); symbol != nil {
				return symbol
			}
			if symbol := file.Locals.Lookup(text); symbol != nil {
				b.report(ast.BindingInaccessibleMember, name, symbol.ValueDeclaration, fmt.Sprintf("Member %q is private to module %q", text, file.ModuleName))
				return nil
			}
		}
		if file.ImportedCOM && file.ModuleKind.IsClass() {
			return nil // The checker handles undeclared members on imported COM classes.
		}
	}
	b.report(ast.BindingMemberNotFound, name, nil, fmt.Sprintf("Member %q does not exist in %q", text, owner.Name))
	return nil
}

// Resolve only syntactically known receiver classes. Variant/Object receivers,
// assignment-based inference, default members and external libraries stay deferred.
func (b *Binder) receiverSymbol(node *ast.Node) *ast.Symbol {
	node = ast.SkipParentheses(node)
	if node == nil {
		return nil
	}
	if node.Kind == ast.KindCallExpression {
		call := node.AsCallExpression()
		target := ast.SkipParentheses(call.Expression)
		if target == nil || target.Symbol == nil {
			return nil
		}
		if node.Symbol != nil && node.Symbol.Library == stdlib.Err {
			return node.Symbol
		}
		symbol := target.Symbol
		declaration := symbol.ValueDeclaration
		if call.Arguments != nil && len(call.Arguments.Nodes) != 0 &&
			!isArraySymbol(symbol) &&
			(declaration == nil || !ast.IsProcedureDeclaration(declaration) ||
				len(declaration.AsFunctionDeclaration().Parameters.Nodes) == 0) {
			// A value or a parameterless getter's result can apply its default
			// member. Its type after that application is known by the checker.
			return nil
		}
		return b.resultClass(symbol)
	}
	if node.Kind == ast.KindNewExpression {
		return node.Symbol
	}
	symbol := node.Symbol
	if symbol == nil {
		return nil
	}
	if symbol.Flags&(ast.SymbolFlagsValueModule|ast.SymbolFlagsRegularEnum) != 0 {
		return symbol
	}
	if symbol.Flags&ast.SymbolFlagsClass != 0 {
		file := ast.SourceFileOf(symbol.ValueDeclaration)
		if node.Kind == ast.KindMeExpression || file != nil && file.PredeclaredID {
			return symbol
		}
		return nil
	}
	if isArraySymbol(symbol) {
		return nil // A bare array has no instance members.
	}
	return b.resultClass(symbol)
}

func (b *Binder) resultClass(symbol *ast.Symbol) *ast.Symbol {
	if symbol == nil || symbol.ValueDeclaration == nil || ast.DesignerControlType(symbol) != nil {
		return nil
	}
	decl := symbol.ValueDeclaration
	var annotation *ast.Node
	switch {
	case decl.Kind == ast.KindVariableDeclaration || decl.Kind == ast.KindFieldDeclaration:
		annotation = decl.AsVariableDeclaration().Type
	case decl.Kind == ast.KindParameter:
		annotation = decl.AsParameterDeclaration().Type
	case ast.IsProcedureDeclaration(decl):
		annotation = decl.AsFunctionDeclaration().Type
	}
	if annotation != nil && annotation.Kind == ast.KindTypeReference {
		// Resolve in the declaration's module, before that file's bodies have
		// necessarily been visited. Type names never use value/local lookup.
		s := b.resolveTypeName(annotation.AsTypeReference().TypeName)
		if s != nil && s.Flags&(ast.SymbolFlagsClass|ast.SymbolFlagsUserDefinedType) != 0 {
			return s
		}
	}
	return nil
}

func (b *Binder) resolveClassName(node *ast.Node) *ast.Symbol {
	symbol := b.resolveTypeName(node)
	if symbol != nil && symbol.Flags&ast.SymbolFlagsClass != 0 {
		node.Symbol = symbol
		return symbol
	}
	return nil
}

func (b *Binder) checkAccessorVisibility(node *ast.Node, symbol *ast.Symbol, kind ast.Kind) bool {
	accessor := ast.PropertyAccessor(symbol, kind)
	if accessor != nil && b.project != nil && !ast.CallableAccessible(accessor, node, b.file) {
		message := "The requested property accessor is private to its module"
		if accessor.AsFunctionDeclaration().Modifiers()&ast.ModifierPrivate == 0 {
			message = "The requested property accessor is internal to its library"
		}
		b.report(ast.BindingInaccessibleMember, node, accessor, message)
		return false
	}
	return true
}

func (b *Binder) resolveConstantMember(node *ast.Node, moduleOnly bool) *ast.Symbol {
	if node.Kind == ast.KindIdentifier {
		name := node.AsIdentifier().Text
		if !moduleOnly {
			node.Symbol = b.container.Locals.Lookup(name)
		}
		if node.Symbol == nil {
			var ambiguous bool
			node.Symbol, ambiguous = b.moduleValue(b.file, name, node, false)
			if ambiguous {
				return nil
			}
		}
		if node.Symbol == nil && b.project != nil {
			var ambiguous bool
			node.Symbol, ambiguous = b.lookupProjectName(name, node)
			if ambiguous {
				return nil
			}
		}
		if node.Symbol == nil {
			node.Symbol = b.intrinsics.Lookup(name)
		}
		if node.Symbol == nil {
			b.report(ast.BindingConstantExpressionExpected, node, nil, "Constant expression expected")
		}
		return node.Symbol
	}
	if node.Kind == ast.KindPropertyAccessExpression {
		member := node.AsPropertyAccessExpression()
		if member.Expression != nil && member.OperatorToken.Kind == ast.KindDOT {
			owner := b.resolveConstantMember(member.Expression, moduleOnly)
			if owner != nil {
				if b.project != nil && owner == b.project.symbol || owner.Flags&(ast.SymbolFlagsValueModule|ast.SymbolFlagsRegularEnum) != 0 {
					node.Symbol = b.lookupMember(owner, member.Name)
					member.Name.Symbol = node.Symbol
					return node.Symbol
				}
				b.report(ast.BindingConstantExpressionExpected, node, nil, "Constant expression expected")
			}
			return nil
		}
	}
	b.report(ast.BindingConstantExpressionExpected, node, nil, "Constant expression expected")
	return nil
}
