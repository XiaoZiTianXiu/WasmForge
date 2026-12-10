// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "uLang/Common/Containers/SharedPointer.h"
#include "uLang/Common/Common.h"

namespace uLang
{
CSharedMix::~CSharedMix()
{
    ULANG_ASSERTF(_RefCount == 0, "Shared pointer being destructed still has references!");
}
} // namespace uLang