// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ComputeFramework/ComputeKernelSource.h"

#include "PCGComputeKernelSource.generated.h"

UCLASS(MinimalAPI)
class UPCGComputeKernelSource : public UComputeKernelSource
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	//~ Begin UComputeKernelSource Interface.
	FString GetSource() const override
	{
		return Source;
	}
	//~ End UComputeKernelSource Interface.

	void SetSource(FString const& InSource)
	{
		Source = InSource;
	}
#endif

protected:
#if WITH_EDITOR
	// Transient string used only during compilation.
	FString Source;
#endif
};
