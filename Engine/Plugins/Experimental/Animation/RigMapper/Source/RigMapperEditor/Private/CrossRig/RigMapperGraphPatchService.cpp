// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperGraphPatchService.h"

#include "RigMapperAssetAccess.h"
#include "RigMapperDefinition.h"
#include "RigMapperEditorLog.h"
#include "RigMapperProcessor.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"
#include "UObject/Package.h"
#include "ScopedTransaction.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#define LOCTEXT_NAMESPACE "RigMapperGraphPatchService"

namespace UE::RigMapper::CrossRig::Private
{
	/** The number of features named InName, compared with InSearchCase. */
	static int32 CountFeaturesNamed(const FRigMapperFeatureDefinitions& InFeatures, const FString& InName, ESearchCase::Type InSearchCase)
	{
		int32 Count = 0;
		const auto CountIn = [&InName, InSearchCase, &Count](const auto& InArray)
		{
			for (const auto& Feature : InArray)
			{
				Count += Feature.Name.Equals(InName, InSearchCase) ? 1 : 0;
			}
		};
		CountIn(InFeatures.WeightedSums);
		CountIn(InFeatures.SDKs);
		CountIn(InFeatures.Multiply);
		CountIn(InFeatures.MathOps);
		return Count;
	}

	/**
	 * Locate a feature by name across all four feature arrays and report which array it was in.
	 *
	 * Hand-rolled rather than FRigMapperFeatureDefinitions::Find because the payload edits below need
	 * the CONCRETE type, and Find only hands back an FRigMapperFeature*. Returning the index alongside
	 * the type lets the caller reach the typed element without a second scan.
	 *
	 * Duplicate names are allowed, so this finds the feature the evaluator uses for the name: it keys features
	 * by FName, which ignores case, and keeps the last one, adding Multiply, WeightedSums, SDKs then MathOps.
	 * Patches still address it case-sensitively: these names leave the engine as JSON and as solver input, where
	 * casing is significant (see FRigMapperNameKeyFuncs). So a feature another one shadows is not found.
	 */
	static bool FindFeature(const FRigMapperFeatureDefinitions& InFeatures, const FString& InName, ERigMapperFeatureType& OutType, int32& OutIndex)
	{
		OutType = ERigMapperFeatureType::Invalid;
		OutIndex = INDEX_NONE;
		const FString* EvaluatedName = nullptr;
		const auto FindLast = [&InName, &OutType, &OutIndex, &EvaluatedName](const auto& InArray, ERigMapperFeatureType InType)
		{
			for (int32 Index = InArray.Num() - 1; Index >= 0; --Index)
			{
				if (InArray[Index].Name.Equals(InName, ESearchCase::IgnoreCase))
				{
					OutType = InType;
					OutIndex = Index;
					EvaluatedName = &InArray[Index].Name;
					return true;
				}
			}
			return false;
		};
		const bool bFound = FindLast(InFeatures.MathOps, ERigMapperFeatureType::MathOp)
			|| FindLast(InFeatures.SDKs, ERigMapperFeatureType::SDK)
			|| FindLast(InFeatures.WeightedSums, ERigMapperFeatureType::WeightedSum)
			|| FindLast(InFeatures.Multiply, ERigMapperFeatureType::Multiply);
		if (bFound && EvaluatedName->Equals(InName, ESearchCase::CaseSensitive))
		{
			return true;
		}
		OutType = ERigMapperFeatureType::Invalid;
		OutIndex = INDEX_NONE;
		return false;
	}

	// True when the name is already taken by an Input or by any feature. Both namespaces matter: the
	// definition's own validation rejects a feature that collides with an input name. Ignoring case, as the runtime's
	// FName keys do: a feature named as a case variant of an input would take over every reference to that input.
	static bool IsNameTaken(const URigMapperDefinition& InDefinition, const FString& InName)
	{
		const bool bIsInput = InDefinition.Inputs.ContainsByPredicate(
			[&InName](const FString& InInput)
			{
				return InInput.Equals(InName, ESearchCase::IgnoreCase);
			});

		if (bIsInput)
		{
			return true;
		}

		// Any feature, including one another feature shadows, for the same reason.
		return CountFeaturesNamed(InDefinition.Features, InName, ESearchCase::IgnoreCase) > 0;
	}

	static FRigMapperGraphPatchResult MakeFailure(const FRigMapperGraphPatch& InPatch, const FString& InMessage)
	{
		FRigMapperGraphPatchResult Result;
		Result.bSucceeded = false;
		Result.Op = InPatch.Op;
		Result.NodeName = InPatch.NodeName;
		Result.Validation.AddError(InMessage);
		return Result;
	}

	static FRigMapperGraphPatchResult MakeSuccess(const FRigMapperGraphPatch& InPatch)
	{
		FRigMapperGraphPatchResult Result;
		Result.bSucceeded = true;
		Result.Op = InPatch.Op;
		Result.NodeName = InPatch.NodeName;
		return Result;
	}

