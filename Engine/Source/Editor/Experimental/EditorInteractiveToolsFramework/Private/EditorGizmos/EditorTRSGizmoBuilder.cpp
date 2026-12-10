// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorTRSGizmoBuilder.h"

#include "BaseGizmos/GizmoElementGroup.h"
#include "BaseGizmos/GizmoRenderingUtil.h"
#include "BaseGizmos/GizmoViewContext.h"
#include "BaseGizmos/ViewBasedTransformAdjusters.h"
#include "ContextObjectStore.h"
#include "CoreGlobals.h"
#include "EditorGizmoElementHitMultiTarget.h"
#include "EditorGizmos/EditorGizmoElementSharedInternal.h"
#include "EditorGizmos/EditorTransformGizmoSource.h"
#include "EditorGizmos/EditorTransformGizmoUtil.h"
#include "EditorGizmos/EditorTransformProxy.h"
#include "EditorModeManager.h"
#include "TransformGizmoEditorSettings.h"
#include "EditorGizmos/EditorTRSGizmo.h"
#include "EditorGizmos/TransformGizmo.h"
#include "HAL/IConsoleManager.h"
#include "Templates/Function.h"
#include "Tools/AssetEditorContextInterface.h"

namespace UE::Editor::InteractiveToolsFramework::Private::EditorTRSGizmoBuilderLocals
{
	// DPI is not visible with render/hit-test parity (FSceneViewWrapper reports 1), so cover the Windows maximum (500%).
	// Over-pushing is free: constant-scale motion along the view ray is projectively invariant and elements draw in SDPG_Foreground.
	constexpr double DPIScaleAllowance = 5.0;

	constexpr double NearPlaneClearanceMargin = 1.05;

	// Caps the push at ~50x the near plane when the bound cannot clear it (radius growing as fast as depth), rather than hiding the gizmo.
	constexpr double MinDepthPerUnitDistance = 0.02;

	// ~89 degrees, outside any frustum (editor FOV caps at 170).
	constexpr double MinCosViewAngle = 0.01;

	static TAutoConsoleVariable<bool> CVarTRSGizmoAvoidNearPlane(
		TEXT("Editor.TRSGizmo.AvoidNearPlane"),
		true,
		TEXT("Slide the TRS gizmo along the view ray so that no part of it is clipped by the near plane."));

	// Upper bound, in gizmo units (pixels at DPI 1), of the gizmo's extent from its origin.
	static double ComputeNearPlaneClearanceRadius(const FTransformGizmoStyle& InStyle, const double InSizeCoefficient)
	{
		const double AxisSizeMultiplier = InStyle.GetModifiedAxisSizeMultiplier();
		const double HandleSizeMultiplier = InStyle.HandleSizeMultiplier;

		// @see UGizmoElementTranslateAxis::ApplyStyle
		const FGizmoElementTranslateAxisStyle& TranslateAxis = InStyle.TranslateStyle.AxisStyle;
		const double TranslateExtent = TranslateAxis.AxisOffsetFromCenter
			+ TranslateAxis.AxisLength * AxisSizeMultiplier
			+ TranslateAxis.ArrowHeight * TranslateAxis.ArrowSizeMultiplier * HandleSizeMultiplier;

		// @see UGizmoElementScaleAxis::ApplyStyle
		const FGizmoElementScaleAxisStyle& ScaleAxis = InStyle.ScaleStyle.AxisStyle;
		const double ScaleExtent = ScaleAxis.AxisOffsetFromCenter
			+ ScaleAxis.AxisLength * AxisSizeMultiplier
			+ ScaleAxis.HeadSize * HandleSizeMultiplier;

		// @see UEditorTRSGizmo::MakeRotateScreenSpaceHandle
		const FGizmoElementRotateStyle& Rotate = InStyle.RotateStyle;
		const double RotateExtent = FMath::Max<double>(Rotate.AxisStyle.Radius + Rotate.ScreenSpaceRadiusOffset, Rotate.ArcballStyle.Radius) * AxisSizeMultiplier;

		// Far corner of the planar handle. @see UGizmoElementTranslateGroup::ApplyStyle
		const double PlanarSize = FMath::Max(InStyle.TranslateStyle.PlanarStyle.Size, InStyle.ScaleStyle.PlanarStyle.Size) * HandleSizeMultiplier;
		const double PlanarHalfSize = PlanarSize * 0.5;
		const double PlanarExtent = UE_DOUBLE_SQRT_2 * (FMath::Max<double>(InStyle.PlanarAxisOffsetFromOrigin, PlanarHalfSize) + PlanarHalfSize);

		const double MaxExtent = FMath::Max(FMath::Max(TranslateExtent, ScaleExtent), FMath::Max(RotateExtent, PlanarExtent));

		return MaxExtent * InSizeCoefficient + InStyle.PixelHitDistanceThreshold;
	}

