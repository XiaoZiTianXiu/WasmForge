// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "DataLinkOAuthSettingsFactory.generated.h"

class UDataLinkOAuthSettings;

UCLASS()
class UDataLinkOAuthSettingsFactory : public UFactory
{
	GENERATED_BODY()

public:
	UDataLinkOAuthSettingsFactory();

	//~ Begin UFactory
	virtual FText GetDisplayName() const override;
	virtual FString GetDefaultNewAssetName() const override;
	virtual uint32 GetMenuCategories() const override;
	virtual bool ConfigureProperties() override;
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* InWarn) override;
	//~ End UFactory

private:
	/** The OAuth Settings Type to create */
	UPROPERTY(EditAnywhere, Category="OAuth")
	TSubclassOf<UDataLinkOAuthSettings> OAuthSettingsClass;
};