	/**
	 * Strip every reference to a feature name from the rest of the definition.
	 *
	 * Removing a node without this leaves dangling input references that fail validation with an error
	 * naming the SURVIVING feature, not the one that was deleted - which reads as an unrelated problem
	 * and is very hard to trace back to the delete that caused it.
	 */
	static void RemoveReferencesToFeature(URigMapperDefinition& InDefinition, const FString& InName)
	{
		// The runtime resolves references by FName, ignoring case, so every spelling points at nothing once the
		// feature is gone. With an input of that name every spelling resolves to the input instead, so none dangles.
		if (InDefinition.Inputs.ContainsByPredicate([&InName](const FString& InInput)
			{
				return InInput.Equals(InName, ESearchCase::IgnoreCase);
			}))
		{
			return;
		}
		const TFunction<bool(const FString&)> MatchName = [&InName](const FString& InCandidate)
		{
			return InCandidate.Equals(InName, ESearchCase::IgnoreCase);
		};

		for (FRigMapperWsFeature& Feature : InDefinition.Features.WeightedSums)
		{
			for (TMap<FString, double>::TIterator It = Feature.Inputs.CreateIterator(); It; ++It)
			{
				if (MatchName(It.Key()))
				{
					It.RemoveCurrent();
				}
			}
		}

		for (FRigMapperMultiplyFeature& Feature : InDefinition.Features.Multiply)
		{
			Feature.Inputs.RemoveAll(MatchName);
		}

		for (FRigMapperSdkFeature& Feature : InDefinition.Features.SDKs)
		{
			if (MatchName(Feature.Input))
			{
				Feature.Input.Reset();
			}
		}

		for (FRigMapperMathFeature& Feature : InDefinition.Features.MathOps)
		{
			for (FRigMapperMathInput& Input : Feature.Inputs)
			{
				if (MatchName(Input.NodeName))
				{
					// Emptied rather than removed: a MathOp's input count is fixed by its operation, so
					// shrinking the array would make the feature invalid for a different reason.
					Input.NodeName.Reset();
				}
			}
		}

		// An Output whose driver was deleted becomes an Output driven by nothing, which the definition
		// treats as an error. Demoting it to a NullOutput preserves the author's statement that the
		// target curve is accounted for, without claiming something drives it.
		for (TMap<FString, FString>::TIterator It = InDefinition.Outputs.CreateIterator(); It; ++It)
		{
			if (MatchName(It.Value()))
			{
				InDefinition.NullOutputs.AddUnique(It.Key());
				It.RemoveCurrent();
			}
		}
	}

	static bool HasValidParameterPayload(const FRigMapperGraphPatch& InPatch, FString& OutError);

	// Write the payload carried by a patch onto an existing feature. Shared by AddNode and RetuneNode so
	// the two cannot drift in how they interpret the same patch fields.
	static bool ApplyPayload(URigMapperDefinition& InDefinition, const FRigMapperGraphPatch& InPatch,
		ERigMapperFeatureType InType, int32 InIndex, FString& OutError)
	{
		FRigMapperGraphPatch ParameterPatch = InPatch;
		if (InType == ERigMapperFeatureType::WeightedSum)
		{
			ParameterPatch.Op = ERigMapperGraphPatchOp::SetNodeWeight;
			if (!HasValidParameterPayload(ParameterPatch, OutError))
			{
				return false;
			}
			ParameterPatch.Op = ERigMapperGraphPatchOp::SetNodeRange;
			if (!HasValidParameterPayload(ParameterPatch, OutError))
			{
				return false;
			}
		}
		else if (InType == ERigMapperFeatureType::SDK)
		{
			ParameterPatch.Op = ERigMapperGraphPatchOp::SetSdkKeys;
			if (!HasValidParameterPayload(ParameterPatch, OutError))
			{
				return false;
			}
		}

		switch (InType)
		{
		case ERigMapperFeatureType::WeightedSum:
		{
			FRigMapperWsFeature& Feature = InDefinition.Features.WeightedSums[InIndex];
			Feature.Inputs.Reset();
			for (const TPair<FString, double>& Weight : InPatch.InputWeights)
			{
				Feature.Inputs.Add(Weight.Key, Weight.Value);
			}
			Feature.Range = InPatch.Range;
			return true;
		}

		case ERigMapperFeatureType::SDK:
		{
			FRigMapperSdkFeature& Feature = InDefinition.Features.SDKs[InIndex];

			// Validate names before writing keys so a rejected Retune leaves staging unchanged.
			const bool bHasSdkInput = !InPatch.SdkInput.IsEmpty();
			if (InPatch.InputNames.Num() > 1)
			{
				OutError = TEXT("An SDK connection requires exactly one input.");
				return false;
			}
			if (bHasSdkInput && InPatch.InputNames.Num() == 1
				&& !InPatch.SdkInput.Equals(InPatch.InputNames[0], ESearchCase::CaseSensitive))
			{
				OutError = TEXT("SdkInput and InputNames disagree on the SDK source.");
				return false;
			}
			if (!bHasSdkInput && InPatch.InputNames.Num() == 1 && InPatch.InputNames[0].IsEmpty())
			{
				OutError = TEXT("An SDK connection requires exactly one input.");
				return false;
			}

			Feature.Keys = InPatch.SdkKeys;
			if (bHasSdkInput)
			{
				Feature.Input = InPatch.SdkInput;
			}
			else if (InPatch.InputNames.Num() == 1)
			{
				Feature.Input = InPatch.InputNames[0];
			}

			// Sorted on load elsewhere in the module; an unsorted key table evaluates against the wrong
			// segment rather than failing, so it is done here too rather than trusting the caller.
			Feature.Keys.Sort([](const FRigMapperSdkKey& InLeft, const FRigMapperSdkKey& InRight)
			{
				return InLeft.In < InRight.In;
			});
			return true;
		}

		case ERigMapperFeatureType::Multiply:
		{
			FRigMapperMultiplyFeature& Feature = InDefinition.Features.Multiply[InIndex];
			Feature.Inputs = InPatch.InputNames;
			return true;
		}

		case ERigMapperFeatureType::MathOp:
		{
			FRigMapperMathFeature& Feature = InDefinition.Features.MathOps[InIndex];
			Feature.Operation = InPatch.MathOperation;
			Feature.Inputs.Reset();
			for (const FString& InputName : InPatch.InputNames)
			{
				FRigMapperMathInput& Input = Feature.Inputs.AddDefaulted_GetRef();
				Input.NodeName = InputName;
			}
			return true;
		}

		default:
			OutError = FString::Printf(TEXT("Feature type %d cannot carry a payload."), static_cast<int32>(InType));
			return false;
		}
	}

