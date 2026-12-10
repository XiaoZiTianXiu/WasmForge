// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraph.h"
#include "RigMapperDefinitionEditorGraph.generated.h"

#define UE_API RIGMAPPEREDITOR_API

enum class ERigMapperFeatureType : uint8;
class URigMapperDefinitionEditorGraphNode;
class URigMapperDefinition;
class UEdGraphNode_Comment;

DECLARE_MULTICAST_DELEGATE(FOnGraphStructureUpdated);
DECLARE_MULTICAST_DELEGATE(FOnDefinitionDirtyStateChanged);
DECLARE_DELEGATE_OneParam(FOnFocusNodeRequested, URigMapperDefinitionEditorGraphNode*);

/**
 * 
 */
UCLASS(MinimalAPI)
class URigMapperDefinitionEditorGraph : public UEdGraph
{
	GENERATED_UCLASS_BODY()

public:
	UE_API void Initialize(URigMapperDefinition* InDefinition);
	UE_API virtual void PostEditUndo() override;
	
	FOnGraphStructureUpdated OnGraphStructureUpdated;
	/** Broadcast when the graph starts or stops holding changes that have not been applied to the definition. */
	FOnDefinitionDirtyStateChanged OnDefinitionDirtyStateChanged;
	FOnFocusNodeRequested OnFocusNodeRequested;

	/**
	 * Applies graph nodes state to the definition this graph was initialized with, discarding its
	 * previous state.
	 * Intended to call only on save and close so it does not call Modify() in order not to dirty the state of Definition again.
	 * If needed elsewhere, in order to preserve the undo stack, call Modify outside this method.
	 */
	UE_API void ApplyToDefinition();

	/**
	 * Applies graph nodes state to an arbitrary target definition, discarding its previous state.
	 *
	 * Added for the cross-rig live preview (see FRigMapperPreviewViewModel::RefreshFromGraph): while the
	 * asset editor is open, the graph is ahead of whatever was last saved to WeakDefinition's asset, and
	 * the preview must never write into that live asset outside of an explicit save. Passing a
	 * transient scratch definition here compiles the CURRENT, possibly-unsaved graph state without
	 * touching the saved one. The no-arg overload above is exactly this call targeting WeakDefinition.
	 */
	UE_API void ApplyToDefinition(URigMapperDefinition* InTargetDefinition);
	/**
	 * Rebuilds the graph from the definition and marks every earlier graph snapshot as predating it, so undoing a
	 * transaction that recorded the graph before this reports a conflict rather than leaving unapplied edits a save
	 * would apply.
	 */
	UE_API void RebuildGraph();

	/** RebuildGraph, for resolving a sync conflict in favor of the definition. */
	UE_API void RebuildGraphKeepingDefinition();

	/**
	 * Applies the graph to the definition and marks every earlier definition snapshot as predating it (see
	 * URigMapperDefinition::EditorGraphKeepEpoch), so undoing a definition edit made before this reports a conflict
	 * rather than rebuilding the graph from content that never held its edits.
	 */
	UE_API void ApplyToDefinitionKeepingGraph();

	/**
	 * Brings the graph back in sync with the definition when its content changed outside the graph
	 * (bake, JSON import) since the graph was last built or applied. No-op when the content hash
	 * matches. If current graph content already matches the definition, only the sync baseline changes.
	 * When the graph holds unapplied edits AND the definition changed, the graph is kept and a warning
	 * is logged (see HasSyncConflictWithDefinition) - the caller resolves the conflict explicitly.
	 * Only with no unapplied edits does this fall through to a full RebuildGraph (node positions are
	 * not preserved).
	 */
	UE_API void SyncGraphFromDefinition();

	/**
	 * True when the definition changed outside this graph (bake, JSON import) while the graph holds
	 * unapplied edits of its own, when undo restored unapplied graph content from before a
	 * RebuildGraph, or when undo restored definition content from before an
	 * ApplyToDefinitionKeepingGraph. SyncGraphFromDefinition refuses to rebuild in that state - the
	 * definition would silently discard artist work; the caller must resolve the conflict explicitly.
	 * Pure: no pin resolution, no baseline update, no package dirtied.
	 */
	UE_API bool HasSyncConflictWithDefinition() const;

	/**
	 * Identifies both sides of a sync conflict, so a resolution decided on an earlier read can be refused once
	 * either side changed: a non-negative 53-bit hash of the definition's and the compiled graph's content
	 * hashes, and of the graph state KeepDefinition discards (node positions, properties and links, comment
	 * bounds). -1 when there is no conflict. Compiles the graph into a transient definition; nothing else
	 * changes.
	 */
	UE_API int64 ComputeSyncConflictStamp();
	void RequestRefreshLayout(bool bInRefreshLayout) { bRefreshLayout = bInRefreshLayout; }
	bool NeedsRefreshLayout() const { return bRefreshLayout; }

