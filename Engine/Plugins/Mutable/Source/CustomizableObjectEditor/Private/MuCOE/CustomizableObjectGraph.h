// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraph.h"

#include "CustomizableObjectGraph.generated.h"

#define UE_API CUSTOMIZABLEOBJECTEDITOR_API

class UEdGraphNode;
class UEdGraphPin;
class UObject;

namespace UE::Mutable::Private
{
	/**
	 * Marks the current thread as running Customizable Object graph backwards compatible fixups.
	 * PostBackwardsCompatibleFixup runs on every load (some nodes reconstruct there unconditionally), and version fixups run on
	 * every load of an asset saved with an older version, so random pin ids and node guids make every save or cook of an
	 * unchanged asset differ. Inside the scope, UCustomizableObjectNode::CustomCreatePin, CreateNewNodeGuid and MakeNewNodeName
	 * derive them from the graph content instead.
	 */
	class FDeterministicFixupIdScope
	{
	public:
		FDeterministicFixupIdScope();
		~FDeterministicFixupIdScope();

		FDeterministicFixupIdScope(const FDeterministicFixupIdScope&) = delete;
		FDeterministicFixupIdScope& operator=(const FDeterministicFixupIdScope&) = delete;

	private:
		const UEdGraphNode* PreviousSourceNode;
		int32 PreviousPhase;
		int32 PreviousNumNodesCreated;
	};

	/** Marks SourceNode as the node whose fixup is running. Nodes created inside get guids derived from it, the phase and their creation order. */
	class FDeterministicFixupSourceScope
	{
	public:
		/** Phase is the custom version of the fixup, or PostFixupPhase for PostBackwardsCompatibleFixup. */
		FDeterministicFixupSourceScope(const UEdGraphNode& SourceNode, int32 Phase);
		~FDeterministicFixupSourceScope();

		FDeterministicFixupSourceScope(const FDeterministicFixupSourceScope&) = delete;
		FDeterministicFixupSourceScope& operator=(const FDeterministicFixupSourceScope&) = delete;

		static constexpr int32 PostFixupPhase = -1;

	private:
		const UEdGraphNode* PreviousSourceNode;
		int32 PreviousPhase;
		int32 PreviousNumNodesCreated;
	};

	/** Return true while a FDeterministicFixupIdScope is active on this thread. */
	bool IsRunningDeterministicFixup();

	/**
	 * When a FDeterministicFixupIdScope is active on this thread, replaces the random id of NewPin with one derived from its
	 * owning node, its name and direction, and the ids of the node's other pins.
	 * Called by UCustomizableObjectNode::CustomCreatePin, before anything stores the pin id (pin data, FEdGraphPinReference).
	 */
	void MakeFixupPinIdDeterministic(UEdGraphPin& NewPin);

	/**
	 * Replacement for UEdGraphNode::CreateNewGuid at node creation sites. Inside a FDeterministicFixupIdScope the guid is derived
	 * from the node outer path, the active FDeterministicFixupSourceScope, the number of nodes it already created and the node class,
	 * and never matches the guid of another node in the graph. Outside, it calls CreateNewGuid.
	 */
	void CreateNewNodeGuid(UEdGraphNode& Node);

	/**
	 * Name for a node created from a template. Inside a FDeterministicFixupIdScope it returns a name unique in Graph whose number
	 * only depends on the graph content. Templates created in the transient package get a number that depends on how many
	 * templates the process created before, and DuplicateObject keeps it. Outside, it returns NAME_None.
	 */
	FName MakeNewNodeName(UObject& Graph, const UEdGraphNode& NodeTemplate);
}

UCLASS(MinimalAPI)
class UCustomizableObjectGraph : public UEdGraph
{
public:
	GENERATED_BODY()

	UE_API UCustomizableObjectGraph();

	// UObject Interface
	UE_API virtual void PostLoad() override;
	UE_API void PostRename(UObject * OldOuter, const FName OldName) override;

	UE_API virtual bool IsEditorOnly() const override;

	// Own Interface
	UE_API void NotifyNodeIdChanged(const FGuid& OldGuid, const FGuid& NewGuid);

	UE_API FGuid RequestNotificationForNodeIdChange(const FGuid& OldGuid, const FGuid& NodeToNotifyGuid);

	UE_API void PostDuplicate(bool bDuplicateForPIE) override;

	/** Adds the necessary nodes for a CO to work */
	UE_API void AddEssentialGraphNodes();

	UE_API void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion);

	UE_API void PostBackwardsCompatibleFixup();

	UE_API bool IsMacro() const;

private:

	// Request Node Id Update Map
	TMap<FGuid, TSet<FGuid>> NodesToNotifyMap;

	// Guid map with the key beeing the old Guid and the Value the new one, filled after duplicating COs
	TMap<FGuid, FGuid> NotifiedNodeIdsMap;
};

#undef UE_API
