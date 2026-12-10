// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindMeshAnalyzer.h"

#if WITH_EDITOR
#include "DynamicWindSkeletalData.h"
#include "DynamicWindProjectedAreaFit.h"

#include "Async/ParallelFor.h"
#include "BoneWeights.h"
#include "Engine/NaniteAssemblyData.h"
#include "HAL/IConsoleManager.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "ReferenceSkeleton.h"
#include "SkeletalMeshAttributes.h"
#include "SkinWeightsAttributesRef.h"
#include "StaticMeshAttributes.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Math/Float16.h"

DEFINE_LOG_CATEGORY_STATIC(LogDynamicWindMeshAnalyzer, Log, All);

static TAutoConsoleVariable<bool> CVarLogAssemblySections(
	TEXT("DynamicWind.LogAssemblySections"),
	false,
	TEXT("Log per-part, per-section assembly geometry during skeletal mesh analysis: triangles, area, ")
	TEXT("enclosed volume, and volume/area as an effective thickness. A closed branch tube gives a ")
	TEXT("thickness near r/2, but only for closed tubes -- open card geometry makes the volume term ")
	TEXT("an origin-dependent artifact, so the net-normal fraction (netN) is logged alongside it: ")
	TEXT("that is what classification actually keys off, and it is origin-independent. Diagnostic ")
	TEXT("only, changes no behaviour."),
	ECVF_Default);

static TAutoConsoleVariable<bool> CVarOcclusionEnable(
	TEXT("DynamicWind.Bake.OcclusionEnable"),
	true,
	TEXT("Run the ray-traced canopy occlusion trace during the bake. When false every bone bakes ")
	TEXT("fully exposed, which matches behaviour from before the feature existed."),
	ECVF_Default);

static TAutoConsoleVariable<bool> CVarDumpOcclusionAtlas(
	TEXT("DynamicWind.Bake.DumpOcclusionAtlas"),
	false,
	TEXT("Write a per-bone directional occlusion atlas to Saved/DynamicWind during the bake. Each ")
	TEXT("bone gets two equirectangular tiles: the raw ray-traced transmission field and its ")
	TEXT("spherical-harmonic reconstruction, so a bad trace and a bad fit can be told apart. Blue ")
	TEXT("is sheltered, red is exposed. Diagnostic only, changes no behaviour."),
	ECVF_Default);

namespace UE::DynamicWind
{

namespace
{
	/** Walk the reference skeleton's parent chain to compute a bone's component-space transform. */
	FTransform ComputeComponentSpaceTransform(const FReferenceSkeleton& RefSkeleton, int32 BoneIndex)
	{
		const TArray<FTransform>& RefBonePose = RefSkeleton.GetRefBonePose();
		FTransform Result = FTransform::Identity;
		int32 Current = BoneIndex;
		while (Current != INDEX_NONE)
		{
			Result = Result * RefBonePose[Current];
			Current = RefSkeleton.GetParentIndex(Current);
		}
		return Result;
	}

	/**
	 * Per-bone accumulators for the directional-area bake, in component space.
	 *
	 * The tensor is sum(TriArea * Normal x Normal), whose quadratic form gives projected area per
	 * direction. Normal x Normal is invariant to the normal's sign, so a double-sided leaf card needs
	 * no special case here -- both faces reinforce the same axis. That also makes the tensor immune to
	 * the mixed winding common in foliage source meshes, unlike the signed-volume integration nearby.
	 *
	 * AxisMoment[j] is sum(TriArea * Normal_j^2 * Centroid): the area-weighted centroid seen by wind
	 * along component axis j, before dividing by that axis's tensor diagonal. Keeping it unnormalised
	 * lets the subtree pass merge bones by plain addition.
	 */
	/**
	 * One aerodynamic surface triangle in component space, tagged with the bone that owns it and the
	 * optical depth it presents. The occlusion trace consumes these; nothing else does.
	 */
	struct FOccluderTriangle
	{
		FVector3f P0;
		FVector3f P1;
		FVector3f P2;
		int32     OwnerBone     = INDEX_NONE;
		float     OpticalDepth  = 0.0f;
		float     ReceiverWeight = 1.0f;
		bool      bIsWood = true;
	};

	void AccumulateOcclusionRayInternal(
		TConstArrayView<FOcclusionRayHit> SortedHits,
		float RayAreaCm2,
		TArrayView<double> OutIntercepted,
		TArrayView<double> OutUnshielded)
	{
		check(OutIntercepted.Num() == OutUnshielded.Num());
		const float MergeDistanceCm = 1.0e-3f;
		float Transmission = 1.0f;

		int32 HitIndex = 0;
		while (HitIndex < SortedHits.Num())
		{
			const FOcclusionRayHit& Hit = SortedHits[HitIndex];
			float FrontReceiverWeight = Hit.bIsFrontFace ? Hit.ReceiverWeight : 0.0f;
			float BackReceiverWeight = Hit.bIsFrontFace ? 0.0f : Hit.ReceiverWeight;
			int32 NextIndex = HitIndex + 1;
			// Merge coincident sheet faces, not neighboring leaves or a solid's entry and exit.
			while (NextIndex < SortedHits.Num()
				&& SortedHits[NextIndex].OwnerBone == Hit.OwnerBone
				&& SortedHits[NextIndex].InstanceIndex == Hit.InstanceIndex
				&& SortedHits[NextIndex].bIsWood == Hit.bIsWood
				&& (!Hit.bIsWood || SortedHits[NextIndex].bIsFrontFace == Hit.bIsFrontFace)
				&& (SortedHits[NextIndex].Depth - Hit.Depth) < MergeDistanceCm)
			{
				const FOcclusionRayHit& CoincidentHit = SortedHits[NextIndex];
				if (CoincidentHit.bIsFrontFace)
				{
					FrontReceiverWeight = FMath::Max(FrontReceiverWeight, CoincidentHit.ReceiverWeight);
				}
				else
				{
					BackReceiverWeight = FMath::Max(BackReceiverWeight, CoincidentHit.ReceiverWeight);
				}
				++NextIndex;
			}

			if (Hit.OwnerBone >= 0 && Hit.OwnerBone < OutIntercepted.Num())
			{
				const float ObstacleTransmission = FMath::Exp(-Hit.OpticalDepth);
				// Shared triangle edges are one face; opposite leaf faces retain their physical area factors.
				const float ReceiverWeight = FrontReceiverWeight + BackReceiverWeight;
				// Optical depth attenuates downstream flow; it is not a receiver-area multiplier.
				OutIntercepted[Hit.OwnerBone] += double(RayAreaCm2 * Transmission * ReceiverWeight);
				OutUnshielded[Hit.OwnerBone] += double(RayAreaCm2 * ReceiverWeight);
				Transmission *= ObstacleTransmission;
			}

			// Fully shadowed surfaces still belong in the unshielded denominator.
			HitIndex = NextIndex;
		}
	}

	/**
	 * One placement of a unique assembly part. Parts are shared by many instances -- a frond mesh
	 * appears once but is placed hundreds of times -- so the trace stores the placement rather than a
	 * transformed copy of the geometry, and expands it only into per-direction scratch.
	 */
	struct FOccluderInstance
	{
		int32      PartIndex       = INDEX_NONE;
		int32      OwnerBone       = INDEX_NONE;
		FMatrix44f PartToComponent = FMatrix44f::Identity;
	};

	/**
	 * Flat binary BVH node over a part's own triangles. Built once per UNIQUE part and reused by every
	 * placement of it, which is the entire point: a frond mesh placed three hundred times is built and
	 * stored once.
	 *
	 * Count == 0 marks an interior node, where LeftOrFirst is the left child (right child is left + 1).
	 * Count > 0 marks a leaf, where LeftOrFirst indexes into the part's TriOrder array.
	 */
	struct FOccluderBVHNode
	{
		FVector3f BoundsMin = FVector3f::ZeroVector;
		FVector3f BoundsMax = FVector3f::ZeroVector;
		int32     LeftOrFirst = 0;
		int32     Count = 0;
	};

	/**
	 * Unique aerodynamic geometry in its own local space, plus the acceleration structure over it.
	 * TriangleBone is only populated for geometry whose bone ownership varies per triangle (the base
	 * skeletal mesh); placed assembly parts take their owner from the placement instead.
	 */
	struct FOccluderPart
	{
		TArray<FVector3f> P0;
		TArray<FVector3f> P1;
		TArray<FVector3f> P2;
		TArray<float>     Tau;
		TArray<float>     ReceiverWeight;
		TArray<uint8>     WoodFlags;
		TArray<int32>     TriangleBone;
		TArray<int32>     TriOrder;
		TArray<FOccluderBVHNode> Nodes;
	};

	/**
	 * Median-split BVH build, filling a node that the CALLER has already allocated. Children are
	 * allocated as a contiguous pair so the right child is always left + 1, which is what lets
	 * traversal push both from a single index. Deterministic, so the bake stays reproducible.
	 */
	void BuildOccluderBVHNode(FOccluderPart& Part, const TArray<FVector3f>& Centroids, int32 NodeIndex, int32 First, int32 Count)
	{
		FVector3f Min(TNumericLimits<float>::Max());
		FVector3f Max(TNumericLimits<float>::Lowest());
		for (int32 Index = First; Index < First + Count; ++Index)
		{
			const int32 TriIdx = Part.TriOrder[Index];
			Min = FVector3f::Min(Min, FVector3f::Min(Part.P0[TriIdx], FVector3f::Min(Part.P1[TriIdx], Part.P2[TriIdx])));
			Max = FVector3f::Max(Max, FVector3f::Max(Part.P0[TriIdx], FVector3f::Max(Part.P1[TriIdx], Part.P2[TriIdx])));
		}
		Part.Nodes[NodeIndex].BoundsMin = Min;
		Part.Nodes[NodeIndex].BoundsMax = Max;

		constexpr int32 MaxTrianglesPerLeaf = 8;
		if (Count <= MaxTrianglesPerLeaf)
		{
			Part.Nodes[NodeIndex].LeftOrFirst = First;
			Part.Nodes[NodeIndex].Count = Count;
			return;
		}

		// Split along whichever axis the geometry spreads furthest across.
		const FVector3f Extent = Max - Min;
		const int32 Axis = (Extent.X > Extent.Y)
			? ((Extent.X > Extent.Z) ? 0 : 2)
			: ((Extent.Y > Extent.Z) ? 1 : 2);

		// Partition about the spatial midpoint of that axis. Falls back to the object median when the
		// split puts everything on one side, which happens with coincident or highly clustered
		// geometry and would otherwise recurse forever.
		const float SplitPos = 0.5f * (Min[Axis] + Max[Axis]);
		int32 Left = First;
		int32 Right = First + Count - 1;
		while (Left <= Right)
		{
			if (Centroids[Part.TriOrder[Left]][Axis] < SplitPos)
			{
				++Left;
			}
			else
			{
				Swap(Part.TriOrder[Left], Part.TriOrder[Right]);
				--Right;
			}
		}

		int32 Mid = Left - First;
		if (Mid == 0 || Mid == Count)
		{
			Mid = Count / 2;
		}

		const int32 LeftIndex = Part.Nodes.AddDefaulted(2);
		Part.Nodes[NodeIndex].LeftOrFirst = LeftIndex;
		Part.Nodes[NodeIndex].Count = 0;

		BuildOccluderBVHNode(Part, Centroids, LeftIndex, First, Mid);
		BuildOccluderBVHNode(Part, Centroids, LeftIndex + 1, First + Mid, Count - Mid);
	}

	void BuildOccluderBVH(FOccluderPart& Part)
	{
		const int32 NumTriangles = Part.P0.Num();
		Part.TriOrder.SetNumUninitialized(NumTriangles);
		for (int32 Index = 0; Index < NumTriangles; ++Index)
		{
			Part.TriOrder[Index] = Index;
		}

		if (NumTriangles == 0)
		{
			return;
		}

		TArray<FVector3f> Centroids;
		Centroids.SetNumUninitialized(NumTriangles);
		for (int32 Index = 0; Index < NumTriangles; ++Index)
		{
			Centroids[Index] = (Part.P0[Index] + Part.P1[Index] + Part.P2[Index]) / 3.0f;
		}

		Part.Nodes.Reserve(FMath::Max(1, NumTriangles / 2));
		Part.Nodes.AddDefaulted(1);
		BuildOccluderBVHNode(Part, Centroids, 0, 0, NumTriangles);
	}

	struct FBoneAeroAccumulators
	{
		TArray<FVector3f> TensorDiagonal;     // Sxx, Syy, Szz
		TArray<FVector3f> TensorOffDiagonal;  // Sxy, Sxz, Syz
		TArray<FVector3f> AxisMoment[3];


		void Init(int32 NumBones)
		{
			TensorDiagonal.Init(FVector3f::ZeroVector, NumBones);
			TensorOffDiagonal.Init(FVector3f::ZeroVector, NumBones);
			AxisMoment[0].Init(FVector3f::ZeroVector, NumBones);
			AxisMoment[1].Init(FVector3f::ZeroVector, NumBones);
			AxisMoment[2].Init(FVector3f::ZeroVector, NumBones);
		}
	};

	/**
	 * Fold one area-weighted normal distribution into a bone. Takes the tensor already built rather
	 * than a single normal, so assembly sections (whose tensors are conjugated by the node rotation
	 * before they arrive) and base-mesh triangles can share the accumulation.
	 */
	void AccumulateAeroContribution(
		const int32 OwnerBone,
		const FVector3f& TensorDiagonal,
		const FVector3f& TensorOffDiagonal,
		const FVector3f& CentroidCm,
		FBoneAeroAccumulators& Aero)
	{
		Aero.TensorDiagonal[OwnerBone]    += TensorDiagonal;
		Aero.TensorOffDiagonal[OwnerBone] += TensorOffDiagonal;
		Aero.AxisMoment[0][OwnerBone]     += CentroidCm * TensorDiagonal.X;
		Aero.AxisMoment[1][OwnerBone]     += CentroidCm * TensorDiagonal.Y;
		Aero.AxisMoment[2][OwnerBone]     += CentroidCm * TensorDiagonal.Z;
	}

