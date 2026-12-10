// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

//~=============================================================================
// UCurveLinearColorAtlasFactory
//~=============================================================================

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Factories/Factory.h"
#include "CurveLinearColorAtlasFactory.generated.h"

UCLASS(hidecategories=(Object, Texture))
class UCurveLinearColorAtlasFactory : public UFactory
{
	GENERATED_UCLASS_BODY()

	/** Width of the texture atlas */
	UPROPERTY(meta=(ToolTip="Width of the texture atlas"))
	int32 Width;

	virtual FText GetDisplayName() const override;

	//~ Begin UFactory Interface
	virtual UObject* FactoryCreateNew(UClass* Class,UObject* InParent,FName Name,EObjectFlags Flags,UObject* Context,FFeedbackContext* Warn) override;
	//~ Begin UFactory Interface	
};



