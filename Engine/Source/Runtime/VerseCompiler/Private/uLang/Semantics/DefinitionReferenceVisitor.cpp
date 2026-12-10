// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "uLang/Semantics/DefinitionReferenceVisitor.h"

#include "uLang/Semantics/Definition.h"
#include "uLang/Semantics/Expression.h"
#include "uLang/Semantics/ModuleAlias.h"
#include "uLang/Semantics/SemanticClass.h"
#include "uLang/Semantics/SemanticEnumeration.h"
#include "uLang/Semantics/SemanticProgram.h"
#include "uLang/Semantics/TypeAlias.h"
#include "uLang/SourceProject/VerseScope.h"

namespace uLang
{

namespace
{

struct AUTORTFM_DISABLE FDefinitionReferenceVisitor : public SAstVisitor
{
	explicit FDefinitionReferenceVisitor(const CSemanticProgram& InProgram, TFunction<void(const CDefinition&)> InOnReference)
		: Program(InProgram)
		, OnReference(Move(InOnReference))
	{}

	virtual ~FDefinitionReferenceVisitor() = default;

	virtual void Visit(const char* FieldName, CAstNode& AstNode) override { VisitElement(AstNode); }
	virtual void VisitElement(CAstNode& AstNode) override;

	const CSemanticProgram& Program;
	TFunction<void(const CDefinition&)> OnReference;
};

void FDefinitionReferenceVisitor::VisitElement(CAstNode& AstNode)
{
	// Switch must list every EAstNodeType: VerseCompiler enables -Werror=switch-enum so that
	// adding a new node kind forces a decision here instead of silently slipping past the walk.
	switch (AstNode.GetNodeType())
	{
	case EAstNodeType::Identifier_Function:
		OnReference(static_cast<const CExprIdentifierFunction&>(AstNode)._Function);
		break;
	case EAstNodeType::Identifier_OverloadedFunction:
		// In current Verse, this node survives in the final AST only as the argument to
		// @getter/@setter accessor attributes (SemanticAnalyzer.cpp:14663 sets
		// bAllowNonInvokedReferenceToOverloadedFunction only in that context;
		// SemanticAnalyzer.cpp:11616 rejects every other non-invoked overload reference
		// as "not yet implemented"). Successful invocations get rewritten to
		// Identifier_Function with the resolved overload at SemanticAnalyzer.cpp:14205.
		// In the accessor case the overload set IS the set of accessor implementations
		// being registered - every candidate is legitimately referenced - so recording
		// all of them is correct, not a false positive. Mirrors the analyzer's own
		// VisitAllDefinitions (SemanticAnalyzer.cpp:1098). Revisit if Verse later
		// allows first-class references to overloaded function names.
		// TODO: https://epicgames.atlassian.net/browse/SOL-9494
		for (const CFunction* Function : static_cast<const CExprIdentifierOverloadedFunction&>(AstNode)._FunctionOverloads)
		{
			if (Function)
			{
				OnReference(*Function);
			}
		}
		break;
	case EAstNodeType::Identifier_Data:
		OnReference(static_cast<const CExprIdentifierData&>(AstNode)._DataDefinition);
		break;
	case EAstNodeType::Identifier_Class:
		if (const CClass* Class = static_cast<const CExprIdentifierClass&>(AstNode).GetClass(Program))
		{
			OnReference(*Class->_Generalized);
		}
		break;
	case EAstNodeType::Identifier_Enum:
		if (const CEnumeration* Enumeration = static_cast<const CExprEnumerationType&>(AstNode).GetEnumeration(Program))
		{
			OnReference(*Enumeration);
		}
		break;
	case EAstNodeType::Identifier_TypeAlias:
		OnReference(static_cast<const CExprIdentifierTypeAlias&>(AstNode)._TypeAlias);
		break;
	case EAstNodeType::Identifier_Module:
		if (const CModule* Module = static_cast<const CExprIdentifierModule&>(AstNode).GetModule(Program))
		{
			OnReference(*Module);
		}
		break;
	case EAstNodeType::Identifier_ModuleAlias:
		OnReference(static_cast<const CExprIdentifierModuleAlias&>(AstNode)._ModuleAlias);
		break;

	// Identifier kinds we deliberately skip (no useful definition to record uses of).
	case EAstNodeType::Identifier_Unresolved:
	case EAstNodeType::Identifier_TypeVariable:
	case EAstNodeType::Identifier_Self:
	case EAstNodeType::Identifier_Local:
	case EAstNodeType::Identifier_BuiltInMacro:
	// Definitions are declaration sites, not uses.
	case EAstNodeType::Definition:
	case EAstNodeType::Definition_Module:
	case EAstNodeType::Definition_Enum:
	case EAstNodeType::Definition_Class:
	case EAstNodeType::Definition_Data:
	case EAstNodeType::Definition_IterationPair:
	case EAstNodeType::Definition_Function:
	case EAstNodeType::Definition_TypeAlias:
	case EAstNodeType::Definition_Using:
	case EAstNodeType::Definition_Import:
	case EAstNodeType::Definition_Where:
	case EAstNodeType::Definition_Var:
	case EAstNodeType::Definition_Live:
	case EAstNodeType::Definition_ScopedAccessLevel:
	// Everything else - definition references inside these reach OnReference via their child
	// identifier nodes.
	case EAstNodeType::Error_:
	case EAstNodeType::Placeholder_:
	case EAstNodeType::Noop_:
	case EAstNodeType::External:
	case EAstNodeType::PathPlusSymbol:
	case EAstNodeType::Literal_Logic:
	case EAstNodeType::Literal_Number:
	case EAstNodeType::Literal_Char:
	case EAstNodeType::Literal_String:
	case EAstNodeType::Literal_Path:
	case EAstNodeType::Literal_Enum:
	case EAstNodeType::Literal_Type:
	case EAstNodeType::Literal_Function:
	case EAstNodeType::MacroCall:
	case EAstNodeType::Invoke_Invocation:
	case EAstNodeType::Invoke_UnaryArithmetic:
	case EAstNodeType::Invoke_BinaryArithmetic:
	case EAstNodeType::Invoke_ShortCircuitAnd:
	case EAstNodeType::Invoke_ShortCircuitOr:
	case EAstNodeType::Invoke_LogicalNot:
	case EAstNodeType::Invoke_Comparison:
	case EAstNodeType::Invoke_QueryValue:
	case EAstNodeType::Invoke_MakeOption:
	case EAstNodeType::Invoke_MakeArray:
	case EAstNodeType::Invoke_MakeMap:
	case EAstNodeType::Invoke_MakeTuple:
	case EAstNodeType::Invoke_TupleElement:
	case EAstNodeType::Invoke_MakeRange:
	case EAstNodeType::Invoke_Type:
	case EAstNodeType::Invoke_PointerToReference:
	case EAstNodeType::Invoke_Set:
	case EAstNodeType::Invoke_NewPointer:
	case EAstNodeType::Invoke_ReferenceToValue:
	case EAstNodeType::Assignment:
	case EAstNodeType::Invoke_ArrayFormer:
	case EAstNodeType::Invoke_GeneratorFormer:
	case EAstNodeType::Invoke_MapFormer:
	case EAstNodeType::Invoke_OptionFormer:
	case EAstNodeType::Invoke_Subtype:
	case EAstNodeType::Invoke_TupleType:
	case EAstNodeType::Invoke_Arrow:
	case EAstNodeType::Invoke_ArchetypeInstantiation:
	case EAstNodeType::Invoke_MakeNamed:
	case EAstNodeType::Flow_CodeBlock:
	case EAstNodeType::Flow_Let:
	case EAstNodeType::Flow_Defer:
	case EAstNodeType::Flow_If:
	case EAstNodeType::Flow_Iteration:
	case EAstNodeType::Flow_First:
	case EAstNodeType::Flow_Loop:
	case EAstNodeType::Flow_Break:
	case EAstNodeType::Flow_Return:
	case EAstNodeType::Flow_ProfileBlock:
	case EAstNodeType::Ir_AllOne:
	case EAstNodeType::Ir_For:
	case EAstNodeType::Ir_IteratedBody:
	case EAstNodeType::Ir_ArrayAdd:
	case EAstNodeType::Ir_MapAdd:
	case EAstNodeType::Ir_ArrayUnsafeCall:
	case EAstNodeType::Ir_ConvertToDynamic:
	case EAstNodeType::Ir_ConvertFromDynamic:
	case EAstNodeType::Ir_DataOfDynamic:
	case EAstNodeType::Concurrent_Sync:
	case EAstNodeType::Concurrent_Rush:
	case EAstNodeType::Concurrent_Race:
	case EAstNodeType::Concurrent_SyncIterated:
	case EAstNodeType::Concurrent_RushIterated:
	case EAstNodeType::Concurrent_RaceIterated:
	case EAstNodeType::Concurrent_Branch:
	case EAstNodeType::Concurrent_Spawn:
	case EAstNodeType::Concurrent_Await:
	case EAstNodeType::Concurrent_Batch:
	case EAstNodeType::Concurrent_Upon:
	case EAstNodeType::Concurrent_When:
	case EAstNodeType::Context_Project:
	case EAstNodeType::Context_CompilationUnit:
	case EAstNodeType::Context_Package:
	case EAstNodeType::Context_Snippet:
		break;
	}

	AstNode.VisitChildren(*this);
}

} // namespace

void ForEachDefinitionReferenceInUserPackages(
	const CSemanticProgram& Program,
	const TFunction<void(const CAstPackage& Package, const CDefinition& Definition)>& OnReference)
{
	if (!Program._AstProject)
	{
		return;
	}

	for (const CAstCompilationUnit* CompilationUnit : Program._AstProject->OrderedCompilationUnits())
	{
		for (const CAstPackage* Package : CompilationUnit->Packages())
		{
			// Only walk user-scope packages, matching the inline @experimental gating that
			// previously lived in SemanticAnalyzer (scope-only, no role filter).
			const bool bIsUserPackage = Package->_VerseScope == EVerseScope::PublicUser
				|| Package->_VerseScope == EVerseScope::InternalUser;
			if (!bIsUserPackage)
			{
				continue;
			}
			if (!Package->_RootModule || !Package->_RootModule->GetAstPackage())
			{
				continue;
			}

			const CAstPackage& PackageRef = *Package;
			FDefinitionReferenceVisitor Visitor(Program, [&OnReference, &PackageRef](const CDefinition& Definition)
			{
				OnReference(PackageRef, Definition);
			});
			Package->_RootModule->GetAstPackage()->VisitChildren(Visitor);
		}
	}
}

} // namespace uLang
