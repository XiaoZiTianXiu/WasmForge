// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MassCommonTypes.h"
#include "MassEntityTraitBase.h"
#include "MassEntityTypes.h"

#include "MassCharacterDebugTrait.generated.h"

/** Per-archetype debug visualization parameters. Read by UMassCharacterDebugVisualizationProcessor
 *  when drawing per-entity boxes; absent archetypes fall back to the global GDebugBoxSize. */
USTRUCT()
struct FMassCharacterDebugVisualizationParameters : public FMassConstSharedFragment
{
	GENERATED_BODY()

	/** Box size in cm (full size). Default fits a humanoid Character capsule. */
	UPROPERTY(Transient)
	FVector BoxSize = FVector(84.0f, 84.0f, 176.0f);
};

/**
 * Optional trait that customizes the debug box size for an archetype (e.g. mounts, large NPCs).
 * Without this trait, entities draw using the global default (UE::Mass::Characters::Debug::GDebugBoxSize).
 */
UCLASS(MinimalAPI, meta = (DisplayName = "Character Debug Visualization"))
class UMassCharacterDebugVisualizationTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	/** Box size in cm (full size, X/Y/Z). Default fits a humanoid Character capsule (~84 wide, ~176 tall). */
	UPROPERTY(EditAnywhere, Category = "Mass|Debug")
	FVector BoxSize = FVector(84.0f, 84.0f, 176.0f);

protected:
	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;
};
