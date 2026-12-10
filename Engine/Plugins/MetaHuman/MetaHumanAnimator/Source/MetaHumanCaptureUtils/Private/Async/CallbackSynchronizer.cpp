// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/CallbackSynchronizer.h"

PRAGMA_DISABLE_DEPRECATION_WARNINGS

FCallbackSynchronizer::FCallbackSynchronizer() = default;

FCallbackSynchronizer::~FCallbackSynchronizer()
{
	check(Counter == 0);
}

void FCallbackSynchronizer::AfterAll(FAfterAllDelegate InAfterAllDelegate, bool bExecuteIfCounterZero)
{
	AfterAllDelegate = MoveTemp(InAfterAllDelegate);

	if (Counter == 0 && bExecuteIfCounterZero)
	{
		AfterAllDelegate.ExecuteIfBound();
	}
}

TSharedPtr<FCallbackSynchronizer> FCallbackSynchronizer::Create()
{
	return MakeShared<FCallbackSynchronizer>();
}

void FCallbackSynchronizer::Decrease()
{
	if (--Counter == 0)
	{
		AfterAllDelegate.ExecuteIfBound();
	}
}

PRAGMA_ENABLE_DEPRECATION_WARNINGS
