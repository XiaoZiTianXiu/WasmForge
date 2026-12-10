// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "SkeletalMesh/SkeletalMeshToolsHelper.h"

#include "BoneWeights.h"
#include "SkeletalMeshAttributes.h"
#include "Components/BaseDynamicMeshComponent.h"
#include "Components/DynamicMeshComponent.h"
#include "DynamicMesh/DynamicVertexSkinWeightsAttribute.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Parameterization/MeshPlanarSymmetry.h"
#include "Async/ParallelFor.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "DynamicMesh/MeshNormals.h"
#include "MeshModelingToolsEditorOnly.h"
#include "MeshQueries.h"

#include <atomic>

void SkeletalMeshToolsHelper::SetupPreviewTangentMode(UDynamicMeshComponent* Component)
{
	using namespace UE::Geometry;

	if (!Component)
	{
		return;
	}

	const FDynamicMesh3* Mesh = Component->GetMesh();
	if (Mesh && Mesh->Attributes() && Mesh->Attributes()->HasTangentSpace())
	{
		// HasTangentSpace only checks overlay existence. The MeshDescription tangent
		// attribute is always present and gets copied through the converter even when the
		// artist didn't export tangents — in that case the overlay holds all-zero vectors.
		// Spot-check the first valid element: non-zero => real imported tangents (leave
		// at Default); zero => junk, fall through to AutoCalculated.
		const FDynamicMeshNormalOverlay* TangentOverlay = Mesh->Attributes()->PrimaryTangents();
		if (TangentOverlay && TangentOverlay->ElementCount() > 0)
		{
			for (int32 ElementID = 0; ElementID <= TangentOverlay->MaxElementID(); ++ElementID)
			{
				if (TangentOverlay->IsElement(ElementID))
				{
					if (!TangentOverlay->GetElement(ElementID).IsNearlyZero())
					{
						return;
					}
					break;
				}
			}
		}
	}

	Component->SetTangentsType(EDynamicMeshComponentTangentsMode::AutoCalculated);
}

void SkeletalMeshToolsHelper::GetUnposedMesh(
	TFunctionRef<void(FVertInfo, const FVector&)> WriteFunc,
	TFunctionRef<FVector(int32)> GetPosedVertexFunc,
	const FDynamicMesh3& SourceMesh,
	const TArray<FMatrix>& BoneMatrices,
	FName SkinWeightProfile,
	const TMap<FName, float>& MorphTargetWeights,
	const TArray<int32>& VertArray
	)
{

	using namespace UE::Geometry;
	using namespace UE::AnimationCore;

	SkinWeightProfile = SkinWeightProfile == NAME_None ? FSkeletalMeshAttributes::DefaultSkinWeightProfileName : SkinWeightProfile;
	FDynamicMeshVertexSkinWeightsAttribute* SkinWeightAttribute = SourceMesh.Attributes()->GetSkinWeightsAttribute(SkinWeightProfile);

	bool bHasVertSelection = VertArray.Num() > 0;
	int32 NumToProcess = bHasVertSelection ? VertArray.Num() : SourceMesh.MaxVertexID();
	
	ParallelFor(NumToProcess, [&](int32 Index)
		{
			int32 VertID = bHasVertSelection ? VertArray[Index] : Index;
			
			if (!SourceMesh.IsVertex(VertID))
			{
				return;
			}
				
			FBoneWeights BoneWeights;
			SkinWeightAttribute->GetValue(VertID, BoneWeights);
			
			FMatrix SkinMatrix = FMatrix(FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector);
			SkinMatrix.M[3][3] = 0.0f;

			for (const FBoneWeight& BW : BoneWeights)
			{
				SkinMatrix += BoneMatrices[BW.GetBoneIndex()] * BW.GetWeight();
			}
			FVector PosedVertPos = GetPosedVertexFunc(VertID);
				
			FVector UnposedVertPos = SkinMatrix.Inverse().TransformPosition(PosedVertPos);

			for (const TPair<FName, float>& MorphTargetWeight : MorphTargetWeights)
			{
				if (!FMath::IsNearlyZero(MorphTargetWeight.Value))
				{
					const FDynamicMeshMorphTargetAttribute* MorphTargetAttribute =
						SourceMesh.Attributes()->GetMorphTargetAttribute(MorphTargetWeight.Key);

					if (ensure(MorphTargetAttribute))
					{
						FVector Delta;
						MorphTargetAttribute->GetValue(VertID, Delta);
				
						UnposedVertPos += MorphTargetWeight.Value * Delta * (-1.0f);
					}
				}
			}

			FVertInfo Info = {
				bHasVertSelection ? Index : INDEX_NONE,
				VertID,
			};
			
			WriteFunc(Info, UnposedVertPos);
		});
}

