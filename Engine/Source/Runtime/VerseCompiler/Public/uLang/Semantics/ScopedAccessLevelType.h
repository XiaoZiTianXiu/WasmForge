// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// uLang Compiler Public API

#pragma once

#include "uLang/Semantics/SemanticTypes.h"
#include "uLang/Semantics/SemanticClass.h"

#define UE_API VERSECOMPILER_API

namespace uLang
{
    class CScopedAccessLevelDefinition;
    class CExprScopedAccessLevelDefinition;

    /**
     * AccessLevelDefinition type
     **/
    class CScopedAccessLevelDefinition : public CClass
    {
    public:
        UE_API CScopedAccessLevelDefinition(TOptional<CSymbol> ClassName, CScope& EnclosingScope);

        TArray<const CScope*> _Scopes;
        bool _IsAnonymous;

        // CDefinition interface glue.
        UE_API void SetAstNode(CExprScopedAccessLevelDefinition* AstNode);
        UE_API CExprScopedAccessLevelDefinition* GetAstNode() const;

        UE_API void SetIrNode(CExprScopedAccessLevelDefinition* AstNode);
        UE_API CExprScopedAccessLevelDefinition* GetIrNode(bool bForce = false) const;

        UE_API virtual CUTF8String AsCodeRecursive(ETypeSyntaxPrecedence OuterPrecedence, TArray<const CFlowType*>& VisitedFlowTypes, bool bLinkable, ETypeStringFlag Flag) const override;
    };
}

#undef UE_API
