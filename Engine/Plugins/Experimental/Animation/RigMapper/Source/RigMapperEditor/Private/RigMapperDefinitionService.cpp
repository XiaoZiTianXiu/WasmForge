// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigMapperDefinitionService.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "CrossRig/RigMapperGraphPatchService.h"
#include "CrossRig/RigMapperRigDescriptorBuilder.h"
#include "Engine/SkeletalMesh.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Math/UnrealMathUtility.h"
#include "RigMapper.h"
#include "RigMapperAssetAccess.h"
#include "RigMapperEditorGraphUtils.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"
#include "UObject/Package.h"


namespace UE::RigMapper::DefinitionService::Private
{
	/**
	 * A bake lists inputs, features and null outputs in the order it reaches them from the final source's outputs,
	 * which the evaluation does not depend on, so reordering those outputs must not make a stored bake look stale.
	 */
	static uint32 ComputeBakeOrderIndependentHash(const URigMapperDefinition& InDefinition)
	{
		URigMapperDefinition* Canonical = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Canonical->Inputs = InDefinition.Inputs;
		Canonical->Features = InDefinition.Features;
		Canonical->Outputs = InDefinition.Outputs;
		Canonical->NullOutputs = InDefinition.NullOutputs;
		// Stable, so features sharing a name keep the order that decides which of them a link reaches.
		const auto ByName = [](const auto& A, const auto& B) { return A.Name < B.Name; };
		Canonical->Features.Multiply.StableSort(ByName);
		Canonical->Features.WeightedSums.StableSort(ByName);
		Canonical->Features.SDKs.StableSort(ByName);
		Canonical->Features.MathOps.StableSort(ByName);
		Canonical->Inputs.Sort();
		Canonical->NullOutputs.Sort();
		return Canonical->ComputeContentHash();
	}

	static bool MatchesNameFilter(const FString& InName, const FString& InFilter)
	{
		if (InFilter.IsEmpty())
		{
			return true;
		}
		if (InFilter.Contains(TEXT("*")) || InFilter.Contains(TEXT("?")))
		{
			return InName.MatchesWildcard(InFilter, ESearchCase::IgnoreCase);
		}
		return InName.Contains(InFilter, ESearchCase::IgnoreCase);
	}

	static void ApplyPage(TArray<FRigMapperScriptNodeInfo>& InOutNodes, int32 InOffset, int32 InLimit)
	{
		if (InOffset > 0)
		{
			const int32 Start = FMath::Min(InOffset, InOutNodes.Num());
			InOutNodes.RemoveAt(0, Start);
		}
		if (InLimit > 0 && InOutNodes.Num() > InLimit)
		{
			InOutNodes.SetNum(InLimit);
		}
	}

	static FRigMapperScriptNodeInfo MakeGraphNodeInfo(const URigMapperDefinitionEditorGraphNode& InNode)
	{
		FRigMapperScriptNodeInfo Info;
		Info.Name = InNode.NodeName;
		Info.NodeType = InNode.GetNodeType();
		Info.NodeGuid = InNode.NodeGuid;
		Info.PositionX = InNode.NodePosX;
		Info.PositionY = InNode.NodePosY;
		const TArray<UEdGraphPin*>& InputPins = InNode.GetInputPins();
		Info.InputNames.Reserve(InputPins.Num());
		Info.InputConstants.Reserve(InputPins.Num());
		for (int32 PinIndex = 0; PinIndex < InputPins.Num(); ++PinIndex)
		{
			const UEdGraphPin* Pin = InputPins[PinIndex];
			FString LinkedName;
			if (Pin && Pin->LinkedTo.Num() > 0)
			{
				if (const URigMapperDefinitionEditorGraphNode* LinkedNode =
					Cast<URigMapperDefinitionEditorGraphNode>(Pin->LinkedTo[0]->GetOwningNode()))
				{
					LinkedName = LinkedNode->NodeName;
				}
			}
			Info.InputNames.Add(LinkedName);
			double Constant = 0.0;
			if (LinkedName.IsEmpty())
			{
				if (const URigMapperDefinitionEditorGraphNode_MathOp* MathNode =
					Cast<URigMapperDefinitionEditorGraphNode_MathOp>(&InNode))
				{
					if (MathNode->Inputs.IsValidIndex(PinIndex))
					{
						Constant = MathNode->Inputs[PinIndex].ConstantValue;
					}
				}
			}
			Info.InputConstants.Add(Constant);
		}
		if (InNode.GetNodeType() == ERigMapperFeatureType::Output && Info.InputNames.Num() > 0)
		{
			Info.DrivenBy = Info.InputNames[0];
		}
		return Info;
	}

