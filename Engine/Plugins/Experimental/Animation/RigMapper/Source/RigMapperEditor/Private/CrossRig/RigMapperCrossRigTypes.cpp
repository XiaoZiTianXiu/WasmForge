// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperCrossRigTypes.h"

#include "Misc/Crc.h"

TArray<FString> FRigMapperRigDescriptor::GetElementNames(bool bInDrivableOnly) const
{
	TArray<FString> Names;
	Names.Reserve(Elements.Num());

	for (const FRigMapperRigElement& Element : Elements)
	{
		if (!bInDrivableOnly || Element.IsDrivable())
		{
			Names.Add(Element.Name);
		}
	}

	return Names;
}

int32 FRigMapperRigDescriptor::CountBySource(ERigMapperRigElementSource InSource) const
{
	int32 Count = 0;
	for (const FRigMapperRigElement& Element : Elements)
	{
		if (Element.Source == InSource)
		{
			++Count;
		}
	}
	return Count;
}

void FRigMapperRigDescriptor::RecomputeElementListHash()
{
	ElementListHash = ComputeElementListHash(Elements);
}

uint32 FRigMapperRigDescriptor::ComputeElementListHash(const TArray<FRigMapperRigElement>& InElements)
{
	// FCrc::StrCrc32 rather than GetTypeHash(FString): the latter folds case, which would make two rigs
	// differing only in name casing hash identically. Casing matters here because these names are written
	// out as text (definition JSON, CSV, the offline solver) where the comparison is case-sensitive.
	//
	// The source is folded in as well, because a control and the bone it drives share a name and must not
	// hash as the same element.
	TArray<uint32> ElementHashes;
	ElementHashes.Reserve(InElements.Num());

	for (const FRigMapperRigElement& Element : InElements)
	{
		const uint32 NameHash = FCrc::StrCrc32(*Element.Name);
		ElementHashes.Add(HashCombine(NameHash, static_cast<uint32>(Element.Source)));
	}

	// Sort before combining so the result depends on the set of elements, not the order they were gathered
	// in. Enumeration order is not guaranteed stable across skeleton, mesh and control rig sources.
	ElementHashes.Sort();

	uint32 CombinedHash = static_cast<uint32>(InElements.Num());
	for (const uint32 ElementHash : ElementHashes)
	{
		CombinedHash = HashCombine(CombinedHash, ElementHash);
	}

	return CombinedHash;
}

FString FRigMapperRigDescriptor::ToString() const
{
	return FString::Printf(
		TEXT("%s (%d elements: %d skeleton curves, %d mesh curves, %d rig curves, %d control channels, %d bones; hash 0x%08X)"),
		*SkeletalMesh.ToString(),
		Elements.Num(),
		CountBySource(ERigMapperRigElementSource::SkeletonCurve),
		CountBySource(ERigMapperRigElementSource::MeshCurve),
		CountBySource(ERigMapperRigElementSource::ControlRigCurve),
		CountBySource(ERigMapperRigElementSource::ControlRigControl),
		CountBySource(ERigMapperRigElementSource::Bone),
		ElementListHash);
}

FString FRigMapperCandidateEdge::ToString() const
{
	FString Result = FString::Printf(
		TEXT("%s -> %s (gain %.4f, %s, confidence %.3f, %s)"),
		*SourceCurveName,
		*TargetCurveName,
		Gain,
		*LexToString(Provider),
		Confidence,
		*LexToString(ReviewState));

	if (HasRange())
	{
		Result += FString::Printf(
			TEXT(" [%s, %s]"),
			Range.bHasLowerBound ? *FString::SanitizeFloat(Range.LowerBound) : TEXT("-inf"),
			Range.bHasUpperBound ? *FString::SanitizeFloat(Range.UpperBound) : TEXT("+inf"));
	}

	return Result;
}

int32 FRigMapperCandidateSet::CountByReviewState(ERigMapperCandidateReviewState InState) const
{
	int32 Count = 0;
	for (const FRigMapperCandidateEdge& Edge : Edges)
	{
		if (Edge.ReviewState == InState)
		{
			++Count;
		}
	}
	return Count;
}

int32 FRigMapperCandidateSet::CountByProvider(ERigMapperCandidateProvider InProvider) const
{
	int32 Count = 0;
	for (const FRigMapperCandidateEdge& Edge : Edges)
	{
		if (Edge.Provider == InProvider)
		{
			++Count;
		}
	}
	return Count;
}

TArray<FRigMapperCandidateEdge> FRigMapperCandidateSet::GetApprovedEdges() const
{
	TArray<FRigMapperCandidateEdge> ApprovedEdges;
	for (const FRigMapperCandidateEdge& Edge : Edges)
	{
		if (Edge.IsApproved())
		{
			ApprovedEdges.Add(Edge);
		}
	}
	return ApprovedEdges;
}