void SkeletalMeshToolsHelper::GetPosedMesh(
	TFunctionRef<void(FVertInfo, const FVector&)> WriteFunc, 
	const FDynamicMesh3& SourceMesh,
	const TArray<FMatrix>& BoneMatrices,
	FName SkinWeightProfile,
	const TMap<FName, float>& MorphTargetWeights,
	const TArray<int32>& VertArray
	)
{
	using namespace UE::Geometry;
	using namespace UE::AnimationCore;

	SkinWeightProfile = SkinWeightProfile == NAME_None
		? FSkeletalMeshAttributes::DefaultSkinWeightProfileName
		: SkinWeightProfile;

	// Tolerate malformed input from procedural / blueprint-generated meshes:
	//  - missing attribute set                  -> no morph or skin work; vertex stays at input position
	//  - missing skin weight attribute          -> no skin step; vertex stays at morph-deformed input
	//  - empty BoneWeights for a vertex         -> no skin step; vertex stays at morph-deformed input
	//  - bone index out of range                -> that weight is skipped, others still applied
	//  - total applied weight is zero           -> no skin transform (avoids collapsing to origin)
	//  - missing morph target attribute         -> that morph delta is skipped
	const FDynamicMeshAttributeSet* AttributeSet = SourceMesh.Attributes();
	FDynamicMeshVertexSkinWeightsAttribute* SkinWeightAttribute = AttributeSet
		? AttributeSet->GetSkinWeightsAttribute(SkinWeightProfile)
		: nullptr;

	const int32 NumBoneMatrices = BoneMatrices.Num();
	const bool bHasVertSelection = VertArray.Num() > 0;
	const int32 NumToProcess = bHasVertSelection ? VertArray.Num() : SourceMesh.MaxVertexID();

	ParallelFor(NumToProcess, [&](int32 Index)
		{
			const int32 VertID = bHasVertSelection ? VertArray[Index] : Index;
			if (!SourceMesh.IsVertex(VertID))
			{
				return;
			}

			FVector PosedVertPos = SourceMesh.GetVertex(VertID);

			if (AttributeSet)
			{
				for (const TPair<FName, float>& MorphTargetWeight : MorphTargetWeights)
				{
					if (FMath::IsNearlyZero(MorphTargetWeight.Value))
					{
						continue;
					}
					const FDynamicMeshMorphTargetAttribute* MorphTargetAttribute
						= AttributeSet->GetMorphTargetAttribute(MorphTargetWeight.Key);
					if (MorphTargetAttribute)
					{
						FVector Delta;
						MorphTargetAttribute->GetValue(VertID, Delta);
						PosedVertPos += MorphTargetWeight.Value * Delta;
					}
				}
			}

			if (SkinWeightAttribute)
			{
				FBoneWeights BoneWeights;
				SkinWeightAttribute->GetValue(VertID, BoneWeights);

				if (BoneWeights.Num() > 0)
				{
					FMatrix SkinMatrix(FVector::ZeroVector, FVector::ZeroVector,
						FVector::ZeroVector, FVector::ZeroVector);
					SkinMatrix.M[3][3] = 0.0f;

					float TotalAppliedWeight = 0.0f;
					for (const FBoneWeight& BoneWeight : BoneWeights)
					{
						const int32 BoneIndex = BoneWeight.GetBoneIndex();
						if (BoneIndex >= 0 && BoneIndex < NumBoneMatrices)
						{
							const float Weight = BoneWeight.GetWeight();
							SkinMatrix += BoneMatrices[BoneIndex] * Weight;
							TotalAppliedWeight += Weight;
						}
					}

					if (TotalAppliedWeight > UE_SMALL_NUMBER)
					{
						PosedVertPos = SkinMatrix.TransformPosition(PosedVertPos);
					}
				}
			}

			FVertInfo Info = {
				bHasVertSelection ? Index : INDEX_NONE,
				VertID,
			};
			WriteFunc(Info, PosedVertPos);
		});
}

