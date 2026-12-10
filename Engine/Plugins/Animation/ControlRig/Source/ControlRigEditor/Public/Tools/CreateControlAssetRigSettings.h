// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


/**
 * Default Settings for the Control Rig Asset, including the Default Asset Name
 */

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "CreateControlAssetRigSettings.generated.h"

UCLASS(BlueprintType, config = EditorSettings)
class  UCreateControlPoseAssetRigSettings : public UObject
{
public:
	UCreateControlPoseAssetRigSettings(const FObjectInitializer& Initializer);

	GENERATED_BODY()

	/** Asset Name*/
	UPROPERTY(EditAnywhere, Category = "Control Pose")
	FString AssetName;

};