const FRigMapperCandidateEdge* FRigMapperCandidateSet::FindEdge(const FString& InSourceCurveName, const FString& InTargetCurveName) const
{
	return Edges.FindByPredicate([&InSourceCurveName, &InTargetCurveName](const FRigMapperCandidateEdge& Edge)
	{
		return Edge.SourceCurveName.Equals(InSourceCurveName, ESearchCase::CaseSensitive)
			&& Edge.TargetCurveName.Equals(InTargetCurveName, ESearchCase::CaseSensitive);
	});
}

FString FRigMapperCandidateSet::ToString() const
{
	return FString::Printf(
		TEXT("%s: %d edges from %s to %s (%d pending, %d accepted, %d rejected, %d modified)"),
		*ProviderName,
		Edges.Num(),
		*SourceRig.ToString(),
		*TargetRig.ToString(),
		CountByReviewState(ERigMapperCandidateReviewState::Pending),
		CountByReviewState(ERigMapperCandidateReviewState::Accepted),
		CountByReviewState(ERigMapperCandidateReviewState::Rejected),
		CountByReviewState(ERigMapperCandidateReviewState::Modified));
}

FString FRigMapperGraphPatch::ToString() const
{
	FString Result = FString::Printf(TEXT("%s '%s'"), *LexToString(Op), *NodeName);

	if (!Rationale.IsEmpty())
	{
		Result += FString::Printf(TEXT(" - %s"), *Rationale);
	}

	return Result;
}

FString FRigMapperGraphPatchResult::ToString() const
{
	return FString::Printf(
		TEXT("%s '%s': %s (%d errors, %d warnings)"),
		*LexToString(Op),
		*NodeName,
		bSucceeded ? TEXT("succeeded") : TEXT("failed"),
		Validation.GetErrorCount(),
		Validation.GetWarningCount());
}

int32 FRigMapperGraphPatchBatchResult::GetSuccessCount() const
{
	int32 Count = 0;
	for (const FRigMapperGraphPatchResult& Result : Results)
	{
		if (Result.bSucceeded)
		{
			++Count;
		}
	}
	return Count;
}

int32 FRigMapperGraphPatchBatchResult::GetFailureCount() const
{
	return Results.Num() - GetSuccessCount();
}

FString FRigMapperGraphPatchBatchResult::ToString() const
{
	return FString::Printf(
		TEXT("Batch %s: %d of %d patches succeeded (%d errors, %d warnings)"),
		bSucceeded ? TEXT("applied") : TEXT("canceled"),
		GetSuccessCount(),
		Results.Num(),
		Validation.GetErrorCount(),
		Validation.GetWarningCount());
}

FString LexToString(ERigMapperRigElementSource InSource)
{
	switch (InSource)
	{
	case ERigMapperRigElementSource::SkeletonCurve:
		return TEXT("SkeletonCurve");
	case ERigMapperRigElementSource::MeshCurve:
		return TEXT("MeshCurve");
	case ERigMapperRigElementSource::ControlRigCurve:
		return TEXT("ControlRigCurve");
	case ERigMapperRigElementSource::ControlRigControl:
		return TEXT("ControlRigControl");
	case ERigMapperRigElementSource::Bone:
		return TEXT("Bone");
	default:
		return TEXT("Unknown");
	}
}

FString LexToString(ERigMapperCandidateProvider InProvider)
{
	switch (InProvider)
	{
	case ERigMapperCandidateProvider::Exact:
		return TEXT("Exact");
	case ERigMapperCandidateProvider::Alias:
		return TEXT("Alias");
	case ERigMapperCandidateProvider::Semantic:
		return TEXT("Semantic");
	case ERigMapperCandidateProvider::Solver:
		return TEXT("Solver");
	case ERigMapperCandidateProvider::Manual:
		return TEXT("Manual");
	default:
		return TEXT("Unknown");
	}
}

FString LexToString(ERigMapperCandidateReviewState InReviewState)
{
	switch (InReviewState)
	{
	case ERigMapperCandidateReviewState::Pending:
		return TEXT("Pending");
	case ERigMapperCandidateReviewState::Accepted:
		return TEXT("Accepted");
	case ERigMapperCandidateReviewState::Rejected:
		return TEXT("Rejected");
	case ERigMapperCandidateReviewState::Modified:
		return TEXT("Modified");
	default:
		return TEXT("Unknown");
	}
}

FString LexToString(ERigMapperGraphPatchOp InOp)
{
	switch (InOp)
	{
	case ERigMapperGraphPatchOp::AddNode:
		return TEXT("AddNode");
	case ERigMapperGraphPatchOp::RemoveNode:
		return TEXT("RemoveNode");
	case ERigMapperGraphPatchOp::RetuneNode:
		return TEXT("RetuneNode");
	case ERigMapperGraphPatchOp::ConnectPins:
		return TEXT("ConnectPins");
	case ERigMapperGraphPatchOp::DisconnectPins:
		return TEXT("DisconnectPins");
	case ERigMapperGraphPatchOp::SetNodeWeight:
		return TEXT("SetNodeWeight");
	case ERigMapperGraphPatchOp::SetNodeRange:
		return TEXT("SetNodeRange");
	case ERigMapperGraphPatchOp::SetSdkKeys:
		return TEXT("SetSdkKeys");
	default:
		return TEXT("Unknown");
	}
}
