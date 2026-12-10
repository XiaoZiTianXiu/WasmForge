// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ComputeFramework/ComputeKernelSource.h"
#include "OptimusKernelSource.generated.h"

UCLASS(MinimalAPI)
class UOptimusKernelSource :
	public UComputeKernelSource
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	void SetSource(FString const& InSource)
	{
		Source = InSource;
	}
	
	//~ Begin UComputeKernelSource Interface.
	FString GetSource() const override
	{
		return Source;
	}
	//~ End UComputeKernelSource Interface.
#endif

protected:
#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FString Source;
#endif
};
