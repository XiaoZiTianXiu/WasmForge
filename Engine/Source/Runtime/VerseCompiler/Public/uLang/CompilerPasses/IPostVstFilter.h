// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "uLang/CompilerPasses/CompilerTypes.h"
#include "uLang/Toolchain/ModularFeature.h"

namespace uLang
{

class IPostVstFilter : public TModularFeature<IPostVstFilter>
{
    ULANG_FEATURE_ID_DECL(IPostVstFilter);

public:
    virtual void Filter(const Verse::Vst::TNodeRef<Verse::Vst::Snippet>& VstSnippet, const SBuildContext& BuildContext) = 0;
};

}
