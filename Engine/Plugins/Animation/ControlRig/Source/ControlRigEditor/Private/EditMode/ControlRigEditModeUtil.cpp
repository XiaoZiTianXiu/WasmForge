// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditMode/ControlRigEditModeUtil.h"

#include "ControlRig.h"
#include "CollisionQueryParams.h"
#include "Components/PrimitiveComponent.h"
#include "EditorViewportClient.h"
#include "Engine/HitResult.h"
#include "EngineUtils.h"
#include "IControlRigObjectBinding.h"
#include "LevelEditorViewport.h"
#include "Rigs/RigHierarchy.h"
#include "Settings/LevelEditorViewportSettings.h"
#include "Transform/TransformConstraint.h"
#include "Transform/TransformConstraintUtil.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ControlRigEditModeUtil)

namespace UE::ControlRigEditMode
{

FExplicitRotationInteraction::FExplicitRotationInteraction(const FControlRigInteractionTransformContext& InContext,
	UControlRig* InControlRig,
	URigHierarchy* InHierarchy,
	FRigControlElement* InControlElement,
	const FTransform& InComponentWorldTransform)
		: TransformContext(InContext)
		, ControlRig(InControlRig)
		, Hierarchy(InHierarchy)
		, ControlElement(InControlElement)
		, ComponentWorldTransform(InComponentWorldTransform)
{}
	
bool FExplicitRotationInteraction::IsValid() const
{
	const bool bIsExplicitRotation = TransformContext.bRotation && TransformContext.Space == EControlRigInteractionTransformSpace::Explicit && !TransformContext.Rot.IsZero();
	if (!bIsExplicitRotation)
	{
		return false;
	}

	if (!ControlRig || !Hierarchy)
	{
		return false;
	}

	if (ControlRig->IsAdditive() || !Hierarchy->UsesPreferredEulerAngles())	
	{
		return false;
	}

	if (!ControlElement)
	{
		return false;
	}
	
	const ERigControlType ControlType = Hierarchy->GetControlType(ControlElement);
	return ControlType == ERigControlType::Rotator || ControlType == ERigControlType::EulerTransform;
}

void FExplicitRotationInteraction::Apply(
	const FTransform& InGlobalTransform,
	const FRigControlModifiedContext& InContext,
	const bool bPrintPython,
	const TArray< TWeakObjectPtr<UTickableConstraint> >& InConstraints) const
{
	static constexpr bool bNotify = true, bUndo = true;

	const FName ControlName = ControlElement->GetKey().Name;
	const ERigControlType ControlType = Hierarchy->GetControlType(ControlElement);
	
	const FVector DeltaEulerAngle(TransformContext.Rot.Roll, TransformContext.Rot.Pitch, TransformContext.Rot.Yaw);
	FVector NewEulerAngle = Hierarchy->GetControlSpecifiedEulerAngle(ControlElement);
	NewEulerAngle += DeltaEulerAngle;
	
	if (ControlType == ERigControlType::Rotator)
	{
		const FQuat Quat = Hierarchy->GetControlQuaternion(ControlElement, NewEulerAngle);
		const FRotator Rotator(Quat);
			
		Hierarchy->SetControlSpecifiedEulerAngle(ControlElement, NewEulerAngle);
		ControlRig->SetControlValue<FRotator>(ControlName, Rotator, bNotify, InContext, bUndo, bPrintPython);
	}
	else if (ControlType == ERigControlType::EulerTransform)
	{
		FRigControlModifiedContext Context = InContext;
		
		const FQuat Quat = Hierarchy->GetControlQuaternion(ControlElement, NewEulerAngle);

		FEulerTransform EulerTransform;
		if (InConstraints.IsEmpty())
		{
			FRigControlValue NewValue = ControlRig->GetControlValueFromGlobalTransform(ControlName, InGlobalTransform, ERigTransformType::CurrentGlobal);
			EulerTransform = NewValue.Get<FRigControlValue::FEulerTransform_Float>().ToTransform();
			EulerTransform.Rotation = FRotator(Quat);
		}
		else
		{
			Context.bConstraintUpdate = false;
			
			const FTransform WorldTransform = InGlobalTransform * ComponentWorldTransform;
			FTransform LocalTransform = ControlRig->GetControlLocalTransform(ControlName);

			const TOptional<FTransform> RelativeTransform =
				UE::TransformConstraintUtil::GetConstraintsRelativeTransform(InConstraints, LocalTransform, WorldTransform);
			if (ensure(RelativeTransform))
			{
				LocalTransform = *RelativeTransform; 
			}

			EulerTransform = FEulerTransform(LocalTransform);
			EulerTransform.Rotation = FRotator(Quat);
		}
		
		Hierarchy->SetControlSpecifiedEulerAngle(ControlElement, NewEulerAngle);
		ControlRig->SetControlValue<FRigControlValue::FEulerTransform_Float>(ControlName, EulerTransform, bNotify, Context, bUndo, bPrintPython);
		Hierarchy->SetControlSpecifiedEulerAngle(ControlElement, NewEulerAngle);
	}
}

FSelectionHelper::FSelectionHelper(
	FEditorViewportClient* InViewportClient,
	const TMap<TWeakObjectPtr<UControlRig>, TArray<TObjectPtr<AControlRigShapeActor>>>& InControlRigShapeActors,
	TMap<TWeakObjectPtr<UControlRig>, TArray<FRigElementKey>>& OutElements)
	: ViewportClient(InViewportClient)
	, ControlRigShapeActors(InControlRigShapeActors)
	, Elements(OutElements)
	, LevelEditorViewportSettings(GetDefault<ULevelEditorViewportSettings>())
{
	if (ensure(InViewportClient))
	{
		if (InViewportClient->IsLevelEditorClient())
		{
			FLevelEditorViewportClient* LevelViewportClient = static_cast<FLevelEditorViewportClient*>(InViewportClient);
			HiddenLayers = LevelViewportClient->ViewHiddenLayers;
		}
	}
}

bool FSelectionHelper::IsValid() const
{
	return ViewportClient && ViewportClient->Viewport;
}

bool FSelectionHelper::IsInHiddenLayer(const AControlRigShapeActor* const InShapeActor) const
{
	if (HiddenLayers.IsEmpty())
	{
		return false;
	}

	for (const FName& Layer : InShapeActor->Layers)
	{
		if (HiddenLayers.Contains(Layer))
		{
			return true;
		}
	}

	return false;
}
	
void FSelectionHelper::GetFromFrustum(const FConvexVolume& InFrustum) const
{
	if (!IsValid())
	{
		return;
	}

	// Region membership is geometry-based (deterministic and complete). We intentionally do not read the
	// viewport hit-proxy buffer, which - because the gizmos are translucent and overlap - records only a
	// varying subset of them per render and caused the original "marquee selects different controls each
	// time" bug.
	//
	// Control gizmos ARE depth-tested, so a control whose shape is entirely behind the rig's mesh is not
	// visible and should not be selected. That occlusion is tested explicitly (see IsComponentVisible) and
	// gated by the editor's "Box Select Occluded Objects" preference. When it is on we select every control
	// in the region; otherwise controls fully hidden by the mesh are dropped.
	const bool bSelectOccluded = LevelEditorViewportSettings->bTransparentBoxSelection;
	const FVector ViewLocation = ViewportClient->GetViewLocation();

	for (const auto& [WeakControlRig, ShapeActors] : ControlRigShapeActors)
	{
		const TStrongObjectPtr<UControlRig> ControlRig = WeakControlRig.Pin();
		if (!ControlRig.IsValid() || !ControlRig->GetControlsVisible())
		{
			continue;
		}

		// The mesh this rig drives is the occluder. If it can't be resolved (or has no collision) the
		// visibility test below finds nothing and every control is treated as visible, so the filter can
		// only ever over-select, never wrongly drop a control.
		UPrimitiveComponent* OccluderMesh = nullptr;

		if (!bSelectOccluded)
		{
			if (const TSharedPtr<IControlRigObjectBinding> Binding = ControlRig->GetObjectBinding())
			{
				OccluderMesh = Cast<UPrimitiveComponent>(Binding->GetBoundObject());
			}
		}

		for (AControlRigShapeActor* const ShapeActor : ShapeActors)
		{
			const bool bTreatShape = ShapeActor && ShapeActor->IsSelectable() && !ShapeActor->IsTemporarilyHiddenInEditor();
			if (!bTreatShape)
			{
				continue;
			}

			// Skip controls whose actor belongs to a layer hidden in this viewport
			if (IsInHiddenLayer(ShapeActor))
			{
				continue;
			}

			for (UActorComponent* const Component : ShapeActor->GetComponents())
			{
				UPrimitiveComponent* const PrimitiveComponent = Cast<UPrimitiveComponent>(Component);

				const bool bTouchingSelectionFrustum = PrimitiveComponent
					&& PrimitiveComponent->IsRegistered()
					&& PrimitiveComponent->IsVisibleInEditor()
					&& PrimitiveComponent->IsShown(ViewportClient->EngineShowFlags)
					&& PrimitiveComponent->ComponentIsTouchingSelectionFrustum(InFrustum, /*bConsiderOnlyBSP=*/false, /*bMustEncompassEntireComponent=*/false);
				if (!bTouchingSelectionFrustum)
				{
					continue;
				}

				if (OccluderMesh && !IsComponentVisible(*PrimitiveComponent, *OccluderMesh, ViewLocation))
				{
					// This gizmo component is fully occluded. Keep checking the actor's other components.
					continue;
				}

				Elements.FindOrAdd(ControlRig.Get()).AddUnique(ShapeActor->GetElementKey());
				break;
			}
		}
	}
}

bool FSelectionHelper::IsComponentVisible(const UPrimitiveComponent& InComponent, UPrimitiveComponent& InOccluderMesh, const FVector& InViewLocation) const
{
	// Sample the gizmo's world-space bounds (center + the 8 box corners) rather than just its pivot. A control's
	// pivot often sits inside the body while its gizmo pokes out in front of it. The control counts as visible if
	// ANY sample point is not occluded by the mesh, which keeps partially visible gizmos while still dropping
	// controls whose entire extent is behind the mesh.

	const FBoxSphereBounds& Bounds = InComponent.Bounds;
	const FVector SamplePoints[] =
	{
		Bounds.Origin,
		Bounds.Origin + Bounds.BoxExtent * FVector(-1.0, -1.0, -1.0),
		Bounds.Origin + Bounds.BoxExtent * FVector( 1.0, -1.0, -1.0),
		Bounds.Origin + Bounds.BoxExtent * FVector(-1.0,  1.0, -1.0),
		Bounds.Origin + Bounds.BoxExtent * FVector( 1.0,  1.0, -1.0),
		Bounds.Origin + Bounds.BoxExtent * FVector(-1.0, -1.0,  1.0),
		Bounds.Origin + Bounds.BoxExtent * FVector( 1.0, -1.0,  1.0),
		Bounds.Origin + Bounds.BoxExtent * FVector(-1.0,  1.0,  1.0),
		Bounds.Origin + Bounds.BoxExtent * FVector( 1.0,  1.0,  1.0)
	};
	const FCollisionQueryParams QueryParams(TEXT("ControlRigMarqueeOcclusion"), /*bTraceComplex*/ false);

	for (const FVector& Sample : SamplePoints)
	{
		const FVector ToSample = Sample - InViewLocation;
		const double Distance = ToSample.Size();
		if (Distance <= UE_KINDA_SMALL_NUMBER)
		{
			return true;
		}

		// Stop a little short of the sample so a gizmo resting on the visible surface isn't reported as
		// occluded by the very surface it sits on (biases borderline controls toward visible).
		constexpr double EndEpsilon = 2.0; // cm
		const double TraceFraction = FMath::Max(0.0, Distance - EndEpsilon) / Distance;
		const FVector TraceEnd = InViewLocation + ToSample * TraceFraction;

		FHitResult Hit;
		if (!InOccluderMesh.LineTraceComponent(Hit, InViewLocation, TraceEnd, QueryParams))
		{
			return true; // this sample is unoccluded -> at least part of the gizmo is visible
		}
	}

	return false; // every sample is occluded by the mesh
}

}
