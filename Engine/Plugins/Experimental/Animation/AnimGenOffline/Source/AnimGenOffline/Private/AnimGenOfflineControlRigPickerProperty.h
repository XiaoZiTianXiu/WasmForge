// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "UObject/SoftObjectPtr.h"
#include "AnimGenOfflineControlRigPickerProperty.generated.h"

// Lends the Add Character Control Rig picker a property handle. The engine asset picker only shows engine
// and plugin content regardless of the Content Browser settings when the property metadata asks for it.
UCLASS(Transient)
class UAnimGenOfflineControlRigPickerProperty : public UObject
{
	GENERATED_BODY()

public:
	static FName GetControlRigAssetPropertyName()
	{
		return GET_MEMBER_NAME_CHECKED(UAnimGenOfflineControlRigPickerProperty, ControlRigAsset);
	}

private:
	UPROPERTY(EditAnywhere, Category = "Control Rig", meta = (ForceShowEngineContent, ForceShowPluginContent))
	TSoftObjectPtr<UObject> ControlRigAsset;
};
