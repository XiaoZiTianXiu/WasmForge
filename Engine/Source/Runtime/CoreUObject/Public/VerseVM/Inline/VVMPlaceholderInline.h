// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "VerseVM/VVMPlaceholder.h"
#include "VerseVM/VVMTransaction.h"

namespace Verse
{
inline void VPlaceholder::SetModeTrailed(FAllocationContext Context, FTrail& Trail, EMode InMode)
{
	Trail.LogBeforeWrite(Context, Mode());
	Mode() = InMode;
}
} // namespace Verse

#endif
