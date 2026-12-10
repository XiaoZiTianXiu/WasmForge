// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Factories/Factory.h"
#include "IKRigDefinitionFactory.generated.h"

#define UE_API IKRIGEDITOR_API

class SWindow;

UCLASS(MinimalAPI, BlueprintType, hidecategories=Object)
class UIKRigDefinitionFactory : public UFactory
{
	GENERATED_BODY()

public:

	UE_API UIKRigDefinitionFactory();

	// UFactory interface
	UE_API virtual UObject* FactoryCreateNew(
        UClass* Class,
        UObject* InParent,
        FName InName,
        EObjectFlags InFlags,
        UObject* Context,
        FFeedbackContext* Warn) override;
	UE_API virtual FText GetDisplayName() const override;
	UE_API virtual uint32 GetMenuCategories() const override;
	UE_API virtual FText GetToolTip() const override;
	UE_API virtual FString GetDefaultNewAssetName() const override;
	UE_API virtual bool ShouldShowInNewMenu() const override;
	// END UFactory interface

	/**
	 * Create a new IK Rig rig asset at a specified location in your project's content folder.
	 * Raises a script error, and creates nothing, if the folder is not writable or not available.
	 * @param InDesiredPackagePath The package path to where the new IK Rig will be placed. (ie "/Game/MyIKRigs/")
	 * @param InAssetName The name of the new asset (ie "IK_MyNewRig")
	 */
	UFUNCTION(BlueprintCallable, Category = "IK Rig", DisplayName="Create New IK Rig Asset")
	static UE_API UIKRigDefinition* CreateNewIKRigAsset(const FString& InPackagePath, const FString& InAssetName);
};

#undef UE_API
