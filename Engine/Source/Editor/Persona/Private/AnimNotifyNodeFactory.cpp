// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "AnimNotifyNodeFactory.h"


TArray<FAnimNotifyNodeFactoryFunction> FAnimNotifyNodeFactory::RegisteredFactories;
TArray<FDelegateHandle> FAnimNotifyNodeFactory::RegisteredFactoryHandles;

FDelegateHandle FAnimNotifyNodeFactory::RegisterFactory(FAnimNotifyNodeFactoryFunction InFactory)
{
	FDelegateHandle NewHandle(FDelegateHandle::GenerateNewHandle);
	RegisteredFactories.Add(InFactory);
	RegisteredFactoryHandles.Add(NewHandle);
	return NewHandle;
}

void FAnimNotifyNodeFactory::UnregisterFactory(FDelegateHandle InHandle)
{
	int32 Index;
	if (RegisteredFactoryHandles.Find(InHandle, Index))
	{
		RegisteredFactoryHandles.RemoveAt(Index);
		RegisteredFactories.RemoveAt(Index);
	}
}
