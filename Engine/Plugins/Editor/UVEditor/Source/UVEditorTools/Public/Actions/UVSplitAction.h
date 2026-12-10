// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Actions/UVToolAction.h"
#include "CoreMinimal.h"

#include "UVSplitAction.generated.h"

#define UE_API UVEDITORTOOLS_API

UCLASS(MinimalAPI)
class UUVSplitAction : public UUVToolAction
{	
	GENERATED_BODY()

public:
	UE_API virtual bool CanExecuteAction() const override;
	UE_API virtual bool ExecuteAction() override;
};

#undef UE_API
