// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "UObject/ObjectMacros.h"

#include "SubtitleFactory.generated.h"

UCLASS(hidecategories = Object, MinimalAPI)
class USubtitleFactory : public UFactory
{
	GENERATED_UCLASS_BODY()

	// UFactory Begin
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* InFeedbackContext) override;
	// UFactory End
};
