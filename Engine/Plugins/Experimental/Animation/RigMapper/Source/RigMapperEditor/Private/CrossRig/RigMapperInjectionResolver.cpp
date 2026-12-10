// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperInjectionResolver.h"

#include "RigMapperDefinition.h"

bool FRigMapperInjectionResolver::IsDefinitionInput(const URigMapperDefinition* InDefinition, const FString& InName)
{
	return InDefinition->Inputs.ContainsByPredicate(
		[&InName](const FString& InInput)
		{
			return InInput.Equals(InName, ESearchCase::CaseSensitive);
		});
}

void FRigMapperInjectionResolver::CollectUpstreamInputs(
	const URigMapperDefinition* InDefinition,
	const FString& InNodeName,
	FRigMapperNameSet& InOutVisited,
	FRigMapperNameSet& OutInputs)
{
	if (InNodeName.IsEmpty() || InOutVisited.Contains(InNodeName))
	{
		return;
	}

	InOutVisited.Add(InNodeName);

	// An Input is a leaf of this walk.
	if (IsDefinitionInput(InDefinition, InNodeName))
	{
		OutInputs.Add(InNodeName);
		return;
	}

	// Find() is non-const; this walk only reads, but the runtime struct exposes no const overload.
	FRigMapperFeatureDefinitions& Features = const_cast<URigMapperDefinition*>(InDefinition)->Features;

	ERigMapperFeatureType FoundType = ERigMapperFeatureType::Invalid;
	const FRigMapperFeature* Feature = Features.Find(InNodeName, FoundType);

	// Find() matches case-insensitively. Reject a case-folded hit rather than walk the wrong feature's
	// inputs; this fails closed (resolves nothing) since no case-sensitive lookup is exposed.
	if (Feature && !Feature->Name.Equals(InNodeName, ESearchCase::CaseSensitive))
	{
		Feature = nullptr;
	}

	if (Feature)
	{
		TArray<FString> FeatureInputs;
		Feature->GetInputs(FeatureInputs);

		for (const FString& FeatureInput : FeatureInputs)
		{
			CollectUpstreamInputs(InDefinition, FeatureInput, InOutVisited, OutInputs);
		}
	}
}

TArray<FString> FRigMapperInjectionResolver::ResolveInjectionInputs(
	const URigMapperDefinition* InDefinition,
	TArrayView<const FRigMapperInjectionNode> InSelectedNodes)
{
	TArray<FString> Result;

	if (!InDefinition)
	{
		return Result;
	}

	FRigMapperNameSet Inputs;

	for (const FRigMapperInjectionNode& Node : InSelectedNodes)
	{
		if (Node.Name.IsEmpty())
		{
			continue;
		}

		// Visited is per-selected-node: sharing it across the selection would let one node's walk consume
		// entries a sibling still needs, silently dropping inputs shared between two selected outputs.
		FRigMapperNameSet Visited;

		switch (Node.Type)
		{
		case ERigMapperFeatureType::Input:
			// Trusts the node type over a definition lookup, so a freshly created Input node not yet
			// compiled into the definition can still be injected.
			Inputs.Add(Node.Name);
			break;

		case ERigMapperFeatureType::Output:
		{
			// Scanned by hand rather than TMap::Find: Outputs compares keys case-insensitively.
			for (const TPair<FString, FString>& Output : InDefinition->Outputs)
			{
				if (Output.Key.Equals(Node.Name, ESearchCase::CaseSensitive))
				{
					CollectUpstreamInputs(InDefinition, Output.Value, Visited, Inputs);
					break;
				}
			}
			break;
		}

		case ERigMapperFeatureType::NullOutput:
			// Names a target curve nothing drives; there is no upstream to walk.
			break;

		case ERigMapperFeatureType::WeightedSum:
		case ERigMapperFeatureType::SDK:
		case ERigMapperFeatureType::Multiply:
		case ERigMapperFeatureType::MathOp:
			CollectUpstreamInputs(InDefinition, Node.Name, Visited, Inputs);
			break;

		default:
			// Comment nodes and anything unrecognized contribute nothing.
			break;
		}
	}

	Result = Inputs.Array();

	// Sorted so the status line naming the injected inputs is stable between selections.
	Result.Sort(
		[](const FString& InA, const FString& InB)
		{
			return InA.Compare(InB, ESearchCase::CaseSensitive) < 0;
		});

	return Result;
}
