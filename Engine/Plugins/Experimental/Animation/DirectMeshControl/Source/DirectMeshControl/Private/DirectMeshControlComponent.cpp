// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "DirectMeshControlComponent.h"

#include "SkeletalMeshDeformerHelpers.h"
#include "SkeletalMeshSceneProxy.h"
#include "SkeletalRenderPublic.h"
#include "Animation/MeshDeformerInstance.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshRenderData.h"

namespace
{
	/** Scene proxy that suppresses the editor selection outline for the DMC meshes. */
	class FDirectMeshControlSceneProxy : public FSkeletalMeshSceneProxy
	{
	public:
		FDirectMeshControlSceneProxy(const USkinnedMeshComponent* Component, FSkeletalMeshRenderData* InSkelMeshRenderData)
			: FSkeletalMeshSceneProxy(Component, InSkelMeshRenderData)
		{
			bWantsSelectionOutline = false;
		}

		virtual SIZE_T GetTypeHash() const override
		{
			static size_t UniquePointer;
			return reinterpret_cast<size_t>(&UniquePointer);
		}
	};
}

void UDirectMeshControlComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (const USkinnedMeshComponent* Source = SourceComponent.Get())
	{
		// follow the source bounds as it animates
		SourceBounds = Source->Bounds;
		const FBoxSphereBounds PreviousBounds = Bounds;
		UpdateBounds();
		if (!Bounds.Origin.Equals(PreviousBounds.Origin) || !Bounds.BoxExtent.Equals(PreviousBounds.BoxExtent))
		{
			MarkRenderTransformDirty();
		}
	}
	else if (SourceComponent.IsStale())
	{
		// the source is gone, fall back to the inflated sub mesh bounds once
		SourceComponent.Reset();
		SourceBounds.Reset();
		UpdateBounds();
		MarkRenderTransformDirty();
	}
}

void UDirectMeshControlComponent::SetSourceComponent(USkinnedMeshComponent* InSourceComponent)
{
	SourceComponent = InSourceComponent;
	SourceBounds = InSourceComponent ? InSourceComponent->Bounds : TOptional<FBoxSphereBounds>();
	UpdateBounds();
	MarkRenderTransformDirty();
}

FBoxSphereBounds UDirectMeshControlComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	if (SourceBounds.IsSet())
	{
		// world space query (UpdateBounds), no need to go through this component's transform
		if (LocalToWorld.Equals(GetComponentTransform()))
		{
			return SourceBounds.GetValue();
		}

		// the source bounds are in world space, express them in the space requested by LocalToWorld (identity for local bounds)
		const FMatrix WorldToRequested = GetComponentTransform().ToInverseMatrixWithScale() * LocalToWorld.ToMatrixWithScale();
		return SourceBounds->TransformBy(WorldToRequested);
	}

	// without a source the sub mesh bounds placed at the shape transform can be far from the rendered geometry, so inflate them
	constexpr double NoSourceBoundsScale = 1000.0;
	FBoxSphereBounds FallbackBounds = Super::CalcBounds(LocalToWorld);
	FallbackBounds.BoxExtent *= NoSourceBoundsScale;
	FallbackBounds.SphereRadius *= NoSourceBoundsScale;
	return FallbackBounds;
}

void UDirectMeshControlComponent::SendRenderDynamicData_Concurrent()
{
#if WITH_STATE_STREAM_ACTOR
	return;
#endif

	USkeletalMesh* SkeletalMeshPtr = GetSkeletalMeshAsset();
	
#if WITH_EDITOR
	if (SkeletalMeshPtr && SkeletalMeshPtr->IsCompiling())
	{
		return;
	}
#endif
	
	// skinned mesh component override
	// USkinnedMeshComponent::SendRenderDynamicData_Concurrent();
	
	if (MeshObject && SkeletalMeshPtr && (bRecentlyRendered || !MeshObject->bHasBeenUpdatedAtLeastOnce))
	{
		const int32 MinLodIndex = ComputeMinLOD();
		const int32 MaxLODIndex = MeshObject->GetSkeletalMeshRenderData().LODRenderData.Num() - 1;
		int32 UseLOD = FMath::Clamp(GetPredictedLODLevel(), MinLodIndex, MaxLODIndex);
		
		// Only update the state if PredictedLODLevel is valid
		FSkeletalMeshRenderData* SkelMeshRenderData = GetSkeletalMeshRenderData();
		if (SkelMeshRenderData && SkelMeshRenderData->LODRenderData.IsValidIndex(UseLOD))
		{
			ActiveMorphTargets.Empty();
			MeshObject->Update(
				UseLOD,
				this,
				ActiveMorphTargets,
				MorphTargetWeights,
				EPreviousBoneTransformUpdateMode::None,
				GetExternalMorphWeights(UseLOD)
			);  // send to rendering thread

			MeshObject->bHasBeenUpdatedAtLeastOnce = true;
		}

		if (UMeshDeformerInstance* DeformerInstanceForLOD = GetMeshDeformerInstanceForLOD(UseLOD))
		{
#if WITH_EDITORONLY_DATA
			for (TUniquePtr<FMeshDeformerGeometryReadbackRequest>& Request : GeometryReadbackRequests)
			{
				DeformerInstanceForLOD->RequestReadbackDeformerGeometry(MoveTemp(Request));
			}
#endif // WITH_EDITORONLY_DATA
			
			UMeshDeformerInstance::FEnqueueWorkDesc Desc;
			Desc.Scene = GetScene();
			Desc.OwnerName = SkeletalMeshPtr ? SkeletalMeshPtr->GetFName() : GetFName();
			Desc.ExecutionGroup = UMeshDeformerInstance::ExecutionGroup_BeginInitViews;
		
			// Fallback is to reset the passthrough vertex factory if the deformer fails to run.
			Desc.FallbackDelegate.BindLambda([MeshObjectPtr = MeshObject, UseLOD]()
			{
				FSkeletalMeshDeformerHelpers::ResetVertexFactoryBufferOverrides(MeshObjectPtr, UseLOD);
			});
			DeformerInstanceForLOD->EnqueueWork(Desc);
		}
	}

	UActorComponent::SendRenderDynamicData_Concurrent();

#if WITH_EDITORONLY_DATA
	// Avoid unbound accumulation of readback requests, each readback request must be picked up by the deformer instance within the same frame or ignored otherwise
	GeometryReadbackRequests.Reset();
#endif // WITH_EDITORONLY_DATA 
}

FPrimitiveSceneProxy* UDirectMeshControlComponent::CreateSceneProxy()
{
	FSkeletalMeshRenderData* SkelMeshRenderData = GetSkeletalMeshRenderData();

	const bool bUsesNanite = MeshObject && MeshObject->IsNaniteMesh() && ShouldNaniteSkin();

	// mirror USkinnedMeshComponent::CreateSceneProxy's readiness check for the ordinary skeletal path so
	// we only swap in the custom proxy when the base class would also have built FSkeletalMeshSceneProxy.
	if (!bUsesNanite &&
		SkelMeshRenderData &&
		SkelMeshRenderData->LODRenderData.IsValidIndex(GetPredictedLODLevel()) &&
		!bHideSkin &&
		MeshObject)
	{
		return ::new FDirectMeshControlSceneProxy(this, SkelMeshRenderData);
	}

	// Defer Nanite, PSO-precache and not-yet-ready cases to the base implementation.
	return Super::CreateSceneProxy();
}