	void IntegrateClusterTriangle(
		const int32 OwnerBone,
		const FVector3f& P0, const FVector3f& P1, const FVector3f& P2,
		TArray<float>& BaseMeshVolumeCm3,
		TArray<float>& SurfaceAreaCm2,
		TArray<FVector3f>& MassWeightedSumCm,
		TArray<FVector3f>& AreaWeightedSumCm,
		FBoneAeroAccumulators& Aero)
	{
		const FVector3f Cross = FVector3f::CrossProduct(P1 - P0, P2 - P0);
		const float TriAreaCm2 = Cross.Size() * 0.5f;
		const FVector3f TriCentroid = (P0 + P1 + P2) / 3.0f;
		SurfaceAreaCm2[OwnerBone]    += TriAreaCm2;
		AreaWeightedSumCm[OwnerBone] += TriCentroid * TriAreaCm2;

		if (TriAreaCm2 > UE_KINDA_SMALL_NUMBER)
		{
			const FVector3f N = Cross / (2.0f * TriAreaCm2);
			AccumulateAeroContribution(
				OwnerBone,
				FVector3f(N.X * N.X, N.Y * N.Y, N.Z * N.Z) * TriAreaCm2,
				FVector3f(N.X * N.Y, N.X * N.Z, N.Y * N.Z) * TriAreaCm2,
				TriCentroid,
				Aero);
		}

		const float TetVolumeCm3 = FVector3f::DotProduct(P0, FVector3f::CrossProduct(P1, P2)) / 6.0f;
		MassWeightedSumCm[OwnerBone] += (P0 + P1 + P2) * (TetVolumeCm3 / 4.0f);
		BaseMeshVolumeCm3[OwnerBone] += TetVolumeCm3;
	}