	static void AppendDefinitionNodes(const URigMapperDefinition& InDefinition, TArray<FRigMapperScriptNodeInfo>& OutNodes)
	{
		for (const FString& Input : InDefinition.Inputs)
		{
			FRigMapperScriptNodeInfo Info;
			Info.Name = Input;
			Info.NodeType = ERigMapperFeatureType::Input;
			OutNodes.Add(Info);
		}
		for (const FRigMapperWsFeature& Feature : InDefinition.Features.WeightedSums)
		{
			FRigMapperScriptNodeInfo Info;
			Info.Name = Feature.Name;
			Info.NodeType = ERigMapperFeatureType::WeightedSum;
			for (const TPair<FString, double>& Pair : Feature.Inputs)
			{
				Info.InputNames.Add(Pair.Key);
				Info.InputConstants.Add(0.0);
			}
			OutNodes.Add(Info);
		}
		for (const FRigMapperSdkFeature& Feature : InDefinition.Features.SDKs)
		{
			FRigMapperScriptNodeInfo Info;
			Info.Name = Feature.Name;
			Info.NodeType = ERigMapperFeatureType::SDK;
			if (!Feature.Input.IsEmpty())
			{
				Info.InputNames.Add(Feature.Input);
				Info.InputConstants.Add(0.0);
			}
			OutNodes.Add(Info);
		}
		for (const FRigMapperMultiplyFeature& Feature : InDefinition.Features.Multiply)
		{
			FRigMapperScriptNodeInfo Info;
			Info.Name = Feature.Name;
			Info.NodeType = ERigMapperFeatureType::Multiply;
			for (const FString& Input : Feature.Inputs)
			{
				Info.InputNames.Add(Input);
				Info.InputConstants.Add(0.0);
			}
			OutNodes.Add(Info);
		}
		for (const FRigMapperMathFeature& Feature : InDefinition.Features.MathOps)
		{
			FRigMapperScriptNodeInfo Info;
			Info.Name = Feature.Name;
			Info.NodeType = ERigMapperFeatureType::MathOp;
			for (const FRigMapperMathInput& Input : Feature.Inputs)
			{
				Info.InputNames.Add(Input.NodeName);
				Info.InputConstants.Add(Input.ConstantValue);
			}
			OutNodes.Add(Info);
		}
		for (const TPair<FString, FString>& Pair : InDefinition.Outputs)
		{
			FRigMapperScriptNodeInfo Info;
			Info.Name = Pair.Key;
			Info.NodeType = ERigMapperFeatureType::Output;
			Info.DrivenBy = Pair.Value;
			if (!Pair.Value.IsEmpty())
			{
				Info.InputNames.Add(Pair.Value);
				Info.InputConstants.Add(0.0);
			}
			OutNodes.Add(Info);
		}
		for (const FString& NullOutput : InDefinition.NullOutputs)
		{
			FRigMapperScriptNodeInfo Info;
			Info.Name = NullOutput;
			Info.NodeType = ERigMapperFeatureType::NullOutput;
			OutNodes.Add(Info);
		}
	}
}

FString URigMapperDefinitionService::DescribeDefinition(URigMapperDefinition* Definition)
{
	if (!Definition)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("No RigMapper definition was given."));
		return TEXT("{\"error\":\"No RigMapper definition was given.\"}");
	}
	return FRigMapperGraphPatchService::DescribeDefinition(Definition);
}