TArray<FMatrix> SkeletalMeshToolsHelper::ComputeBoneMatrices(const TArray<FTransform>& ComponentSpaceTransformsRefPose,
	const TArray<FTransform>& ComponentSpaceTransforms)
{
	check(ComponentSpaceTransformsRefPose.Num() == ComponentSpaceTransforms.Num());
	
	TArray<FMatrix> BoneMatrices;
	BoneMatrices.SetNumUninitialized(ComponentSpaceTransforms.Num());
	for (int32 BoneIndex = 0; BoneIndex < ComponentSpaceTransforms.Num(); ++BoneIndex)
	{
		BoneMatrices[BoneIndex] =
				ComponentSpaceTransformsRefPose[BoneIndex].ToMatrixWithScale().Inverse() *
				ComponentSpaceTransforms[BoneIndex].ToMatrixWithScale();
	}

	return BoneMatrices;
}

void SkeletalMeshToolsHelper::FPoseChangeDetector::CheckPose(const TArray<FTransform>& ComponentSpaceTransforms,
	const TMap<FName, float>& MorphTargetWeights)
{
	auto HasPoseChanged = [&]()
		{
			if (ComponentSpaceTransforms.Num() != PreviousComponentSpaceTransforms.Num())
			{
				return true;
			}
				
			for (int32 BoneIndex=0; BoneIndex< ComponentSpaceTransforms.Num(); ++BoneIndex)
			{
				const FTransform& CurrentBoneTransform = ComponentSpaceTransforms[BoneIndex];
				const FTransform& PrevBoneTransform = PreviousComponentSpaceTransforms[BoneIndex];
				if (!CurrentBoneTransform.Equals(PrevBoneTransform))
				{
					return true;
				}
			}
				
			if (!MorphTargetWeights.OrderIndependentCompareEqual(PreviousMorphTargetWeights))
			{
				return true;
			}
				
			return false;
		};

	const bool bPoseChanged = HasPoseChanged();
	bool bNotify = bPoseChanged;
	if (bPoseChanged)
	{
		if (State == PoseStoppedChanging)
		{
			State = PoseJustChanged;
		}
		else if (State == PoseJustChanged)
		{
			State = PoseChanged;
		}
	}
	else
	{
		if (State != PoseStoppedChanging)
		{
			State = PoseStoppedChanging;
			bNotify = true;
		}
	}

	if (bNotify)
	{
		if (PreviousComponentSpaceTransforms.IsEmpty())
		{
			PreviousComponentSpaceTransforms = ComponentSpaceTransforms;
			PreviousMorphTargetWeights = MorphTargetWeights;
		}
	
		FPayload Payload = {
			State,
			ComponentSpaceTransforms,
			MorphTargetWeights,
			PreviousComponentSpaceTransforms,
			PreviousMorphTargetWeights
		};
	
		Notifier.Broadcast(Payload);	
	}

	if (bPoseChanged)
	{
		PreviousComponentSpaceTransforms = ComponentSpaceTransforms;
		PreviousMorphTargetWeights = MorphTargetWeights;	
	}
}

SkeletalMeshToolsHelper::FPoseChangeDetector::FNotifier& SkeletalMeshToolsHelper::FPoseChangeDetector::GetNotifier() { return Notifier; }


FString SkeletalMeshToolsHelper::FMeshMorphTargetChange::ToString() const
{
	return TEXT("Edited Morph Target");
}

void SkeletalMeshToolsHelper::FMeshMorphTargetChange::ApplyChangeToMesh(UE::Geometry::FDynamicMesh3* Mesh, bool bRevert) const
{
	using namespace UE::Geometry;

	FDynamicMeshMorphTargetAttribute* MorphTargetAttribute = Mesh->Attributes()->GetMorphTargetAttribute(MorphTargetName);
	if (!MorphTargetAttribute)
	{
		return;
	}

	const TArray<FVector>& Deltas = bRevert ? OldDeltas : NewDeltas;
	ParallelFor(Vertices.Num(), [&](int32 Index)
	{
		MorphTargetAttribute->SetValue(Vertices[Index], Deltas[Index]);
	});
}


namespace SkeletalMeshToolsHelper::Private
{
	static void SnapshotMorphDeltas(
		const UE::Geometry::FDynamicMesh3& Mesh,
		const UE::Geometry::FDynamicMeshMorphTargetAttribute& Attr,
		TArray<FVector>& OutDeltas)
	{
		OutDeltas.SetNumUninitialized(Mesh.MaxVertexID());
		ParallelFor(Mesh.MaxVertexID(), [&](int32 VID)
		{
			if (Mesh.IsVertex(VID))
			{
				Attr.GetValue(VID, OutDeltas[VID]);
			}
		});
	}

