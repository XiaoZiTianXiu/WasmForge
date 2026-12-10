// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "OpenXRSpatialEntitiesTypes.h"
#include "OpenXRSpatialAnchorComponent.generated.h"

class UOpenXRSpatialAnchor;
class UOpenXRSpatialAnchorComponent;

// Game-thread multicast events. The Component arg lets one listener fan
// events in from many components.

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOpenXRSpatialAnchorComponentCreatedDelegate,
	UOpenXRSpatialAnchorComponent*, Component, bool, bSuccess);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOpenXRSpatialAnchorComponentLoadedDelegate,
	UOpenXRSpatialAnchorComponent*, Component, bool, bSuccess);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOpenXRSpatialAnchorComponentPersistedDelegate,
	UOpenXRSpatialAnchorComponent*, Component, FOpenXRSpatialUuid, Uuid, bool, bSuccess);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOpenXRSpatialAnchorComponentUnpersistedDelegate,
	UOpenXRSpatialAnchorComponent*, Component, bool, bSuccess);

/**
 * Scene component that follows a UOpenXRSpatialAnchor. As root, the actor
 * tracks the anchor; otherwise only this component moves.
 *
 * The component does not own the anchor's lifetime (the subsystem does),
 * so binding and unbinding is cheap.
 */
UCLASS(BlueprintType, ClassGroup = (OpenXR), meta = (BlueprintSpawnableComponent))
class OPENXRSPATIALENTITIES_API UOpenXRSpatialAnchorComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UOpenXRSpatialAnchorComponent();

	// --- Component-managed lifecycle (preferred) -------------------------------
	// Component creates/loads/destroys/persists its own anchor and exposes
	// BoundAnchor for inspection. BPs hold the component, not the anchor.

	/** Create a runtime anchor at the component's current world transform. Refuses if already bound. */
	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities")
	bool CreateAnchor();

	/** Async rebind to a persisted anchor. Refuses if already bound. Snap on success. */
	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities")
	void LoadAnchor(const FOpenXRSpatialUuid& Uuid);

	/** Tear down the bound runtime anchor. Persisted entry is NOT removed - use Unpersist for that. */
	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities")
	void DestroyAnchor();

	/** Save the bound anchor to the local-anchor persistence store. */
	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities")
	void Persist();

	/** Remove the bound anchor's persistence entry. Runtime entity remains until DestroyAnchor. */
	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities")
	void Unpersist();

	/** True iff BoundAnchor && BoundAnchor->IsValidAnchor(). */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	bool IsAnchorBound() const;

	/** Bound anchor's persisted UUID, or default-invalid. */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	FOpenXRSpatialUuid GetPersistedUuid() const;

	UPROPERTY(BlueprintAssignable, Category = "OpenXR|Spatial Entities")
	FOpenXRSpatialAnchorComponentCreatedDelegate OnAnchorCreated;

	UPROPERTY(BlueprintAssignable, Category = "OpenXR|Spatial Entities")
	FOpenXRSpatialAnchorComponentLoadedDelegate OnAnchorLoaded;

	UPROPERTY(BlueprintAssignable, Category = "OpenXR|Spatial Entities")
	FOpenXRSpatialAnchorComponentPersistedDelegate OnAnchorPersisted;

	UPROPERTY(BlueprintAssignable, Category = "OpenXR|Spatial Entities")
	FOpenXRSpatialAnchorComponentUnpersistedDelegate OnAnchorUnpersisted;

	// --- Escape hatch ----------------------------------------------------------
	// For binding an anchor created outside this component (e.g. via the
	// subsystem directly). Prefer the lifecycle API above for new code.

	/** Bind to InAnchor (releases any previous binding) and snap to its current transform. */
	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities")
	void SetBoundAnchor(UOpenXRSpatialAnchor* InAnchor);

	/** Currently-bound anchor, or nullptr. May still report IsValidAnchor() == false. */
	UFUNCTION(BlueprintPure, Category = "OpenXR|Spatial Entities")
	UOpenXRSpatialAnchor* GetBoundAnchor() const { return BoundAnchor; }

	/** Hide the owner when BoundAnchor becomes invalid so callers do not see a frozen pose. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenXR|Spatial Entities")
	bool bHideOwnerWhenAnchorOrphaned = true;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

protected:
	/** Mutate only through SetBoundAnchor so the OnPoseUpdated subscription stays in sync. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "OpenXR|Spatial Entities")
	TObjectPtr<UOpenXRSpatialAnchor> BoundAnchor;

private:
	UFUNCTION()
	void HandleAnchorPoseUpdated(FTransform WorldTransform, EOpenXRSpatialAnchorTrackingState NewState);

	UFUNCTION()
	void HandleLoadComplete(EOpenXRSpatialPersistResult Result, UOpenXRSpatialAnchor* OutAnchor);

	UFUNCTION()
	void HandlePersistComplete(EOpenXRSpatialPersistResult Result, FOpenXRSpatialUuid OutUuid);

	UFUNCTION()
	void HandleUnpersistComplete(EOpenXRSpatialPersistResult Result);

	void ApplyAnchorTransform();

	/** Diagnostic one-shot, reset to false in SetBoundAnchor on each new bind. */
	bool bHasLoggedFirstPose = false;
};
