// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperPosePairViewModel.h"

#include "ControlRig.h"
#include "CrossRig/RigMapperPoseCapture.h"
#include "GameFramework/Actor.h"
#include "IControlRigObjectBinding.h"
#include "RigMapperDefinition.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"

FRigMapperPosePairViewModel::FRigMapperPosePairViewModel() = default;

void FRigMapperPosePairViewModel::SetGraph(URigMapperDefinitionEditorGraph* InGraph)
{
	WatchedGraph = InGraph;
	bMappedStale = true;
	bCoverageValid = false;
}

bool FRigMapperPosePairViewModel::CaptureSourceFromComponent(const USkeletalMeshComponent* InComponent, FString& OutError)
{
	const bool bCaptured = FRigMapperPoseCapture::CaptureFromComponentCurves(InComponent, Library.SourceBuffer, OutError);
	LastError = bCaptured ? FString() : OutError;
	// The mapped buffer maps the OLD source pose; a new capture makes it stale even though the
	// graph did not change.
	bMappedStale |= bCaptured;
	bCoverageValid &= !bCaptured;
	return bCaptured;
}

bool FRigMapperPosePairViewModel::CaptureSourceFromAnimSequence(const UAnimSequence* InSequence, float InTimeSeconds, FString& OutError)
{
	const bool bCaptured = FRigMapperPoseCapture::CaptureFromAnimSequence(InSequence, InTimeSeconds, Library.SourceBuffer, OutError);
	LastError = bCaptured ? FString() : OutError;
	bMappedStale |= bCaptured;
	bCoverageValid &= !bCaptured;
	return bCaptured;
}

bool FRigMapperPosePairViewModel::CaptureSourceFromControlRig(const UControlRig* InControlRig, FString& OutError)
{
	const bool bCaptured = FRigMapperPoseCapture::CaptureFromControlRig(InControlRig, Library.SourceBuffer, OutError);
	LastError = bCaptured ? FString() : OutError;
	bMappedStale |= bCaptured;
	bCoverageValid &= !bCaptured;
	return bCaptured;
}

bool FRigMapperPosePairViewModel::CaptureReferenceFromComponent(const USkeletalMeshComponent* InComponent, FString& OutError)
{
	const bool bCaptured = FRigMapperPoseCapture::CaptureFromComponentCurves(InComponent, Library.TargetReferenceBuffer, OutError);
	LastError = bCaptured ? FString() : OutError;
	bCoverageValid &= !bCaptured;
	return bCaptured;
}

bool FRigMapperPosePairViewModel::CaptureReferenceFromAnimSequence(const UAnimSequence* InSequence, float InTimeSeconds, FString& OutError)
{
	const bool bCaptured = FRigMapperPoseCapture::CaptureFromAnimSequence(InSequence, InTimeSeconds, Library.TargetReferenceBuffer, OutError);
	LastError = bCaptured ? FString() : OutError;
	bCoverageValid &= !bCaptured;
	return bCaptured;
}

bool FRigMapperPosePairViewModel::CaptureReferenceFromControlRig(const UControlRig* InControlRig, FString& OutError)
{
	const bool bCaptured = FRigMapperPoseCapture::CaptureFromControlRig(InControlRig, Library.TargetReferenceBuffer, OutError);
	LastError = bCaptured ? FString() : OutError;
	bCoverageValid &= !bCaptured;
	return bCaptured;
}

