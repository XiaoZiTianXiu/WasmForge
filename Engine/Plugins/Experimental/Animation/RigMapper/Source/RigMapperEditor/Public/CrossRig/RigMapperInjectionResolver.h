// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "CrossRig/RigMapperCrossRigTypes.h"

#define UE_API RIGMAPPEREDITOR_API

class URigMapperDefinition;
enum class ERigMapperFeatureType : uint8;

/** One graph node the user has selected, identified the way the graph itself identifies it. */
struct FRigMapperInjectionNode
{
	FString Name;

	/**
	 * Taken from the selected graph node rather than inferred from the name, since a definition's
	 * Outputs map is keyed by target-rig curve name while features and inputs are source-side names,
	 * and nothing prevents the same name existing as both.
	 */
	ERigMapperFeatureType Type = ERigMapperFeatureType::Invalid;

	FRigMapperInjectionNode() = default;

	FRigMapperInjectionNode(const FString& InName, ERigMapperFeatureType InType)
		: Name(InName)
		, Type(InType)
	{
	}
};

/**
 * Resolves a graph selection to the set of definition Inputs it should drive, for the preview's
 * injection mode.
 *
 * Selecting an Input injects that input. Selecting an Output or a feature injects the transitive
 * upstream closure of Inputs feeding it. Selecting several nodes injects the union.
 *
 * Pure logic over a definition - no world, components or graph pins - so it is testable headlessly.
 */
class FRigMapperInjectionResolver
{
public:
	/**
	 * @param InDefinition    Compiled definition to walk.
	 * @param InSelectedNodes Selected nodes. Types other than Input/Output/NullOutput/feature are ignored.
	 * @return Input names to drive, sorted, without duplicates. Empty if nothing selected resolves to a drivable input.
	 */
	static UE_API TArray<FString> ResolveInjectionInputs(
		const URigMapperDefinition* InDefinition,
		TArrayView<const FRigMapperInjectionNode> InSelectedNodes);

private:
	/**
	 * Walks upstream from a node name, adding every Input reachable from it.
	 *
	 * @param InDefinition  Definition to walk.
	 * @param InNodeName    Node to start from.
	 * @param InOutVisited  Names already visited, to guard against cycles in a mid-edit graph.
	 * @param OutInputs     Receives every Input name reached.
	 */
	static void CollectUpstreamInputs(
		const URigMapperDefinition* InDefinition,
		const FString& InNodeName,
		FRigMapperNameSet& InOutVisited,
		FRigMapperNameSet& OutInputs);

	/** @return True if InName is one of the definition's declared Inputs, compared case-sensitively. */
	static bool IsDefinitionInput(const URigMapperDefinition* InDefinition, const FString& InName);
};

#undef UE_API
