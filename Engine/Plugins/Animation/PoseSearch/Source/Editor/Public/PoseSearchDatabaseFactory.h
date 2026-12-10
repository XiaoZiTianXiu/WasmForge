// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Factories/Factory.h"
#include "PoseSearchDatabaseFactory.generated.h"

#define UE_API POSESEARCHEDITOR_API

struct FAssetData;
class SWindow;

UCLASS(MinimalAPI)
class UPoseSearchDatabaseFactory : public UFactory
{
	GENERATED_UCLASS_BODY()

	UPROPERTY()
	TObjectPtr<class UPoseSearchSchema> TargetSchema;

	TSharedPtr<SWindow> PickerWindow;

	// UFactory interface
	UE_API virtual bool ConfigureProperties() override;
	UE_API virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	UE_API virtual FString GetDefaultNewAssetName() const override;
	// End of UFactory interface

	UE_API void OnTargetSchemaSelected(const FAssetData& SelectedAsset);
};

#undef UE_API