	// Diffs the post-edit attribute against the pre-edit snapshot to fill OutChange. Lets the
	// per-vertex algorithms above stay verbatim instead of having to capture before/after inline.
	static void CollectChangedDeltas(
		const UE::Geometry::FDynamicMesh3& Mesh,
		const UE::Geometry::FDynamicMeshMorphTargetAttribute& Attr,
		const TArray<FVector>& OldDeltas,
		FName MorphTargetName,
		SkeletalMeshToolsHelper::FMeshMorphTargetChange& OutChange)
	{
		OutChange.MorphTargetName = MorphTargetName;

		for (int32 VID : Mesh.VertexIndicesItr())
		{
			FVector NewDelta;
			Attr.GetValue(VID, NewDelta);
			if (!NewDelta.Equals(OldDeltas[VID]))
			{
				OutChange.Vertices.Add(VID);
				OutChange.OldDeltas.Add(OldDeltas[VID]);
				OutChange.NewDeltas.Add(NewDelta);
			}
		}
	}
}

SkeletalMeshToolsHelper::FMorphTargetSymmetryContext::FMorphTargetSymmetryContext(
	const UE::Geometry::FDynamicMesh3& InMesh,
	const UE::Geometry::FMeshPlanarSymmetry& InSymmetry)
	: Mesh(InMesh)
	, Symmetry(InSymmetry)
{
	using namespace UE::Geometry;

	const FFrame3d& SymmetryFrame = Symmetry.GetSymmetryFrame();
	const FVector3d PlaneNormal = SymmetryFrame.Z();

	constexpr bool bForceSameSizeWithGaps = true;
	TArray<int32> MirroredVertID;
	TArray<FVector3d> ProbePosition;
	for (int32 VertID : Mesh.VertexIndicesItr())
	{
		// GetMirrorVertexROI returns the pair for a positive-side (source) vert, the vert itself for
		// a paired negative-side vert, and INDEX_NONE for on-plane or unmatched verts.
		Symmetry.GetMirrorVertexROI({VertID}, MirroredVertID, bForceSameSizeWithGaps);
		if (MirroredVertID[0] != INDEX_NONE)
		{
			if (MirroredVertID[0] != VertID)
			{
				PositiveNegativePairs.Emplace(VertID, MirroredVertID[0]);
			}
			continue;
		}

		// The plane constraint only moves on-plane verts, which tells them apart from unmatched ones
		// without duplicating FMeshPlanarSymmetry's internal tolerance.
		const FVector3d Position = Mesh.GetVertex(VertID);
		ProbePosition.Reset();
		ProbePosition.Add(Position + PlaneNormal);
		Symmetry.ApplySymmetryPlaneConstraints({VertID}, ProbePosition);
		if (!ProbePosition[0].Equals(Position + PlaneNormal))
		{
			OnPlaneVertices.Add(VertID);
		}
		else if ((Position - SymmetryFrame.Origin).Dot(PlaneNormal) > 0.0)
		{
			UnpairedPositiveVertices.Add(VertID);
		}
		else
		{
			UnpairedNegativeVertices.Add(VertID);
		}
	}

	VertexAreas.SetNumZeroed(Mesh.MaxVertexID());
	for (int32 TriID : Mesh.TriangleIndicesItr())
	{
		const double ThirdArea = Mesh.GetTriArea(TriID) / 3.0;
		const FIndex3i Triangle = Mesh.GetTriangle(TriID);
		VertexAreas[Triangle.A] += ThirdArea;
		VertexAreas[Triangle.B] += ThirdArea;
		VertexAreas[Triangle.C] += ThirdArea;
	}

	if (UnpairedPositiveVertices.IsEmpty() && UnpairedNegativeVertices.IsEmpty())
	{
		return;
	}

	// Min/max over the corners so triangles straddling the plane count for both sides.
	TriangleMinSignedDistances.SetNumZeroed(Mesh.MaxTriangleID());
	TriangleMaxSignedDistances.SetNumZeroed(Mesh.MaxTriangleID());
	for (int32 TriID : Mesh.TriangleIndicesItr())
	{
		FVector3d A, B, C;
		Mesh.GetTriVertices(TriID, A, B, C);
		const double DistanceA = (A - SymmetryFrame.Origin).Dot(PlaneNormal);
		const double DistanceB = (B - SymmetryFrame.Origin).Dot(PlaneNormal);
		const double DistanceC = (C - SymmetryFrame.Origin).Dot(PlaneNormal);
		TriangleMinSignedDistances[TriID] = FMath::Min3(DistanceA, DistanceB, DistanceC);
		TriangleMaxSignedDistances[TriID] = FMath::Max3(DistanceA, DistanceB, DistanceC);
	}

	double EdgeLengthSum = 0.0;
	int32 EdgeCount = 0;
	for (int32 EdgeID : Mesh.EdgeIndicesItr())
	{
		const FIndex2i EdgeV = Mesh.GetEdgeV(EdgeID);
		EdgeLengthSum += FVector3d::Distance(Mesh.GetVertex(EdgeV.A), Mesh.GetVertex(EdgeV.B));
		++EdgeCount;
	}
	MeanEdgeLength = EdgeCount > 0 ? EdgeLengthSum / EdgeCount : 0.0;

	Spatial = MakePimpl<FDynamicMeshAABBTree3>(&Mesh, true);
}

