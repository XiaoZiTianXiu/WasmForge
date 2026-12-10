// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/UAFStack.h"

namespace UE::UAF
{
	const FUAFStack::FEntryHeader* FUAFStack::PeekImpl(uint32 OffsetFromTop) const
	{
		const FEntryHeader* EntryHeader = Top;

		uint32 Count = 0;
		while (EntryHeader != nullptr && Count < OffsetFromTop)
		{
			EntryHeader = EntryHeader->PrevTop;
			Count++;
		}

		if (Count != OffsetFromTop)
		{
			// Offset is too far, not enough entries
			checkf(false, TEXT("Attempting to peek at an element that exceeds the stack size."));
			return nullptr;
		}

		check(EntryHeader != nullptr);
		return EntryHeader;
	}
}