	/**
	 * True while the graph holds changes ApplyToDefinition has not yet written to the asset definition.
	 * The runtime processor evaluates the definition, so this is exactly the state a Blueprint-like
	 * compile/dirty indicator should surface. That includes a definition undo restored from before
	 * ApplyToDefinitionKeepingGraph: the graph then holds content the definition lost.
	 */
	bool IsDefinitionOutOfSync() const { return bDefinitionOutOfSync || IsDefinitionRestoredFromBeforeKeepGraph(); }

	/**
	 * Records a definition undo restored from before ApplyToDefinitionKeepingGraph in the serialized out-of-sync flag.
	 * Call before saving: that state is detected through transient epochs, so without this a reload would rebuild
	 * the graph from the restored definition and discard the content the graph kept. With the flag set, the saved
	 * sync baseline still tells the restored definition apart from the kept one after a reload.
	 */
	UE_API void RecordRestoredDefinitionConflict();

	/**
	 * Clears the flag RecordRestoredDefinitionConflict set once a redo brings back the definition the graph was
	 * synced with, if the graph still matches it. Without this the flag would report edits that do not exist.
	 */
	UE_API void ClearStaleRestoredDefinitionConflict();

	/** Marks the graph as holding unapplied changes. No-op while RebuildGraph is constructing nodes. */
	UE_API void MarkDefinitionOutOfSync();

	/**
	 * Recomputes the out-of-sync flag by compiling the current graph into a transient definition
	 * and comparing it to the sync baseline (see IsAtSyncBaseline). The transactional flag cannot
	 * be trusted after save: ApplyToDefinition clears it without Modify(), so undo of a later edit
	 * would restore Applied while the graph no longer matches the saved definition.
	 */
	UE_API void RecomputeDefinitionOutOfSync();

	UE_API void LayoutNodes() const;
	
	URigMapperDefinition* GetDefinition() const { return WeakDefinition.Get(); };

	void GetExistingNodeNames(const ERigMapperFeatureType InNodeType, TArray<FString>& OutExistingNames);

	UE_API URigMapperDefinitionEditorGraphNode* CreateGraphNode(const ERigMapperFeatureType InNodeType, UEdGraphPin* InFromPin, const FVector2f& InLocation, bool bSelectNewNode = true, const FString InDesiredNodeName = TEXT(""));

	/**
	 * Deletes the given nodes the same way the graph editor does: schema neighbour cleanup,
	 * DestroyNode, maps, unapplied flag. Comments do not mark the definition out of sync.
	 */
	UE_API void RemoveNodes(const TArray<UEdGraphNode*>& InNodes);
	UE_API TArray<URigMapperDefinitionEditorGraphNode*> GetNodesByName(const TArray<FString>& Inputs, const TArray<FString>& Features, const TArray<FString>& Outputs, const TArray<FString>& NullOutputs) const;
	/** Retrieves first feature node that matches the InNodeName (assumes node names are unique and includes input nodes) */
	UE_API URigMapperDefinitionEditorGraphNode* FindFeatureNodeByName(const FString& InNodeName);
	/** Retrieves first output node that matches the InNodeName (assumes output node names are unique and includes nulloutput nodes) */
	UE_API URigMapperDefinitionEditorGraphNode* FindOutputNodeByName(const FString& InNodeName);
	/** Retrieves all names of requested type nodes */
	UE_API TArray<FString> GetNodesByType(ERigMapperFeatureType InNodeType) const;
	/** Updates the key in the node map when the node is renamed (assumes new name is unique) */
	UE_API bool UpdateNodeNameInMap(const FString& InOldName, const FString& InNewName, const ERigMapperFeatureType InNodeType);
	/** Removes node from the map when deleted */
	UE_API bool RemoveNodeFromMap(const FString& InNodeName, const ERigMapperFeatureType InNodeType);
	/** Rebuilds node map from graph nodes **/
	UE_API void RebuildNodeMaps();
	/**
	 * Inputs compile in Nodes order (see ConstructNodes). Graphs saved before inputs were constructed
	 * first can hold them output-first; while the graph is in sync its input names match the definition,
	 * so this moves input nodes into definition order within their existing Nodes slots. No-op otherwise.
	 */
	UE_API void NormalizeInputNodeOrder();
	/** Gets the next available node position. Input types are placed in the input column; all other types in the output column. */
	UE_API FVector2D GetNextNodeSlotPosition(ERigMapperFeatureType InNodeType) const;
	/** Gets the position for the next node below the given node **/
	UE_API FVector2D GetNextNodeSlotPositionFromNode(const URigMapperDefinitionEditorGraphNode* InNode) const;