	// Never below GNearClippingPlane: the per-element ITF.Gizmos.AvoidNearPlane pass hides elements closer than a fraction of it.
	static double GetNearPlaneDistance(const GizmoRenderingUtil::ISceneViewInterface& InView)
	{
		// Reversed-Z: device depth is 1 at the near plane.
		const FMatrix& ProjectionMatrix = InView.GetProjectionMatrix();
		const double Denominator = 1.0 - ProjectionMatrix.M[2][2];
		const double ProjectionNearPlane = FMath::Abs(Denominator) > UE_DOUBLE_SMALL_NUMBER ? ProjectionMatrix.M[3][2] / Denominator : 0.0;

		return FMath::Max(ProjectionNearPlane, static_cast<double>(GNearClippingPlane));
	}

	// Moving along the view ray under constant scale keeps the gizmo's screen position and size unchanged.
	static void PushClearOfNearPlane(const GizmoRenderingUtil::ISceneViewInterface& InView, const double InClearanceRadius, FVector& InOutLocation)
	{
		if (!InView.IsPerspectiveProjection() || !CVarTRSGizmoAvoidNearPlane.GetValueOnAnyThread())
		{
			return;
		}

		const FVector ViewLocation = InView.GetViewLocation();
		const FVector CameraToGizmo = InOutLocation - ViewLocation;
		const double DistanceToGizmo = CameraToGizmo.Length();
		if (DistanceToGizmo < UE_DOUBLE_KINDA_SMALL_NUMBER)
		{
			return;
		}

		const FVector DirectionToGizmo = CameraToGizmo / DistanceToGizmo;
		const double CosViewAngle = FVector::DotProduct(DirectionToGizmo, InView.GetViewDirection());
		if (CosViewAngle <= MinCosViewAngle)
		{
			return;
		}

		// Constant scale is linear in depth, so the clearance radius is too.
		FVector UnusedFlattenScale;
		const double PixelToWorldScalePerUnitDepth = GizmoRenderingUtil::CalculateViewDependentScaleAndFlatten<double>(
			&InView,
			ViewLocation + InView.GetViewDirection(), 
			0.5, 
			UnusedFlattenScale);
		const double RadiusPerUnitDepth = InClearanceRadius * DPIScaleAllowance * PixelToWorldScalePerUnitDepth;

		const double DepthPerUnitDistance = CosViewAngle * FMath::Max(1.0 - RadiusPerUnitDepth, MinDepthPerUnitDistance);
		const double RequiredDistance = GetNearPlaneDistance(InView) * NearPlaneClearanceMargin / DepthPerUnitDistance;
		if (RequiredDistance > DistanceToGizmo)
		{
			InOutLocation = ViewLocation + DirectionToGizmo * RequiredDistance;
		}
	}

	// Rendering and hit testing both go through the gizmo's adjuster; interaction uses the unadjusted transform.
	class FNearPlaneClearanceTransformAdjuster : public GizmoRenderingUtil::IViewBasedTransformAdjuster
	{
	public:
		FNearPlaneClearanceTransformAdjuster(const TSharedRef<GizmoRenderingUtil::IViewBasedTransformAdjuster>& InInnerAdjuster, TUniqueFunction<double()>&& InClearanceRadiusProvider)
			: InnerAdjuster(InInnerAdjuster)
			, ClearanceRadiusProvider(MoveTemp(InClearanceRadiusProvider))
		{
		}

		virtual FTransform GetAdjustedComponentToWorld(const GizmoRenderingUtil::ISceneViewInterface& InView, const FTransform& InCurrentComponentToWorld) override
		{
			FTransform AdjustedTransform = InnerAdjuster->GetAdjustedComponentToWorld(InView, InCurrentComponentToWorld);

			FVector Location = AdjustedTransform.GetLocation();
			PushClearOfNearPlane(InView, ClearanceRadiusProvider() * AdjustedTransform.GetScale3D().X, Location);
			AdjustedTransform.SetLocation(Location);

			return AdjustedTransform;
		}

		virtual void UpdateWorldLocalState(bool bInWorld) override
		{
			InnerAdjuster->UpdateWorldLocalState(bInWorld);
		}

		virtual FBoxSphereBounds GetViewIndependentBounds(const FTransform& InLocalToWorld, const FBoxSphereBounds& InOriginalBounds) override
		{
			return InnerAdjuster->GetViewIndependentBounds(InLocalToWorld, InOriginalBounds);
		}

