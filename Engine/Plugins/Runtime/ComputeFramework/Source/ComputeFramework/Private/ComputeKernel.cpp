// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ComputeFramework/ComputeKernel.h"
#include "ComputeFramework/ComputeKernelSource.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ComputeKernel)

#if WITH_EDITOR

void UComputeKernel::PostLoad()
{
	Super::PostLoad();
	if (KernelSource != nullptr)
	{
		KernelSource->ConditionalPostLoad();
	}
}

#endif // WITH_EDITOR