bool FRigMapperPosePairViewModel::EvaluateMapped(FString& OutError)
{
	if (Library.SourceBuffer.IsEmpty())
	{
		OutError = TEXT("No source pose has been captured - there is nothing to map.");
		LastError = OutError;
		return false;
	}

	if (!RefreshMappedDefinition(OutError))
	{
		LastError = OutError;
		return false;
	}

	TMap<FName, float> SourceCurves;
	SourceCurves.Reserve(Library.SourceBuffer.Values.Num());
	TMap<FName, FString> FirstSpelling;
	FirstSpelling.Reserve(Library.SourceBuffer.Values.Num());
	for (const FRigMapperPoseValue& SourceValue : Library.SourceBuffer.Values)
	{
		// FName compare is case-insensitive; the definition's own keys go through the same
		// conversion, so a capture name that differs only by case still joins the way the
		// processor itself would join it.
		const FName CurveName(*SourceValue.Name);
		if (const float* Existing = SourceCurves.Find(CurveName))
		{
			// Case variants are distinct measured values in the buffer but one evaluation key.
			// If they disagree, which one survives depends on buffer order; reject instead.
			if (*Existing != static_cast<float>(SourceValue.Value))
			{
				OutError = FString::Printf(
					TEXT("Source names '%s' and '%s' differ only by case but were measured differently; the evaluation key cannot hold both."),
					*FirstSpelling.FindChecked(CurveName), *SourceValue.Name);
				LastError = OutError;
				return false;
			}
			continue;
		}
		SourceCurves.Add(CurveName, static_cast<float>(SourceValue.Value));
		FirstSpelling.Add(CurveName, SourceValue.Name);
	}

	TMap<FName, float> MappedCurves;
	if (!MappedEvaluator.EvaluatePose(SourceCurves, MappedCurves))
	{
		OutError = TEXT("The definition failed to evaluate the captured source pose.");
		LastError = OutError;
		return false;
	}

	FRigMapperPoseCapture::CaptureMappedPose(MappedCurves, Library.TargetMappedBuffer);
	bMappedStale = false;
	LastError.Reset();
	return true;
}

bool FRigMapperPosePairViewModel::CommitCurrentPair(const FString& InLabel, FString& OutError)
{
	const bool bCommitted = Library.CommitCurrentPair(InLabel, OutError);
	LastError = bCommitted ? FString() : OutError;
	return bCommitted;
}

bool FRigMapperPosePairViewModel::RemovePair(const FString& InLabel)
{
	return Library.RemovePair(InLabel);
}

void FRigMapperPosePairViewModel::SetSourceValueForTest(const FString& InName, double InValue)
{
	Library.SourceBuffer.SetValue(InName, InValue);
	bMappedStale = true;
	bCoverageValid = false;
}

void FRigMapperPosePairViewModel::SetReferenceValueForTest(const FString& InName, double InValue)
{
	Library.TargetReferenceBuffer.SetValue(InName, InValue);
	bCoverageValid = false;
}

bool FRigMapperPosePairViewModel::RefreshMappedDefinition(FString& OutError)
{
	URigMapperDefinitionEditorGraph* Graph = WatchedGraph.Get();
	if (Graph == nullptr)
	{
		OutError = TEXT("No editor graph is available to compile the mapping from.");
		return false;
	}

	if (!MappedScratchDefinition.IsValid())
	{
		// Reused across recompiles: the evaluator clears this object's processor cache entry before
		// every rebuild, so a fresh object per recompile would leak one dead cache entry per edit.
		MappedScratchDefinition.Reset(NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient));
	}

	// Compiles the current graph, including unsaved edits. Never pass the asset itself here.
	Graph->ApplyToDefinition(MappedScratchDefinition.Get());

	// Validates so a half-finished graph is reported rather than silently mapping to nothing, and to
	// suppress the processor's "not validated" warning on every recompile.
	FRigMapperValidationContext ValidationContext;
	if (!MappedScratchDefinition->Validate(&ValidationContext))
	{
		for (const FRigMapperValidationMessage& Message : ValidationContext.Messages)
		{
			if (Message.Severity == ERigMapperValidationSeverity::Error)
			{
				OutError = FString::Printf(TEXT("The graph does not currently validate: %s"), *Message.Message);
				return false;
			}
		}

		OutError = TEXT("The graph does not currently validate.");
		return false;
	}

	MappedEvaluator.SetDefinition(MappedScratchDefinition.Get());
	return true;
}

