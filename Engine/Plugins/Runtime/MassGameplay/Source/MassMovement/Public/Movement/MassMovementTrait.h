// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "MassEntityTraitBase.h"
#include "MassMovementFragments.h"
#include "MassMovementTrait.generated.h"

#define UE_API MASSMOVEMENT_API

UCLASS(MinimalAPI, meta = (DisplayName = "Movement"))
class UMassMovementTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

protected:
	UE_API virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;

	UPROPERTY(Category="Movement", EditAnywhere)
	FMassMovementParameters Movement;
};

#undef UE_API
