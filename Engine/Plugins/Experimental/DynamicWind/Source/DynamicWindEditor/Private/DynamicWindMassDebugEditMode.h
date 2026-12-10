// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimationEditMode.h"
#include "Containers/Array.h"
#include "CoreMinimal.h"
#include "Math/Transform.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"

class FPrimitiveDrawInterface;
class FSceneView;
class UDebugSkelMeshComponent;
class UDynamicWindSkeletalData;
class USkeletalMesh;
struct FDynamicWindMassViewerState;

/** Which set of baked per-bone physics fields the viewer reads and draws. */
enum class EDynamicWindMassViewerField : uint8
{
	/** Per-bone (self) mass / drag area / centroids. */
	Self,

	/** Aggregated subtree fields: this bone plus all its descendants. The runtime resolves drag, CoP
	 *  and inertia from these, for branch bones as well as trunk. */
	Subtree
};

/** Which resolved physics quantity the curve graph plots and the heat overlay colours by. */
enum class EDynamicWindCurveMode : uint8
{
	Frequency,
	SettlingTime,
	BounceCount,
};

/**
 * Quantity the heat overlay colours by. A superset of the curve modes: baked quantities like mass come
 * from geometry rather than the length ramp, so they have no meaningful curve against chain length and
 * exist here only.
 */
enum class EDynamicWindHeatField : uint8
{
	Frequency,
	ModalFrequency,
	Fallback,
	SettlingTime,
	BounceCount,
	Mass,
	DragArea,
};

/**
 * Shared, mutable view state owned by the viewer tab panel and read by the edit mode each frame.
 * Held by TSharedPtr so the Slate panel and the viewport edit mode observe the same toggles
 * without either owning the other.
 */
struct FDynamicWindMassViewerState
{
	/** Field set to visualize. */
	EDynamicWindMassViewerField Field = EDynamicWindMassViewerField::Self;

	/** Draw the center-of-mass gizmo: a sphere whose volume is the bone's own volume, at world scale. */
	bool bShowCenterOfMass = true;

	/** Draw the center-of-pressure gizmo. */
	bool bShowCenterOfPressure = true;

	/** Draw a disc at the center of pressure whose AREA equals the bone's drag area, so its radius is
	 *  sqrt(A/pi). Drawn at world scale, facing along the bone axis. */
	bool bShowDragAreaDisc = false;

	/** Draw the three bind-space SGGX function slices at the directional center of pressure. */
	bool bShowDirectionalAreaFunction = false;

	/** Draw baked directional transmittance as heat-coloured slice rings: blue where the bone is
	 *  sheltered from that direction, red where it is exposed. Radius is fixed, so only colour varies --
	 *  a shape here would be read as area, which this is not. */
	bool bShowDirectionalOcclusion = false;

	/** Draw the bone's measured cross-section as a ring in its own section plane, at true geometric
	 *  scale so it can be compared against the mesh silhouette. */
	bool bShowSectionRing = false;

	/** Draw gizmos for every bone, not just the selected one. Non-selected bones are dimmed only while
	 *  a bone is selected; with no selection every bone draws at full strength. */
	bool bShowAllBones = true;

	/** Colour each bone segment by its resolved value for HeatField, scaled across the whole skeleton. */
	bool bShowHeatMap = false;

	/** Quantity the heat overlay colours by. */
	EDynamicWindHeatField HeatField = EDynamicWindHeatField::Frequency;

	/** Quantity the curve graph plots against chain length. */
	EDynamicWindCurveMode CurveMode = EDynamicWindCurveMode::Frequency;

	/**
	 * Value mapped to the top of the heat ramp, per field. Fixed rather than fitted to the skeleton being
	 * viewed, so a colour means the same value in every asset. Values above the ceiling saturate.
	 */
	float HeatRangeMaxFrequency = 10.0f;
	float HeatRangeMaxFallback = 1.0f;
	float HeatRangeMaxSettlingTime = 6.0f;
	float HeatRangeMaxBounceCount = 12.0f;
	float HeatRangeMaxMass = 2.0f;
	float HeatRangeMaxDragArea = 0.5f;

	float& GetHeatRangeMax(EDynamicWindHeatField InField)
	{
		switch (InField)
		{
		case EDynamicWindHeatField::ModalFrequency:
			return HeatRangeMaxFrequency;
		case EDynamicWindHeatField::Fallback:
			return HeatRangeMaxFallback;
		case EDynamicWindHeatField::SettlingTime:
			return HeatRangeMaxSettlingTime;
		case EDynamicWindHeatField::BounceCount:
			return HeatRangeMaxBounceCount;
		case EDynamicWindHeatField::Mass:
			return HeatRangeMaxMass;
		case EDynamicWindHeatField::DragArea:
			return HeatRangeMaxDragArea;
		case EDynamicWindHeatField::Frequency:
		default:
			return HeatRangeMaxFrequency;
		}
	}

	float GetHeatRangeMax(EDynamicWindHeatField InField) const
	{
		return const_cast<FDynamicWindMassViewerState*>(this)->GetHeatRangeMax(InField);
	}

	/** Multiplier on the mapped gizmo radius (magnitude -> cm). Applies only to the mass and
	 *  center-of-pressure spheres; the inertia, drag-area and section-ring gizmos are true scale. */
	float SphereScale = 5.0f;
};

class FDynamicWindMassDebugEditMode : public FAnimationEditMode
{
public:
	static const FEditorModeID ModeId;

	FDynamicWindMassDebugEditMode() = default;

	void SetViewerState(const TSharedPtr<FDynamicWindMassViewerState>& InState) { ViewerState = InState; }
	bool IsViewerState(const TSharedPtr<FDynamicWindMassViewerState>& InState) const { return ViewerState.HasSameObject(InState.Get()); }

	// FEdMode interface
	virtual bool IsCompatibleWith(FEditorModeID OtherModeID) const override { return true; }
	virtual void Render(const FSceneView* View, FViewport* Viewport, FPrimitiveDrawInterface* PDI) override;
	virtual void DrawHUD(FEditorViewportClient* ViewportClient, FViewport* Viewport, const FSceneView* View, FCanvas* Canvas) override;
	virtual bool GetCameraTarget(FSphere& OutTarget) const override;
	virtual bool HandleClick(FEditorViewportClient* InViewportClient, HHitProxy* HitProxy, const FViewportClick& Click) override;
	virtual class IPersonaPreviewScene& GetAnimPreviewScene() const override;

private:
	const UDynamicWindSkeletalData* ResolveSkeletalData(USkeletalMesh*& OutMesh) const;

	void EnsureRefPose(USkeletalMesh* Mesh) const;

	FVector ComputeGizmoWorldPosition(int32 BoneIndex, const FTransform& LiveBoneWorld, const FVector& BindPoseComponentSpaceOffset) const;

	/** Draws each bone segment coloured by its resolved value, scaled across the skeleton's own range. */
	void RenderHeatMap(
		const UDynamicWindSkeletalData& SkeletalData,
		const USkeletalMesh& Mesh,
		const UDebugSkelMeshComponent& PreviewComponent,
		const FDynamicWindMassViewerState& State,
		int32 NumBones,
		FPrimitiveDrawInterface* PDI) const;

	TWeakPtr<FDynamicWindMassViewerState> ViewerState;

	mutable TArray<FTransform> CachedRefPoseComponentSpace;
};
