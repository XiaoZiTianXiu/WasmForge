// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/**
* Factory for SubUVAnimation assets
*/

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Factories/Factory.h"
#include "SubUVAnimationFactory.generated.h"

UCLASS(MinimalAPI)
class USubUVAnimationFactory : public UFactory
{
	GENERATED_UCLASS_BODY()

	/** An initial texture to use */
	UPROPERTY()
	TObjectPtr<class UTexture2D> InitialTexture;

	// UFactory interface
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual uint32 GetMenuCategories() const;
	// End of UFactory interface
};
