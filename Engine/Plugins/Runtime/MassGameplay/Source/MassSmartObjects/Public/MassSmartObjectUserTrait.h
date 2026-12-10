// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassEntityTraitBase.h"
#include "GameplayTagContainer.h"
#include "MassSmartObjectUserTrait.generated.h"

#define UE_API MASSSMARTOBJECTS_API

/**
 * Trait to allow an entity to interact with SmartObjects
 */
UCLASS(MinimalAPI, meta = (DisplayName = "SmartObject User"))
class UMassSmartObjectUserTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

protected:
	UE_API virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;

	/** Tags describing the SmartObject user. Used when searching smart objects. */
	UPROPERTY(EditAnywhere, Category = Parameter)
	FGameplayTagContainer UserTags;
};

#undef UE_API
