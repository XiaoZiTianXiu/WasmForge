// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassEntityTraitBase.h"
#include "Fragments/CharacterTrajectoryUAFFragments.h"

#include "CharacterTrajectoryUAFTrait.generated.h"

// This trait adds the UAF component wrapper and configures variable name
// references used by UCharacterTrajectoryToUAFProcessor. It should be used alongside
// UCharacterTrajectoryTrait when UAF integration is needed.
UCLASS(EditInlineNew, CollapseCategories, meta = (DisplayName = "Character Trajectory UAF Setup"))
class UCharacterTrajectoryUAFTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

protected:
	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;

	UPROPERTY(Category = "UAF", EditAnywhere)
	FCharacterTrajectoryUAFData UAFData;
};