FRigMapperScriptDocumentInfo URigMapperDefinitionService::GetDocument(URigMapperDefinition* Definition)
{
	FRigMapperScriptDocumentInfo Info;
	Info.Definition = Definition;
	if (!Definition)
	{
		Info.Status = TEXT("No RigMapper definition was given.");
		UKismetSystemLibrary::RaiseScriptError(Info.Status);
		return Info;
	}
	Info.bSucceeded = true;
	Info.bPackageDirty = Definition->GetOutermost()->IsDirty();
	Info.bEditorOpen = UE::RigMapper::EditorGraph::IsDefinitionEditorOpen(Definition);
	if (URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition))
	{
		Info.bHasEditorGraph = true;
		Info.bHasUnappliedGraphChanges = Graph->IsDefinitionOutOfSync();
		Info.GraphGuid = Graph->GraphGuid;
		Info.bInSyncConflict = Graph->HasSyncConflictWithDefinition();
		Info.ConflictStamp = Graph->ComputeSyncConflictStamp();
	}
	if (Info.bInSyncConflict)
	{
		Info.Status = TEXT("The editor graph holds unapplied changes AND the definition changed outside the graph. Saving will not persist the graph edits; resolve the conflict first.");
	}
	else
	{
		Info.Status = Info.bHasUnappliedGraphChanges
			? TEXT("The editor graph holds unapplied changes; they are compiled on save.")
			: TEXT("The document matches the last applied definition.");
	}
	return Info;
}

FRigMapperScriptNodeList URigMapperDefinitionService::ListNodes(URigMapperDefinition* Definition, const FString& NameFilter,
	int32 Offset, int32 Limit)
{
	using namespace UE::RigMapper::DefinitionService::Private;
	FRigMapperScriptNodeList Result;
	if (!Definition)
	{
		Result.Status = TEXT("No RigMapper definition was given.");
		UKismetSystemLibrary::RaiseScriptError(Result.Status);
		return Result;
	}
	Result.bSucceeded = true;
	TArray<FRigMapperScriptNodeInfo> Nodes;
	if (URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition))
	{
		Result.bFromEditorGraph = true;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (URigMapperDefinitionEditorGraphNode* RigMapperNode = Cast<URigMapperDefinitionEditorGraphNode>(Node))
			{
				if (MatchesNameFilter(RigMapperNode->NodeName, NameFilter))
				{
					Nodes.Add(MakeGraphNodeInfo(*RigMapperNode));
				}
			}
		}
		Result.Status = TEXT("Listed nodes from the unsaved editor graph.");
	}
	else
	{
		AppendDefinitionNodes(*Definition, Nodes);
		if (!NameFilter.IsEmpty())
		{
			Nodes.RemoveAll([NameFilter](const FRigMapperScriptNodeInfo& Node)
			{
				return !MatchesNameFilter(Node.Name, NameFilter);
			});
		}
		Result.Status = TEXT("Listed nodes from the saved definition; no editor graph is open.");
	}
	ApplyPage(Nodes, Offset, Limit);
	Result.Nodes = MoveTemp(Nodes);
	return Result;
}

FRigMapperScriptValidationReport URigMapperDefinitionService::ValidateDefinition(URigMapperDefinition* Definition)
{
	FRigMapperScriptValidationReport Report;
	if (!Definition)
	{
		Report.Status = TEXT("No RigMapper definition was given.");
		UKismetSystemLibrary::RaiseScriptError(Report.Status);
		return Report;
	}
	Report.bSucceeded = true;
	URigMapperDefinition* Target = Definition;
	if (URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition))
	{
		Target = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Graph->ApplyToDefinition(Target);
		Report.bFromEditorGraph = true;
	}
	// IsDefinitionValid, not Validate: Validate writes bValidated through Modify(), which would dirty
	// the live asset from a Read verb. The scratch branch is transient either way.
	Report.bValid = Target->IsDefinitionValid(&Report.Context, false, true);
	Report.Status = Report.bValid
		? (Report.bFromEditorGraph
			? TEXT("The unsaved graph compiles to a valid definition.")
			: TEXT("The saved definition is valid."))
		: (Report.bFromEditorGraph
			? TEXT("The unsaved graph has validation errors.")
			: TEXT("The saved definition has validation errors."));
	return Report;
}

