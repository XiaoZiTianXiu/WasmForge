// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OpenXRSpatialEntitiesTypes.h"
#include "OpenXRSpatialAnchorActor.generated.h"

class UOpenXRSpatialAnchorComponent;

/**
 * Actor with a UOpenXRSpatialAnchorComponent root.
 *
 * Spawn with a valid InitialUuid to restore from save (LoadAnchor) or with
 * the default invalid one to create at spawn transform. Set
 * bAutoInitializeAnchor=false to defer the create/load decision and call
 * Initialize() manually.
 */
UCLASS(BlueprintType, Blueprintable, ClassGroup = (OpenXR))
class OPENXRSPATIALENTITIES_API AOpenXRSpatialAnchorActor : public AActor
{
	GENERATED_BODY()

public:
	AOpenXRSpatialAnchorActor();

	/** Spawn-time UUID for the LOAD path; default-invalid takes the CREATE path. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenXR|Spatial Entities",
		meta = (ExposeOnSpawn = "true"))
	FOpenXRSpatialUuid InitialUuid;

	/** When true, BeginPlay calls Initialize(). Set false to defer the create/load decision. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenXR|Spatial Entities",
		meta = (ExposeOnSpawn = "true"))
	bool bAutoInitializeAnchor = true;

	/**
	 * When true and Initialize() takes the CREATE path, immediately call
	 * Persist(). No effect on the LOAD path (the anchor is already persisted).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenXR|Spatial Entities",
		meta = (ExposeOnSpawn = "true"))
	bool bAutoPersistAfterCreate = false;

	/** Routes to AnchorComponent->LoadAnchor or CreateAnchor based on InitialUuid validity. */
	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities")
	void Initialize();

	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	UOpenXRSpatialAnchorComponent* GetAnchorComponent() const { return AnchorComponent; }

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OpenXR|Spatial Entities")
	TObjectPtr<UOpenXRSpatialAnchorComponent> AnchorComponent;
};
