// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Changes/MeshChange.h"
#include "DynamicSubmesh3.h"
#include "Templates/PimplPtr.h"

#define UE_API MESHMODELINGTOOLSEDITORONLY_API

class UDynamicMeshComponent;

namespace UE::Geometry
{
	class FDynamicMesh3;
	class FMeshPlanarSymmetry;
	template <class TriangleMeshType> class TMeshAABBTree3;
}

namespace SkeletalMeshToolsHelper
{
	using namespace UE::Geometry;

	struct FVertInfo
	{
		int32 VertArrayIndex;
		int32 VertID;
	};


	// Sets tangent mode for the provided preview mesh based on if there is a valid tangent overlay.
	UE_API void SetupPreviewTangentMode(UDynamicMeshComponent* Component);

	// Unposes a mesh: for each SourceMesh vertex (or those in VertArray), reads the posed position
	// via GetPosedVertexFunc, removes skin transform, removes morph contributions in MorphTargetWeights
	// using deltas from SourceMesh, and emits the resulting ref-pose position via WriteFunc.
	UE_API void GetUnposedMesh(
		TFunctionRef<void(FVertInfo, const FVector&)> WriteFunc,
		TFunctionRef<FVector(int32)> GetPosedVertexFunc,
		const FDynamicMesh3& SourceMesh,
		const TArray<FMatrix>& BoneMatrices,
		FName SkinWeightProfile,
		const TMap<FName, float>& MorphTargetWeights,
		const TArray<int32>& VertArray = {}
		);

	
	UE_API void GetPosedMesh(
		TFunctionRef<void(FVertInfo, const FVector&)> WriteFunc,
		const FDynamicMesh3& SourceMesh,
		const TArray<FMatrix>& BoneMatrices,
		FName SkinWeightProfile,
		const TMap<FName, float>& MorphTargetWeights,
		const TArray<int32>& VertArray = {}
		);
	
	UE_API TArray<FMatrix> ComputeBoneMatrices(
		const TArray<FTransform>& ComponentSpaceTransformsRefPose,
		const TArray<FTransform>& ComponentSpaceTransforms
		);

	// Records before/after morph-target vertex deltas for undo/redo. Shared between the brush-stroke
	// commit path in the morph sculpt tool and the in-tool mirror action.
	class FMeshMorphTargetChange : public FMeshChange
	{
	public:
		FName MorphTargetName;
		TArray<int32> Vertices;
		TArray<FVector> OldDeltas;
		TArray<FVector> NewDeltas;

		FMeshMorphTargetChange() = default;

		UE_API virtual FString ToString() const override;
		UE_API virtual void ApplyChangeToMesh(UE::Geometry::FDynamicMesh3* Mesh, bool bRevert) const override;
	};

	// Symmetry data shared by morph target Mirror/Flip. Vertices with an exact mirror pair use it. Meshes
	// that look symmetric are often tessellated differently on each side, so vertices without a pair
	// instead sample the opposite side's surface at their mirrored position.
	// Mesh positions and topology must not change while this is alive; morph attributes may.
	class FMorphTargetSymmetryContext
	{
	public:
		UE_API FMorphTargetSymmetryContext(const UE::Geometry::FDynamicMesh3& InMesh, const UE::Geometry::FMeshPlanarSymmetry& InSymmetry);

		// Interpolates Deltas (indexed by vertex ID) on the source side's surface at VertexID's mirrored
		// position and returns the reflected result. Returns false when no source-side surface facing
		// the same way is within reach, in which case the vertex should be left alone.
		UE_API bool SampleMirroredDelta(int32 VertexID, bool bSourceIsPositiveSide, TConstArrayView<FVector> Deltas, FVector& OutDelta) const;

		const UE::Geometry::FDynamicMesh3& Mesh;
		const UE::Geometry::FMeshPlanarSymmetry& Symmetry;

		// (positive-side, negative-side) vertex pairs that mirror each other exactly
		TArray<TPair<int32, int32>> PositiveNegativePairs;
		TArray<int32> OnPlaneVertices;
		TArray<int32> UnpairedPositiveVertices;
		TArray<int32> UnpairedNegativeVertices;

		// Per-vertex share of the surrounding surface area, indexed by vertex ID
		TArray<double> VertexAreas;

	private:
		TPimplPtr<UE::Geometry::TMeshAABBTree3<UE::Geometry::FDynamicMesh3>> Spatial;
		TArray<double> TriangleMinSignedDistances;
		TArray<double> TriangleMaxSignedDistances;
		double MeanEdgeLength = 0.0;
	};

	// Mirror MorphTargetName's deltas on Mesh across the symmetry plane in place. The side with the
	// larger area-weighted delta magnitude is the source; the other side receives the reflected delta.
	// On-plane vertices have their delta snapped to the plane.
	//
	// Pass OutDeltaChange to capture the per-vertex before/after for an undo record. Pass nullptr
	// when the caller has its own change tracking (e.g. USkeletalMeshBackedDynamicMeshComponent's
	// FChangeScope + MorphTargetChangeTracker).
	UE_API void MirrorMorphTargetOnMesh(
		UE::Geometry::FDynamicMesh3& Mesh,
		FName MorphTargetName,
		const FMorphTargetSymmetryContext& Context,
		FMeshMorphTargetChange* OutDeltaChange = nullptr);

	// Convenience overload that builds a one-off FMorphTargetSymmetryContext.
	UE_API void MirrorMorphTargetOnMesh(
		UE::Geometry::FDynamicMesh3& Mesh,
		FName MorphTargetName,
		const UE::Geometry::FMeshPlanarSymmetry& Symmetry,
		FMeshMorphTargetChange* OutDeltaChange = nullptr);

	// Swap MorphTargetName's deltas between the two sides of the symmetry plane, reflecting them.
	// On-plane vertices have the plane-normal component of their delta flipped.
	UE_API void FlipMorphTargetOnMesh(
		UE::Geometry::FDynamicMesh3& Mesh,
		FName MorphTargetName,
		const FMorphTargetSymmetryContext& Context);

	struct FPoseChangeDetector
	{
		enum EState
		{
			PoseJustChanged,
			PoseChanged,
			PoseStoppedChanging
		};
		
		struct FPayload
		{
			EState CurrentState;
			const TArray<FTransform>& ComponentSpaceTransforms;
			const TMap<FName, float>& MorphTargetWeights;
			const TArray<FTransform>& PreviousComponentSpaceTransforms;
			const TMap<FName, float>& PreviousMorphTargetWeights;
		};

		DECLARE_MULTICAST_DELEGATE_OneParam(FNotifier, FPayload);	
		
		UE_API void CheckPose(const TArray<FTransform>& ComponentSpaceTransforms, const TMap<FName,float>& MorphTargetWeights);
		UE_API FNotifier& GetNotifier();
	
	protected:
		FNotifier Notifier;
	
		TArray<FTransform> PreviousComponentSpaceTransforms;
		TMap<FName, float> PreviousMorphTargetWeights;

		EState State = PoseStoppedChanging;
	};

}

#undef UE_API