FRigMapperScriptEvaluateResult URigMapperDefinitionService::EvaluateDefinition(URigMapperDefinition* Definition,
	const TArray<FRigMapperScriptSample>& Inputs)
{
	FRigMapperScriptEvaluateResult Result;
	if (!Definition)
	{
		Result.Status = TEXT("No RigMapper definition was given.");
		UKismetSystemLibrary::RaiseScriptError(Result.Status);
		return Result;
	}

	for (const FRigMapperScriptSample& Sample : Inputs)
	{
		if (!FMath::IsFinite(Sample.Value))
		{
			Result.Status = FString::Printf(TEXT("Sample '%s' is not a finite number."), *Sample.Name);
			UKismetSystemLibrary::RaiseScriptError(Result.Status);
			return Result;
		}
	}

	URigMapperDefinition* Target = Definition;
	if (URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition))
	{
		Target = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Graph->ApplyToDefinition(Target);
		Result.bFromEditorGraph = true;
	}

	// IsDefinitionValid, not Validate: Validate writes bValidated through Modify(), which would dirty
	// the live asset from a Read verb.
	FRigMapperValidationContext Context;
	Result.bValid = Target->IsDefinitionValid(&Context, false, true);

	FacialRigMapping::FRigMapper Mapper;
	if (!Mapper.LoadDefinition(Target))
	{
		Result.Status = Result.bFromEditorGraph
			? TEXT("The unsaved graph could not be compiled for evaluation.")
			: TEXT("The saved definition could not be compiled for evaluation.");
		UKismetSystemLibrary::RaiseScriptError(Result.Status);
		return Result;
	}

	TArray<FString> UnknownNames;
	for (const FRigMapperScriptSample& Sample : Inputs)
	{
		const FName InputName(*Sample.Name);
		if (!Mapper.SetDirectValue(InputName, Sample.Value))
		{
			UnknownNames.Add(Sample.Name);
		}
	}

	const TMap<FName, double> OutputValues = Mapper.GetOutputValues(true);
	Result.Outputs.Reserve(OutputValues.Num());
	for (const TPair<FName, double>& Pair : OutputValues)
	{
		FRigMapperScriptSample Output;
		Output.Name = Pair.Key.ToString();
		Output.Value = Pair.Value;
		Result.Outputs.Add(Output);
	}

	Result.bSucceeded = true;
	if (UnknownNames.Num() > 0)
	{
		Result.Status = FString::Printf(TEXT("Evaluated with unknown input names: %s."), *FString::Join(UnknownNames, TEXT(", ")));
	}
	else
	{
		Result.Status = Result.bFromEditorGraph
			? TEXT("Evaluated the unsaved editor graph.")
			: TEXT("Evaluated the saved definition.");
	}
	return Result;
}

FRigMapperScriptAssetList URigMapperDefinitionService::ListDefinitions(const FString& PathFilter)
{
	FRigMapperScriptAssetList Result;
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	FARFilter Filter;
	Filter.ClassPaths.Add(URigMapperDefinition::StaticClass()->GetClassPathName());
	Filter.bRecursiveClasses = true;
	Filter.bRecursivePaths = true;
	if (!PathFilter.IsEmpty())
	{
		FString Normalized = PathFilter;
		Normalized.ReplaceInline(TEXT("\\"), TEXT("/"));
		if (Normalized.EndsWith(TEXT("/")))
		{
			Normalized.LeftChopInline(1);
		}
		Filter.PackagePaths.Add(*Normalized);
	}

	TArray<FAssetData> Assets;
	Registry.GetAssets(Filter, Assets);
	Result.Assets.Reserve(Assets.Num());
	for (const FAssetData& Asset : Assets)
	{
		if (!UE::RigMapper::AssetAccess::IsAssetVisible(Asset))
		{
			continue;
		}
		FRigMapperScriptAssetInfo Info;
		Info.bSucceeded = true;
		Info.AssetPath = Asset.GetObjectPathString();
		Info.Status = Asset.AssetName.ToString();
		Info.Definition = Cast<URigMapperDefinition>(Asset.FastGetAsset(false));
		Result.Assets.Add(Info);
	}
	Result.bSucceeded = true;
	Result.Status = FString::Printf(TEXT("Found %d RigMapper definition(s)."), Result.Assets.Num());
	return Result;
}