	/**
	 * Definition nodes each comment encloses: those wholly inside its box, measured as the graph editor measures
	 * them, so these are exactly the nodes it moves with the comment (see
	 * URigMapperDefinitionEditorGraphSchema::IsNodeUnderComment). Membership is the box alone, so it survives save,
	 * reload and undo with the box. Comments enclosing nothing are omitted.
	 *
	 * bIncludeFittedNodes also includes nodes inside the box at their stored Dimensions, the size a comment was
	 * last fitted to. For layouts, which refit each box: a widget measured after the fit can be larger than the
	 * box, as when a rebuild fits it around default sizes, and the node must stay with it.
	 */
	TArray<TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>> CollectCommentContents(bool bIncludeFittedNodes = false) const;

	/**
	 * Forgets what InComment held when RebuildGraph fitted it, for an edit that sets its bounds: restoring the fitted
	 * bounds later, as by undo, must not bring back members the new bounds were meant to exclude.
	 */
	void ForgetRebuildCommentMembers(const UEdGraphNode_Comment* InComment);

private:
	/** Advances the nontransactional sync baseline only when both current representations already agree. */
	bool TryReconcileMatchingDefinition();
	/**
	 * True when the graph holds pin state compiling drops (see HasWeightedInputsCompilingDrops) other than the state it
	 * last synced with, whether edited or restored by undo. Reporting the graph as matching its definition would let a
	 * rebuild discard it.
	 */
	bool HoldsUnappliedDroppedPinState() const;
	/** Hash of the pin state compiling drops, zero when there is none. */
	uint32 HashDroppedPinState() const;
	/**
	 * True when a weighted sum holds pin state compiling drops: an input with no driver, which keeps its weight for a
	 * relink, or pins sharing a driver, which are summed into one weight. A compiled comparison cannot see that state.
	 */
	bool HasWeightedInputsCompilingDrops() const;
	/** Places every node, then fits each given comment around its nodes. */
	void LayoutNodes(const TArray<TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>>& InCommentContents) const;
	UE_API void ConstructNodes();
	/** Removes every node built from the definition; graph-only comment boxes are kept. */
	UE_API void RemoveDefinitionNodes();
	UE_API URigMapperDefinitionEditorGraphNode* ConstructGraphNode(const FString& NodeName, const ERigMapperFeatureType NodeType);
	UE_API URigMapperDefinitionEditorGraphNode* ConstructGraphNodesRec(URigMapperDefinition* Definition, const FString& InNodeName, bool bIsOutputNode);
	UE_API URigMapperDefinitionEditorGraphNode* ConstructOutputNode(URigMapperDefinition* Definition, const FString& NodeName);
	UE_API URigMapperDefinitionEditorGraphNode* ConstructFeatureNode(URigMapperDefinition* Definition, const FString& NodeName);
	static UE_API void LinkGraphNodes(URigMapperDefinitionEditorGraphNode* InNode, URigMapperDefinitionEditorGraphNode* OutNode);
	UE_API void LayoutNodeRec(URigMapperDefinitionEditorGraphNode* InNode, double InputsWidth, double PosY, TArray<URigMapperDefinitionEditorGraphNode*>& LayedOutNodes) const;
	
	void AddNodeToMap(const ERigMapperFeatureType NodeType, const FString& NodeName, URigMapperDefinitionEditorGraphNode* Node);

private:
	TWeakObjectPtr<URigMapperDefinition> WeakDefinition;
	TMap<FString, URigMapperDefinitionEditorGraphNode*> InputNodes;
	TMap<FString, URigMapperDefinitionEditorGraphNode*> SDKNodes;
	TMap<FString, URigMapperDefinitionEditorGraphNode*> WSNodes;
	TMap<FString, URigMapperDefinitionEditorGraphNode*> MultiplyNodes;
	TMap<FString, URigMapperDefinitionEditorGraphNode*> MathNodes;
	TMap<FString, URigMapperDefinitionEditorGraphNode*> OutputNodes;
	TMap<FString, URigMapperDefinitionEditorGraphNode*> NullOutputNodes;

	bool bRefreshLayout = false;

	/** A node RebuildGraph placed, with the position it was given there. */
	struct FRebuildPlacedNode
	{
		TWeakObjectPtr<UEdGraphNode> Node;
		FIntPoint Position;