bool SkeletalMeshToolsHelper::FMorphTargetSymmetryContext::SampleMirroredDelta(
	int32 VertexID,
	bool bSourceIsPositiveSide,
	TConstArrayView<FVector> Deltas,
	FVector& OutDelta) const
{
	using namespace UE::Geometry;

	if (!Spatial)
	{
		return false;
	}

	const FVector3d Position = Mesh.GetVertex(VertexID);
	const FVector3d MirroredPosition = Symmetry.GetMirroredPosition(Position);
	const FVector3d MirroredNormal = Symmetry.GetMirroredAxis(FMeshNormals::ComputeVertexNormal(Mesh, VertexID));

	// Further than a couple of edges means no mirrored counterpart (e.g. an asymmetric part).
	// Local edges keep the limit fair in coarse regions.
	double LocalEdgeLengthSum = 0.0;
	int32 LocalEdgeCount = 0;
	for (int32 NeighborVertID : Mesh.VtxVerticesItr(VertexID))
	{
		LocalEdgeLengthSum += FVector3d::Distance(Position, Mesh.GetVertex(NeighborVertID));
		++LocalEdgeCount;
	}
	const double LocalMeanEdgeLength = LocalEdgeCount > 0 ? LocalEdgeLengthSum / LocalEdgeCount : 0.0;
	const double MaxSampleDistance = 2.0 * FMath::Max(MeanEdgeLength, LocalMeanEdgeLength);

	// Facing check keeps e.g. an upper-lip vert from sampling the lower lip; skipped if the normal is degenerate.
	const bool bCheckFacing = MirroredNormal.SquaredLength() > 0.5;
	IMeshSpatial::FQueryOptions QueryOptions(MaxSampleDistance, [this, bSourceIsPositiveSide, bCheckFacing, MirroredNormal](int32 TriID)
	{
		const bool bIsOnSourceSide = bSourceIsPositiveSide ? TriangleMaxSignedDistances[TriID] >= 0.0 : TriangleMinSignedDistances[TriID] <= 0.0;
		return bIsOnSourceSide && (!bCheckFacing || Mesh.GetTriNormal(TriID).Dot(MirroredNormal) > 0.0);
	});

	double NearestDistanceSqr = 0.0;
	const int32 NearestTriID = Spatial->FindNearestTriangle(MirroredPosition, NearestDistanceSqr, QueryOptions);
	if (NearestTriID == IndexConstants::InvalidID)
	{
		return false;
	}

	const FDistPoint3Triangle3d Distance = TMeshQueries<FDynamicMesh3>::TriangleDistance(Mesh, NearestTriID, MirroredPosition);
	const FIndex3i Triangle = Mesh.GetTriangle(NearestTriID);
	const FVector3d& BaryCoords = Distance.TriangleBaryCoords;
	const FVector SampledDelta = BaryCoords.X * Deltas[Triangle.A] + BaryCoords.Y * Deltas[Triangle.B] + BaryCoords.Z * Deltas[Triangle.C];

	OutDelta = Symmetry.GetMirroredAxis(SampledDelta);
	return true;
}

