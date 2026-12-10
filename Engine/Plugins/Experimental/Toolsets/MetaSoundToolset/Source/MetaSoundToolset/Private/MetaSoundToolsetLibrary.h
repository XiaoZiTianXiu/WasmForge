// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaSoundToolsetTypes.h"
#include "MetasoundBuilderBase.h"
#include "MetasoundFrontendLiteral.h"
#include "MetasoundFrontendQuery.h"
#include "UObject/TopLevelAssetPath.h"

namespace UE::MetaSoundToolset::Library
{
	// ---------- Registry lookups ----------

	/**
	 * The asset a class came from, null for a native one. An asset's class name is its GUID, so this
	 * is the only thing saying which asset a patch or source node instantiates.
	 */
	FTopLevelAssetPath FindAssetPathForClass(const FMetasoundFrontendClassMetadata& Metadata);

	// ---------- Introspection ----------

	/**
	 * A node's pins and the values authored onto them, or empty arrays if it is not on PageId.
	 * Out-params rather than a record: the callers wanting only pins are on the mutation path.
	 */
	void GetNodeInstancePins(UMetaSoundBuilderBase* Builder, const FGuid& NodeId, const FGuid& PageId,
		TArray<FMetaSoundToolsetInstancePin>& OutInputs, TArray<FMetaSoundToolsetInstancePin>& OutOutputs);

	/**
	 * Adds pins and position to the identities a node listing already reports.
	 *
	 * Takes the whole listing because the class table, the edges and the stored locations are each
	 * walked once for the batch; projecting node by node rescans all three every time.
	 */
	TArray<FMetaSoundToolsetNodeInstance> GetNodeInstances(UMetaSoundBuilderBase* Builder,
		const FGuid& PageId, const TArray<FMetaSoundToolsetNode>& Identities);

	/** One node's instance record. Default-constructed when the page does not carry it. */
	FMetaSoundToolsetNodeInstance GetNodeInstance(UMetaSoundBuilderBase* Builder,
		const FMetaSoundToolsetNode& Node, const FGuid& PageId);

	/**
	 * The interface the node's class declares, accounting for a node configuration.
	 * For naming a node's pins with their descriptions, which the node itself does not carry.
	 */
	FMetaSoundNodeClassPins GetClassInterfaceForNode(UMetaSoundBuilderBase* Builder,
		const FGuid& NodeId, const FGuid& PageId);

	/**
	 * The highest registered version of a class the add menus would offer. Unset when no class has
	 * that name, or its access flags keep it out of new graphs.
	 *
	 * Loads an unloaded class too, so a node can be added straight off the listing.
	 */
	TOptional<FMetasoundFrontendClass> FindHighestOfferedClass(const FMetasoundFrontendClassName& ClassName);

	/**
	 * FindHighestOfferedClass's version, or the default 1.0 when it finds nothing, so callers can't tell that from a real 1.0.
	 * For the callers that have to state a version rather than merely resolve one.
	 *
	 * Loads an unloaded class too, so a node can be added straight off the listing.
	 */
	FMetasoundFrontendVersionNumber GetHighestClassVersion(const FMetasoundFrontendClassName& ClassName);

	/**
	 * Name, data type and constructor flag per graph input. Default is left unset. An input whose
	 * node cannot be re-found is skipped, so the result can be shorter than the graph's input list.
	 */
	TArray<FMetaSoundToolsetGraphMember> GetGraphInputs(UMetaSoundBuilderBase* Builder);

	/** Same for graph outputs, reading the constructor flag off the input pin instead. */
	TArray<FMetaSoundToolsetGraphMember> GetGraphOutputs(UMetaSoundBuilderBase* Builder);

	/** Name, data type and initial value per graph variable on PageId. */
	TArray<FMetaSoundToolsetGraphMember> GetGraphVariables(UMetaSoundBuilderBase* Builder, const FGuid& PageId);

	/** Which variable a node belongs to, and which access it performs. */
	struct FVariableNodeBinding
	{
		FName Variable;

		/** Unset on the variable's own InitVariable node, which performs no access. */
		TOptional<EMetaSoundToolsetVariableNodeKind> Kind;
	};

	/**
	 * Variable bindings by node id on PageId, covering the accessor, mutator, deferred-accessor and
	 * InitVariable nodes. A variable node's class carries the access kind but never the variable name,
	 * which lives only on the graph's variable list.
	 */
	TMap<FGuid, FVariableNodeBinding> GetVariableNodeBindings(UMetaSoundBuilderBase* Builder,
		const FGuid& PageId);

	TArray<FMetasoundFrontendVersion> GetBuilderInterfaces(UMetaSoundBuilderBase* Builder);

	/**
	 * Every node on PageId — interface-provided, graph I/O, processing and variable alike. Ref left
	 * empty; naming nodes is the toolset layer's job. Empty when the asset lacks that page.
	 *
	 * PageId is deliberately not defaulted: the nil GUID is Default's real id, so a default would
	 * read Default rather than mean "unspecified".
	 */
	TArray<FMetaSoundToolsetNode> GetAllNodes(UMetaSoundBuilderBase* Builder, const FGuid& PageId);

	/**
	 * Every edge on PageId, addressed by node id. Same PageId contract as GetAllNodes.
	 * Edges whose pin names cannot be resolved against the live document are omitted.
	 */
	TArray<FMetaSoundToolsetConnection> GetAllEdges(UMetaSoundBuilderBase* Builder, const FGuid& PageId);

	/**
	 * Resolves a node id against the builder's active page.
	 * OutResult is Failed when the id names no node on that page.
	 */
	FMetaSoundNodeHandle FindNodeById(UMetaSoundBuilderBase* Builder, const FGuid& NodeId,
		EMetaSoundBuilderResult& OutResult);

