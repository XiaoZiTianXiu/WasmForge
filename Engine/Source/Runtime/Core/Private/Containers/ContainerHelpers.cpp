// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/ContainerHelpers.h"
#include "CoreGlobals.h"

void UE::Core::Private::OnInvalidArrayNum(unsigned long long NewNum)
{
	UE_LOGF(LogCore, Fatal, "Trying to resize TArray to an invalid size of %llu", NewNum);
	for (;;);
}

void UE::Core::Private::OnInvalidSetNum(unsigned long long NewNum)
{
	UE_LOGF(LogCore, Fatal, "Trying to resize TSet to an invalid size of %llu", NewNum);
	for (;;);
}