FRigMapperScriptValidationReport URigMapperDefinitionService::ValidateLinkedDefinitions(URigMapperLinkedDefinitions* LinkedDefinitions)
{
	FRigMapperScriptValidationReport Report;
	if (!LinkedDefinitions)
	{
		Report.Status = TEXT("No RigMapper linked definitions were given.");
		UKismetSystemLibrary::RaiseScriptError(Report.Status);
		return Report;
	}
	Report.bSucceeded = true;
	// AreLinkedDefinitionsValid, not Validate: Validate writes each definition's bValidated through Modify(),
	// which would dirty assets from a Read verb. Forced, like ValidateDefinition: saving applies graph edits
	// without clearing a definition's earlier validated state. With warnings, as ValidateDefinition reports them.
	Report.bValid = LinkedDefinitions->AreLinkedDefinitionsValid(&Report.Context, true, true);
	// The asset-level check accepts any source count, but a chain BakeDefinitions refuses is not valid here.
	const int32 SourceCount = LinkedDefinitions->SourceDefinitions.Num();
	if (SourceCount < 2)
	{
		Report.Context.AddError(FString::Printf(
			TEXT("BakeDefinitions needs at least two source definitions; this chain has %d."), SourceCount));
		Report.bValid = false;
	}
	bool bStaleBake = false;
	if (SourceCount >= 2)
	{
		// The checks above judge the stored bake, and only warn about layers that do not connect; the current
		// layers can still fail to bake any output. Bake them into a transient copy to find out without
		// touching the stored bake. Tried even when the stored bake is invalid or empty, as a rebake would be.
		URigMapperLinkedDefinitions* Trial = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Trial->SourceDefinitions = LinkedDefinitions->SourceDefinitions;
		Trial->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		FRigMapperValidationContext TrialContext;
		if (!Trial->BakeDefinitions(&TrialContext))
		{
			Report.Context.AddError(TEXT("Baking the current source definitions gives an invalid definition:"));
			Report.bValid = false;
		}
		else if (LinkedDefinitions->BakedDefinition
			&& UE::RigMapper::DefinitionService::Private::ComputeBakeOrderIndependentHash(*Trial->BakedDefinition)
				!= UE::RigMapper::DefinitionService::Private::ComputeBakeOrderIndependentHash(*LinkedDefinitions->BakedDefinition))
		{
			// Both can be valid, but the runtime evaluates the stored one.
			bStaleBake = true;
			Report.Context.AddWarning(TEXT("The baked definition differs from baking the current source definitions; run BakeDefinitions to update it."));
		}
		// A bake that succeeds can still drop outputs, which only its messages report. The chain check above
		// already reported some of the same messages. An error there, such as a product too large to bake,
		// leaves the chain invalid even though the rest baked.
		if (TrialContext.GetErrorCount() > 0)
		{
			Report.bValid = false;
		}
		for (const FRigMapperValidationMessage& Message : TrialContext.Messages)
		{
			const bool bAlreadyReported = Report.Context.Messages.ContainsByPredicate([&Message](const FRigMapperValidationMessage& Reported)
			{
				// The same text from another layer is a separate problem to fix.
				return Reported.Message == Message.Message && Reported.DefinitionIndex == Message.DefinitionIndex;
			});
			if (!bAlreadyReported)
			{
				Report.Context.Messages.Add(Message);
			}
		}
	}
	const URigMapperDefinition* Baked = LinkedDefinitions->BakedDefinition;
	const bool bBakedEmpty = !Baked || (Baked->Inputs.IsEmpty() && Baked->Outputs.IsEmpty() && Baked->NullOutputs.IsEmpty());
	if (Report.bValid)
	{
		Report.Status = bStaleBake
			? TEXT("The linked chain and its baked definition are valid, but the baked definition is out of date.")
			: TEXT("The linked chain and its baked definition are valid.");
	}
	else if (bBakedEmpty)
	{
		Report.Status = Baked
			? TEXT("The baked definition is empty; BakeDefinitions fills it. Other errors in Context still apply.")
			: TEXT("No baked definition is set. Other errors in Context still apply.");
	}
	else
	{
		Report.Status = TEXT("The linked chain has validation errors.");
	}
	return Report;
}

