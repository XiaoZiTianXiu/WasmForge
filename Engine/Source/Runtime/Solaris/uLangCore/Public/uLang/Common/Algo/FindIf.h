// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "uLang/Common/Templates/Invoke.h"

namespace uLang {
template <typename TFirst, typename TLast, typename TFunction>
TFirst FindIf(TFirst First, TLast Last, TFunction Function)
{
    for (; First != Last; ++First)
    {
        if (uLang::Invoke(Function, *First))
        {
            break;
        }
    }
    return First;
}
}
