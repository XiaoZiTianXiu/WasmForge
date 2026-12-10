// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// uLang Compiler Public API

#include "uLang/Semantics/Effects.h"

namespace
{
    uLang::SEffectInfo EffectInfos[] =
    {
#define VISIT_EFFECT(Name) { #Name, uLang::EEffect::Name },
VERSE_ENUM_EFFECTS(VISIT_EFFECT)
#undef VISIT_EFFECT
    };
}

namespace uLang
{
TRangeView<SEffectInfo*, SEffectInfo*> AllEffectInfos()
{
    return TRangeView<SEffectInfo*, SEffectInfo*>(EffectInfos, EffectInfos + ULANG_COUNTOF(EffectInfos));
}

SEffectInfo GetEffectInfo(EEffect Effect)
{
    if (size_t(Effect) >= ULANG_COUNTOF(EffectInfos))
    {
        ULANG_ERRORF("Invalid effect enum %zu", size_t(Effect));
        ULANG_UNREACHABLE();
    }
    else
    {
        return EffectInfos[size_t(Effect)];
    }
}
}