	// Only variable-length input lists can be edited by adding/removing names. SDK and MathOp
	// connections have cardinality or positional constraints and are handled separately.
	static bool GetFeatureInputNames(const FRigMapperFeatureDefinitions& InFeatures,
		ERigMapperFeatureType InType, int32 InIndex, TArray<FString>& OutNames)
	{
		switch (InType)
		{
		case ERigMapperFeatureType::WeightedSum:
			InFeatures.WeightedSums[InIndex].Inputs.GetKeys(OutNames);
			return true;

		case ERigMapperFeatureType::Multiply:
			OutNames = InFeatures.Multiply[InIndex].Inputs;
			return true;


		default:
			return false;
		}
	}

	static bool HasValidParameterPayload(const FRigMapperGraphPatch& InPatch, FString& OutError)
	{
		switch (InPatch.Op)
		{
		case ERigMapperGraphPatchOp::SetNodeWeight:
			for (const TPair<FString, double>& Weight : InPatch.InputWeights)
			{
				if (!FMath::IsFinite(Weight.Value))
				{
					OutError = TEXT("Weights must be finite.");
					return false;
				}
			}
			break;
		case ERigMapperGraphPatchOp::SetNodeRange:
			if ((InPatch.Range.bHasLowerBound && !FMath::IsFinite(InPatch.Range.LowerBound))
				|| (InPatch.Range.bHasUpperBound && !FMath::IsFinite(InPatch.Range.UpperBound))
				|| (InPatch.Range.bHasLowerBound && InPatch.Range.bHasUpperBound
					&& InPatch.Range.LowerBound > InPatch.Range.UpperBound))
			{
				OutError = TEXT("Enabled range bounds must be finite and ordered.");
				return false;
			}
			break;
		case ERigMapperGraphPatchOp::SetSdkKeys:
		{
			// AddNode and RetuneNode reach here too and may leave the keys empty for later; one key is never usable.
			if (InPatch.SdkKeys.Num() == 1)
			{
				OutError = TEXT("An SDK needs at least two keys.");
				return false;
			}
			TSet<double> InputValues;
			for (const FRigMapperSdkKey& Key : InPatch.SdkKeys)
			{
				if (!FMath::IsFinite(Key.In) || !FMath::IsFinite(Key.Out))
				{
					OutError = TEXT("SDK key coordinates must be finite.");
					return false;
				}
				// Normalize signed zero so equal coordinates also hash identically.
				const double InputValue = Key.In == 0.0 ? 0.0 : Key.In;
				if (InputValues.Contains(InputValue))
				{
					OutError = TEXT("SDK keys must have distinct input coordinates.");
					return false;
				}
				InputValues.Add(InputValue);
			}
			break;
		}
		default:
			break;
		}
		return true;
	}

	static void CopyDefinitionContent(const URigMapperDefinition& InSource, URigMapperDefinition& OutTarget)
	{
		OutTarget.Inputs = InSource.Inputs;
		OutTarget.Features = InSource.Features;
		OutTarget.Outputs = InSource.Outputs;
		OutTarget.NullOutputs = InSource.NullOutputs;
	}

	static bool CanPatchGraphParameter(
		URigMapperDefinitionEditorGraph& InGraph, const FRigMapperGraphPatch& InPatch, FString& OutError)
	{
		URigMapperDefinitionEditorGraphNode* Node = InGraph.FindFeatureNodeByName(InPatch.NodeName);
		if (!Node || !Node->NodeName.Equals(InPatch.NodeName, ESearchCase::CaseSensitive))
		{
			OutError = FString::Printf(TEXT("No graph feature named '%s'."), *InPatch.NodeName);
			return false;
		}

		switch (InPatch.Op)
		{
		case ERigMapperGraphPatchOp::SetNodeWeight:
		{
			const URigMapperDefinitionEditorGraphNode_WeightedSum* WeightedSum =
				Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(Node);
			if (!WeightedSum)
			{
				OutError = FString::Printf(TEXT("'%s' is not a weighted sum."), *InPatch.NodeName);
				return false;
			}
			for (const TPair<FString, double>& Weight : InPatch.InputWeights)
			{
				int32 MatchingInputs = 0;
				bool bExactMatch = false;
				for (const FRigMapperWsInput& Input : WeightedSum->WeightedInputs)
				{
					if (Input.Name.Equals(Weight.Key, ESearchCase::IgnoreCase))
					{
						++MatchingInputs;
						bExactMatch |= Input.Name.Equals(Weight.Key, ESearchCase::CaseSensitive);
					}
				}
				// Compilation uses a case-insensitive map; ambiguous array entries cannot round-trip a weight edit.
				if (Weight.Key.IsEmpty() || MatchingInputs != 1 || !bExactMatch)
				{
					OutError = TEXT("Graph weight edits require one existing input with exact spelling and no duplicate names.");
					return false;
				}
			}
			return true;
		}
		case ERigMapperGraphPatchOp::SetNodeRange:
			if (Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(Node))
			{
				return true;
			}
			OutError = FString::Printf(TEXT("'%s' is not a weighted sum."), *InPatch.NodeName);
			return false;
		case ERigMapperGraphPatchOp::SetSdkKeys:
			if (Cast<URigMapperDefinitionEditorGraphNode_SDK>(Node))
			{
				return true;
			}
			OutError = FString::Printf(TEXT("'%s' is not an SDK."), *InPatch.NodeName);
			return false;
		default:
			OutError = TEXT("Only existing weights, ranges and SDK keys can be patched while an editor graph exists. "
				"Use the graph editor for structural changes.");
			return false;
		}
	}

