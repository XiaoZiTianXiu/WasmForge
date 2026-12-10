// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "uLang/CompilerPasses/CompilerTypes.h"
#include "uLang/Toolchain/ModularFeature.h"

namespace uLang
{

enum class ELinkerResult
{
    Link_Skipped = -1,
    Link_Success = 0,
    Link_Failure,
    Link_Skipped_ByInjection,
    Link_Skipped_ByEmptyPass
};
inline bool operator! (ELinkerResult E) { return !(int32_t)E; }


class AUTORTFM_DISABLE IAssemblerPass : public TModularFeature<IAssemblerPass>
{
    ULANG_FEATURE_ID_DECL(IAssemblerPass);

public:
    virtual void TranslateExpressions(const TSRef<CSemanticProgram>& SemanticResult, const SBuildContext& BuildContext, const SProgramContext& ProgramContext) const = 0;
    virtual ELinkerResult Link(const SBuildContext& BuildContext, const SProgramContext& ProgramContext) const = 0;
};

}