void SkeletalMeshToolsHelper::MirrorMorphTargetOnMesh(
	UE::Geometry::FDynamicMesh3& Mesh,
	FName MorphTargetName,
	const FMorphTargetSymmetryContext& Context,
	FMeshMorphTargetChange* OutDeltaChange)
{
	using namespace UE::Geometry;

	FDynamicMeshMorphTargetAttribute* MorphTargetAttribute = Mesh.Attributes()->GetMorphTargetAttribute(MorphTargetName);
	if (!MorphTargetAttribute)
	{
		return;
	}

	// Every pass reads from the snapshot so the in-place writes don't depend on iteration order.
	TArray<FVector> OldDeltas;
	Private::SnapshotMorphDeltas(Mesh, *MorphTargetAttribute, OldDeltas);

	// Area-weighted so the more densely tessellated side doesn't win by vertex count.
	double PositiveSideMagnitude = 0.0, NegativeSideMagnitude = 0.0;
	for (const TPair<int32, int32>& Pair : Context.PositiveNegativePairs)
	{
		PositiveSideMagnitude += OldDeltas[Pair.Key].Size() * Context.VertexAreas[Pair.Key];
		NegativeSideMagnitude += OldDeltas[Pair.Value].Size() * Context.VertexAreas[Pair.Value];
	}

	for (int32 VertID : Context.UnpairedPositiveVertices)
	{
		PositiveSideMagnitude += OldDeltas[VertID].Size() * Context.VertexAreas[VertID];
	}

	for (int32 VertID : Context.UnpairedNegativeVertices)
	{
		NegativeSideMagnitude += OldDeltas[VertID].Size() * Context.VertexAreas[VertID];
	}

	// The shape may have been authored on either side (e.g. smile_l vs smile_r)
	// so copy from whichever side carries it rather than assuming the positive side.
	const bool bPositiveSideIsSource = PositiveSideMagnitude >= NegativeSideMagnitude;
	const FMeshPlanarSymmetry& Symmetry = Context.Symmetry;

	// Snap on-plane deltas first so sampling below reads the constrained values. OldDeltas stays untouched for undo.
	TArray<FVector> SourceDeltas = OldDeltas;
	ParallelFor(Context.OnPlaneVertices.Num(), [&Context, &SourceDeltas, &Symmetry, &Mesh, MorphTargetAttribute](int32 Index)
	{
		const int32 VertID = Context.OnPlaneVertices[Index];
		const FVector Position = Mesh.GetVertex(VertID);

		TArray<FVector> ConstrainedPosition;
		ConstrainedPosition.Add(Position + SourceDeltas[VertID]);
		Symmetry.ApplySymmetryPlaneConstraints({VertID}, ConstrainedPosition);

		SourceDeltas[VertID] = ConstrainedPosition[0] - Position;
		MorphTargetAttribute->SetValue(VertID, SourceDeltas[VertID]);
	});

	ParallelFor(Context.PositiveNegativePairs.Num(), [&Context, &SourceDeltas, &Symmetry, MorphTargetAttribute, bPositiveSideIsSource](int32 Index)
	{
		const TPair<int32, int32>& Pair = Context.PositiveNegativePairs[Index];
		const int32 SourceVertID = bPositiveSideIsSource ? Pair.Key : Pair.Value;
		const int32 TargetVertID = bPositiveSideIsSource ? Pair.Value : Pair.Key;
		MorphTargetAttribute->SetValue(TargetVertID, Symmetry.GetMirroredAxis(SourceDeltas[SourceVertID]));
	});

	const TArray<int32>& UnpairedTargetVertices = bPositiveSideIsSource ? Context.UnpairedNegativeVertices : Context.UnpairedPositiveVertices;
	std::atomic<int32> NumFailedSamples = 0;
	ParallelFor(UnpairedTargetVertices.Num(), [&UnpairedTargetVertices, &Context, &SourceDeltas, &NumFailedSamples, MorphTargetAttribute, bPositiveSideIsSource](int32 Index)
	{
		const int32 VertID = UnpairedTargetVertices[Index];
		FVector MirroredDelta;
		if (Context.SampleMirroredDelta(VertID, bPositiveSideIsSource, SourceDeltas, MirroredDelta))
		{
			MorphTargetAttribute->SetValue(VertID, MirroredDelta);
		}
		else
		{
			++NumFailedSamples;
		}
	});

	UE_CLOGF(NumFailedSamples > 0, LogMeshModelingToolsEditor, Warning,
		"Mirror morph target '%ls': %d vertices have no mirrored counterpart on the mesh and were left unchanged.",
		*MorphTargetName.ToString(), NumFailedSamples.load());

	if (OutDeltaChange)
	{
		Private::CollectChangedDeltas(Mesh, *MorphTargetAttribute, OldDeltas, MorphTargetName, *OutDeltaChange);
	}
}

