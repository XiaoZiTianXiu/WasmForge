// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// uLang Compiler Public API

#include "uLang/Semantics/ScopedAccessLevelType.h"
#include "uLang/Semantics/SemanticScope.h"
#include "uLang/Semantics/SemanticProgram.h"

namespace uLang
{
    //=======================================================================================
    // CScopedAccessLevelDefinition
    //=======================================================================================

    CScopedAccessLevelDefinition::CScopedAccessLevelDefinition(TOptional<CSymbol> ClassName, CScope& EnclosingScope)
        : CClass(EClassKind::Class, EnclosingScope,
            ClassName.IsSet() ? *ClassName : CSymbol(),
            EnclosingScope.GetProgram()._scopedClass, {}, EffectSets::ClassAndInterfaceDefault, this)
        , _IsAnonymous(!ClassName.IsSet())
    {
        // Built directly with _scopedClass as its fixed superclass, so its inheritance is final here.
        SetInheritanceInitialized();
    }

    // CDefinition interface
    void CScopedAccessLevelDefinition::SetAstNode(CExprScopedAccessLevelDefinition* AstNode)
    {
        CDefinition::SetAstNode(AstNode);
    }

    CExprScopedAccessLevelDefinition* CScopedAccessLevelDefinition::GetAstNode() const
    {
        return static_cast<CExprScopedAccessLevelDefinition*>(CDefinition::GetAstNode());
    }

    void CScopedAccessLevelDefinition::SetIrNode(CExprScopedAccessLevelDefinition* AstNode)
    {
        CDefinition::SetIrNode(AstNode);
    }

    CExprScopedAccessLevelDefinition* CScopedAccessLevelDefinition::GetIrNode(bool bForce) const
    {
        return static_cast<CExprScopedAccessLevelDefinition*>(CDefinition::GetIrNode(bForce));
    }

    CUTF8String CScopedAccessLevelDefinition::AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const
    {
        CUTF8StringBuilder Builder;
        Builder.Append("scoped{");
        const char* Seperator = "";
        for (const CScope* Scope : _Scopes)
        {
            Builder.AppendFormat("%s%s", Seperator, Scope->GetScopePath('/', CScope::EPathMode::PrefixSeparator).AsCString());
            Seperator = ", ";
        }
        Builder.Append('}');

        return Builder.MoveToString();
    }
} 