	static void CommitGraphParameters(
		URigMapperDefinitionEditorGraph& InGraph, const URigMapperDefinition& InStaged, const FRigMapperGraphPatchBatch& InBatch)
	{
		TSet<URigMapperDefinitionEditorGraphNode*> ChangedNodes;
		for (const FRigMapperGraphPatch& Patch : InBatch.Patches)
		{
			URigMapperDefinitionEditorGraphNode* Node = InGraph.FindFeatureNodeByName(Patch.NodeName);
			check(Node);
			if (!ChangedNodes.Contains(Node))
			{
				ChangedNodes.Add(Node);
				Node->Modify();
			}

			ERigMapperFeatureType FeatureType = ERigMapperFeatureType::Invalid;
			int32 FeatureIndex = INDEX_NONE;
			const bool bFound = FindFeature(InStaged.Features, Patch.NodeName, FeatureType, FeatureIndex);
			check(bFound);
			if (URigMapperDefinitionEditorGraphNode_WeightedSum* WeightedSum =
				Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(Node))
			{
				const FRigMapperWsFeature& Feature = InStaged.Features.WeightedSums[FeatureIndex];
				// Keep input ordering, unconnected slots and pins; write only explicitly requested parameters.
				if (Patch.Op == ERigMapperGraphPatchOp::SetNodeWeight)
				{
					for (FRigMapperWsInput& Input : WeightedSum->WeightedInputs)
					{
						for (const TPair<FString, double>& Weight : Patch.InputWeights)
						{
							if (Input.Name.Equals(Weight.Key, ESearchCase::CaseSensitive))
							{
								Input.Weight = Feature.Inputs.FindChecked(Weight.Key);
							}
						}
					}
				}
				else
				{
					WeightedSum->Range = Feature.Range;
				}
			}
			else if (URigMapperDefinitionEditorGraphNode_SDK* Sdk = Cast<URigMapperDefinitionEditorGraphNode_SDK>(Node))
			{
				Sdk->Keys = InStaged.Features.SDKs[FeatureIndex].Keys;
			}
			Node->UpdateNodeFields();
		}
	}
}

FRigMapperGraphPatchService::FRigMapperOnDefinitionPatched& FRigMapperGraphPatchService::OnDefinitionPatched()
{
	static FRigMapperOnDefinitionPatched Delegate;
	return Delegate;
}

FRigMapperGraphPatchResult FRigMapperGraphPatchService::ApplyPatch(URigMapperDefinition* InDefinition, const FRigMapperGraphPatch& InPatch)
{
	FRigMapperGraphPatchBatch Batch;
	Batch.Patches.Add(InPatch);
	Batch.TransactionDescription = InPatch.Rationale.IsEmpty() ? TEXT("Patch Rig Mapper Definition") : InPatch.Rationale;

	const FRigMapperGraphPatchBatchResult BatchResult = ApplyPatchBatch(InDefinition, Batch);

	if (BatchResult.Results.Num() == 1)
	{
		FRigMapperGraphPatchResult Result = BatchResult.Results[0];
		Result.bSucceeded = BatchResult.bSucceeded;
		Result.Validation.Messages.Append(BatchResult.Validation.Messages);
		return Result;
	}

	// The batch failed before reaching the op at all (null definition, empty batch). Report against the
	// patch the caller passed rather than returning a defaulted result that names no operation.
	FRigMapperGraphPatchResult Result = UE::RigMapper::CrossRig::Private::MakeFailure(
		InPatch, TEXT("The patch was rejected before it could be applied."));
	Result.Validation.Messages.Append(BatchResult.Validation.Messages);
	return Result;
}

