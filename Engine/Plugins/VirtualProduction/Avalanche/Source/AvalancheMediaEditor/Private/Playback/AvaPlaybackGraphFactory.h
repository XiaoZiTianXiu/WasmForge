// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "AvaPlaybackGraphFactory.generated.h"

UCLASS()
class UAvaPlaybackGraphFactory : public UFactory
{
	GENERATED_BODY()

public:

	UAvaPlaybackGraphFactory();
	virtual ~UAvaPlaybackGraphFactory() override;

protected:
	
	//~ Begin UFactory Interface
	virtual bool CanCreateNew() const override;
	virtual uint32 GetMenuCategories() const override;
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual FString GetDefaultNewAssetName() const override;
	//~ Begin UFactory Interface
};