	private:
		TSharedRef<GizmoRenderingUtil::IViewBasedTransformAdjuster> InnerAdjuster;
		TUniqueFunction<double()> ClearanceRadiusProvider;
	};
}

UInteractiveGizmo* UEditorTRSGizmoBuilder::BuildGizmo(const FToolBuilderState& SceneState) const
{
	if (!GetDefault<UTransformGizmoEditorSettings>()->UsesNewTRSGizmo())
	{
		// Fall back to the old implementation
		return Super::BuildGizmo(SceneState);
	}

	UGizmoViewContext* GizmoViewContext = SceneState.ToolManager->GetContextObjectStore()->FindContext<UGizmoViewContext>();
	check(GizmoViewContext && GizmoViewContext->IsValidLowLevel());

	IToolsContextQueriesAPI* QueriesAPI = SceneState.GizmoManager->GetContextQueriesAPI();
	ensureAlways(QueriesAPI);

	UEditorTRSGizmo* TransformGizmo = NewObject<UEditorTRSGizmo>(SceneState.GizmoManager);
	TransformGizmo->SetCustomizationFunction(CustomizationFunction);
	TransformGizmo->Setup();
	TransformGizmo->TransformGizmoSource = UEditorTransformGizmoSource::CreateNew(TransformGizmo, GetTransformGizmoContext(SceneState));
	using namespace UE::Editor::InteractiveToolsFramework::Private::EditorTRSGizmoBuilderLocals;
	TransformGizmo->TransformAdjuster = MakeShared<FNearPlaneClearanceTransformAdjuster>(
		MakeShared<UE::Editor::InteractiveToolsFramework::Internal::FTransformGizmoScaleAdjuster>(QueriesAPI, TransformGizmo->TransformGizmoSource),
			[WeakGizmo = TWeakObjectPtr<UEditorTRSGizmo>(TransformGizmo)]() -> double
			{
				const UEditorTRSGizmo* Gizmo = WeakGizmo.Get();

				return Gizmo ? ComputeNearPlaneClearanceRadius(Gizmo->GetStyle(), Gizmo->GetSizeCoefficient()) : 0.0;
			});
	TransformGizmo->GizmoViewContext = GizmoViewContext;
	// TransformGizmo->AssetEditorContext = SceneState.ToolManager->GetContextObjectStore()->FindContext<IAssetEditorContextInterface>();

	// A UGizmoElementHitMultiTarget will be constructed and both the
	// render and hit target's Construct methods will take the gizmo element root as input.
	TransformGizmo->HitTarget = UEditorGizmoElementHitMultiTarget::Construct(TransformGizmo->GizmoElementRoot, GizmoViewContext);
	TransformGizmo->HitTarget->SetTransformAdjuster(TransformGizmo->TransformAdjuster);

	return TransformGizmo;
}

void UEditorTRSGizmoBuilder::UpdateGizmoForSelection(UInteractiveGizmo* Gizmo, const FToolBuilderState& SceneState)
{
	if (!GetDefault<UTransformGizmoEditorSettings>()->UsesNewTRSGizmo())
	{
		// Fall back to the old implementation
		Super::UpdateGizmoForSelection(Gizmo, SceneState);
		return;
	}

	if (UTransformGizmo* TransformGizmo = Cast<UTransformGizmo>(Gizmo))
	{
		// UE_LOGF(LogTemp, Warning, "UEditorTransformGizmoBuilder::UpdateGizmoForSelection");

		const UEditorTransformGizmoContextObject* GizmoContextObject = GetTransformGizmoContext(SceneState);
		FEditorModeTools* ModeTools = GizmoContextObject ? GizmoContextObject->GetModeTools() : nullptr;
		ensure(ModeTools);

		// Used to retrieve type elements
		IAssetEditorContextInterface* AssetEditorContext = SceneState.ToolManager->GetContextObjectStore()->FindContext<IAssetEditorContextInterface>();

		UEditorTransformProxy* TransformProxy = UEditorTransformProxy::CreateNew(GizmoContextObject, AssetEditorContext);
		TransformProxy->SetUseLegacyWidgetScale(false);
		
		TransformGizmo->SetActiveTarget(TransformProxy, nullptr, ModeTools->GetGizmoStateTarget());
		TransformGizmo->SetVisibility(true);

		if (UEditorGizmoElementHitMultiTarget* HitMultiTarget = Cast< UEditorGizmoElementHitMultiTarget>(TransformGizmo->HitTarget))
		{
			HitMultiTarget->GizmoTransformProxy = TransformProxy;
		}
	}
}
