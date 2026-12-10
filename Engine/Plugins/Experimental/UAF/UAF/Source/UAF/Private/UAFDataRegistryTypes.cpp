// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFDataRegistryTypes.h"
#include "UAFDataRegistry.h"

namespace UE::UAF
{

FDataHandle::~FDataHandle()
{
	if (AllocatedBlock != nullptr)
	{
		check(AllocatedBlock->GetRefCount() > 0);

		const int32 CurrentCount = AllocatedBlock->Release();
		check(CurrentCount >= 0);

		if (CurrentCount == 0)
		{
			FDataRegistry::Get()->FreeAllocatedBlock(AllocatedBlock);
		}
	}
}

} // namespace UE::UAF
