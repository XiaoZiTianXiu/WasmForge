// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"

#include "ProceduralVegetationFactory.generated.h"

class UProceduralVegetation;

UCLASS(hidecategories=Object)
class UProceduralVegetationFactory : public UFactory
{
	GENERATED_BODY()

public:
	UProceduralVegetationFactory(const FObjectInitializer& ObjectInitializer);
	
	//~UFactory interface
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* Warn) override;
	virtual bool ShouldShowInNewMenu() const override { return true; }
	virtual bool ConfigureProperties() override;
	virtual FString GetDefaultNewAssetName() const override;
	/** Sets the asset to copy, filling the same slot as the Create dialog's sample pick. AssetTools::CreateAsset skips the dialog, so scripts call this instead. */
	void SetSourceAsset(UProceduralVegetation* InSource);

private:
	UPROPERTY()
	TObjectPtr<UProceduralVegetation> SampleProceduralVegetation = nullptr;

	UPROPERTY()
	TOptional<FString> SampleName;
};