// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/AtomicRefCount.h"
#include "Misc/AssertionMacros.h"

void UE::Private::CheckRefCountIsNonZero()
{
	check(!"Release() was called on an object which is already at a zero refcount.");
}