void FRigMapperPosePairViewModel::GetLiveControlRigs(TArray<TSharedPtr<FLiveRigEntry>>& OutEntries)
{
	OutEntries.Reset();

	for (TObjectIterator<UControlRig> RigIterator; RigIterator; ++RigIterator)
	{
		UControlRig* Rig = *RigIterator;
		if (Rig == nullptr || Rig->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
		{
			continue;
		}
		if (Rig->GetHierarchy() == nullptr)
		{
			continue;
		}

		FString Label;
		if (TSharedPtr<IControlRigObjectBinding> Binding = Rig->GetObjectBinding())
		{
			if (const AActor* HostingActor = Binding->GetHostingActor())
			{
				Label = FString::Printf(TEXT("%s / %s"), *HostingActor->GetActorLabel(), *Rig->GetClass()->GetName());
			}
		}
		if (Label.IsEmpty())
		{
			// Unbound rigs are Control Rig editor preview instances: posed on the board, which is
			// exactly the state a capture wants to read.
			Label = FString::Printf(TEXT("%s (%s)"), *Rig->GetName(), *Rig->GetClass()->GetName());
		}

		TSharedPtr<FLiveRigEntry> Entry = MakeShared<FLiveRigEntry>();
		Entry->Rig = Rig;
		Entry->Label = MoveTemp(Label);
		OutEntries.Add(MoveTemp(Entry));
	}
}

TArray<TSharedPtr<FRigMapperPosePairViewModel::FDiffRow>> FRigMapperPosePairViewModel::BuildDiffRows() const
{
	// Join as FName, matching EvaluateMapped and GetCoverageSummary: a case-only mismatch is the
	// same curve at runtime, so it must be one row with a delta rather than two one-sided rows.
	TArray<TSharedPtr<FDiffRow>> Rows;
	TMap<FName, TSharedPtr<FDiffRow>> RowByName;

	const auto GetOrAddRow = [&Rows, &RowByName](const FString& InName) -> FDiffRow&
	{
		const FName Key(*InName);
		if (const TSharedPtr<FDiffRow>* Existing = RowByName.Find(Key))
		{
			return **Existing;
		}
		TSharedPtr<FDiffRow> NewRow = MakeShared<FDiffRow>();
		NewRow->Name = InName;
		Rows.Add(NewRow);
		RowByName.Add(Key, NewRow);
		return *NewRow;
	};

	for (const FRigMapperPoseValue& ReferenceValue : Library.TargetReferenceBuffer.Values)
	{
		FDiffRow& Row = GetOrAddRow(ReferenceValue.Name);
		if (Row.bHasReference)
		{
			// Case variants are one runtime curve. The first measurement is kept; a disagreeing later
			// one is flagged rather than silently overwriting it, so the UI can show the conflict.
			Row.bReferenceCaseConflict |= Row.Reference != ReferenceValue.Value;
			continue;
		}
		Row.bHasReference = true;
		Row.Reference = ReferenceValue.Value;
		Row.Name = ReferenceValue.Name;
	}
	for (const FRigMapperPoseValue& MappedValue : Library.TargetMappedBuffer.Values)
	{
		FDiffRow& Row = GetOrAddRow(MappedValue.Name);
		Row.bHasMapped = true;
		Row.Mapped = MappedValue.Value;
		if (!Row.bHasReference)
		{
			Row.Name = MappedValue.Name;
		}
	}

	// Rows present on both sides sort by absolute difference first; one-sided rows follow, since a
	// name the mapping never produced is the more interesting failure but not orderable by delta.
	Rows.Sort([](const TSharedPtr<FDiffRow>& InA, const TSharedPtr<FDiffRow>& InB)
	{
		const bool bABoth = InA->bHasReference && InA->bHasMapped;
		const bool bBBoth = InB->bHasReference && InB->bHasMapped;
		if (bABoth != bBBoth)
		{
			return bABoth;
		}
		if (bABoth)
		{
			return FMath::Abs(InA->Reference - InA->Mapped) > FMath::Abs(InB->Reference - InB->Mapped);
		}
		return InA->Name < InB->Name;
	});

	return Rows;
}

int32 FRigMapperPosePairViewModel::CountOverlap(const FRigMapperPoseSnapshot& InSnapshot, const TArray<FString>& InDefinitionNames)
{
	// Joined as FName, matching EvaluateMapped and the runtime processor: a case-only mismatch
	// still drives the mapping, so the summary must not report it as unjoined.
	TSet<FName> DefinitionNames;
	DefinitionNames.Reserve(InDefinitionNames.Num());
	for (const FString& Name : InDefinitionNames)
	{
		DefinitionNames.Add(FName(*Name));
	}
	int32 Count = 0;
	for (const FRigMapperPoseValue& Value : InSnapshot.Values)
	{
		if (DefinitionNames.Contains(FName(*Value.Name)))
		{
			++Count;
		}
	}
	return Count;
}

int32 FRigMapperPosePairViewModel::CountOverlap(const FRigMapperPoseSnapshot& InSnapshot, const TMap<FString, FString>& InDefinitionNames)
{
	TSet<FName> OutputNames;
	OutputNames.Reserve(InDefinitionNames.Num());
	for (const TPair<FString, FString>& OutputPair : InDefinitionNames)
	{
		OutputNames.Add(FName(*OutputPair.Key));
	}
	int32 Count = 0;
	for (const FRigMapperPoseValue& Value : InSnapshot.Values)
	{
		if (OutputNames.Contains(FName(*Value.Name)))
		{
			++Count;
		}
	}
	return Count;
}

uint32 FRigMapperPosePairViewModel::ComputeCoverageGraphFingerprint(const URigMapperDefinitionEditorGraph& InGraph)
{
	// Coverage depends only on which input/output names exist and whether outputs are driven.
	// O(nodes) with no allocation, so it is cheap enough to run on every poll.
	uint32 Hash = GetTypeHash(InGraph.Nodes.Num());
	for (const UEdGraphNode* GraphNode : InGraph.Nodes)
	{
		const URigMapperDefinitionEditorGraphNode* Node = Cast<URigMapperDefinitionEditorGraphNode>(GraphNode);
		if (!Node)
		{
			continue;
		}
		Hash = HashCombine(Hash, GetTypeHash(Node));
		Hash = HashCombine(Hash, GetTypeHash(Node->NodeName));
		Hash = HashCombine(Hash, GetTypeHash(static_cast<uint8>(Node->GetNodeType())));
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			Hash = HashCombine(Hash, GetTypeHash(Pin ? Pin->LinkedTo.Num() : -1));
		}
	}
	return Hash;
}

