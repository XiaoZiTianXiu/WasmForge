// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RHILockTracker.h"
#include "RHI.h"

FRHILockTracker GRHILockTracker;

void FRHILockTracker::RaiseMismatchError()
{
	UE_LOGF(LogRHI, Fatal, "Mismatched RHI buffer locks.");
}