void SkeletalMeshToolsHelper::MirrorMorphTargetOnMesh(
	UE::Geometry::FDynamicMesh3& Mesh,
	FName MorphTargetName,
	const UE::Geometry::FMeshPlanarSymmetry& Symmetry,
	FMeshMorphTargetChange* OutDeltaChange)
{
	const FMorphTargetSymmetryContext Context(Mesh, Symmetry);
	MirrorMorphTargetOnMesh(Mesh, MorphTargetName, Context, OutDeltaChange);
}

void SkeletalMeshToolsHelper::FlipMorphTargetOnMesh(
	UE::Geometry::FDynamicMesh3& Mesh,
	FName MorphTargetName,
	const FMorphTargetSymmetryContext& Context)
{
	using namespace UE::Geometry;

	FDynamicMeshMorphTargetAttribute* MorphTargetAttribute = Mesh.Attributes()->GetMorphTargetAttribute(MorphTargetName);
	if (!MorphTargetAttribute)
	{
		return;
	}

	TArray<FVector> OldDeltas;
	Private::SnapshotMorphDeltas(Mesh, *MorphTargetAttribute, OldDeltas);
	const FMeshPlanarSymmetry& Symmetry = Context.Symmetry;

	ParallelFor(Context.PositiveNegativePairs.Num(), [&Context, &OldDeltas, &Symmetry, MorphTargetAttribute](int32 Index)
	{
		const int32 PosVertID = Context.PositiveNegativePairs[Index].Key;
		const int32 NegVertID = Context.PositiveNegativePairs[Index].Value;
		MorphTargetAttribute->SetValue(PosVertID, Symmetry.GetMirroredAxis(OldDeltas[NegVertID]));
		MorphTargetAttribute->SetValue(NegVertID, Symmetry.GetMirroredAxis(OldDeltas[PosVertID]));
	});

	std::atomic<int32> NumFailedSamples = 0;
	auto FlipUnpairedVertices = [&Context, &OldDeltas, &NumFailedSamples, MorphTargetAttribute](const TArray<int32>& Vertices, bool bSourceIsPositiveSide)
	{
		ParallelFor(Vertices.Num(), [&Vertices, &Context, &OldDeltas, &NumFailedSamples, MorphTargetAttribute, bSourceIsPositiveSide](int32 Index)
		{
			const int32 VertID = Vertices[Index];
			FVector MirroredDelta;
			if (Context.SampleMirroredDelta(VertID, bSourceIsPositiveSide, OldDeltas, MirroredDelta))
			{
				MorphTargetAttribute->SetValue(VertID, MirroredDelta);
			}
			else
			{
				++NumFailedSamples;
			}
		});
	};
	FlipUnpairedVertices(Context.UnpairedPositiveVertices, false);
	FlipUnpairedVertices(Context.UnpairedNegativeVertices, true);

	// Constrain (Position + Delta) to the symmetry plane: if the constraint changes the delta, it has a plane-normal component to flip.
	ParallelFor(Context.OnPlaneVertices.Num(), [&Context, &OldDeltas, &Symmetry, &Mesh, MorphTargetAttribute](int32 Index)
	{
		const int32 VertID = Context.OnPlaneVertices[Index];
		const FVector Position = Mesh.GetVertex(VertID);
		const FVector& Delta = OldDeltas[VertID];

		TArray<FVector> ConstrainedPosition;
		ConstrainedPosition.Add(Position + Delta);
		Symmetry.ApplySymmetryPlaneConstraints({VertID}, ConstrainedPosition);

		if (!(ConstrainedPosition[0] - Position).Equals(Delta))
		{
			MorphTargetAttribute->SetValue(VertID, Symmetry.GetMirroredAxis(Delta));
		}
	});

	UE_CLOGF(NumFailedSamples > 0, LogMeshModelingToolsEditor, Warning,
		"Flip morph target '%ls': %d vertices have no mirrored counterpart on the mesh and were left unchanged.",
		*MorphTargetName.ToString(), NumFailedSamples.load());
}
