// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/Event.h"
#include "Misc/ScopeRWLock.h"

PRAGMA_DISABLE_DEPRECATION_WARNINGS

FCaptureEvent::FCaptureEvent(FString InName) : Name(MoveTemp(InName))
{
}

const FString& FCaptureEvent::GetName() const
{
	return Name;
}

FCaptureEvent::~FCaptureEvent() = default;

PRAGMA_ENABLE_DEPRECATION_WARNINGS
