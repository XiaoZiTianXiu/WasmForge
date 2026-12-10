// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OptimusComponentSource.h"

#include "OptimusSceneComponentSource.generated.h"


UCLASS()
class UOptimusSceneComponentSource :
	public UOptimusComponentSource
{
	GENERATED_BODY()
public:
	// UOptimusComponentSource implementations
	FText GetDisplayName() const override;
	FName GetBindingName() const override { return FName("Scene"); }
	TSubclassOf<UActorComponent> GetComponentClass() const override;
	TArray<FName> GetExecutionDomains() const override;
};