FString FRigMapperPosePairViewModel::GetCoverageSummary() const
{
	// Checked before the cache: WatchedGraph is weak, and a destroyed graph must read as unavailable.
	URigMapperDefinitionEditorGraph* Graph = WatchedGraph.Get();
	if (Graph == nullptr)
	{
		return FString();
	}
	// The cache keys on the graph itself, not only on NotifyGraphEdited: a host that misses a
	// notification must still get a summary of the live graph, which is the point of this getter.
	const uint32 GraphFingerprint = ComputeCoverageGraphFingerprint(*Graph);
	if (bCoverageValid && GraphFingerprint == CoverageGraphFingerprint)
	{
		return CachedCoverageSummary;
	}
	bCoverageValid = true;
	CoverageGraphFingerprint = GraphFingerprint;
	CachedCoverageSummary.Reset();

	const int32 SourceCount = Library.SourceBuffer.Values.Num();
	const int32 ReferenceCount = Library.TargetReferenceBuffer.Values.Num();
	if (SourceCount == 0 && ReferenceCount == 0)
	{
		return CachedCoverageSummary;
	}

	// Own scratch object: the evaluator's definition is only ever written by the validated
	// RefreshMappedDefinition path, so a display getter must not recompile into it.
	if (!CoverageScratchDefinition.IsValid())
	{
		CoverageScratchDefinition.Reset(NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient));
	}
	// Compile the live graph, unsaved edits included - not the saved asset, which only catches up
	// on ApplyToDefinition and would make the join describe a different mapping than EvaluateMapped.
	Graph->ApplyToDefinition(CoverageScratchDefinition.Get());

	const int32 SourceOverlap = CountOverlap(Library.SourceBuffer, CoverageScratchDefinition->Inputs);
	const int32 ReferenceOverlap = CountOverlap(Library.TargetReferenceBuffer, CoverageScratchDefinition->Outputs);

	CachedCoverageSummary = FString::Printf(
		TEXT("%d/%d source names are definition inputs; %d/%d reference names are definition outputs."),
		SourceOverlap, SourceCount, ReferenceOverlap, ReferenceCount);
	return CachedCoverageSummary;
}