	/**
	 * Conjugate a symmetric tensor into the space Rotation maps into. Packed as (diagonal,
	 * off-diagonal) in both directions, since that is how the bake stores it everywhere else.
	 *
	 * Two conventions have to line up here, and getting either wrong is silent rather than loud.
	 *
	 * FMatrix44f is row-vector: TransformPosition computes v*M, so the linear map in column notation
	 * is M^T, and a normal maps as n' = M^T n. The tensor is a sum of n (outer) n, so it conjugates as
	 * S' = M^T S M -- note the transpose lands on the LEFT. Writing the loop the other way round
	 * yields M S M^T, which for a rotation is conjugation by the inverse: a part yawed +90 degrees
	 * would have its broadside axis baked at -90. That reads as correct for identity, 180 degree and
	 * axis-aligned mirrored placements, so it survives casual test content.
	 *
	 * Rotation must be scale-free. Area scaling is applied by the caller exactly once; passing a
	 * matrix that still carries uniform scale s would contribute s^2 here and s^2 again there.
	 */
	void RotateSymmetricTensor(
		const FMatrix44f& Rotation,
		const FVector3f& InDiagonal,
		const FVector3f& InOffDiagonal,
		FVector3f& OutDiagonal,
		FVector3f& OutOffDiagonal)
	{
		const float S[3][3] = {
			{ InDiagonal.X,    InOffDiagonal.X, InOffDiagonal.Y },
			{ InOffDiagonal.X, InDiagonal.Y,    InOffDiagonal.Z },
			{ InOffDiagonal.Y, InOffDiagonal.Z, InDiagonal.Z    }
		};

		float Result[3][3] = {};
		for (int32 Row = 0; Row < 3; ++Row)
		{
			for (int32 Col = 0; Col < 3; ++Col)
			{
				float Sum = 0.0f;
				for (int32 I = 0; I < 3; ++I)
				{
					for (int32 J = 0; J < 3; ++J)
					{
						Sum += Rotation.M[I][Row] * S[I][J] * Rotation.M[J][Col];
					}
				}
				Result[Row][Col] = Sum;
			}
		}

		OutDiagonal    = FVector3f(Result[0][0], Result[1][1], Result[2][2]);
		OutOffDiagonal = FVector3f(Result[0][1], Result[0][2], Result[1][2]);
	}
}

void AccumulateOcclusionRayForTesting(
	TConstArrayView<FOcclusionRayHit> SortedHits,
	float RayAreaCm2,
	TArrayView<double> OutIntercepted,
	TArrayView<double> OutUnshielded)
{
	AccumulateOcclusionRayInternal(SortedHits, RayAreaCm2, OutIntercepted, OutUnshielded);
}

bool AnalyzeSkeletalMesh(
	const USkeletalMesh* Mesh,
	const FMeshAnalyzerSettings& Settings,
	TArray<FDynamicWindMeshBoneData>& OutBoneData,
	const FMeshAssemblySnapshot* AssemblySnapshot,
	FString* OutError)
{
	OutBoneData.Reset();

	if (!Mesh)
	{
		if (OutError) { *OutError = TEXT("Mesh is null"); }
		return false;
	}

	const FMeshDescription* MeshDescription = Mesh->GetMeshDescription(0);
	if (!MeshDescription)
	{
		if (OutError) { *OutError = TEXT("Mesh has no source data (Mesh Description). Reimport with bulk data preserved."); }
		return false;
	}

	const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
	const int32 NumBones = RefSkeleton.GetNum();
	if (NumBones == 0)
	{
		if (OutError) { *OutError = TEXT("Mesh has no bones"); }
		return false;
	}

	OutBoneData.SetNum(NumBones);

	FSkeletalMeshConstAttributes Attributes(*MeshDescription);
	const TVertexAttributesConstRef<FVector3f> VertexPositions = Attributes.GetVertexPositions();
	const FSkinWeightsVertexAttributesConstRef SkinWeights = Attributes.GetVertexSkinWeights();
	if (!VertexPositions.IsValid() || !SkinWeights.IsValid())
	{
		if (OutError) { *OutError = TEXT("Mesh Description missing vertex positions or skin weights"); }
		return false;
	}

	// FMeshDescription uses sparse ID containers; Num() is the count of valid elements, but
	// GetElementIDs() can yield IDs whose GetValue() exceeds Num()-1 when any element has been
	// deleted. Size by GetArraySize() (max ID + 1) so VertexToBone[VertID.GetValue()] is safe.
	const int32 VertexArraySize = MeshDescription->Vertices().GetArraySize();

	// === Pass 1: assign each vertex to its dominant bone, threshold-gated. ===
	TArray<int32> VertexToBone;
	VertexToBone.Init(INDEX_NONE, VertexArraySize);

	for (FVertexID VertID : MeshDescription->Vertices().GetElementIDs())
	{
		const FVertexBoneWeightsConst Weights = SkinWeights.Get(VertID);
		float DominantWeight = Settings.MinDominantWeight;
		int32 DominantBone = INDEX_NONE;
		for (UE::AnimationCore::FBoneWeight Weight : Weights)
		{
			const float W = Weight.GetWeight();
			if (W > DominantWeight)
			{
				DominantWeight = W;
				DominantBone = Weight.GetBoneIndex();
			}
		}
		if (DominantBone >= 0 && DominantBone < NumBones)
		{
			VertexToBone[VertID.GetValue()] = DominantBone;
		}
	}

	// === Cache component-space bind positions. ===
	TArray<FVector3f> BindPosCS;
	BindPosCS.SetNum(NumBones);
	for (int32 BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
	{
		BindPosCS[BoneIdx] = FVector3f(ComputeComponentSpaceTransform(RefSkeleton, BoneIdx).GetLocation());
	}

	// === Pass 2: triangle-by-triangle integration per bone. ===
	// Each bone accumulates: signed volume, surface area, mass-weighted position, area-weighted
	// position. Triangles count toward a bone if at least two of its three vertices are dominantly
	// weighted to that bone.
	//
	// Volume comes from Mirtich-style tetrahedral integration against the bone's bind pose origin.
	// For closed clusters this gives true volume; for thin/open clusters it can give a near-zero
	// signed sweep volume, handled by the mass floor in Pass 3.
	TArray<float>     SurfaceAreaCm2;
	TArray<FVector3f> MassWeightedSumCm;
	TArray<FVector3f> AreaWeightedSumCm;
	TArray<float>     LeafAreaCm2;
	TArray<FVector3f> LeafAreaWeightedSumCm;
	TArray<float>     BaseMeshVolumeCm3;
	TArray<float>     AssemblyWoodVolumeCm3;
	TArray<FVector3f> AssemblyWoodMomentCm;
	TArray<float>     AssemblyWoodSecondMomentCm2;
	TArray<float>     AssemblyWoodAreaCm2;
	BaseMeshVolumeCm3.Init(0.0f, NumBones);
	AssemblyWoodVolumeCm3.Init(0.0f, NumBones);
	AssemblyWoodMomentCm.Init(FVector3f::ZeroVector, NumBones);
	AssemblyWoodSecondMomentCm2.Init(0.0f, NumBones);
	AssemblyWoodAreaCm2.Init(0.0f, NumBones);
	SurfaceAreaCm2.Init(0.0f, NumBones);
	MassWeightedSumCm.Init(FVector3f::ZeroVector, NumBones);
	AreaWeightedSumCm.Init(FVector3f::ZeroVector, NumBones);
	LeafAreaCm2.Init(0.0f, NumBones);
	LeafAreaWeightedSumCm.Init(FVector3f::ZeroVector, NumBones);

	FBoneAeroAccumulators Aero;
	Aero.Init(NumBones);

	// Aerodynamic geometry for the occlusion trace, kept INSTANCED. Base mesh triangles are unique so
	// they are stored directly; assembly parts are shared across many placements, so the part geometry
	// is stored once in part-local space and each placement is just a transform. Flattening these into
	// one soup would duplicate every frond mesh per instance, which is the dominant memory cost on a
	// dense asset.
	TArray<FOccluderTriangle> BaseOccluderTriangles;
	TArray<TArray<FOccluderTriangle>> OccluderPartTriangles;   // part-local, indexed by part
	TArray<FOccluderInstance> OccluderInstances;
	int32 OcclusionTriangleCount = 0;   // expanded count, for budgeting and logging

	for (FTriangleID TriID : MeshDescription->Triangles().GetElementIDs())
	{
		TArrayView<const FVertexInstanceID> VertInstances = MeshDescription->GetTriangleVertexInstances(TriID);
		const FVertexID V0 = MeshDescription->GetVertexInstanceVertex(VertInstances[0]);
		const FVertexID V1 = MeshDescription->GetVertexInstanceVertex(VertInstances[1]);
		const FVertexID V2 = MeshDescription->GetVertexInstanceVertex(VertInstances[2]);

		const int32 B0 = VertexToBone[V0.GetValue()];
		const int32 B1 = VertexToBone[V1.GetValue()];
		const int32 B2 = VertexToBone[V2.GetValue()];

		int32 OwnerBone = INDEX_NONE;
		if      (B0 != INDEX_NONE && (B0 == B1 || B0 == B2)) { OwnerBone = B0; }
		else if (B1 != INDEX_NONE &&  B1 == B2)              { OwnerBone = B1; }
		if (OwnerBone == INDEX_NONE)
		{
			continue;
		}

		const FVector3f BoneBind = BindPosCS[OwnerBone];
		const FVector3f P0 = VertexPositions[V0] - BoneBind;
		const FVector3f P1 = VertexPositions[V1] - BoneBind;
		const FVector3f P2 = VertexPositions[V2] - BoneBind;

		IntegrateClusterTriangle(OwnerBone, P0, P1, P2, BaseMeshVolumeCm3, SurfaceAreaCm2, MassWeightedSumCm, AreaWeightedSumCm, Aero);

		// The occlusion trace works in absolute component space, so collect before the bone-relative
		// shift above. Base skeletal geometry is the trunk and branch tubes: solid.
		BaseOccluderTriangles.Add(FOccluderTriangle{
			VertexPositions[V0], VertexPositions[V1], VertexPositions[V2],
			OwnerBone, Settings.WoodOpticalDepth });
	}

	// Snapshot before assembly area folds in, so base-mesh-only volume is gated against base-mesh-only area.
	const TArray<float> BaseMeshAreaCm2 = SurfaceAreaCm2;

	// === Pass 2b: fold in Nanite assembly geometry (deduplicated per unique part). ===
	if (Settings.bIncludeAssemblyGeometry && AssemblySnapshot)
	{
		// Sections are classified in three layers. The signals answer different questions, so they are
		// ordered rather than allowed to outvote one another.
		//
		//  GATE      |N|/A, N being the summed area-weighted normals. N is zero for a closed surface, and
		//            V(O) = V(0) - (1/3)O.N, so |N|/A bounds how much the signed volume depends on where
		//            the origin happens to sit. Above the cut the volume means nothing and the section is
		//            treated as a sheet: area only.
		//  CLASSIFY  V/A on gated-in sections, an effective half-thickness; the thicker one is wood.
		//            Relative within the part, so there is no absolute threshold and no scale assumption.
		//  OVERRIDE  slot name when it says leaf or wood unambiguously. It may reclassify a trusted
		//            section but can never un-gate one, since a bad volume stays bad however it is named.
		//
		// Volume is measured about each section's own area centroid to minimise |O|. Two earlier rules
		// failed and are worth not retrying: V/A alone INVERTS when the volume is garbage (an open surface
		// far from the origin reads as hugely thick), and boundary-edge fraction misses closed foliage --
		// spindle leaves are closed shells at 0.1-6.9% boundary, indistinguishable from bark.
		constexpr double SheetNetNormalFractionMin = 0.05;

		// -1 leaf, +1 wood, 0 no opinion. Leaf tokens are tested first so "Branch_Leaves" reads as leaf.
		auto ClassifyBySlotName = [](const FName SlotName) -> int32
		{
			const FString Name = SlotName.ToString().ToLower();
			if (Name.Contains(TEXT("leaf")) || Name.Contains(TEXT("leaves")) || Name.Contains(TEXT("foliage"))
				|| Name.Contains(TEXT("frond")) || Name.Contains(TEXT("needle")) || Name.Contains(TEXT("petal")))
			{
				return -1;
			}
			const bool bStem = Name.Contains(TEXT("stem")) && !Name.Contains(TEXT("system"));
			if (Name.Contains(TEXT("bark")) || Name.Contains(TEXT("wood")) || Name.Contains(TEXT("trunk"))
				|| Name.Contains(TEXT("branch")) || bStem || Name.Contains(TEXT("twig")))
			{
				return 1;
			}
			return 0;
		};

		struct FPartAggregate
		{
			// Wood sections are structural, so they contribute enclosed volume as well as area.
			double    WoodAreaCm2             = 0.0;
			FVector3d WoodAreaFirstMomentCm   = FVector3d::ZeroVector;
			double    WoodVolumeCm3           = 0.0;
			FVector3d WoodVolumeFirstMomentCm = FVector3d::ZeroVector;
			// Leaf sections are open cards: area only, since their signed volume is meaningless.
			double    LeafAreaCm2             = 0.0;
			FVector3d LeafAreaFirstMomentCm   = FVector3d::ZeroVector;
			FVector3d TensorDiagonal          = FVector3d::ZeroVector;
			FVector3d TensorOffDiagonal       = FVector3d::ZeroVector;
		};

		// Precompute each unique part's aggregate a single time.
		TArray<FPartAggregate> PartAggregates;
		PartAggregates.SetNum(AssemblySnapshot->Parts.Num());
		OccluderPartTriangles.SetNum(AssemblySnapshot->Parts.Num());

		for (int32 PartIdx = 0; PartIdx < AssemblySnapshot->Parts.Num(); ++PartIdx)
		{
			const FMeshAssemblyPartGeometry& Part = AssemblySnapshot->Parts[PartIdx];
			const FMeshDescription& PartMeshDescription = Part.MeshDescription;

			const FStaticMeshConstAttributes PartAttributes(PartMeshDescription);
			const TVertexAttributesConstRef<FVector3f> PartPositions = PartAttributes.GetVertexPositions();
			if (!PartPositions.IsValid())
			{
				continue;
			}

			const TPolygonGroupAttributesConstRef<FName> SlotNames = PartAttributes.GetPolygonGroupMaterialSlotNames();
			const int32 NumSections = FMath::Max(PartMeshDescription.PolygonGroups().GetArraySize(), 1);

			struct FSectionGeometry
			{
				int32     Triangles         = 0;
				double    AreaCm2           = 0.0;
				FVector3d AreaFirstMomentCm = FVector3d::ZeroVector;
				FVector3d NetNormalCm2      = FVector3d::ZeroVector;
				// Area tensor in PART-local space; the node loop conjugates it into component space.
				FVector3d TensorDiagonal    = FVector3d::ZeroVector;
				FVector3d TensorOffDiagonal = FVector3d::ZeroVector;
				double    VolumeCm3         = 0.0;
				FVector3d VolFirstMomentCm  = FVector3d::ZeroVector;
				FVector3d CentroidCm        = FVector3d::ZeroVector;
				bool      bTrusted          = false;
				bool      bWood             = false;
				float     LeafAreaFactor   = 0.5f;
			};
			TArray<FSectionGeometry> Sections;
			Sections.SetNum(NumSections);

			// Pass A: area, area centroid, and the summed area-weighted normal.
			for (FTriangleID TriID : PartMeshDescription.Triangles().GetElementIDs())
			{
				const int32 SectionIdx = PartMeshDescription.GetTrianglePolygonGroup(TriID).GetValue();
				if (!Sections.IsValidIndex(SectionIdx))
				{
					continue;
				}

				TArrayView<const FVertexInstanceID> VertInstances = PartMeshDescription.GetTriangleVertexInstances(TriID);
				const FVector3f P0 = PartPositions[PartMeshDescription.GetVertexInstanceVertex(VertInstances[0])];
				const FVector3f P1 = PartPositions[PartMeshDescription.GetVertexInstanceVertex(VertInstances[1])];
				const FVector3f P2 = PartPositions[PartMeshDescription.GetVertexInstanceVertex(VertInstances[2])];

				const FVector3f Cross      = FVector3f::CrossProduct(P1 - P0, P2 - P0);
				const double    TriAreaCm2 = Cross.Size() * 0.5;

				FSectionGeometry& Section = Sections[SectionIdx];
				++Section.Triangles;
				Section.AreaCm2           += TriAreaCm2;
				Section.AreaFirstMomentCm += FVector3d((P0 + P1 + P2) / 3.0f) * TriAreaCm2;
				Section.NetNormalCm2      += FVector3d(Cross) * 0.5;

				if (TriAreaCm2 > UE_KINDA_SMALL_NUMBER)
				{
					const FVector3d N = FVector3d(Cross) / (2.0 * TriAreaCm2);
					Section.TensorDiagonal    += FVector3d(N.X * N.X, N.Y * N.Y, N.Z * N.Z) * TriAreaCm2;
					Section.TensorOffDiagonal += FVector3d(N.X * N.Y, N.X * N.Z, N.Y * N.Z) * TriAreaCm2;

				}
			}

			for (FSectionGeometry& Section : Sections)
			{
				if (Section.AreaCm2 > UE_KINDA_SMALL_NUMBER)
				{
					Section.CentroidCm = Section.AreaFirstMomentCm / Section.AreaCm2;
				}
			}

			// Pass B: signed volume about each section's OWN centroid, which minimises the origin term.
			for (FTriangleID TriID : PartMeshDescription.Triangles().GetElementIDs())
			{
				const int32 SectionIdx = PartMeshDescription.GetTrianglePolygonGroup(TriID).GetValue();
				if (!Sections.IsValidIndex(SectionIdx))
				{
					continue;
				}

				FSectionGeometry& Section = Sections[SectionIdx];
				TArrayView<const FVertexInstanceID> VertInstances = PartMeshDescription.GetTriangleVertexInstances(TriID);
				const FVector3d Q0 = FVector3d(PartPositions[PartMeshDescription.GetVertexInstanceVertex(VertInstances[0])]) - Section.CentroidCm;
				const FVector3d Q1 = FVector3d(PartPositions[PartMeshDescription.GetVertexInstanceVertex(VertInstances[1])]) - Section.CentroidCm;
				const FVector3d Q2 = FVector3d(PartPositions[PartMeshDescription.GetVertexInstanceVertex(VertInstances[2])]) - Section.CentroidCm;

				const double TetVolumeCm3 = FVector3d::DotProduct(Q0, FVector3d::CrossProduct(Q1, Q2)) / 6.0;
				Section.VolumeCm3        += TetVolumeCm3;
				Section.VolFirstMomentCm += (Q0 + Q1 + Q2) * (TetVolumeCm3 / 4.0);
			}

			// GATE: an open surface makes the volume origin-dependent, so refuse to trust it.
			for (FSectionGeometry& Section : Sections)
			{
				if (Section.Triangles == 0 || Section.AreaCm2 <= UE_KINDA_SMALL_NUMBER)
				{
					continue;
				}
				Section.bTrusted = ((Section.NetNormalCm2.Size() / Section.AreaCm2) < SheetNetNormalFractionMin)
					&& (FMath::Abs(Section.VolumeCm3) > UE_KINDA_SMALL_NUMBER);
			}

			// CLASSIFY: among trusted sections the thickest is the structural one.
			int32  ThickestSection = INDEX_NONE;
			double ThickestCm      = -1.0;
			for (int32 SectionIdx = 0; SectionIdx < Sections.Num(); ++SectionIdx)
			{
				const FSectionGeometry& Section = Sections[SectionIdx];
				if (!Section.bTrusted)
				{
					continue;
				}
				const double HalfThicknessCm = FMath::Abs(Section.VolumeCm3) / Section.AreaCm2;
				if (HalfThicknessCm > ThickestCm)
				{
					ThickestCm      = HalfThicknessCm;
					ThickestSection = SectionIdx;
				}
			}
			if (Sections.IsValidIndex(ThickestSection))
			{
				Sections[ThickestSection].bWood = true;
			}

			// OVERRIDE by slot name, and fold each section into the part's wood / leaf buckets.
			FPartAggregate& Agg = PartAggregates[PartIdx];
			for (int32 SectionIdx = 0; SectionIdx < Sections.Num(); ++SectionIdx)
			{
				FSectionGeometry& Section = Sections[SectionIdx];
				if (Section.Triangles == 0 || Section.AreaCm2 <= UE_KINDA_SMALL_NUMBER)
				{
					continue;
				}

				const FPolygonGroupID GroupID(SectionIdx);
				const FName SlotName = (SlotNames.IsValid() && PartMeshDescription.PolygonGroups().IsValid(GroupID))
					? SlotNames[GroupID] : NAME_None;

				const bool  bGeometrySaidWood = Section.bWood;
				const int32 NameVerdict       = ClassifyBySlotName(SlotName);
				if (const uint8* bTwoSided = Part.SlotTwoSidedFlags.Find(SlotName))
				{
					Section.LeafAreaFactor = (*bTwoSided != 0) ? 1.0f : Settings.LeafDoubleSidedFactor;
				}
				else
				{
					Section.LeafAreaFactor = Settings.LeafDoubleSidedFactor;
				}

				if (NameVerdict < 0)
				{
					Section.bWood = false;
				}
				else if (NameVerdict > 0 && Section.bTrusted)
				{
					Section.bWood = true;
				}

				if (CVarLogAssemblySections.GetValueOnAnyThread())
				{
					UE_LOG(LogDynamicWindMeshAnalyzer, Log,
						TEXT("AssemblySection: part %3d section %d slot '%ls' tris %6d area %9.2f cm2 vol %9.2f cm3 ")
						TEXT("thick %8.5f cm netN %6.2f%% %ls -> %ls%ls%ls"),
						PartIdx, SectionIdx, *SlotName.ToString(), Section.Triangles, Section.AreaCm2,
						Section.VolumeCm3, FMath::Abs(Section.VolumeCm3) / Section.AreaCm2,
						100.0 * Section.NetNormalCm2.Size() / Section.AreaCm2,
						Section.bWood ? TEXT(" n/a") : *FString::Printf(TEXT("%.2f"), Section.LeafAreaFactor),
						Section.bTrusted ? TEXT("closed") : TEXT("SHEET "),
						Section.bWood ? TEXT("WOOD") : TEXT("LEAF"),
						(bGeometrySaidWood != Section.bWood) ? TEXT(" (name override)") : TEXT(""));
				}

				if (Section.bWood)
				{
					Agg.WoodAreaCm2           += Section.AreaCm2;
					Agg.TensorDiagonal       += Section.TensorDiagonal;
					Agg.TensorOffDiagonal    += Section.TensorOffDiagonal;
					Agg.WoodAreaFirstMomentCm += Section.CentroidCm * Section.AreaCm2;

					// Moments are centroid-relative, so shift the volume centroid back to part-local space.
					// Magnitude is taken absolute: a part is a discrete object, so inverted winding should
					// not subtract from a bone's total.
					if (FMath::Abs(Section.VolumeCm3) > UE_KINDA_SMALL_NUMBER)
					{
						const FVector3d VolCentroidCm = Section.CentroidCm + (Section.VolFirstMomentCm / Section.VolumeCm3);
						const double    VolumeCm3     = FMath::Abs(Section.VolumeCm3);
						Agg.WoodVolumeCm3           += VolumeCm3;
						Agg.WoodVolumeFirstMomentCm += VolCentroidCm * VolumeCm3;
					}
				}
				else
				{
					Agg.LeafAreaCm2           += Section.AreaCm2 * Section.LeafAreaFactor;
					Agg.TensorDiagonal       += Section.TensorDiagonal * Section.LeafAreaFactor;
					Agg.TensorOffDiagonal    += Section.TensorOffDiagonal * Section.LeafAreaFactor;
					Agg.LeafAreaFirstMomentCm += Section.CentroidCm * Section.AreaCm2 * Section.LeafAreaFactor;
				}
			}

			// Cache the part's triangles with their resolved optical depth. Section classification is
			// only in scope here, and the node loop below needs it once per placement.
			for (FTriangleID TriID : PartMeshDescription.Triangles().GetElementIDs())
			{
				const int32 SectionIdx = PartMeshDescription.GetTrianglePolygonGroup(TriID).GetValue();
				if (!Sections.IsValidIndex(SectionIdx))
				{
					continue;
				}

				TArrayView<const FVertexInstanceID> VertInstances = PartMeshDescription.GetTriangleVertexInstances(TriID);
				OccluderPartTriangles[PartIdx].Add(FOccluderTriangle{
					PartPositions[PartMeshDescription.GetVertexInstanceVertex(VertInstances[0])],
					PartPositions[PartMeshDescription.GetVertexInstanceVertex(VertInstances[1])],
					PartPositions[PartMeshDescription.GetVertexInstanceVertex(VertInstances[2])],
					INDEX_NONE,
					Sections[SectionIdx].bWood ? Settings.WoodOpticalDepth : Settings.LeafOpticalDepth,
					Sections[SectionIdx].bWood ? 1.0f : Sections[SectionIdx].LeafAreaFactor,
					Sections[SectionIdx].bWood });
			}
		}

		// Fold each node instance into its owner bone by transforming the cached part aggregate.
		for (const FMeshAssemblyNodeInstance& Node : AssemblySnapshot->Nodes)
		{
			if (!PartAggregates.IsValidIndex(Node.PartIndex))
			{
				continue;
			}
			if (Node.OwnerBoneIndex < 0 || Node.OwnerBoneIndex >= NumBones)
			{
				continue;
			}

			const int32 OwnerBone = Node.OwnerBoneIndex;
			const FVector3f BoneBind = BindPosCS[OwnerBone];

			// Record the placement; the geometry itself stays shared.
			OccluderInstances.Add(FOccluderInstance{ Node.PartIndex, OwnerBone, Node.PartToComponent });
			const FMatrix44f& PartToComponent = Node.PartToComponent;

			// Uniform scale s gives det = s^3, so area (s^2) scales by det^(2/3); |det| covers mirroring.
			// Exact only for similarity transforms: under shear or non-uniform scale the area change depends
			// on each face's orientation, so no scalar is correct. Assembly placements are rigid or uniform.
			const float DetL        = PartToComponent.Determinant();
			const float AreaScale   = FMath::Pow(FMath::Abs(DetL), 2.0f / 3.0f);
			// Volume scales with the determinant directly, not its 2/3 power.
			const float VolumeScale = FMath::Abs(DetL);

			const FPartAggregate& Agg = PartAggregates[Node.PartIndex];

			// Assembly placements are rigid or uniform-scale. Strip the uniform scale before tensor
			// conjugation; the area scale below is the sole s^2 factor.
			FMatrix44f RotationOnly = PartToComponent;
			for (int32 Row = 0; Row < 3; ++Row)
			{
				const float RowLength = FMath::Sqrt(
					RotationOnly.M[Row][0] * RotationOnly.M[Row][0]
					+ RotationOnly.M[Row][1] * RotationOnly.M[Row][1]
					+ RotationOnly.M[Row][2] * RotationOnly.M[Row][2]);
				if (RowLength > UE_KINDA_SMALL_NUMBER)
				{
					const float InvRowLength = 1.0f / RowLength;
					RotationOnly.M[Row][0] *= InvRowLength;
					RotationOnly.M[Row][1] *= InvRowLength;
					RotationOnly.M[Row][2] *= InvRowLength;
				}
			}

			FVector3f RotatedDiagonal;
			FVector3f RotatedOffDiagonal;
			RotateSymmetricTensor(
				RotationOnly,
				FVector3f(Agg.TensorDiagonal),
				FVector3f(Agg.TensorOffDiagonal),
				RotatedDiagonal,
				RotatedOffDiagonal);
			Aero.TensorDiagonal[OwnerBone] += RotatedDiagonal * AreaScale;
			Aero.TensorOffDiagonal[OwnerBone] += RotatedOffDiagonal * AreaScale;

			const FVector3f PartCentroid = PartToComponent.TransformPosition(
				FVector3f(Agg.LeafAreaFirstMomentCm + Agg.WoodAreaFirstMomentCm)
				/ FMath::Max(static_cast<float>(Agg.LeafAreaCm2 + Agg.WoodAreaCm2), 1.0e-6f)) - BoneBind;
			// The compact axis-CoP representation stores one centroid per part instance. A rotated
			// part's full off-diagonal first moment would require a larger directional moment tensor;
			// this part centroid is the deliberate phase-one approximation.
			Aero.AxisMoment[0][OwnerBone] += PartCentroid * RotatedDiagonal.X * AreaScale;
			Aero.AxisMoment[1][OwnerBone] += PartCentroid * RotatedDiagonal.Y * AreaScale;
			Aero.AxisMoment[2][OwnerBone] += PartCentroid * RotatedDiagonal.Z * AreaScale;

			if (Agg.WoodAreaCm2 > UE_KINDA_SMALL_NUMBER)
			{
				const FVector3f CentroidLocal   = FVector3f(Agg.WoodAreaFirstMomentCm / Agg.WoodAreaCm2);
				const FVector3f CentroidRel     = PartToComponent.TransformPosition(CentroidLocal) - BoneBind;
				const float     InstanceAreaCm2 = static_cast<float>(Agg.WoodAreaCm2) * AreaScale;

				SurfaceAreaCm2[OwnerBone]      += InstanceAreaCm2;
				AreaWeightedSumCm[OwnerBone]   += CentroidRel * InstanceAreaCm2;
				AssemblyWoodAreaCm2[OwnerBone] += InstanceAreaCm2;
			}

			if (FMath::Abs(Agg.WoodVolumeCm3) > UE_KINDA_SMALL_NUMBER)
			{
				const FVector3f CentroidLocal     = FVector3f(Agg.WoodVolumeFirstMomentCm / Agg.WoodVolumeCm3);
				const FVector3f CentroidRel       = PartToComponent.TransformPosition(CentroidLocal) - BoneBind;
				const float     InstanceVolumeCm3 = static_cast<float>(Agg.WoodVolumeCm3) * VolumeScale;

				AssemblyWoodVolumeCm3[OwnerBone] += InstanceVolumeCm3;
				AssemblyWoodMomentCm[OwnerBone]  += CentroidRel * InstanceVolumeCm3;

				// Second moment as well as first, because the mean alone cannot tell one lump sitting on the bone
				// axis apart from a ring of stubs arranged around it -- both average to a centroid on the axis --
				// and only the former is a genuine thickening of the stem.
				//
				// Accumulate the PERPENDICULAR offset only. The along-axis component is expected and harmless:
				// assembly wood distributed down the length of a bone is still coaxial with it. Folding axial
				// distance in here makes every bone look maximally spread and rejects all of it.
				{
					const int32 AxisParent = RefSkeleton.GetParentIndex(OwnerBone);
					const FVector3f BoneAxis = (AxisParent != INDEX_NONE)
						? (BoneBind - BindPosCS[AxisParent]).GetSafeNormal()
						: FVector3f::ZeroVector;
					const FVector3f PerpOffset = BoneAxis.IsNearlyZero()
						? CentroidRel
						: (CentroidRel - BoneAxis * FVector3f::DotProduct(CentroidRel, BoneAxis));
					AssemblyWoodSecondMomentCm2[OwnerBone] += PerpOffset.SizeSquared() * InstanceVolumeCm3;
				}
			}

			if (Agg.LeafAreaCm2 > UE_KINDA_SMALL_NUMBER)
			{
				const FVector3f CentroidLocal   = FVector3f(Agg.LeafAreaFirstMomentCm / Agg.LeafAreaCm2);
				const FVector3f CentroidRel     = PartToComponent.TransformPosition(CentroidLocal) - BoneBind;
				const float     InstanceAreaCm2 = static_cast<float>(Agg.LeafAreaCm2) * AreaScale;

				SurfaceAreaCm2[OwnerBone]        += InstanceAreaCm2;
				AreaWeightedSumCm[OwnerBone]     += CentroidRel * InstanceAreaCm2;
				LeafAreaCm2[OwnerBone]           += InstanceAreaCm2;
				LeafAreaWeightedSumCm[OwnerBone] += CentroidRel * InstanceAreaCm2;
			}
		}
	}

	// === Pass 3: convert to physical units, derive offsets and second moment. ===
	int32 GeometrylessBoneCount = 0;

	for (int32 BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
	{
		FDynamicWindMeshBoneData& Bone = OutBoneData[BoneIdx];

		const int32 ParentIdx = RefSkeleton.GetParentIndex(BoneIdx);
		const FVector3f BindPos = BindPosCS[BoneIdx];
		const FVector3f ParentBindPos = (ParentIdx != INDEX_NONE) ? BindPosCS[ParentIdx] : FVector3f::ZeroVector;
		const float RawSegmentLengthM = (BindPos - ParentBindPos).Size() * 0.01f;
		Bone.LengthInMeters = FMath::Max(RawSegmentLengthM, 0.01f);

		bool bUsedAuthoredRadius = false;
		float AuthoredAxisFraction = 0.5f;
		float AuthoredSpanCm = 0.0f;
		float AuthoredSectionRadiusM = 0.0f;
		float AuthoredProfileSpanM = 0.0f;
		float BaseWoodVolAbsCm3 = FMath::Abs(BaseMeshVolumeCm3[BoneIdx]);

		if (ParentIdx != INDEX_NONE
			&& Settings.AuthoredRadiusSamplesM.IsValidIndex(BoneIdx)
			&& Settings.AuthoredSampleDistancesM.IsValidIndex(BoneIdx)
			&& Settings.AuthoredRadiusSamplesM[BoneIdx].Num() >= 2
			&& Settings.AuthoredRadiusSamplesM[BoneIdx].Num() == Settings.AuthoredSampleDistancesM[BoneIdx].Num()
			&& Settings.AuthoredSegmentLengthM.IsValidIndex(BoneIdx)
			&& Settings.AuthoredSegmentLengthM[BoneIdx] > 0.0f)
		{
			const TArray<float>& RadiiM = Settings.AuthoredRadiusSamplesM[BoneIdx];
			const TArray<float>& DistancesM = Settings.AuthoredSampleDistancesM[BoneIdx];
			float AuthoredVolumeCm3 = 0.0f;
			float AuthoredAxialMomentCm4 = 0.0f;
			// Bending compliance, not stiffness: sections along a segment act in series, so it is 1/r^4 that
			// integrates, and the thinnest ring dominates. Averaging r^4 instead would let the thickest ring --
			// at a branch root, the fused junction flare -- set the whole segment's section.
			// Accumulated in double because 1/r^3 reaches ~1e10 for millimetre twigs.
			double AuthoredComplianceIntegral = 0.0;

			for (int32 SampleIndex = 0; SampleIndex + 1 < RadiiM.Num(); ++SampleIndex)
			{
				if (!FMath::IsFinite(RadiiM[SampleIndex]) || !FMath::IsFinite(RadiiM[SampleIndex + 1])
					|| !FMath::IsFinite(DistancesM[SampleIndex]) || !FMath::IsFinite(DistancesM[SampleIndex + 1])
					|| RadiiM[SampleIndex] <= 0.0f || RadiiM[SampleIndex + 1] <= 0.0f
					|| DistancesM[SampleIndex + 1] <= DistancesM[SampleIndex])
				{
					AuthoredVolumeCm3 = 0.0f;
					AuthoredComplianceIntegral = 0.0;
					AuthoredProfileSpanM = 0.0f;
					break;
				}

				const float IntervalLengthCm = (DistancesM[SampleIndex + 1] - DistancesM[SampleIndex]) * 100.0f;
				const float Radius0Cm = RadiiM[SampleIndex] * 100.0f;
				const float Radius1Cm = RadiiM[SampleIndex + 1] * 100.0f;
				const float RadiusSquaredSum = FMath::Square(Radius0Cm) + Radius0Cm * Radius1Cm + FMath::Square(Radius1Cm);
				const float IntervalVolumeCm3 = UE_PI * IntervalLengthCm / 3.0f * RadiusSquaredSum;
				AuthoredVolumeCm3 += IntervalVolumeCm3;

				// Exact for a linearly tapering interval: integral of dt / (r0 + (r1-r0)t/h)^4 over [0,h].
				const float IntervalLengthM = DistancesM[SampleIndex + 1] - DistancesM[SampleIndex];
				const double R0 = RadiiM[SampleIndex];
				const double R1 = RadiiM[SampleIndex + 1];
				const double R0Cubed = R0 * R0 * R0;
				const double R1Cubed = R1 * R1 * R1;
				const double RadiusDelta = R1 - R0;
				// The closed form has a removable singularity at r0 == r1; a straight prism is the limit.
				AuthoredComplianceIntegral += (FMath::Abs(RadiusDelta) > 1.0e-9 * FMath::Max(R0, R1))
					? double(IntervalLengthM) * (1.0 / R0Cubed - 1.0 / R1Cubed) / (3.0 * RadiusDelta)
					: double(IntervalLengthM) / (R0Cubed * R0);
				AuthoredProfileSpanM += IntervalLengthM;

				// Centroid of each conical frustum, as a fraction of its own length from the parent end, then
				// carried to the bone's own axis coordinate so the intervals can be volume-weighted together.
				const float IntervalAxisFraction = (RadiusSquaredSum > UE_KINDA_SMALL_NUMBER)
					? 0.25f * (FMath::Square(Radius0Cm) + 2.0f * Radius0Cm * Radius1Cm + 3.0f * FMath::Square(Radius1Cm)) / RadiusSquaredSum
					: 0.5f;
				const float IntervalStartCm = (DistancesM[SampleIndex] - DistancesM[0]) * 100.0f;
				AuthoredAxialMomentCm4 += IntervalVolumeCm3 * (IntervalStartCm + IntervalAxisFraction * IntervalLengthCm);
			}

			if (AuthoredVolumeCm3 > UE_KINDA_SMALL_NUMBER && FMath::IsFinite(AuthoredVolumeCm3))
			{
				BaseWoodVolAbsCm3 = AuthoredVolumeCm3;
				AuthoredSpanCm = FMath::Max((DistancesM.Last() - DistancesM[0]) * 100.0f, UE_KINDA_SMALL_NUMBER);
				AuthoredAxisFraction = FMath::Clamp(AuthoredAxialMomentCm4 / (AuthoredVolumeCm3 * AuthoredSpanCm), 0.0f, 1.0f);

				// The uniform section with the same bending compliance as the authored taper.
				if (AuthoredProfileSpanM > UE_KINDA_SMALL_NUMBER && AuthoredComplianceIntegral > 0.0)
				{
					const double MeanInverseQuartic = AuthoredComplianceIntegral / double(AuthoredProfileSpanM);
					AuthoredSectionRadiusM = float(1.0 / FMath::Pow(MeanInverseQuartic, 0.25));
				}

				bUsedAuthoredRadius = FMath::IsFinite(AuthoredSectionRadiusM)
					&& AuthoredSectionRadiusM > 0.0005f;
			}
		}

		const float AsmWoodVolAbsCm3  = FMath::Abs(AssemblyWoodVolumeCm3[BoneIdx]);

		// One threshold per source, each from the area that produced that source's volume.
		const float MinRadiusCm = Settings.MinBoneCrossSectionRadius * 100.0f;
		const float BaseVolumeReliableThreshold = FMath::Max(
			0.1f * 0.5f * BaseMeshAreaCm2[BoneIdx] * MinRadiusCm, UE_KINDA_SMALL_NUMBER);
		const float AsmVolumeReliableThreshold = FMath::Max(
			0.1f * 0.5f * AssemblyWoodAreaCm2[BoneIdx] * MinRadiusCm, UE_KINDA_SMALL_NUMBER);

		// Gated once, here. A volume too unreliable to divide by is equally unreliable as mass, and
		// gating one but not the other would park real mass at a centroid that excluded it.
		//
		// The threshold exists to reject triangle-integration noise: a volume that small relative to the
		// surface that produced it means the winding collapsed, not that the section is thin. An authored
		// volume has no such failure mode -- it is integrated analytically from the source tool's own ring
		// profile, so a small result means a genuinely slender section.
		const bool  bBaseVolumeReliable = bUsedAuthoredRadius || BaseWoodVolAbsCm3 > BaseVolumeReliableThreshold;
		const bool  bAsmVolumeReliable  = AsmWoodVolAbsCm3  > AsmVolumeReliableThreshold;
		const float BaseWoodVolCm3      = bBaseVolumeReliable ? BaseWoodVolAbsCm3 : 0.0f;
		const float AsmWoodVolCm3       = bAsmVolumeReliable  ? AsmWoodVolAbsCm3  : 0.0f;

		const float WoodVolumeM3 = (BaseWoodVolCm3 + AsmWoodVolCm3) * 1.0e-6f;
		const float TotalAreaM2  = SurfaceAreaCm2[BoneIdx] * 1.0e-4f;
		const float LeafAreaM2   = LeafAreaCm2[BoneIdx] * 1.0e-4f;
		const float PhysicalAreaM2 = TotalAreaM2;
		const float EffectiveAerodynamicAreaM2 = PhysicalAreaM2 * Settings.SelfOcclusionScale;
		Bone.PhysicalArea = PhysicalAreaM2;
		Bone.LeafArea = LeafAreaM2;
		Bone.DragArea = EffectiveAerodynamicAreaM2;
		Bone.DirectionalPhysicalAreaRatio = (EffectiveAerodynamicAreaM2 > UE_KINDA_SMALL_NUMBER)
			? PhysicalAreaM2 / EffectiveAerodynamicAreaM2
			: 1.0f;

		const float WoodMass = Settings.Density * WoodVolumeM3;
		const float LeafMass = Settings.LeafArealDensity * LeafAreaM2;

		const float GeometryMassKg = WoodMass + LeafMass;

		// Center of pressure: area-weighted centroid over all (wood + leaf) surface area.
		const FVector3f AreaWeightedCentroid = (SurfaceAreaCm2[BoneIdx] > UE_KINDA_SMALL_NUMBER)
			? AreaWeightedSumCm[BoneIdx] / SurfaceAreaCm2[BoneIdx]
			: FVector3f::ZeroVector;

		Bone.CenterOfPressureOffset = AreaWeightedCentroid;

		const FVector3f LeafCentroid = (LeafAreaCm2[BoneIdx] > UE_KINDA_SMALL_NUMBER)
			? LeafAreaWeightedSumCm[BoneIdx] / LeafAreaCm2[BoneIdx]
			: AreaWeightedCentroid;
		// Weighted by the same gated volumes the wood mass was built from.
		const float TotalWoodVolCm3 = BaseWoodVolCm3 + AsmWoodVolCm3;

		FVector3f WoodCentroid = AreaWeightedCentroid;
		if (TotalWoodVolCm3 > UE_KINDA_SMALL_NUMBER)
		{
			FVector3f BaseCentroid = FVector3f::ZeroVector;
			if (bUsedAuthoredRadius)
			{
				// The authored profile runs parent -> bone, and offsets are stored relative to this bone.
				BaseCentroid = (ParentBindPos - BindPos) * (1.0f - AuthoredAxisFraction);
			}
			else if (bBaseVolumeReliable && FMath::Abs(BaseMeshVolumeCm3[BoneIdx]) > UE_KINDA_SMALL_NUMBER)
			{
				BaseCentroid = MassWeightedSumCm[BoneIdx] / BaseMeshVolumeCm3[BoneIdx];
			}

			const FVector3f AsmCentroid = bAsmVolumeReliable
				? AssemblyWoodMomentCm[BoneIdx] / AssemblyWoodVolumeCm3[BoneIdx]
				: FVector3f::ZeroVector;
			WoodCentroid = (BaseCentroid * BaseWoodVolCm3 + AsmCentroid * AsmWoodVolCm3)
				/ TotalWoodVolCm3;
		}

		Bone.CenterOfMassOffset = (GeometryMassKg > UE_KINDA_SMALL_NUMBER)
			? (WoodCentroid * WoodMass + LeafCentroid * LeafMass) / GeometryMassKg
			: AreaWeightedCentroid;

		if (GeometryMassKg <= UE_KINDA_SMALL_NUMBER && SurfaceAreaCm2[BoneIdx] <= UE_KINDA_SMALL_NUMBER)
		{
			++GeometrylessBoneCount;
		}

		const float MinMassKg = Settings.Density * UE_PI * Settings.MinBoneCrossSectionRadius
			* Settings.MinBoneCrossSectionRadius * Bone.LengthInMeters;
		Bone.Mass = FMath::Max(GeometryMassKg, MinMassKg);

		// Retain classified solid assembly wood for the structural fit only when its radial spread lies near the bone axis.
		// The raw assembly volume still contributes to mass above; an outboard attachment contributes inertia,
		// but must not masquerade as coaxial stem section. Smoothstep avoids frequency discontinuities.
		const FVector3f AssemblyCentroidOffset = (AsmWoodVolCm3 > UE_KINDA_SMALL_NUMBER)
			? FVector3f(AssemblyWoodMomentCm[BoneIdx] / AsmWoodVolCm3)
			: FVector3f::ZeroVector;
		const float RadiusReferenceCm = FMath::Max(
			BaseWoodVolCm3 > UE_KINDA_SMALL_NUMBER
				? 100.0f * FMath::Sqrt(
					BaseWoodVolCm3 * 1.0e-6f /
					(UE_PI * FMath::Max(Bone.LengthInMeters, 1.0e-6f)))
				: 0.0f,
			MinRadiusCm);

		const float RmsRadialDistanceCm = (AsmWoodVolCm3 > UE_KINDA_SMALL_NUMBER)
			? FMath::Sqrt(FMath::Max(AssemblyWoodSecondMomentCm2[BoneIdx] / AsmWoodVolCm3, 0.0f))
			: 0.0f;
		const float AssemblyAxisWeight = FMath::SmoothStep(
			RadiusReferenceCm * 2.0f, RadiusReferenceCm * 8.0f, RmsRadialDistanceCm);
		Bone.AssemblyWoodVolumeM3 = AsmWoodVolCm3 * 1.0e-6f * (1.0f - AssemblyAxisWeight);
		Bone.AssemblyWoodCentroidOffset = AssemblyCentroidOffset;
		Bone.AuthoredSectionRadiusM = bUsedAuthoredRadius ? AuthoredSectionRadiusM : 0.0f;
		Bone.AuthoredProfileSpanM = bUsedAuthoredRadius ? AuthoredProfileSpanM : 0.0f;
		Bone.AuthoredSampleCount = bUsedAuthoredRadius ? Settings.AuthoredRadiusSamplesM[BoneIdx].Num() : 0;
		Bone.CrossSectionRadius = bUsedAuthoredRadius
			? AuthoredSectionRadiusM
			: FMath::Sqrt((BaseWoodVolCm3 * 1.0e-6f) / (UE_PI * FMath::Max(Bone.LengthInMeters, 1.0e-4f)));
		Bone.bUsedAuthoredRadius = bUsedAuthoredRadius ? 1 : 0;

		if (bUsedAuthoredRadius)
		{
			Bone.AuthoredSegmentLengthM = Settings.AuthoredSegmentLengthM[BoneIdx];
			Bone.AuthoredRadiusStartM = Settings.AuthoredRadiusSamplesM[BoneIdx][0];
			Bone.AuthoredRadiusEndM = Settings.AuthoredRadiusSamplesM[BoneIdx].Last();
		}

		Bone.DirectionalArea.TensorDiagonal = Aero.TensorDiagonal[BoneIdx];
		Bone.DirectionalArea.TensorOffDiagonal = Aero.TensorOffDiagonal[BoneIdx];
		const FVector3f TensorDiag = Bone.DirectionalArea.TensorDiagonal;
		Bone.DirectionalArea.AxisCenterOfPressureX = (TensorDiag.X > UE_KINDA_SMALL_NUMBER) ? Aero.AxisMoment[0][BoneIdx] / TensorDiag.X : Bone.CenterOfPressureOffset;
		Bone.DirectionalArea.AxisCenterOfPressureY = (TensorDiag.Y > UE_KINDA_SMALL_NUMBER) ? Aero.AxisMoment[1][BoneIdx] / TensorDiag.Y : Bone.CenterOfPressureOffset;
		Bone.DirectionalArea.AxisCenterOfPressureZ = (TensorDiag.Z > UE_KINDA_SMALL_NUMBER) ? Aero.AxisMoment[2][BoneIdx] / TensorDiag.Z : Bone.CenterOfPressureOffset;
	}

	// Trace canopy transmission with shared part BVHs and instance transforms.
	TArray<float> OcclusionTauSamples;   // [Bone * NumDirections + Direction], retained for the atlas dump
	TArray<double> OcclusionInterceptedArea;
	TArray<double> OcclusionUnshieldedArea;
	TArray<double> GeometricProjectedArea;
	TArray<FVector3f> OcclusionDirections;
	{
		const int32 NumDirections = FMath::Max(Settings.OcclusionDirectionCount, 1);

		OcclusionDirections.Reserve(NumDirections);
		const float GoldenAngle = 2.0f * UE_PI * (1.0f - 1.0f / 1.6180339887498949f);
		for (int32 DirIdx = 0; DirIdx < NumDirections; ++DirIdx)
		{
			const float Z   = 1.0f - 2.0f * (DirIdx + 0.5f) / float(NumDirections);
			const float R   = FMath::Sqrt(FMath::Max(1.0f - Z * Z, 0.0f));
			const float Phi = DirIdx * GoldenAngle;
			OcclusionDirections.Add(FVector3f(R * FMath::Cos(Phi), R * FMath::Sin(Phi), Z));
		}

		OcclusionTauSamples.Init(0.0f, NumBones * NumDirections);
		OcclusionInterceptedArea.Init(0.0, NumBones * NumDirections);
		OcclusionUnshieldedArea.Init(0.0, NumBones * NumDirections);
		GeometricProjectedArea.Init(0.0, NumBones * NumDirections);

		TArray<FOccluderPart> Parts;
		Parts.SetNum(1 + OccluderPartTriangles.Num());

		auto FillPart = [](FOccluderPart& Part, const TArray<FOccluderTriangle>& Source, bool bPerTriangleBone)
		{
			const int32 Count = Source.Num();
			Part.P0.SetNumUninitialized(Count);
			Part.P1.SetNumUninitialized(Count);
			Part.P2.SetNumUninitialized(Count);
			Part.Tau.SetNumUninitialized(Count);
			Part.ReceiverWeight.SetNumUninitialized(Count);
			Part.WoodFlags.SetNumUninitialized(Count);
			if (bPerTriangleBone)
			{
				Part.TriangleBone.SetNumUninitialized(Count);
			}
			for (int32 Index = 0; Index < Count; ++Index)
			{
				Part.P0[Index]  = Source[Index].P0;
				Part.P1[Index]  = Source[Index].P1;
				Part.P2[Index]  = Source[Index].P2;
				Part.Tau[Index] = Source[Index].OpticalDepth;
				Part.ReceiverWeight[Index] = Source[Index].ReceiverWeight;
				Part.WoodFlags[Index] = Source[Index].bIsWood ? 1 : 0;
				if (bPerTriangleBone)
				{
					Part.TriangleBone[Index] = Source[Index].OwnerBone;
				}
			}
			BuildOccluderBVH(Part);
		};

		FillPart(Parts[0], BaseOccluderTriangles, /*bPerTriangleBone*/ true);
		for (int32 PartIdx = 0; PartIdx < OccluderPartTriangles.Num(); ++PartIdx)
		{
			FillPart(Parts[PartIdx + 1], OccluderPartTriangles[PartIdx], /*bPerTriangleBone*/ false);
		}

		struct FTraceInstance
		{
			int32      PartIndex = 0;
			int32      OwnerBone = INDEX_NONE;   // INDEX_NONE means the part carries per-triangle bones
			FMatrix44f ComponentToPart = FMatrix44f::Identity;
			FMatrix44f PartToComponent = FMatrix44f::Identity;
			FVector3f  BoundsMin = FVector3f::ZeroVector;
			FVector3f  BoundsMax = FVector3f::ZeroVector;
		};

		TArray<FTraceInstance> Instances;
		Instances.Reserve(OccluderInstances.Num() + 1);

		auto AddInstance = [&Parts, &Instances](int32 PartIndex, int32 OwnerBone, const FMatrix44f& PartToComponent)
		{
			const FOccluderPart& Part = Parts[PartIndex];
			if (Part.Nodes.Num() == 0)
			{
				return;
			}

			const FVector3f LocalMin = Part.Nodes[0].BoundsMin;
			const FVector3f LocalMax = Part.Nodes[0].BoundsMax;
			FVector3f WorldMin(TNumericLimits<float>::Max());
			FVector3f WorldMax(TNumericLimits<float>::Lowest());
			for (int32 Corner = 0; Corner < 8; ++Corner)
			{
				const FVector3f LocalCorner(
					(Corner & 1) ? LocalMax.X : LocalMin.X,
					(Corner & 2) ? LocalMax.Y : LocalMin.Y,
					(Corner & 4) ? LocalMax.Z : LocalMin.Z);
				const FVector3f WorldCorner = PartToComponent.TransformPosition(LocalCorner);
				WorldMin = FVector3f::Min(WorldMin, WorldCorner);
				WorldMax = FVector3f::Max(WorldMax, WorldCorner);
			}

			FTraceInstance Instance;
			Instance.PartIndex = PartIndex;
			Instance.OwnerBone = OwnerBone;
			Instance.ComponentToPart = PartToComponent.Inverse();
			Instance.PartToComponent = PartToComponent;
			Instance.BoundsMin = WorldMin;
			Instance.BoundsMax = WorldMax;
			Instances.Add(Instance);
		};

		AddInstance(0, INDEX_NONE, FMatrix44f::Identity);
		for (const FOccluderInstance& Instance : OccluderInstances)
		{
			AddInstance(Instance.PartIndex + 1, Instance.OwnerBone, Instance.PartToComponent);
		}

		OcclusionTriangleCount = BaseOccluderTriangles.Num();
		for (const FOccluderInstance& Instance : OccluderInstances)
		{
			OcclusionTriangleCount += OccluderPartTriangles[Instance.PartIndex].Num();
		}

		const bool bTraceOcclusion = CVarOcclusionEnable.GetValueOnAnyThread();
		if (Instances.Num() > 0)
		{
			const int32 RaysPerAxis = FMath::Max(Settings.OcclusionRaysPerAxis, 16);

			const int32 GridRes  = FMath::Clamp(FMath::RoundToInt(FMath::Sqrt(float(Instances.Num()))), 4, 128);
			const int32 NumCells = GridRes * GridRes;

			TArray<int32> CellStart;
			CellStart.SetNumUninitialized(NumCells + 1);
			TArray<int32> CellCount;
			CellCount.SetNumUninitialized(NumCells);
			TArray<int32> CellItems;
			TArray<FVector2f> InstanceMinUV, InstanceMaxUV;
			InstanceMinUV.SetNumUninitialized(Instances.Num());
			InstanceMaxUV.SetNumUninitialized(Instances.Num());

			struct FRowContext
			{
				TArray<double> Intercepted;
				TArray<double> Unshielded;
			};

			// Exact additive face projection supplies a coverage check for the finite ray grid.
			// Build each component-space face vector once; only its projection varies by direction.
			// Wood keeps both exterior faces here: their self-shadowing belongs in the separate SH.
			struct FInstanceProjection
			{
				TArray<double> ProjectedArea;
			};
			TArray<FInstanceProjection> InstanceProjections;
			InstanceProjections.SetNum(Instances.Num());
			ParallelFor(
				Instances.Num(),
				[&](int32 InstanceIndex)
				{
					const FTraceInstance& Instance = Instances[InstanceIndex];
					const FOccluderPart& Part = Parts[Instance.PartIndex];
					FInstanceProjection& Projection = InstanceProjections[InstanceIndex];
					const bool bPerTriangleBone = Instance.OwnerBone == INDEX_NONE;
					Projection.ProjectedArea.Init(0.0, (bPerTriangleBone ? NumBones : 1) * NumDirections);
					for (int32 TriangleIndex = 0; TriangleIndex < Part.P0.Num(); ++TriangleIndex)
					{
						const int32 OwnerBone = bPerTriangleBone
							? Part.TriangleBone[TriangleIndex] : Instance.OwnerBone;
						if (OwnerBone < 0 || OwnerBone >= NumBones)
						{
							continue;
						}

						const FVector3f Edge1 = Instance.PartToComponent.TransformVector(Part.P1[TriangleIndex] - Part.P0[TriangleIndex]);
						const FVector3f Edge2 = Instance.PartToComponent.TransformVector(Part.P2[TriangleIndex] - Part.P0[TriangleIndex]);
						const FVector3f AreaVector = FVector3f::CrossProduct(Edge1, Edge2);
						const int32 AreaOffset = bPerTriangleBone ? OwnerBone * NumDirections : 0;
						for (int32 DirIdx = 0; DirIdx < NumDirections; ++DirIdx)
						{
							const double ProjectedCm2 = 0.5 * FMath::Abs(double(FVector3f::DotProduct(
								AreaVector, OcclusionDirections[DirIdx]))) * Part.ReceiverWeight[TriangleIndex];
							Projection.ProjectedArea[AreaOffset + DirIdx] += ProjectedCm2;
						}
					}
				},
				EParallelForFlags::BackgroundPriority);

			for (int32 InstanceIndex = 0; InstanceIndex < Instances.Num(); ++InstanceIndex)
			{
				const FTraceInstance& Instance = Instances[InstanceIndex];
				const TArray<double>& ProjectedArea = InstanceProjections[InstanceIndex].ProjectedArea;
				const int32 DestinationOffset = Instance.OwnerBone != INDEX_NONE
					? Instance.OwnerBone * NumDirections : 0;
				for (int32 SampleIndex = 0; SampleIndex < ProjectedArea.Num(); ++SampleIndex)
				{
					GeometricProjectedArea[DestinationOffset + SampleIndex] += ProjectedArea[SampleIndex];
				}
			}

			for (int32 DirIdx = 0; DirIdx < NumDirections; ++DirIdx)
			{
				const FVector3f Dir = OcclusionDirections[DirIdx];

				// Orthographic frame with W along the flow, so ordering hits by the ray parameter is
				// front-to-back.
				FVector3f AxisU, AxisV;
				Dir.FindBestAxisVectors(AxisU, AxisV);

				FVector2f MinUV(TNumericLimits<float>::Max(), TNumericLimits<float>::Max());
				FVector2f MaxUV(TNumericLimits<float>::Lowest(), TNumericLimits<float>::Lowest());

				for (int32 InstIdx = 0; InstIdx < Instances.Num(); ++InstIdx)
				{
					const FTraceInstance& Instance = Instances[InstIdx];
					FVector2f InstMin(TNumericLimits<float>::Max(), TNumericLimits<float>::Max());
					FVector2f InstMax(TNumericLimits<float>::Lowest(), TNumericLimits<float>::Lowest());
					for (int32 Corner = 0; Corner < 8; ++Corner)
					{
						const FVector3f P(
							(Corner & 1) ? Instance.BoundsMax.X : Instance.BoundsMin.X,
							(Corner & 2) ? Instance.BoundsMax.Y : Instance.BoundsMin.Y,
							(Corner & 4) ? Instance.BoundsMax.Z : Instance.BoundsMin.Z);
						const FVector2f UV(FVector3f::DotProduct(P, AxisU), FVector3f::DotProduct(P, AxisV));
						InstMin = FVector2f::Min(InstMin, UV);
						InstMax = FVector2f::Max(InstMax, UV);
					}
					InstanceMinUV[InstIdx] = InstMin;
					InstanceMaxUV[InstIdx] = InstMax;
					MinUV = FVector2f::Min(MinUV, InstMin);
					MaxUV = FVector2f::Max(MaxUV, InstMax);
				}

				const FVector2f Extent = MaxUV - MinUV;
				if (Extent.X <= UE_KINDA_SMALL_NUMBER || Extent.Y <= UE_KINDA_SMALL_NUMBER)
				{
					continue;
				}

				const FVector2f InvCell(float(GridRes) / Extent.X, float(GridRes) / Extent.Y);

				auto CellRange = [&](int32 InstIdx, int32& OutMinX, int32& OutMaxX, int32& OutMinY, int32& OutMaxY)
				{
					OutMinX = FMath::Clamp(int32((InstanceMinUV[InstIdx].X - MinUV.X) * InvCell.X), 0, GridRes - 1);
					OutMaxX = FMath::Clamp(int32((InstanceMaxUV[InstIdx].X - MinUV.X) * InvCell.X), 0, GridRes - 1);
					OutMinY = FMath::Clamp(int32((InstanceMinUV[InstIdx].Y - MinUV.Y) * InvCell.Y), 0, GridRes - 1);
					OutMaxY = FMath::Clamp(int32((InstanceMaxUV[InstIdx].Y - MinUV.Y) * InvCell.Y), 0, GridRes - 1);
				};

				// Counting sort into flat bins: count, prefix-sum, scatter.
				FMemory::Memzero(CellCount.GetData(), NumCells * sizeof(int32));
				for (int32 InstIdx = 0; InstIdx < Instances.Num(); ++InstIdx)
				{
					int32 MinX, MaxX, MinY, MaxY;
					CellRange(InstIdx, MinX, MaxX, MinY, MaxY);
					for (int32 Y = MinY; Y <= MaxY; ++Y)
					{
						for (int32 X = MinX; X <= MaxX; ++X)
						{
							++CellCount[Y * GridRes + X];
						}
					}
				}

				int32 Running = 0;
				for (int32 CellIdx = 0; CellIdx < NumCells; ++CellIdx)
				{
					CellStart[CellIdx] = Running;
					Running += CellCount[CellIdx];
				}
				CellStart[NumCells] = Running;

				CellItems.SetNumUninitialized(Running, EAllowShrinking::No);
				FMemory::Memzero(CellCount.GetData(), NumCells * sizeof(int32));
				for (int32 InstIdx = 0; InstIdx < Instances.Num(); ++InstIdx)
				{
					int32 MinX, MaxX, MinY, MaxY;
					CellRange(InstIdx, MinX, MaxX, MinY, MaxY);
					for (int32 Y = MinY; Y <= MaxY; ++Y)
					{
						for (int32 X = MinX; X <= MaxX; ++X)
						{
							const int32 CellIdx = Y * GridRes + X;
							CellItems[CellStart[CellIdx] + CellCount[CellIdx]] = InstIdx;
							++CellCount[CellIdx];
						}
					}
				}

				const float RayAreaCm2 = (Extent.X * Extent.Y) / float(RaysPerAxis * RaysPerAxis);

				TArray<FRowContext> RowContexts;
				ParallelForWithTaskContext(
					RowContexts,
					RaysPerAxis,
					[NumBones](int32 /*ContextIndex*/, int32 /*NumContexts*/)
					{
						FRowContext Context;
						Context.Intercepted.Init(0.0, NumBones);
						Context.Unshielded.Init(0.0, NumBones);
						return Context;
					},
					[&](FRowContext& Context, int32 RayY)
					{
						TArray<FOcclusionRayHit, TInlineAllocator<64>> Hits;
						TArray<int32, TInlineAllocator<64>> NodeStack;

						const float V = MinUV.Y + Extent.Y * (RayY + 0.5f) / float(RaysPerAxis);
						const int32 CellY = FMath::Clamp(int32((V - MinUV.Y) * InvCell.Y), 0, GridRes - 1);

						for (int32 RayX = 0; RayX < RaysPerAxis; ++RayX)
						{
							const float U = MinUV.X + Extent.X * (RayX + 0.5f) / float(RaysPerAxis);
							const int32 CellX = FMath::Clamp(int32((U - MinUV.X) * InvCell.X), 0, GridRes - 1);

							const int32 CellIdx  = CellY * GridRes + CellX;
							const int32 ItemFrom = CellStart[CellIdx];
							const int32 ItemTo   = CellStart[CellIdx + 1];
							if (ItemFrom == ItemTo)
							{
								continue;
							}

							// Ray origin sits on the projection plane; t is measured from there and may
							// be negative, which is fine because every hit is collected and sorted.
							const FVector3f RayOrigin = AxisU * U + AxisV * V;

							Hits.Reset();
							for (int32 ItemIdx = ItemFrom; ItemIdx < ItemTo; ++ItemIdx)
							{
								const int32 InstIdx = CellItems[ItemIdx];
								const FTraceInstance& Instance = Instances[InstIdx];
								const FOccluderPart& Part = Parts[Instance.PartIndex];

								// Transform the ray, not the geometry. Leaving the direction
								// unnormalised is what keeps t comparable across instances.
								const FVector3f LocalOrigin = Instance.ComponentToPart.TransformPosition(RayOrigin);
								const FVector3f LocalDir    = Instance.ComponentToPart.TransformVector(Dir);
								const FVector3f InvLocalDir(
									(FMath::Abs(LocalDir.X) > UE_SMALL_NUMBER) ? 1.0f / LocalDir.X : TNumericLimits<float>::Max(),
									(FMath::Abs(LocalDir.Y) > UE_SMALL_NUMBER) ? 1.0f / LocalDir.Y : TNumericLimits<float>::Max(),
									(FMath::Abs(LocalDir.Z) > UE_SMALL_NUMBER) ? 1.0f / LocalDir.Z : TNumericLimits<float>::Max());

								NodeStack.Reset();
								NodeStack.Push(0);
								while (NodeStack.Num() > 0)
								{
									const FOccluderBVHNode& Node = Part.Nodes[NodeStack.Pop(EAllowShrinking::No)];

									// Slab test. The ray is infinite in both directions here, so only
									// the near/far overlap matters, not their sign.
									const float T1X = (Node.BoundsMin.X - LocalOrigin.X) * InvLocalDir.X;
									const float T2X = (Node.BoundsMax.X - LocalOrigin.X) * InvLocalDir.X;
									const float T1Y = (Node.BoundsMin.Y - LocalOrigin.Y) * InvLocalDir.Y;
									const float T2Y = (Node.BoundsMax.Y - LocalOrigin.Y) * InvLocalDir.Y;
									const float T1Z = (Node.BoundsMin.Z - LocalOrigin.Z) * InvLocalDir.Z;
									const float T2Z = (Node.BoundsMax.Z - LocalOrigin.Z) * InvLocalDir.Z;
									const float TNear = FMath::Max3(FMath::Min(T1X, T2X), FMath::Min(T1Y, T2Y), FMath::Min(T1Z, T2Z));
									const float TFar  = FMath::Min3(FMath::Max(T1X, T2X), FMath::Max(T1Y, T2Y), FMath::Max(T1Z, T2Z));
									if (TNear > TFar)
									{
										continue;
									}

									if (Node.Count == 0)
									{
										NodeStack.Push(Node.LeftOrFirst);
										NodeStack.Push(Node.LeftOrFirst + 1);
										continue;
									}

									for (int32 Slot = Node.LeftOrFirst; Slot < Node.LeftOrFirst + Node.Count; ++Slot)
									{
										// Moller-Trumbore in part space.
										const int32 TriIdx = Part.TriOrder[Slot];
										const FVector3f& A = Part.P0[TriIdx];
										const FVector3f  Edge1 = Part.P1[TriIdx] - A;
										const FVector3f  Edge2 = Part.P2[TriIdx] - A;
										const FVector3f  PVec = FVector3f::CrossProduct(LocalDir, Edge2);
										const float Det = FVector3f::DotProduct(Edge1, PVec);
										if (FMath::Abs(Det) <= UE_SMALL_NUMBER)
										{
											continue;   // edge-on: presents no cross-section
										}

										const float InvDet = 1.0f / Det;
										const FVector3f TVec = LocalOrigin - A;
										const float Bary1 = FVector3f::DotProduct(TVec, PVec) * InvDet;
										if (Bary1 < 0.0f || Bary1 > 1.0f)
										{
											continue;
										}

										const FVector3f QVec = FVector3f::CrossProduct(TVec, Edge1);
										const float Bary2 = FVector3f::DotProduct(LocalDir, QVec) * InvDet;
										if (Bary2 < 0.0f || Bary1 + Bary2 > 1.0f)
										{
											continue;
										}

										const float HitT = FVector3f::DotProduct(Edge2, QVec) * InvDet;
										const int32 OwnerBone = (Instance.OwnerBone != INDEX_NONE)
											? Instance.OwnerBone
											: Part.TriangleBone[TriIdx];
										Hits.Add(FOcclusionRayHit{
											HitT, OwnerBone, Part.Tau[TriIdx], Part.ReceiverWeight[TriIdx],
											InstIdx, Part.WoodFlags[TriIdx] != 0, Det > 0.0f });
									}
								}
							}

							if (Hits.Num() == 0)
							{
								continue;
							}

							Hits.Sort([](const FOcclusionRayHit& A, const FOcclusionRayHit& B)
							{
								if (A.Depth != B.Depth)
								{
									return A.Depth < B.Depth;
								}

								if (A.InstanceIndex != B.InstanceIndex)
								{
									return A.InstanceIndex < B.InstanceIndex;
								}

								if (A.OwnerBone != B.OwnerBone)
								{
									return A.OwnerBone < B.OwnerBone;
								}

								return A.bIsWood < B.bIsWood;
							});

							AccumulateOcclusionRayInternal(Hits, RayAreaCm2, Context.Intercepted, Context.Unshielded);
						}
					},
					EParallelForFlags::BackgroundPriority);

				for (int32 BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
				{
					double Intercepted = 0.0;
					double Unshielded  = 0.0;
					for (const FRowContext& Context : RowContexts)
					{
						Intercepted += Context.Intercepted[BoneIdx];
						Unshielded  += Context.Unshielded[BoneIdx];
					}

					OcclusionInterceptedArea[BoneIdx * NumDirections + DirIdx] = Intercepted;
					OcclusionUnshieldedArea[BoneIdx * NumDirections + DirIdx]  = Unshielded;
				}
			}
		}

		// Aggregate intercepted and unshielded areas before converting to optical depth and fitting SH.
		for (int32 BoneIdx = NumBones - 1; BoneIdx > 0; --BoneIdx)
		{
			const int32 ParentIdx = RefSkeleton.GetParentIndex(BoneIdx);
			if (ParentIdx < 0 || ParentIdx >= NumBones)
			{
				continue;
			}

			const int32 ChildBase  = BoneIdx * NumDirections;
			const int32 ParentBase = ParentIdx * NumDirections;
			for (int32 DirIdx = 0; DirIdx < NumDirections; ++DirIdx)
			{
				OcclusionInterceptedArea[ParentBase + DirIdx] += OcclusionInterceptedArea[ChildBase + DirIdx];
				OcclusionUnshieldedArea[ParentBase + DirIdx]  += OcclusionUnshieldedArea[ChildBase + DirIdx];
				GeometricProjectedArea[ParentBase + DirIdx] += GeometricProjectedArea[ChildBase + DirIdx];
			}
		}

		int32 RayFitCount = 0;
		int32 GeometricFitCount = 0;
		int32 PoorFitCount = 0;
		for (int32 BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
		{
			double PeakGeometricArea = 0.0;
			double MaxSamplingError = 0.0;
			for (int32 DirIdx = 0; DirIdx < NumDirections; ++DirIdx)
			{
				const int32 Sample = BoneIdx * NumDirections + DirIdx;
				PeakGeometricArea = FMath::Max(PeakGeometricArea, GeometricProjectedArea[Sample]);
				MaxSamplingError = FMath::Max(MaxSamplingError,
					FMath::Abs(OcclusionUnshieldedArea[Sample] - GeometricProjectedArea[Sample]));
			}

			// Do not interpret an undersampled twig as zero area, or fit its ray-grid aliasing.
			const bool bUseRaySamples = PeakGeometricArea > 0.0 && MaxSamplingError <= 0.05 * PeakGeometricArea;
			TArray<double> ReferenceAreasM2;
			ReferenceAreasM2.SetNumUninitialized(NumDirections);
			for (int32 DirIdx = 0; DirIdx < NumDirections; ++DirIdx)
			{
				const int32 Sample = BoneIdx * NumDirections + DirIdx;
				ReferenceAreasM2[DirIdx] = (bUseRaySamples
					? OcclusionUnshieldedArea[Sample] : GeometricProjectedArea[Sample]) * 1.0e-4;
			}

			const FProjectedAreaFitResult Fit = FitProjectedAreaTensor(OcclusionDirections, ReferenceAreasM2);
			FDynamicWindProjectedAreaFit& BakedFit = OutBoneData[BoneIdx].SubtreeProjectedAreaFit;
			BakedFit.TensorDiagonal = Fit.TensorDiagonal;
			BakedFit.TensorOffDiagonal = Fit.TensorOffDiagonal;
			BakedFit.AreaScaleM2 = Fit.AreaScaleM2;
			BakedFit.RelativeRmsError = Fit.RelativeRmsError;
			BakedFit.MaxRelativeError = Fit.MaxRelativeError;
			BakedFit.bIsValid = Fit.bIsValid;
			BakedFit.bUsedRaySamples = bUseRaySamples;
			if (!Fit.bIsValid && PeakGeometricArea > 0.0)
			{
				UE_LOGF(LogDynamicWindMeshAnalyzer, Warning,
					"Projected-area calibration failed for bone %d; retaining geometric tensor fallback.", BoneIdx);
			}

			if (Fit.bIsValid && PeakGeometricArea > 0.0)
			{
				if (bUseRaySamples)
				{
					++RayFitCount;
				}
				else
				{
					++GeometricFitCount;
					UE_LOGF(LogDynamicWindMeshAnalyzer, Verbose,
						"Projected-area fit bone %d: geometric fallback, ray error %.1f%% of peak area.",
						BoneIdx, 100.0 * MaxSamplingError / PeakGeometricArea);
				}
				if (Fit.RelativeRmsError > 0.1f)
				{
					++PoorFitCount;
					UE_LOGF(LogDynamicWindMeshAnalyzer, Verbose,
						"Projected-area fit bone %d: RMS %.1f%%, max error %.1f%% of peak area.",
						BoneIdx, 100.0f * Fit.RelativeRmsError, 100.0f * Fit.MaxRelativeError);
				}
			}

			for (int32 DirIdx = 0; DirIdx < NumDirections; ++DirIdx)
			{
				const int32 Sample = BoneIdx * NumDirections + DirIdx;
				const double Unshielded = OcclusionUnshieldedArea[Sample];
				if (!bTraceOcclusion || Unshielded <= UE_KINDA_SMALL_NUMBER)
				{
					continue;   // No traced coverage or sheltering disabled: leave tau at zero.
				}

				const double Transmission = FMath::Clamp(OcclusionInterceptedArea[Sample] / Unshielded, 1.0e-6, 1.0);
				OcclusionTauSamples[Sample] = FMath::Clamp(
					float(-FMath::Loge(Transmission)), 0.0f, Settings.MaxOpticalDepth);
			}
		}

		UE_LOGF(LogDynamicWindMeshAnalyzer, Log,
			"Projected-area calibration: %d ray fits, %d geometric coverage fallbacks, %d fits above 10%% RMS error.",
			RayFitCount, GeometricFitCount, PoorFitCount);

		// Least-squares fit of the traced field to second-order SH. A finite direction set does not make
		// the SH basis exactly orthogonal, so solving the normal equations minimises reconstruction error
		// against the actual samples rather than assuming perfect quadrature. The Gram matrix depends only
		// on the shared direction set, so it is factored once and reused for every bone.
		constexpr int32 NumCoefficients = 9;

		TArray<float> BasisSamples;
		BasisSamples.SetNumUninitialized(NumDirections * NumCoefficients);
		double Gram[NumCoefficients][NumCoefficients] = {};
		for (int32 DirIdx = 0; DirIdx < NumDirections; ++DirIdx)
		{
			float Basis[NumCoefficients];
			DynamicWindOcclusionSHBasis(OcclusionDirections[DirIdx], Basis);
			for (int32 Row = 0; Row < NumCoefficients; ++Row)
			{
				BasisSamples[DirIdx * NumCoefficients + Row] = Basis[Row];
				for (int32 Col = 0; Col < NumCoefficients; ++Col)
				{
					Gram[Row][Col] += double(Basis[Row]) * double(Basis[Col]);
				}
			}
		}

		// Gauss-Jordan with partial pivoting into GramInverse.
		double GramInverse[NumCoefficients][NumCoefficients] = {};
		bool bGramInvertible = true;
		{
			double Work[NumCoefficients][NumCoefficients * 2] = {};
			for (int32 Row = 0; Row < NumCoefficients; ++Row)
			{
				for (int32 Col = 0; Col < NumCoefficients; ++Col)
				{
					Work[Row][Col] = Gram[Row][Col];
				}
				Work[Row][NumCoefficients + Row] = 1.0;
			}

			for (int32 Pivot = 0; Pivot < NumCoefficients && bGramInvertible; ++Pivot)
			{
				int32 BestRow = Pivot;
				for (int32 Row = Pivot + 1; Row < NumCoefficients; ++Row)
				{
					if (FMath::Abs(Work[Row][Pivot]) > FMath::Abs(Work[BestRow][Pivot]))
					{
						BestRow = Row;
					}
				}

				if (FMath::Abs(Work[BestRow][Pivot]) < 1.0e-12)
				{
					bGramInvertible = false;
					break;
				}

				if (BestRow != Pivot)
				{
					for (int32 Col = 0; Col < NumCoefficients * 2; ++Col)
					{
						Swap(Work[Pivot][Col], Work[BestRow][Col]);
					}
				}

				const double InvPivot = 1.0 / Work[Pivot][Pivot];
				for (int32 Col = 0; Col < NumCoefficients * 2; ++Col)
				{
					Work[Pivot][Col] *= InvPivot;
				}

				for (int32 Row = 0; Row < NumCoefficients; ++Row)
				{
					if (Row == Pivot)
					{
						continue;
					}
					const double Factor = Work[Row][Pivot];
					if (Factor == 0.0)
					{
						continue;
					}
					for (int32 Col = 0; Col < NumCoefficients * 2; ++Col)
					{
						Work[Row][Col] -= Factor * Work[Pivot][Col];
					}
				}
			}

			if (bGramInvertible)
			{
				for (int32 Row = 0; Row < NumCoefficients; ++Row)
				{
					for (int32 Col = 0; Col < NumCoefficients; ++Col)
					{
						GramInverse[Row][Col] = Work[Row][NumCoefficients + Col];
					}
				}
			}
			else
			{
				// Degenerate direction set: fall back to quadrature so the bake still produces a field.
				UE_LOG(LogDynamicWindMeshAnalyzer, Warning,
					TEXT("DynamicWind: occlusion SH Gram matrix is singular for '%s'; using quadrature projection."),
					Mesh ? *Mesh->GetName() : TEXT("UnknownMesh"));
			}
		}

		const double SphereMeasure = 4.0 * UE_DOUBLE_PI / double(NumDirections);
		for (int32 BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
		{
			double Projected[NumCoefficients] = {};
			for (int32 DirIdx = 0; DirIdx < NumDirections; ++DirIdx)
			{
				const double Tau = double(OcclusionTauSamples[BoneIdx * NumDirections + DirIdx]);
				if (Tau <= 0.0)
				{
					continue;
				}

				for (int32 Coeff = 0; Coeff < NumCoefficients; ++Coeff)
				{
					Projected[Coeff] += Tau * double(BasisSamples[DirIdx * NumCoefficients + Coeff]);
				}
			}

			FDynamicWindOcclusionSH& SH = OutBoneData[BoneIdx].DirectionalOcclusionSH;
			for (int32 Row = 0; Row < NumCoefficients; ++Row)
			{
				if (!bGramInvertible)
				{
					SH[Row] = float(Projected[Row] * SphereMeasure);
					continue;
				}

				double Solved = 0.0;
				for (int32 Col = 0; Col < NumCoefficients; ++Col)
				{
					Solved += GramInverse[Row][Col] * Projected[Col];
				}
				SH[Row] = float(Solved);
			}
		}
	}


	// Debug dump: one equirectangular tile per bone, raw traced field on the left and the SH
	// reconstruction on the right, so a bad trace and a bad fit are distinguishable at a glance.
	if (CVarDumpOcclusionAtlas.GetValueOnAnyThread() && OcclusionTauSamples.Num() > 0)
	{
		const int32 NumDirections = OcclusionDirections.Num();
		constexpr int32 TileW = 32;   // longitude samples
		constexpr int32 TileH = 16;   // latitude samples
		constexpr int32 Pad   = 1;
		const int32 CellW = TileW * 2 + Pad * 3;   // raw | fit
		const int32 CellH = TileH + Pad * 2;
		const int32 Columns = FMath::Max(1, FMath::CeilToInt(FMath::Sqrt(float(NumBones))));
		const int32 Rows    = FMath::DivideAndRoundUp(NumBones, Columns);
		const int32 ImageW  = Columns * CellW;
		const int32 ImageH  = Rows * CellH;

		TArray<FColor> Pixels;
		Pixels.Init(FColor(16, 16, 16, 255), ImageW * ImageH);

		// Transmission 0..1: blue sheltered, through cyan, green and yellow, to red fully exposed.
		// These stops must stay identical to the editor gizmo ramp, or the same bone reads as a
		// different colour in the viewport than in the atlas.
		auto HeatColor = [](float T) -> FColor
		{
			static const FLinearColor HeatStops[] = {
				FLinearColor(0.05f, 0.10f, 1.00f),
				FLinearColor(0.00f, 0.90f, 1.00f),
				FLinearColor(0.10f, 1.00f, 0.20f),
				FLinearColor(1.00f, 0.90f, 0.00f),
				FLinearColor(1.00f, 0.10f, 0.00f),
			};
			constexpr int32 NumStops = UE_ARRAY_COUNT(HeatStops);

			const float Scaled = FMath::Clamp(T, 0.0f, 1.0f) * float(NumStops - 1);
			const int32 Low    = FMath::Clamp(int32(Scaled), 0, NumStops - 2);
			const FLinearColor Blended = FMath::Lerp(HeatStops[Low], HeatStops[Low + 1], Scaled - float(Low));
			return FColor(
				uint8(FMath::Clamp(Blended.R, 0.0f, 1.0f) * 255.0f),
				uint8(FMath::Clamp(Blended.G, 0.0f, 1.0f) * 255.0f),
				uint8(FMath::Clamp(Blended.B, 0.0f, 1.0f) * 255.0f),
				255);
		};

		for (int32 BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
		{
			const int32 CellX = (BoneIdx % Columns) * CellW;
			const int32 CellY = (BoneIdx / Columns) * CellH;
			const FDynamicWindOcclusionSH& SH = OutBoneData[BoneIdx].DirectionalOcclusionSH;

			for (int32 Y = 0; Y < TileH; ++Y)
			{
				// Equirectangular: Y is polar angle, X is azimuth over the full sphere.
				const float Theta = UE_PI * (Y + 0.5f) / float(TileH);
				const float SinTheta = FMath::Sin(Theta);
				const float CosTheta = FMath::Cos(Theta);

				for (int32 X = 0; X < TileW; ++X)
				{
					const float Phi = 2.0f * UE_PI * (X + 0.5f) / float(TileW);
					const FVector3f Dir(SinTheta * FMath::Cos(Phi), SinTheta * FMath::Sin(Phi), CosTheta);

					// Tiles are indexed by the direction wind ARRIVES FROM, which is how a reader
					// naturally interprets them, while the baked field is indexed by the direction wind
					// FLOWS. Negate once here so the atlas and the viewport gizmo agree.
					const FVector3f ArrivalDir = -Dir;

					// Raw: nearest traced sample. Nearest rather than interpolated on purpose -- the
					// Voronoi structure makes the actual sample coverage visible.
					float BestDot = -2.0f;
					float RawTau  = 0.0f;
					for (int32 DirIdx = 0; DirIdx < NumDirections; ++DirIdx)
					{
						const float D = FVector3f::DotProduct(ArrivalDir, OcclusionDirections[DirIdx]);
						if (D > BestDot)
						{
							BestDot = D;
							RawTau  = OcclusionTauSamples[BoneIdx * NumDirections + DirIdx];
						}
					}

					const float FitTau = DynamicWindEvaluateOcclusionSH(SH, ArrivalDir);

					const int32 RowBase = (CellY + Pad + Y) * ImageW;
					Pixels[RowBase + CellX + Pad + X]                 = HeatColor(FMath::Exp(-RawTau));
					Pixels[RowBase + CellX + Pad * 2 + TileW + X]     = HeatColor(FMath::Exp(-FitTau));
				}
			}
		}

		// Uncompressed 32-bit TGA: no image module dependency, opens anywhere.
		TArray<uint8> Tga;
		Tga.Reserve(18 + Pixels.Num() * 4);
		const uint8 Header[18] = {
			0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0,
			uint8(ImageW & 0xFF), uint8((ImageW >> 8) & 0xFF),
			uint8(ImageH & 0xFF), uint8((ImageH >> 8) & 0xFF),
			32, 32 };  // 32 bpp, origin top-left
		Tga.Append(Header, 18);
		for (const FColor& Pixel : Pixels)
		{
			Tga.Add(Pixel.B);
			Tga.Add(Pixel.G);
			Tga.Add(Pixel.R);
			Tga.Add(Pixel.A);
		}

		const FString MeshName = Mesh ? Mesh->GetName() : TEXT("UnknownMesh");
		const FString AtlasPath = FPaths::ProjectSavedDir() / TEXT("DynamicWind") /
			FString::Printf(TEXT("%s_OcclusionAtlas.tga"), *MeshName);
		if (FFileHelper::SaveArrayToFile(Tga, *AtlasPath))
		{
			UE_LOG(LogDynamicWindMeshAnalyzer, Log,
				TEXT("DynamicWind: wrote occlusion atlas for '%s' (%d bones, %d directions, %d occluder triangles) to %s"),
				*MeshName, NumBones, NumDirections, OcclusionTriangleCount, *AtlasPath);
		}
		else
		{
			UE_LOG(LogDynamicWindMeshAnalyzer, Warning,
				TEXT("DynamicWind: failed to write occlusion atlas to %s"), *AtlasPath);
		}
	}


	if (GeometrylessBoneCount > 0)
	{
		UE_LOG(LogDynamicWindMeshAnalyzer, Log,
			TEXT("DynamicWind: %d of %d bones own no skinned geometry; their mass was floored to a thin rod ")
			TEXT("(MinBoneCrossSectionRadius=%.3g m) so they do not act as free hinges."),
			GeometrylessBoneCount, NumBones, Settings.MinBoneCrossSectionRadius);
	}

	const UDynamicWindSkeletalData* SkeletalData = nullptr;
	if (Mesh)
	{
		SkeletalData = const_cast<USkeletalMesh*>(Mesh)->GetAssetUserData<UDynamicWindSkeletalData>();
	}

	auto IsTrunkBoneIdx = [SkeletalData](int32 BoneIdx) -> bool
	{
		return SkeletalData ? SkeletalData->IsTrunkBone(BoneIdx) : false;
	};

	auto GetGroupIdx = [SkeletalData](int32 BoneIdx) -> int32
	{
		return SkeletalData ? SkeletalData->GetBoneSimulationGroupIndex(BoneIdx) : 0;
	};

	// === Pass 4: bottom-up subtree compounding. ===
	// Walk bones in reverse so children are fully resolved before their parent. Each bone
	// starts with its own self values stored in subtree slots; reverse pass merges every
	// child's subtree into its parent's via parallel-axis-around-combined-COM math. Drag
	// area + drag-weighted CoP accumulate (area-weighted for CoP, mass-weighted for COM).
	for (int32 BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
	{
		FDynamicWindMeshBoneData& Bone = OutBoneData[BoneIdx];
		Bone.SubtreeMass                   = Bone.Mass;
		Bone.SubtreeDragArea               = Bone.DragArea;
		Bone.SubtreePhysicalArea           = Bone.PhysicalArea;
		Bone.SubtreeLeafArea               = Bone.LeafArea;
		Bone.SubtreeLeafFraction           = (Bone.PhysicalArea > UE_KINDA_SMALL_NUMBER)
			? Bone.LeafArea / Bone.PhysicalArea : 0.0f;
		Bone.SubtreeInertiaAboutCOM        = Bone.GetRodInertiaAboutCenterOfMass();
		Bone.SubtreeCenterOfMassOffset   = (BindPosCS[BoneIdx] + Bone.CenterOfMassOffset) * Bone.Mass;
		Bone.SubtreeCenterOfPressureOffset = (BindPosCS[BoneIdx] + Bone.CenterOfPressureOffset) * Bone.DragArea;
		Bone.SubtreeDirectionalArea = Bone.DirectionalArea;
		Bone.SubtreeDirectionalArea.AxisCenterOfPressureX = (BindPosCS[BoneIdx] + Bone.DirectionalArea.AxisCenterOfPressureX) * Bone.DirectionalArea.TensorDiagonal.X;
		Bone.SubtreeDirectionalArea.AxisCenterOfPressureY = (BindPosCS[BoneIdx] + Bone.DirectionalArea.AxisCenterOfPressureY) * Bone.DirectionalArea.TensorDiagonal.Y;
		Bone.SubtreeDirectionalArea.AxisCenterOfPressureZ = (BindPosCS[BoneIdx] + Bone.DirectionalArea.AxisCenterOfPressureZ) * Bone.DirectionalArea.TensorDiagonal.Z;
	}

	for (int32 BoneIdx = NumBones - 1; BoneIdx >= 0; --BoneIdx)
	{
		const int32 ParentIdx = RefSkeleton.GetParentIndex(BoneIdx);
		if (ParentIdx == INDEX_NONE)
		{
			continue;
		}

		FDynamicWindMeshBoneData& ChildBone  = OutBoneData[BoneIdx];
		FDynamicWindMeshBoneData& ParentBone = OutBoneData[ParentIdx];

		const float ParentMass = ParentBone.SubtreeMass;
		const float ChildMass  = ChildBone.SubtreeMass;
		const float NewMass    = ParentMass + ChildMass;

		if (NewMass > UE_KINDA_SMALL_NUMBER)
		{
			const FVector3f ParentSumCm = ParentBone.SubtreeCenterOfMassOffset;
			const FVector3f ChildSumCm  = ChildBone.SubtreeCenterOfMassOffset;
			const FVector3f NewSumCm    = ParentSumCm + ChildSumCm;
			const FVector3f NewCOMCm    = NewSumCm / NewMass;

			const FVector3f ParentCOMCm = (ParentMass > UE_KINDA_SMALL_NUMBER) ? (ParentSumCm / ParentMass) : NewCOMCm;
			const FVector3f ChildCOMCm  = (ChildMass  > UE_KINDA_SMALL_NUMBER) ? (ChildSumCm  / ChildMass)  : NewCOMCm;

			const float DistSqParentM = FVector3f::DistSquared(ParentCOMCm, NewCOMCm) * 1.0e-4f;
			const float DistSqChildM  = FVector3f::DistSquared(ChildCOMCm,  NewCOMCm) * 1.0e-4f;

			ParentBone.SubtreeInertiaAboutCOM =
				  ParentBone.SubtreeInertiaAboutCOM + ParentMass * DistSqParentM
				+ ChildBone.SubtreeInertiaAboutCOM  + ChildMass  * DistSqChildM;

			ParentBone.SubtreeMass                 = NewMass;
			ParentBone.SubtreeCenterOfMassOffset = NewSumCm;
		}

		const float ParentArea = ParentBone.SubtreePhysicalArea;
		const float ChildArea = ChildBone.SubtreePhysicalArea;
		const float CombinedArea = ParentArea + ChildArea;
		ParentBone.SubtreeDragArea               += ChildBone.SubtreeDragArea;
		ParentBone.SubtreePhysicalArea = CombinedArea;
		ParentBone.SubtreeLeafArea += ChildBone.SubtreeLeafArea;
		ParentBone.SubtreeLeafFraction = (CombinedArea > UE_KINDA_SMALL_NUMBER)
			? ParentBone.SubtreeLeafArea / CombinedArea : 0.0f;
		ParentBone.SubtreeCenterOfPressureOffset += ChildBone.SubtreeCenterOfPressureOffset;

		ParentBone.SubtreeDirectionalArea.TensorDiagonal += ChildBone.SubtreeDirectionalArea.TensorDiagonal;
		ParentBone.SubtreeDirectionalArea.TensorOffDiagonal += ChildBone.SubtreeDirectionalArea.TensorOffDiagonal;
		ParentBone.SubtreeDirectionalArea.AxisCenterOfPressureX += ChildBone.SubtreeDirectionalArea.AxisCenterOfPressureX;
		ParentBone.SubtreeDirectionalArea.AxisCenterOfPressureY += ChildBone.SubtreeDirectionalArea.AxisCenterOfPressureY;
		ParentBone.SubtreeDirectionalArea.AxisCenterOfPressureZ += ChildBone.SubtreeDirectionalArea.AxisCenterOfPressureZ;

		// Cuts the path length at simulation group boundaries.
		if (GetGroupIdx(BoneIdx) == GetGroupIdx(ParentIdx))
		{
			ParentBone.LongestPathArcLength = FMath::Max(
				ParentBone.LongestPathArcLength,
				ChildBone.LengthInMeters + ChildBone.LongestPathArcLength);
		}
	}

	// === Pass 4b: convert per-bone leaf reach into longest-path-through-bone arc length. ===
	{
		TArray<float> DistFromRoot;
		DistFromRoot.Init(0.0f, NumBones);
		for (int32 BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
		{
			FDynamicWindMeshBoneData& Bone = OutBoneData[BoneIdx];
			const int32 ParentIdx = RefSkeleton.GetParentIndex(BoneIdx);
			const bool bParentInSameGroup = (ParentIdx != INDEX_NONE) && (GetGroupIdx(ParentIdx) == GetGroupIdx(BoneIdx));
			DistFromRoot[BoneIdx] = (bParentInSameGroup ? DistFromRoot[ParentIdx] : 0.0f) + Bone.LengthInMeters;

			// LongestPathArcLength currently holds the leaf reach from this bone's tip (Pass 4).
			Bone.LongestPathArcLength += DistFromRoot[BoneIdx];
		}
	}

	// Convert mass- and area-weighted absolute sums to bone-relative offsets.
	for (int32 BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
	{
		FDynamicWindMeshBoneData& Bone = OutBoneData[BoneIdx];
		FDynamicWindProjectedAreaFit& Fit = Bone.SubtreeProjectedAreaFit;
		if (Fit.bIsValid)
		{
			const float AreaRatio = Bone.SubtreeDragArea > 0.0f ? Fit.AreaScaleM2 / Bone.SubtreeDragArea : 0.0f;
			const float PackedAreaRatio = FFloat16(AreaRatio).GetFloat();
			if (!FMath::IsFinite(PackedAreaRatio) || PackedAreaRatio <= 0.0f)
			{
				Fit.bIsValid = false;
				UE_LOGF(LogDynamicWindMeshAnalyzer, Warning,
					"Projected-area fit bone %d cannot represent its area scale in the GPU ratio field.", BoneIdx);
			}
		}

		if (Bone.SubtreeMass > UE_KINDA_SMALL_NUMBER)
		{
			Bone.SubtreeCenterOfMassOffset = (Bone.SubtreeCenterOfMassOffset / Bone.SubtreeMass) - BindPosCS[BoneIdx];
		}

		if (Bone.SubtreeDragArea > UE_KINDA_SMALL_NUMBER)
		{
			Bone.SubtreeCenterOfPressureOffset = (Bone.SubtreeCenterOfPressureOffset / Bone.SubtreeDragArea) - BindPosCS[BoneIdx];
		}

		const FVector3f SubtreeDiag = Bone.SubtreeDirectionalArea.TensorDiagonal;
		Bone.SubtreeDirectionalArea.AxisCenterOfPressureX = (SubtreeDiag.X > UE_KINDA_SMALL_NUMBER) ? (Bone.SubtreeDirectionalArea.AxisCenterOfPressureX / SubtreeDiag.X) - BindPosCS[BoneIdx] : Bone.CenterOfPressureOffset;
		Bone.SubtreeDirectionalArea.AxisCenterOfPressureY = (SubtreeDiag.Y > UE_KINDA_SMALL_NUMBER) ? (Bone.SubtreeDirectionalArea.AxisCenterOfPressureY / SubtreeDiag.Y) - BindPosCS[BoneIdx] : Bone.CenterOfPressureOffset;
		Bone.SubtreeDirectionalArea.AxisCenterOfPressureZ = (SubtreeDiag.Z > UE_KINDA_SMALL_NUMBER) ? (Bone.SubtreeDirectionalArea.AxisCenterOfPressureZ / SubtreeDiag.Z) - BindPosCS[BoneIdx] : Bone.CenterOfPressureOffset;
	}

	return true;
}

bool GatherAssemblyGeometry(
	const USkeletalMesh* Mesh,
	FMeshAssemblySnapshot& OutSnapshot,
	FString* OutError)
{
	OutSnapshot.Parts.Reset();
	OutSnapshot.Nodes.Reset();

	if (!Mesh)
	{
		if (OutError) { *OutError = TEXT("Mesh is null"); }
		return false;
	}

	// No assembly data is the common case (a plain foliage skeletal mesh); succeed with an empty snapshot.
	const FNaniteAssemblyData& AssemblyData = Mesh->GetNaniteSettings().NaniteAssemblyData;
	if (!AssemblyData.IsValid())
	{
		return true;
	}

	const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
	const int32 NumBones = RefSkeleton.GetNum();
	if (NumBones == 0)
	{
		if (OutError) { *OutError = TEXT("Mesh has no bones"); }
		return false;
	}

	// Component-space bind pose per bone, matching the space the base-mesh analysis integrates in.
	// Reused to place BoneRelative nodes (see the weighted-bind-pose composition below).
	TArray<FMatrix44f> ComponentSpaceRefPose;
	ComponentSpaceRefPose.SetNum(NumBones);
	for (int32 BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
	{
		ComponentSpaceRefPose[BoneIdx] = FMatrix44f(ComputeComponentSpaceTransform(RefSkeleton, BoneIdx).ToMatrixWithScale());
	}

	// Copy each part's source geometry. AssemblyData.Parts and the cached reference meshes are 1:1
	// by construction (RecacheNaniteAssemblyReferences fills the cache per part, in order).
	const TArray<TObjectPtr<USkeletalMesh>>& ReferenceMeshes = Mesh->GetCachedNaniteAssemblyReferences();
	const int32 NumParts = AssemblyData.Parts.Num();
	OutSnapshot.Parts.SetNum(NumParts);

	for (int32 PartIdx = 0; PartIdx < NumParts; ++PartIdx)
	{
		USkeletalMesh* PartMesh = ReferenceMeshes.IsValidIndex(PartIdx) ? ReferenceMeshes[PartIdx].Get() : nullptr;
		if (!PartMesh)
		{
			if (OutError)
			{
				*OutError = FString::Printf(TEXT("Nanite assembly part %d (%s) failed to resolve"),
					PartIdx, *AssemblyData.Parts[PartIdx].MeshObjectPath.ToString());
			}
			return false;
		}

		const FMeshDescription* PartMeshDescription = PartMesh->GetMeshDescription(0);
		if (!PartMeshDescription)
		{
			if (OutError)
			{
				*OutError = FString::Printf(TEXT("Nanite assembly part %s has no source data (Mesh Description)"),
					*PartMesh->GetName());
			}
			return false;
		}

		FMeshAssemblyPartGeometry& OutPart = OutSnapshot.Parts[PartIdx];
		OutPart.MeshDescription = *PartMeshDescription;

		for (const FSkeletalMaterial& SkeletalMaterial : PartMesh->GetMaterials())
		{
			if (SkeletalMaterial.MaterialInterface != nullptr)
			{
				OutPart.SlotTwoSidedFlags.Add(
					SkeletalMaterial.MaterialSlotName,
					SkeletalMaterial.MaterialInterface->IsTwoSided() ? 1 : 0);
			}
		}
	}

	// Resolve each node into an owner bone and a part-local -> component-space transform.
	OutSnapshot.Nodes.Reserve(AssemblyData.Nodes.Num());
	for (const FNaniteAssemblyNode& Node : AssemblyData.Nodes)
	{
		if (!AssemblyData.Parts.IsValidIndex(Node.PartIndex))
		{
			continue;
		}

		// Owner bone = the node's dominant (max-weight) bone influence. Nodes with no valid influence
		// can't be attributed to a bone, so they're skipped for physics purposes.
		int32 OwnerBone = INDEX_NONE;
		float BestWeight = 0.0f;
		for (const FNaniteAssemblyBoneInfluence& Influence : Node.BoneInfluences)
		{
			if (Influence.BoneIndex >= 0 && Influence.BoneIndex < NumBones && Influence.BoneWeight > BestWeight)
			{
				BestWeight = Influence.BoneWeight;
				OwnerBone = Influence.BoneIndex;
			}
		}
		if (OwnerBone == INDEX_NONE)
		{
			continue;
		}

		FMatrix44f PartToComponent = Node.Transform.ToMatrixWithScale();
		if (Node.TransformSpace == ENaniteAssemblyNodeTransformSpace::BoneRelative)
		{
			float TotalWeight = 0.0f;
			for (const FNaniteAssemblyBoneInfluence& Influence : Node.BoneInfluences)
			{
				if (!FMath::IsNearlyZero(Influence.BoneWeight) && ComponentSpaceRefPose.IsValidIndex(Influence.BoneIndex))
				{
					TotalWeight += Influence.BoneWeight;
				}
			}

			if (TotalWeight > UE_KINDA_SMALL_NUMBER)
			{
				const float InvTotalWeight = 1.0f / TotalWeight;
				FMatrix44f WeightedBindPose(ForceInitToZero);
				for (const FNaniteAssemblyBoneInfluence& Influence : Node.BoneInfluences)
				{
					if (!FMath::IsNearlyZero(Influence.BoneWeight) && ComponentSpaceRefPose.IsValidIndex(Influence.BoneIndex))
					{
						WeightedBindPose += ComponentSpaceRefPose[Influence.BoneIndex] * (Influence.BoneWeight * InvTotalWeight);
					}
				}
				PartToComponent = PartToComponent * WeightedBindPose;
			}
		}

		FMeshAssemblyNodeInstance& OutNode = OutSnapshot.Nodes.AddDefaulted_GetRef();
		OutNode.PartIndex = Node.PartIndex;
		OutNode.OwnerBoneIndex = OwnerBone;
		OutNode.PartToComponent = PartToComponent;
	}

	return true;
}

} // namespace UE::DynamicWind

#endif // WITH_EDITOR
