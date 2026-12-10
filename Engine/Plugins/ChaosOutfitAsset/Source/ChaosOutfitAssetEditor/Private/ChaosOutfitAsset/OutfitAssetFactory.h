// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "OutfitAssetFactory.generated.h"

/**
 * Allows the Outfit Asset to be created from the Editor's menus.
 */
UCLASS()
class UChaosOutfitAssetFactory final : public UFactory
{
	GENERATED_BODY()
public:
	UChaosOutfitAssetFactory(const FObjectInitializer& ObjectInitializer);

private:
	//~ Begin UFactory interface
	virtual bool CanCreateNew() const override { return true; }
	virtual bool FactoryCanImport(const FString& Filename) override { return false; }
	virtual bool ShouldShowInNewMenu() const override { return true; }
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual FString GetDefaultNewAssetName() const override;
	//~ End UFactory interface
};