FRigMapperGraphPatchBatchResult FRigMapperGraphPatchService::ApplyPatchBatch(
	URigMapperDefinition* InDefinition, const FRigMapperGraphPatchBatch& InBatch)
{
	using namespace UE::RigMapper::CrossRig::Private;

	FRigMapperGraphPatchBatchResult BatchResult;

	if (!InDefinition)
	{
		BatchResult.Validation.AddError(TEXT("No definition supplied."));
		return BatchResult;
	}

	if (InBatch.Patches.IsEmpty())
	{
		BatchResult.Validation.AddError(TEXT("The patch batch is empty."));
		return BatchResult;
	}

	if (!IsInGameThread())
	{
		BatchResult.Validation.AddError(TEXT("Graph patches must be applied on the game thread."));
		return BatchResult;
	}

	// After the thread check: the permission checks read editor state that is only safe to read on the game thread.
	FString AccessError;
	if (!UE::RigMapper::AssetAccess::CanEditAsset(*InDefinition, AccessError))
	{
		BatchResult.Validation.AddError(AccessError);
		return BatchResult;
	}

	URigMapperDefinitionEditorGraph* Graph = Cast<URigMapperDefinitionEditorGraph>(InDefinition->EditorGraph);
	if (InDefinition->EditorGraph && (!Graph || Graph->GetDefinition() != InDefinition))
	{
		BatchResult.Validation.AddError(TEXT("The definition has an incompatible or uninitialized editor graph."));
		return BatchResult;
	}

	// Stage before opening a transaction: Cancel() discards the undo record, not the mutations.
	URigMapperDefinition* Staged = NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
	if (Graph)
	{
		Graph->ApplyToDefinition(Staged);
	}
	else
	{
		CopyDefinitionContent(*InDefinition, *Staged);
	}

	bool bAnyFailed = false;
	for (const FRigMapperGraphPatch& Patch : InBatch.Patches)
	{
		FString PatchError;
		const bool bCanApply = HasValidParameterPayload(Patch, PatchError)
			&& (!Graph || CanPatchGraphParameter(*Graph, Patch, PatchError));
		FRigMapperGraphPatchResult Result = bCanApply
			? ApplySinglePatch_Internal(*Staged, Patch)
			: MakeFailure(Patch, PatchError);
		bAnyFailed |= !Result.bSucceeded;
		BatchResult.Results.Add(MoveTemp(Result));
		if (bAnyFailed && InBatch.bStopOnFirstFailure)
		{
			break;
		}
	}

	if (bAnyFailed)
	{
		BatchResult.Validation.AddError(TEXT("The batch was rejected. No changes were applied."));
		for (FRigMapperGraphPatchResult& Result : BatchResult.Results)
		{
			if (Result.bSucceeded)
			{
				Result.bSucceeded = false;
				Result.Validation.AddError(TEXT("This operation was not committed because another operation failed."));
			}
		}
		return BatchResult;
	}

	// Incomplete definitions are allowed during authoring. Report validation separately from whether
	// the requested operations can be applied, and never validate by mutating the live definition.
	Staged->bValidated = Staged->IsDefinitionValid(&BatchResult.Validation, false, true);
	const FText TransactionText = InBatch.TransactionDescription.IsEmpty()
		? LOCTEXT("PatchDefinition", "Patch Rig Mapper Definition")
		: FText::FromString(InBatch.TransactionDescription);
	{
		FScopedTransaction Transaction(TransactionText);
		if (Graph)
		{
			// Nodes only: recording the graph would let undo restore its node list after a resync replaced it.
			// Each restored node's PostEditUndo recomputes the graph's sync state instead.
			CommitGraphParameters(*Graph, *Staged, InBatch);
		}
		else
		{
			InDefinition->Modify();
			CopyDefinitionContent(*Staged, *InDefinition);
			InDefinition->bValidated = Staged->bValidated;
		}
	}

	BatchResult.bSucceeded = true;
	if (Graph)
	{
		// Do not broadcast OnDefinitionPatched: its consumers rebuild from the saved definition.
		Graph->RecomputeDefinitionOutOfSync();
		Graph->NotifyGraphChanged();
		Graph->OnGraphStructureUpdated.Broadcast();
	}
	else
	{
		FRigMapperDefinitionsSingleton::Get().ClearFromCache(InDefinition);
		OnDefinitionPatched().Broadcast(InDefinition);
	}
	return BatchResult;
}