	// ---------- Node handle identity ----------

	/** Builds a node handle from a node id. */
	FMetaSoundNodeHandle MakeNodeHandle(const FGuid& NodeId);

	/** Returns a node handle's id. */
	FGuid GetNodeHandleId(const FMetaSoundNodeHandle& Handle);

	// ---------- Paged graphs ----------

	/** Pages the asset carries, naming which one the builder targets. */
	TArray<FMetaSoundToolsetPageInfo> GetGraphPages(UMetaSoundBuilderBase* Builder);

	/** The page mutations target. Invalid only when Builder is null. */
	FGuid GetBuildPageId(UMetaSoundBuilderBase* Builder);

	/** Whether the asset carries this page, as opposed to the project merely declaring it. */
	bool AssetCarriesPage(UMetaSoundBuilderBase* Builder, const FGuid& PageId);

	/**
	 * A page's declared name, None when undeclared.
	 * Not UMetaSoundSettings::GetPageName, which answers "Default" for an id it cannot find.
	 */
	FName GetPageName(const FGuid& PageId);

	/** The id a project page name refers to, null when no page carries that name. */
	const FGuid* FindPageIdByName(FName PageName);

	/** Pages declared in project MetaSound settings, Default first. */
	TArray<FName> GetProjectPages();

	/**
	 * Switches the build page: transacted, re-registers so audible instances follow. Succeeds without
	 * switching when already there. Failed when the asset lacks the page, or no editor.
	 */
	void SetBuildPage(UMetaSoundBuilderBase* Builder, const FGuid& PageId,
		EMetaSoundBuilderResult& OutResult);

	/** Graph inputs with a default on this page; the rest omitted. */
	TArray<FMetaSoundToolsetDefaultInfo> GetGraphInputDefaults(
		UMetaSoundBuilderBase* Builder, const FGuid& PageId);

	/**
	 * Adds a paged graph to the builder's asset.
	 * OutResult is Failed when the id is not a project page, or is already on the asset.
	 * @param bDuplicateLastGraph Initializes the new page from the most recently added page rather
	 *                            than starting it empty.
	 */
	void AddGraphPage(UMetaSoundBuilderBase* Builder, const FGuid& PageId, bool bDuplicateLastGraph,
		bool bSetAsBuildGraph, EMetaSoundBuilderResult& OutResult);

	/**
	 * Removes a paged graph from the builder's asset. Removing the active build page switches the
	 * builder to an adjacent page. The Default page cannot be removed.
	 */
	void RemoveGraphPage(UMetaSoundBuilderBase* Builder, const FGuid& PageId,
		EMetaSoundBuilderResult& OutResult);

	/**
	 * Sets a graph-input default on one page without moving the builder's active build page.
	 * OutResult is Failed when the asset does not carry that page.
	 */
	void SetGraphInputDefaultOnPage(UMetaSoundBuilderBase* Builder, FName InputName,
		const FMetasoundFrontendLiteral& Default, const FGuid& PageId, EMetaSoundBuilderResult& OutResult);

	// ---------- Values ----------

	bool AreLiteralsEqual(const FMetasoundFrontendLiteral& A, const FMetasoundFrontendLiteral& B);

	/**
	 * Renders a literal in the same encoding the toolset accepts when setting one, so a read value
	 * can be written straight back. Scalars render bare — "true", "440", "0.5", the string itself,
	 * an object's asset path — and arrays as JSON. Floats render at the shortest precision that
	 * reads back identically, rather than the fixed six decimals LexToString gives.
	 *
	 * Renders empty for three different things: a literal with no value, an object literal holding
	 * null, and a value that fails to read as its own type. GetLiteralType separates the first.
	 */
	FString GetLiteralValueString(const FMetasoundFrontendLiteral& Literal);

	/** A literal's type, or None when it carries no value. */
	EMetasoundFrontendLiteralType GetLiteralType(const FMetasoundFrontendLiteral& Literal);

	// ---------- Layout ----------

	/**
	 * Arranges the active page's drawn nodes left to right by connection depth, discarding any manual
	 * arrangement. Each comment box is laid out as a block holding its members and refit around them.
	 * Node sizes are estimated from the document, so the result does not depend on whether the asset
	 * editor is open. One undo transaction, which restores an asset; a transient builder's document is not
	 * transactional, so it records nothing. OutNodesPositioned counts the nodes written, which is every
	 * node the editor draws. Returns false when the builder is null, or when the build page carries no
	 * graph -- the case that otherwise arranges nothing and reads as success.
	 */
	bool LayoutGraph(UMetaSoundBuilderBase* Builder, int32& OutNodesPositioned);

	/**
	 * Gives a position to any drawn node that has none, on every page, without moving the rest. A node added
	 * to a document carries no location, and the editor builds its graph view from stored locations, so
	 * without this an added node stays invisible. False when the builder is null or nothing needed a position.
	 */
	bool PlaceUnpositionedNodes(UMetaSoundBuilderBase* Builder);

	/**
	 * Re-registers the owning asset with force-view-synchronization, which is what makes an open
	 * editor's graph view redraw: it rebuilds only on a registration event, so without this a
	 * mutation stays invisible until the asset is reopened. False when there is nothing to sync,
	 * including the common case of no asset editor being open.
	 */
	bool RefreshEditorGraph(UMetaSoundBuilderBase* Builder);

	/** Nodes the open editor's graph view has drawn, or -1 when no editor graph exists. */
	int32 GetEditorGraphNodeCount(UMetaSoundBuilderBase* Builder);
}