FRigMapperScriptRigChannelList URigMapperDefinitionService::ListRigChannels(USkeletalMesh* Mesh,
	const TArray<ERigMapperRigElementSource>& Sources, const FString& NameFilter)
{
	FRigMapperScriptRigChannelList Result;
	if (!Mesh)
	{
		Result.Status = TEXT("No skeletal mesh was given.");
		UKismetSystemLibrary::RaiseScriptError(Result.Status);
		return Result;
	}
	if (Sources.Contains(ERigMapperRigElementSource::Bone))
	{
		Result.Status = TEXT("Bones cannot be listed: a RigMapper definition cannot drive them.");
		UKismetSystemLibrary::RaiseScriptError(Result.Status);
		return Result;
	}

	// Only the requested sources are gathered: the ControlRig ones load the mesh's default rig synchronously.
	// Elements deduplicate per source, so leaving a source out does not change the others.
	const auto IsRequested = [&Sources](ERigMapperRigElementSource InSource)
	{
		return Sources.IsEmpty() || Sources.Contains(InSource);
	};
	FRigMapperRigDescriptorBuilder::FOptions Options;
	Options.bIncludeBones = false;
	Options.bIncludeSkeletonCurves = IsRequested(ERigMapperRigElementSource::SkeletonCurve);
	Options.bIncludeMeshCurves = IsRequested(ERigMapperRigElementSource::MeshCurve);
	Options.bIncludeControlRigElements = IsRequested(ERigMapperRigElementSource::ControlRigCurve)
		|| IsRequested(ERigMapperRigElementSource::ControlRigControl);
	const FRigMapperRigDescriptor Descriptor = FRigMapperRigDescriptorBuilder::BuildDescriptor(Mesh, Options);
	// The builder skips a default rig that fails to load or has no hierarchy, which would make an incomplete list look
	// complete. The builder has loaded the rig by now, so this lookup does not load it again.
	const TSoftObjectPtr<UObject> DefaultAnimatingRig = Mesh->GetDefaultAnimatingRig();
	if (Options.bIncludeControlRigElements && !DefaultAnimatingRig.IsNull()
		&& !FRigMapperRigDescriptorBuilder::GetDefaultRigHierarchy(*Mesh))
	{
		Result.Status = FString::Printf(
			TEXT("The mesh's default Control Rig %s could not be loaded or has no hierarchy, so its channels cannot be listed."),
			*DefaultAnimatingRig.ToString());
		UKismetSystemLibrary::RaiseScriptError(Result.Status);
		return Result;
	}
	for (const FRigMapperRigElement& Element : Descriptor.Elements)
	{
		// Same rules as the picker: IsDrivable is the authority, and the filter is a human search string.
		if (Element.IsDrivable()
			&& IsRequested(Element.Source)
			&& (NameFilter.IsEmpty() || Element.Name.Contains(NameFilter, ESearchCase::IgnoreCase)))
		{
			Result.Channels.Add(Element);
		}
	}
	Result.Channels.Sort([](const FRigMapperRigElement& InA, const FRigMapperRigElement& InB)
	{
		return InA.Name.Compare(InB.Name, ESearchCase::CaseSensitive) < 0;
	});
	Result.bSucceeded = true;
	Result.Status = FString::Printf(TEXT("Listed %d channels."), Result.Channels.Num());
	return Result;
}
