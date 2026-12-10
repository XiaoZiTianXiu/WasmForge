// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"

#include "DMTextureSetFactory.generated.h"

UCLASS(MinimalAPI)
class UDMTextureSetFactory : public UFactory
{
	GENERATED_BODY()

public:
	UDMTextureSetFactory();

	//~ Begin UFactory
	DYNAMICMATERIALTEXTURESETEDITOR_API virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags,
		UObject* Context, FFeedbackContext* Warn) override;
	virtual FText GetDisplayName() const override;
	virtual FText GetToolTip() const override;
	//~ End UFactory
};