		bool IsUnmoved() const
		{
			const UEdGraphNode* PlacedNode = Node.Get();
			return PlacedNode && PlacedNode->NodePosX == Position.X && PlacedNode->NodePosY == Position.Y;
		}
	};
	/** A comment RebuildGraph fitted, its fitted size, and the nodes it fitted it around. */
	struct FRebuildCommentMembers
	{
		FRebuildPlacedNode Comment;
		FIntPoint Size;
		TArray<FRebuildPlacedNode> Members;
	};
	/**
	 * What each comment held when RebuildGraph fitted it, for the next LayoutNodes. That fit used the recreated nodes'
	 * cached sizes; their widgets can since have measured them larger, and a geometric collection would then drop them
	 * from the box instead of refitting it. Once the comment moves or is resized, or a node moves, only the geometric
	 * rule applies to it.
	 */
	mutable TArray<FRebuildCommentMembers> RebuildCommentMembers;
	/** CollectCommentContents(true), plus the RebuildCommentMembers still describing their comments. */
	TArray<TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>> CollectCommentContentsWithRebuildMembers() const;

	/**
	 * True while the graph holds changes ApplyToDefinition has not yet written to the asset definition.
	 * Serialized (not transactional) so a conflict save - a package written with an unapplied graph
	 * next to an externally changed definition - still reports unapplied work after reload; without
	 * it, the first SyncGraphFromDefinition would rebuild from the definition and discard that work.
	 * Save clears it without Modify(), so undo recomputes it from content rather than restoring a
	 * snapshot (see RecomputeDefinitionOutOfSync).
	 */
	UPROPERTY(NonTransactional)
	bool bDefinitionOutOfSync = false;

	/**
	 * True while bDefinitionOutOfSync was set only by RecordRestoredDefinitionConflict. A redo can then restore the
	 * definition the graph was synced with; see ClearStaleRestoredDefinitionConflict.
	 * Saved with that flag, so a reload does not leave it set with nothing able to clear it.
	 */
	UPROPERTY(NonTransactional)
	bool bOutOfSyncFromRestoredDefinition = false;

	/** Set while RebuildGraph constructs nodes so construction-time pin links are not read as user edits. */
	bool bIsRebuildingGraph = false;

	UE_API void SetDefinitionOutOfSync(bool bOutOfSync);

	/**
	 * Content hash of the definition the graph is currently in sync with
	 * (see URigMapperDefinition::ComputeContentHash). Updated by RebuildGraph, SyncGraphFromDefinition
	 * and ApplyToDefinition on the asset definition. Zero on old assets, which forces one harmless
	 * resync the first time they are opened after this was introduced.
	 */
	UPROPERTY(NonTransactional)
	uint32 SyncedDefinitionContentHash = 0;

	/**
	 * Advanced by RebuildGraph, which replaces the graph outside undo. Undo can still restore a graph snapshot
	 * from before it; that snapshot's GraphResolutionEpoch is older, so its unapplied content is reported as a
	 * conflict instead of being applied over the definition the resolution kept.
	 */
	UPROPERTY(NonTransactional)
	int32 ResolutionEpoch = 0;

	/** ResolutionEpoch when the graph content was last rebuilt, applied or reconciled; restored by undo. */
	UPROPERTY()
	int32 GraphResolutionEpoch = 0;

	/**
	 * The definition's EditorGraphKeepEpoch when the graph was last rebuilt from, applied to or reconciled with it.
	 * A definition holding another value was restored by undo from before ApplyToDefinitionKeepingGraph.
	 * Transient like that epoch, so both start again at zero after a reload.
	 */
	UPROPERTY(Transient, NonTransactional)
	int32 DefinitionKeepEpoch = 0;

	/**
	 * Hash of the features, exported in full, of the definition the graph is in sync with; recorded with
	 * SyncedDefinitionContentHash. Unlike that JSON hash it covers values such as a disabled bound, which applying
	 * the graph would still overwrite. Saved like it, so a conflict over such a value survives a reload. Zero on
	 * graphs saved before it was recorded: the content hash alone is their baseline until the next sync.
	 */
	UPROPERTY(NonTransactional)
	uint32 SyncedDefinitionStateHash = 0;

	/**
	 * HashDroppedPinState when the graph last synced with its definition. That state compiles to nothing, so the
	 * comparisons with the definition cannot tell applied state from new; only a change from this is unapplied work.
	 * Saved with the other baseline hashes. Graphs saved before it was recorded treat any such state as unapplied.
	 */
	UPROPERTY(NonTransactional)
	uint32 SyncedDroppedPinStateHash = 0;

	UPROPERTY(NonTransactional)
	bool bSyncedDroppedPinStateRecorded = false;

	/** Records the definition's content and full feature state as the one the graph is in sync with. */
	void RecordSyncBaseline(const URigMapperDefinition& InDefinition);
	/** True when InDefinition holds the content and feature state the graph was last synced with. */
	bool IsAtSyncBaseline(const URigMapperDefinition& InDefinition) const;

	/** True when undo restored definition content from before ApplyToDefinitionKeepingGraph. */
	bool IsDefinitionRestoredFromBeforeKeepGraph() const;
	/** Records both epochs as current: the graph and the definition now agree. */
	void MarkEpochsCurrent();
};

#undef UE_API
