// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "Internationalization/IBreakIterator.h"
#include "Internationalization/BreakIterator.h"

#if UE_ENABLE_ICU
#include "Internationalization/ICUBreakIterator.h"

TSharedRef<IBreakIterator> FBreakIterator::CreateWordBreakIterator()
{
	return MakeShareable(new FICUBreakIterator(FICUBreakIteratorManager::Get().CreateWordBreakIterator()));
}

TSharedRef<IBreakIterator> FBreakIterator::GetWordBreakIterator()
{
	static thread_local TSharedPtr<IBreakIterator> CachedWordBreakIterator;
	if (!CachedWordBreakIterator.IsValid())
	{
		CachedWordBreakIterator = MakeShareable(new FICUBreakIterator(FICUBreakIteratorManager::Get().CreateWordBreakIterator()));
	}

	check(CachedWordBreakIterator.IsValid());
	return CachedWordBreakIterator.ToSharedRef();
}

#endif
