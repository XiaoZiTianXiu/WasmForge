// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/Transfer/AttributeProxies.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Operations/InpaintVertexValues.h"
#include "Polygroups/PolygroupUtil.h"

namespace UE
{
namespace Geometry
{

FSkinWeightsProxy::FSkinWeightsProxy(
	const FDynamicMeshVertexSkinWeightsAttribute* InAttribute,
	const FName InDstName,
	const FSkinWeightsProxyOptions& InOptions)
	: SrcAttribute(InAttribute)
	, DstName(InDstName)
	, Options(InOptions)
{
	check(SrcAttribute);
}

bool FSkinWeightsProxy::GetOrCreateDestAttribute(FDynamicMesh3& InDstMesh)
{
	FDynamicMeshAttributeSet* DstAttributes = InDstMesh.Attributes();
	DstAttribute = DstAttributes->GetSkinWeightsAttribute(DstName);
	if (!DstAttribute)
	{
		DstAttribute = new FDynamicMeshVertexSkinWeightsAttribute(&InDstMesh);
		DstAttributes->AttachSkinWeightsAttribute(DstName, DstAttribute);
	}
	return DstAttribute != nullptr;
}

void FSkinWeightsProxy::Transfer(const int32 VertexID, const FIndex3i& Triangle, const FVector3f& BaryWeights) const
{
	using namespace AnimationCore;

	if (ensure(DstAttribute))
	{
		FBoneWeights Weight1, Weight2, Weight3;
		SrcAttribute->GetValue(Triangle[0], Weight1);
		SrcAttribute->GetValue(Triangle[1], Weight2);
		SrcAttribute->GetValue(Triangle[2], Weight3);

		FBoneWeightsSettings BlendSettings;
		BlendSettings.SetNormalizeType(Options.bNormalizeToOne ? EBoneWeightNormalizeType::Always : EBoneWeightNormalizeType::None);
		BlendSettings.SetBlendZeroInfluence(true);
		BlendSettings.SetMaxWeightCount(Options.MaxNumInfluences);

		FBoneWeights Weights = FBoneWeights::Blend(Weight1, Weight2, Weight3, BaryWeights[0], BaryWeights[1], BaryWeights[2], BlendSettings);

		// TODO: Blend method can potentially skip applying renormalization and prunning weights to match MaxNumInfluences
		// using the BlendSettings so force renormalization. Remove this once FBoneWeights::Blend is fixed.
		Weights.Renormalize(BlendSettings);

		// Check if we need to remap the indices
		if (!Options.SourceIndexToBone.IsEmpty() && !Options.TargetBoneToIndex.IsEmpty())
		{
			FBoneWeightsSettings BoneSettings;
			BoneSettings.SetNormalizeType(EBoneWeightNormalizeType::None);

			FBoneWeights MappedWeights;

			for (int32 WeightIdx = 0; WeightIdx < Weights.Num(); ++WeightIdx)
			{
				const FBoneWeight& BoneWeight = Weights[WeightIdx];

				FBoneIndexType FromIdx = BoneWeight.GetBoneIndex();
				uint16 FromWeight = BoneWeight.GetRawWeight();

				checkSlow(FromIdx < Options.SourceIndexToBone.Num());
				if (FromIdx < Options.SourceIndexToBone.Num())
				{
					FName BoneName = Options.SourceIndexToBone[FromIdx];
					if (Options.TargetBoneToIndex.Contains(BoneName))
					{
						FBoneIndexType ToIdx = Options.TargetBoneToIndex[BoneName];
						FBoneWeight MappedBoneWeight(ToIdx, FromWeight);
						MappedWeights.SetBoneWeight(MappedBoneWeight, BoneSettings);
					}
					else
					{
						UE_LOGF(LogGeometry, Error, "FSkinWeightsProxy: Bone name %ls does not exist in the target mesh.", *BoneName.ToString());
					}
				}
			}

			if (MappedWeights.Num() == 0)
			{
				// If no bone mappings were found, add a single entry for the root bone
				MappedWeights.SetBoneWeight(FBoneWeight(0, 1.0f), FBoneWeightsSettings());
			}
			else if (Weights.Num() != MappedWeights.Num() && Options.bNormalizeToOne)
			{
				// In case some of the bones were not mapped we need to renormalize
				MappedWeights.Renormalize(FBoneWeightsSettings());
			}

			Weights = MappedWeights;
		}

		DstAttribute->SetValue(VertexID, Weights);
	}
}

int32 FSkinWeightsProxy::GetNumInpaintChannels() const
{
	const FDynamicMesh3* DstMesh = DstAttribute ? DstAttribute->GetParent() : nullptr;
	if (ensure(DstMesh))
	{
		const FDynamicMeshAttributeSet* Attributes = DstMesh->Attributes();
		return Attributes ? Attributes->GetNumBones() : 0;
	}
	return 0;
}

void FSkinWeightsProxy::GatherInpaintConstraint(const int32 VertexID, TArray<FInpaintVertexValueEntry>& OutEntries) const
{
	using namespace AnimationCore;

	if (ensure(DstAttribute))
	{
		FBoneWeights Weights;
		DstAttribute->GetValue(VertexID, Weights);
		for (int32 Index = 0; Index < Weights.Num(); ++Index)
		{
			FInpaintVertexValueEntry& Entry = OutEntries.AddDefaulted_GetRef();
			Entry.VertexID = VertexID;
			Entry.Channel = Weights[Index].GetBoneIndex();
			Entry.Value = Weights[Index].GetWeight();
		}
	}
}

void FSkinWeightsProxy::ApplyInpaintValues(const int32 VertexID, TConstArrayView<TPair<int32, double>> Channels) const
{
	using namespace AnimationCore;

	if (ensure(DstAttribute))
	{
		FBoneWeightsSettings SetSettings;
		SetSettings.SetNormalizeType(EBoneWeightNormalizeType::None);

		FBoneWeights Weights;
		for (const TPair<int32, double>& Channel : Channels)
		{
			const FBoneWeight BoneWeight(static_cast<FBoneIndexType>(Channel.Key), static_cast<float>(Channel.Value));
			Weights.SetBoneWeight(BoneWeight, SetSettings);
		}

		FBoneWeightsSettings BlendSettings;
		BlendSettings.SetNormalizeType(Options.bNormalizeToOne ? EBoneWeightNormalizeType::Always : EBoneWeightNormalizeType::None);
		BlendSettings.SetBlendZeroInfluence(true);
		BlendSettings.SetMaxWeightCount(Options.MaxNumInfluences);

		Weights.Renormalize(BlendSettings);

		DstAttribute->SetValue(VertexID, Weights);
	}
}

FMorphTargetProxy::FMorphTargetProxy(const FDynamicMeshMorphTargetAttribute* InAttribute, const FName InDstName)
	: SrcAttribute(InAttribute)
	, DstName(InDstName)
{
	check(SrcAttribute);
}

bool FMorphTargetProxy::GetOrCreateDestAttribute(FDynamicMesh3& InDstMesh)
{
	FDynamicMeshAttributeSet* DstAttributes = InDstMesh.Attributes();
	DstAttribute = DstAttributes->GetMorphTargetAttribute(DstName);
	if (!DstAttribute)
	{
		DstAttribute = new FDynamicMeshMorphTargetAttribute(&InDstMesh);
		DstAttributes->AttachMorphTargetAttribute(DstName, DstAttribute);
	}
	return DstAttribute != nullptr;
}

void FMorphTargetProxy::Transfer(const int32 VertexID, const FIndex3i& Triangle, const FVector3f& BaryWeights) const
{
	if (ensure(DstAttribute))
	{
		FVector3f Delta1, Delta2, Delta3;
		SrcAttribute->GetValue(Triangle[0], Delta1);
		SrcAttribute->GetValue(Triangle[1], Delta2);
		SrcAttribute->GetValue(Triangle[2], Delta3);
	
		const float Alpha = BaryWeights[0], Beta = BaryWeights[1], Theta  = BaryWeights[2];
		const FVector3f Delta(
			Alpha * Delta1[0] + Beta * Delta2[0] + Theta * Delta3[0],
			Alpha * Delta1[1] + Beta * Delta2[1] + Theta * Delta3[1],
			Alpha * Delta1[2] + Beta * Delta2[2] + Theta * Delta3[2]);
	
		DstAttribute->SetValue(VertexID, Delta);
	}
}

int32 FMorphTargetProxy::GetNumInpaintChannels() const
{
	constexpr int32 NumChannels = 3;
	return NumChannels;
}

void FMorphTargetProxy::GatherInpaintConstraint(const int32 VertexID, TArray<FInpaintVertexValueEntry>& OutEntries) const
{
	if (ensure(DstAttribute))
	{
		FVector3f Delta;
		DstAttribute->GetValue(VertexID, Delta);
		for (int32 Channel = 0; Channel < 3; ++Channel)
		{
			FInpaintVertexValueEntry& Entry = OutEntries.AddDefaulted_GetRef();
			Entry.VertexID = VertexID;
			Entry.Channel = Channel;
			Entry.Value = Delta[Channel];
		}
	}
}

void FMorphTargetProxy::ApplyInpaintValues(const int32 VertexID, TConstArrayView<TPair<int32, double>> Channels) const
{
	if (ensure(DstAttribute))
	{
		FVector3f Delta(0.f);
		for (const TPair<int32, double>& Channel : Channels)
		{
			if (Channel.Key >= 0 && Channel.Key < 3)
			{
				Delta[Channel.Key] = static_cast<float>(Channel.Value);
			}
		}
		DstAttribute->SetValue(VertexID, Delta);
	}
}

FPolygroupProxy::FPolygroupProxy(const FDynamicMeshPolygroupAttribute* InAttribute, const FName InDstName)
	: SrcAttribute(InAttribute)
	, DstName(InDstName)
{
	check(SrcAttribute);
}

FPolygroupProxy::FPolygroupProxy(const FDynamicMesh3* InSrcMesh, const FName InDstName)
	: SrcMesh(InSrcMesh)
	, DstName(InDstName)
{
	check(SrcMesh && SrcMesh->HasTriangleGroups());
}

bool FPolygroupProxy::GetOrCreateDestAttribute(FDynamicMesh3& InDstMesh)
{
	FDynamicMeshAttributeSet* DstAttributes = InDstMesh.Attributes();
	DstAttribute = FindPolygroupLayerByName(InDstMesh, DstName);
	if (!DstAttribute)
	{
		int32 TargetLayerIdx = DstAttributes->NumPolygroupLayers();
		DstAttributes->SetNumPolygroupLayers(TargetLayerIdx + 1);
		DstAttribute = DstAttributes->GetPolygroupLayer(TargetLayerIdx);
		DstAttribute->SetName(DstName);
	}
	return DstAttribute != nullptr;
}

void FPolygroupProxy::Transfer(const int32 SrcTriangleID, const int32 DstTriangleID) const
{
	if (ensure(DstAttribute))
	{
		DstAttribute->SetValue(DstTriangleID, SrcAttribute ? SrcAttribute->GetValue(SrcTriangleID) : SrcMesh->GetTriangleGroup(SrcTriangleID));
	}
}

FDefaultPolygroupProxy::FDefaultPolygroupProxy(const FDynamicMeshPolygroupAttribute* InAttribute)
	: SrcAttribute(InAttribute)
{
	check(SrcAttribute);
}

FDefaultPolygroupProxy::FDefaultPolygroupProxy(const FDynamicMesh3* InSrcMesh)
	: SrcMesh(InSrcMesh)
{
	check(SrcMesh && SrcMesh->HasTriangleGroups());
}

bool FDefaultPolygroupProxy::GetOrCreateDestAttribute(FDynamicMesh3& InDstMesh)
{
	if (!InDstMesh.HasTriangleGroups())
	{
		InDstMesh.EnableTriangleGroups();
	}

	// start from the current groups so that unmatched triangles are left untouched by FinalizeDestAttribute
	DstGroups.SetNumUninitialized(InDstMesh.MaxTriangleID());
	for (const int32 TriangleID : InDstMesh.TriangleIndicesItr())
	{
		DstGroups[TriangleID] = InDstMesh.GetTriangleGroup(TriangleID);
	}
	return true;
}

void FDefaultPolygroupProxy::Transfer(const int32 SrcTriangleID, const int32 DstTriangleID)
{
	if (ensure(DstGroups.IsValidIndex(DstTriangleID)))
	{
		DstGroups[DstTriangleID] = SrcAttribute ? SrcAttribute->GetValue(SrcTriangleID) : SrcMesh->GetTriangleGroup(SrcTriangleID);
	}
}

void FDefaultPolygroupProxy::FinalizeDestAttribute(FDynamicMesh3& InDstMesh)
{
	if (ensure(InDstMesh.HasTriangleGroups() && DstGroups.Num() == InDstMesh.MaxTriangleID()))
	{
		// serial on purpose: FDynamicMesh3::SetTriangleGroup updates a mesh-wide group ID counter
		for (const int32 TriangleID : InDstMesh.TriangleIndicesItr())
		{
			InDstMesh.SetTriangleGroup(TriangleID, DstGroups[TriangleID]);
		}
	}
}

FTriangleLabelProxy::FTriangleLabelProxy(const FDynamicMeshTriangleLabelAttribute* InAttribute, const FName InDstName)
	: SrcAttribute(InAttribute)
	, DstName(InDstName)
{
	check(SrcAttribute);
}

bool FTriangleLabelProxy::GetOrCreateDestAttribute(FDynamicMesh3& InDstMesh)
{
	FDynamicMeshAttributeSet* DstAttributes = InDstMesh.Attributes();
	DstAttribute = DstAttributes->FindTriangleLabelAttribute(DstName);
	if (!DstAttribute)
	{
		DstAttribute = new FDynamicMeshTriangleLabelAttribute(&InDstMesh);
		DstAttributes->AttachTriangleLabelAttribute(DstName, DstAttribute);
	}
	return DstAttribute != nullptr;
}

void FTriangleLabelProxy::Transfer(const int32 SrcTriangleID, const int32 DstTriangleID) const
{
	if (ensure(DstAttribute))
	{
		DstAttribute->SetValue(DstTriangleID, SrcAttribute->GetValue(SrcTriangleID));
	}
}

} // end namespace UE::Geometry
} // end namespace UE