FRigMapperGraphPatchResult FRigMapperGraphPatchService::ApplySinglePatch_Internal(
	URigMapperDefinition& InDefinition, const FRigMapperGraphPatch& InPatch)
{
	using namespace UE::RigMapper::CrossRig::Private;

	if (InPatch.NodeName.IsEmpty())
	{
		return MakeFailure(InPatch, TEXT("The patch names no node."));
	}

	ERigMapperFeatureType FoundType = ERigMapperFeatureType::Invalid;
	int32 FoundIndex = INDEX_NONE;
	const bool bExists = FindFeature(InDefinition.Features, InPatch.NodeName, FoundType, FoundIndex);
	const int32 SameNameCount = CountFeaturesNamed(InDefinition.Features, InPatch.NodeName, ESearchCase::IgnoreCase);
	if (InPatch.Op != ERigMapperGraphPatchOp::AddNode
		&& !bExists && CountFeaturesNamed(InDefinition.Features, InPatch.NodeName, ESearchCase::CaseSensitive) > 0)
	{
		// Editing it would report success and change nothing the runtime evaluates.
		return MakeFailure(InPatch, FString::Printf(TEXT("A later feature with the name '%s', compared ignoring case, shadows this one; "
			"the runtime evaluates that one instead."), *InPatch.NodeName));
	}
	if (InPatch.Op == ERigMapperGraphPatchOp::RemoveNode && bExists && SameNameCount > 1)
	{
		// The references to the name would then resolve to another of these features, which can have other
		// inputs, even a cycle. Applying the definition's graph keeps only the evaluated feature of each name.
		return MakeFailure(InPatch, FString::Printf(TEXT("%d features use the name '%s', compared ignoring case; removing one would make "
			"another the evaluated one. Remove the duplicates by applying the definition's graph instead."), SameNameCount, *InPatch.NodeName));
	}

	switch (InPatch.Op)
	{
	case ERigMapperGraphPatchOp::AddNode:
	{
		if (IsNameTaken(InDefinition, InPatch.NodeName))
		{
			// Refused rather than silently uniquified: the caller referred to this node by name in the
			// rest of its batch, so renaming it here would connect the following ops to the wrong node.
			return MakeFailure(InPatch, FString::Printf(TEXT("'%s' is already used by an input or a feature."), *InPatch.NodeName));
		}

		int32 NewIndex = INDEX_NONE;
		switch (InPatch.NodeType)
		{
		case ERigMapperFeatureType::WeightedSum:
			NewIndex = InDefinition.Features.WeightedSums.Add(FRigMapperWsFeature(InPatch.NodeName));
			break;
		case ERigMapperFeatureType::SDK:
			NewIndex = InDefinition.Features.SDKs.Add(FRigMapperSdkFeature(InPatch.NodeName));
			break;
		case ERigMapperFeatureType::Multiply:
			NewIndex = InDefinition.Features.Multiply.Add(FRigMapperMultiplyFeature(InPatch.NodeName));
			break;
		case ERigMapperFeatureType::MathOp:
			NewIndex = InDefinition.Features.MathOps.Add(FRigMapperMathFeature(InPatch.NodeName));
			break;
		default:
			return MakeFailure(InPatch, FString::Printf(TEXT("'%s' is not a feature type that can be added."), *InPatch.NodeName));
		}

		FString PayloadError;
		if (!ApplyPayload(InDefinition, InPatch, InPatch.NodeType, NewIndex, PayloadError))
		{
			// Remove the empty feature so later collect-all diagnostics do not treat it as created.
			switch (InPatch.NodeType)
			{
			case ERigMapperFeatureType::WeightedSum:
				InDefinition.Features.WeightedSums.RemoveAt(NewIndex);
				break;
			case ERigMapperFeatureType::SDK:
				InDefinition.Features.SDKs.RemoveAt(NewIndex);
				break;
			case ERigMapperFeatureType::Multiply:
				InDefinition.Features.Multiply.RemoveAt(NewIndex);
				break;
			case ERigMapperFeatureType::MathOp:
				InDefinition.Features.MathOps.RemoveAt(NewIndex);
				break;
			default:
				break;
			}
			return MakeFailure(InPatch, PayloadError);
		}

		return MakeSuccess(InPatch);
	}

	case ERigMapperGraphPatchOp::RemoveNode:
	{
		if (!bExists)
		{
			return MakeFailure(InPatch, FString::Printf(TEXT("No feature named '%s'."), *InPatch.NodeName));
		}

		// References first: RemoveReferencesToFeature reads the name, and removing the feature would not
		// invalidate that, but doing it in this order keeps the feature present for anything that wants
		// to inspect it while unwiring.
		RemoveReferencesToFeature(InDefinition, InPatch.NodeName);

		switch (FoundType)
		{
		case ERigMapperFeatureType::WeightedSum:
			InDefinition.Features.WeightedSums.RemoveAt(FoundIndex);
			break;
		case ERigMapperFeatureType::SDK:
			InDefinition.Features.SDKs.RemoveAt(FoundIndex);
			break;
		case ERigMapperFeatureType::Multiply:
			InDefinition.Features.Multiply.RemoveAt(FoundIndex);
			break;
		case ERigMapperFeatureType::MathOp:
			InDefinition.Features.MathOps.RemoveAt(FoundIndex);
			break;
		default:
			return MakeFailure(InPatch, FString::Printf(TEXT("'%s' has no removable feature type."), *InPatch.NodeName));
		}

		return MakeSuccess(InPatch);
	}

	case ERigMapperGraphPatchOp::RetuneNode:
	{
		if (!bExists)
		{
			return MakeFailure(InPatch, FString::Printf(TEXT("No feature named '%s'."), *InPatch.NodeName));
		}

		if (FoundType == ERigMapperFeatureType::MathOp)
		{
			return MakeFailure(InPatch, TEXT("MathOp RetuneNode cannot preserve operand constants. "
				"Use the graph editor to retune a MathOp."));
		}

		FString PayloadError;
		if (!ApplyPayload(InDefinition, InPatch, FoundType, FoundIndex, PayloadError))
		{
			return MakeFailure(InPatch, PayloadError);
		}

		return MakeSuccess(InPatch);
	}

	case ERigMapperGraphPatchOp::ConnectPins:
	case ERigMapperGraphPatchOp::DisconnectPins:
	{
		if (!bExists)
		{
			return MakeFailure(InPatch, FString::Printf(TEXT("No feature named '%s'."), *InPatch.NodeName));
		}

		const bool bConnecting = InPatch.Op == ERigMapperGraphPatchOp::ConnectPins;
		if (InPatch.InputNames.IsEmpty() || InPatch.InputNames.ContainsByPredicate([](const FString& Name)
		{
			return Name.IsEmpty();
		}))
		{
			return MakeFailure(InPatch, TEXT("Connection edits require nonempty input names."));
		}

		if (FoundType == ERigMapperFeatureType::SDK)
		{
			FRigMapperSdkFeature& Feature = InDefinition.Features.SDKs[FoundIndex];
			if (bConnecting)
			{
				if (InPatch.InputNames.Num() != 1)
				{
					return MakeFailure(InPatch, TEXT("An SDK connection requires exactly one input."));
				}
				const FString& InputName = InPatch.InputNames[0];
				if (!Feature.Input.IsEmpty() && !Feature.Input.Equals(InputName, ESearchCase::CaseSensitive))
				{
					return MakeFailure(InPatch, TEXT("The SDK already has an input. Disconnect it before connecting a different input."));
				}
				Feature.Input = InputName;
			}
			else if (InPatch.InputNames.ContainsByPredicate([&Feature](const FString& Name)
			{
				return Feature.Input.Equals(Name, ESearchCase::CaseSensitive);
			}))
			{
				Feature.Input.Reset();
			}
			return MakeSuccess(InPatch);
		}

		if (FoundType == ERigMapperFeatureType::MathOp)
		{
			if (bConnecting)
			{
				// Empty names are constant operands, not vacant pins. Without an operand index a
				// name-only connection cannot choose a slot without guessing or overwriting a constant.
				return MakeFailure(InPatch, TEXT("MathOp ConnectPins requires an operand index, which this patch does not provide. "
					"Use the graph editor to edit a specific operand."));
			}
			FRigMapperMathFeature& Feature = InDefinition.Features.MathOps[FoundIndex];
			for (FRigMapperMathInput& Input : Feature.Inputs)
			{
				if (InPatch.InputNames.ContainsByPredicate([&Input](const FString& Name)
				{
					return Input.NodeName.Equals(Name, ESearchCase::CaseSensitive);
				}))
				{
					// Keep the operand's position and stored constant fallback.
					Input.NodeName.Reset();
				}
			}
			return MakeSuccess(InPatch);
		}

		TArray<FString> InputNames;
		if (!GetFeatureInputNames(InDefinition.Features, FoundType, FoundIndex, InputNames))
		{
			return MakeFailure(InPatch, FString::Printf(TEXT("'%s' has no editable input list."), *InPatch.NodeName));
		}

		for (const FString& Name : InPatch.InputNames)
		{
			if (bConnecting)
			{
				InputNames.AddUnique(Name);
			}
			else
			{
				InputNames.RemoveAll([&Name](const FString& InExisting)
				{
					return InExisting.Equals(Name, ESearchCase::CaseSensitive);
				});
			}
		}

		// Routed back through ApplyPayload's shapes by hand, because the weight/constant that pairs with
		// each input is payload the connect op does not carry and must not invent.
		switch (FoundType)
		{
		case ERigMapperFeatureType::WeightedSum:
		{
			FRigMapperWsFeature& Feature = InDefinition.Features.WeightedSums[FoundIndex];
			TMap<FString, double> Rebuilt;
			for (const FString& Name : InputNames)
			{
				// Preserve existing weights; a newly connected input contributes with unit weight.
				const double* Existing = Feature.Inputs.Find(Name);
				Rebuilt.Add(Name, Existing ? *Existing : 1.0);
			}
			Feature.Inputs = MoveTemp(Rebuilt);
			break;
		}
		case ERigMapperFeatureType::Multiply:
			InDefinition.Features.Multiply[FoundIndex].Inputs = InputNames;
			break;
		default:
			return MakeFailure(InPatch, FString::Printf(TEXT("'%s' has no editable input list."), *InPatch.NodeName));
		}

		return MakeSuccess(InPatch);
	}

	case ERigMapperGraphPatchOp::SetNodeWeight:
	{
		if (!bExists)
		{
			return MakeFailure(InPatch, FString::Printf(TEXT("No feature named '%s'."), *InPatch.NodeName));
		}
		if (FoundType != ERigMapperFeatureType::WeightedSum)
		{
			return MakeFailure(InPatch, FString::Printf(TEXT("'%s' is not a weighted sum."), *InPatch.NodeName));
		}

		if (InPatch.InputWeights.IsEmpty())
		{
			return MakeFailure(InPatch, TEXT("SetNodeWeight carries no weight."));
		}

		FRigMapperWsFeature& Feature = InDefinition.Features.WeightedSums[FoundIndex];
		for (const TPair<FString, double>& Weight : InPatch.InputWeights)
		{
			// Add rather than FindOrAdd-then-assign: this op is also the sanctioned way to introduce a
			// weighted input, which is what a solver emitting a single edge actually wants.
			Feature.Inputs.Add(Weight.Key, Weight.Value);
		}

		return MakeSuccess(InPatch);
	}

	case ERigMapperGraphPatchOp::SetNodeRange:
	{
		if (!bExists)
		{
			return MakeFailure(InPatch, FString::Printf(TEXT("No feature named '%s'."), *InPatch.NodeName));
		}
		if (FoundType != ERigMapperFeatureType::WeightedSum)
		{
			return MakeFailure(InPatch, FString::Printf(TEXT("'%s' is not a weighted sum."), *InPatch.NodeName));
		}

		InDefinition.Features.WeightedSums[FoundIndex].Range = InPatch.Range;
		return MakeSuccess(InPatch);
	}

	case ERigMapperGraphPatchOp::SetSdkKeys:
	{
		if (!bExists)
		{
			return MakeFailure(InPatch, FString::Printf(TEXT("No feature named '%s'."), *InPatch.NodeName));
		}
		if (FoundType != ERigMapperFeatureType::SDK)
		{
			return MakeFailure(InPatch, FString::Printf(TEXT("'%s' is not an SDK."), *InPatch.NodeName));
		}
		// Matches SetSdkKeys: replacing the keys of an existing SDK must leave it usable.
		if (InPatch.SdkKeys.Num() < 2)
		{
			return MakeFailure(InPatch, TEXT("An SDK needs at least two keys."));
		}

		FRigMapperSdkFeature& Feature = InDefinition.Features.SDKs[FoundIndex];
		Feature.Keys = InPatch.SdkKeys;
		Feature.Keys.Sort([](const FRigMapperSdkKey& InLeft, const FRigMapperSdkKey& InRight)
		{
			return InLeft.In < InRight.In;
		});
		return MakeSuccess(InPatch);
	}

	default:
		return MakeFailure(InPatch, TEXT("Unrecognized patch operation."));
	}
}

