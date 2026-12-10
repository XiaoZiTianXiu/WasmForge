// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "InteractiveTool.h"
#include "UObject/Interface.h"

#include "IMorphTargetEditingToolInterface.generated.h"

class UMorphTargetEditingToolProperties;

UINTERFACE(MinimalAPI)
class UMorphTargetEditingToolInterface : public UInterface
{
	GENERATED_BODY()
};

class IMorphTargetEditingToolInterface : public IInterface
{
	GENERATED_BODY()
public:
	virtual void SetupMorphEditingToolCommon();
	virtual void ShutdownMorphEditingToolCommon();
	virtual void SetupCommonProperties(const TFunction<void(UMorphTargetEditingToolProperties*)>& InSetupFunction) = 0;
};

UCLASS()
class UMorphTargetEditingToolProperties : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere, Category = "MorphTarget", meta = (NoResetToDefault, DisplayName = "Name"))
	FName EditMorphTargetName;
};
