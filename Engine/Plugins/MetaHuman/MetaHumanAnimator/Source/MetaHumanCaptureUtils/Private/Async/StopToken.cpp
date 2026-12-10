// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/StopToken.h"

FStopToken::FStopToken() :
	SharedState(MakeShared<FSharedState>())
{
}

void FStopToken::RequestStop()
{
	check(SharedState.IsValid());
	SharedState->State.store(true);
}

bool FStopToken::IsStopRequested() const
{
	check(SharedState.IsValid());
	return SharedState->State.load();
}