FString FRigMapperGraphPatchService::DescribeDefinition(const URigMapperDefinition* InDefinition)
{
	if (!InDefinition)
	{
		return TEXT("{}");
	}

	const FString DefinitionName = InDefinition->GetName();
	if (InDefinition->EditorGraph)
	{
		URigMapperDefinitionEditorGraph* Graph = Cast<URigMapperDefinitionEditorGraph>(InDefinition->EditorGraph);
		if (!IsInGameThread() || !Graph || Graph->GetDefinition() != InDefinition)
		{
			return TEXT("{\"error\":\"Cannot describe the current editor graph.\"}");
		}
		URigMapperDefinition* Scratch = NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
		Graph->ApplyToDefinition(Scratch);
		Scratch->bValidated = Scratch->IsDefinitionValid(nullptr, false, true);
		InDefinition = Scratch;
	}

	FString WriterOutput;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&WriterOutput);

	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("name"), DefinitionName);
	Writer->WriteValue(TEXT("validated"), InDefinition->WasDefinitionValidated());

	Writer->WriteArrayStart(TEXT("inputs"));
	for (const FString& Input : InDefinition->Inputs)
	{
		Writer->WriteValue(Input);
	}
	Writer->WriteArrayEnd();

	Writer->WriteArrayStart(TEXT("features"));

	const TFunction<void(const FString&, const TCHAR*)> WriteFeatureHeader = [&Writer](const FString& InName, const TCHAR* InType)
	{
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("name"), InName);
		Writer->WriteValue(TEXT("type"), InType);
	};

	for (const FRigMapperWsFeature& Feature : InDefinition->Features.WeightedSums)
	{
		WriteFeatureHeader(Feature.Name, TEXT("weighted_sum"));
		Writer->WriteObjectStart(TEXT("weights"));
		for (const TPair<FString, double>& Input : Feature.Inputs)
		{
			Writer->WriteValue(Input.Key, Input.Value);
		}
		Writer->WriteObjectEnd();
		if (Feature.Range.bHasLowerBound)
		{
			Writer->WriteValue(TEXT("min"), Feature.Range.LowerBound);
		}
		if (Feature.Range.bHasUpperBound)
		{
			Writer->WriteValue(TEXT("max"), Feature.Range.UpperBound);
		}
		Writer->WriteObjectEnd();
	}

	for (const FRigMapperSdkFeature& Feature : InDefinition->Features.SDKs)
	{
		WriteFeatureHeader(Feature.Name, TEXT("sdk"));
		Writer->WriteValue(TEXT("input"), Feature.Input);
		Writer->WriteArrayStart(TEXT("keys"));
		for (const FRigMapperSdkKey& Key : Feature.Keys)
		{
			Writer->WriteObjectStart();
			Writer->WriteValue(TEXT("in"), Key.In);
			Writer->WriteValue(TEXT("out"), Key.Out);
			Writer->WriteObjectEnd();
		}
		Writer->WriteArrayEnd();
		Writer->WriteObjectEnd();
	}

	for (const FRigMapperMultiplyFeature& Feature : InDefinition->Features.Multiply)
	{
		WriteFeatureHeader(Feature.Name, TEXT("multiply"));
		Writer->WriteArrayStart(TEXT("inputs"));
		for (const FString& Input : Feature.Inputs)
		{
			Writer->WriteValue(Input);
		}
		Writer->WriteArrayEnd();
		Writer->WriteObjectEnd();
	}

	for (const FRigMapperMathFeature& Feature : InDefinition->Features.MathOps)
	{
		WriteFeatureHeader(Feature.Name, TEXT("math_op"));
		Writer->WriteValue(TEXT("operation"), static_cast<int32>(Feature.Operation));
		Writer->WriteArrayStart(TEXT("inputs"));
		for (const FRigMapperMathInput& Input : Feature.Inputs)
		{
			Writer->WriteValue(Input.NodeName);
		}
		Writer->WriteArrayEnd();
		Writer->WriteObjectEnd();
	}

	Writer->WriteArrayEnd();

	Writer->WriteObjectStart(TEXT("outputs"));
	for (const TPair<FString, FString>& Output : InDefinition->Outputs)
	{
		Writer->WriteValue(Output.Key, Output.Value);
	}
	Writer->WriteObjectEnd();

	Writer->WriteArrayStart(TEXT("null_outputs"));
	for (const FString& NullOutput : InDefinition->NullOutputs)
	{
		Writer->WriteValue(NullOutput);
	}
	Writer->WriteArrayEnd();

	/**
	 * Inputs that nothing consumes.
	 *
	 * The single most useful thing to hand an author that is deciding what to do next, and the reason
	 * this is not just ExportAsJsonString: "which of this rig's curves am I not using yet" cannot be
	 * read off the interchange format without walking every feature, which a caller reasoning about the
	 * definition should not have to reimplement.
	 */
	TSet<FString, FRigMapperNameKeyFuncs> ConsumedNames;
	for (const FRigMapperWsFeature& Feature : InDefinition->Features.WeightedSums)
	{
		TArray<FString> Names;
		Feature.Inputs.GetKeys(Names);
		ConsumedNames.Append(Names);
	}
	for (const FRigMapperMultiplyFeature& Feature : InDefinition->Features.Multiply)
	{
		ConsumedNames.Append(Feature.Inputs);
	}
	for (const FRigMapperSdkFeature& Feature : InDefinition->Features.SDKs)
	{
		ConsumedNames.Add(Feature.Input);
	}
	for (const FRigMapperMathFeature& Feature : InDefinition->Features.MathOps)
	{
		for (const FRigMapperMathInput& Input : Feature.Inputs)
		{
			ConsumedNames.Add(Input.NodeName);
		}
	}

	for (const TPair<FString, FString>& Output : InDefinition->Outputs)
	{
		ConsumedNames.Add(Output.Value);
	}

	Writer->WriteArrayStart(TEXT("unconsumed_inputs"));
	for (const FString& Input : InDefinition->Inputs)
	{
		if (!ConsumedNames.Contains(Input))
		{
			Writer->WriteValue(Input);
		}
	}
	Writer->WriteArrayEnd();

	Writer->WriteObjectEnd();
	Writer->Close();

	return WriterOutput;
}

#undef LOCTEXT_NAMESPACE
