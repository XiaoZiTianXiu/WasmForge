// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "Internationalization/Text.h"
#include "Math/MathFwd.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/SharedPointer.h"

class FCompilerResultsLog;
class FSlateRect;
class IAssetReferenceFilter;
class UClass;
class UEdGraph;
class UEdGraphNode;
class UObject;
class UUAFAnimTreeEdGraph;
class UUAFAnimTreeEdGraphNode;
struct FAssetData;

#define UE_API UAFANIMNODEUNCOOKEDONLY_API

namespace UE::UAF
{
	class UUAFAnimTree;
	struct FUAFAnimNodeDesc;
	struct FUAFAnimNodeDescEx;
}

namespace UE::UAF::UncookedOnly::AnimTreeGraph
{
	/** Result of converting an FUAFAnimNodeDesc(Ex) hierarchy into a node graph. */
	struct FGraphBuildResult
	{
		TArray<UUAFAnimTreeEdGraphNode*> CreatedNodes;

		UUAFAnimTreeEdGraphNode* RootNode = nullptr;
	};

	/**
	 * Route to FUAFAnimNodeDataFactory, which lives in UAFAnimNodeEditor.
	 *
	 * That module depends on this one, so the dependency cannot be followed directly. UAFAnimNodeEditor binds these
	 * on startup; until then, asset drops and asset pastes are simply unavailable rather than broken.
	 */
	struct FUAFAnimNodeDescFactoryBridge
	{
		DECLARE_DELEGATE_RetVal_OneParam(bool, FIsAssetSupported, const UObject*);
		DECLARE_DELEGATE_RetVal_TwoParams(TInstancedStruct<FUAFAnimNodeDesc>, FMakeDescFromAsset, UObject*, const TInstancedStruct<FUAFAnimNodeDesc>&);
		DECLARE_DELEGATE_OneParam(FSpawnAssetRefusedNotification, const UObject*);
		DECLARE_DELEGATE_RetVal_OneParam(FText, FGetAssetRefusedReason, const UObject*);

		static UE_API FIsAssetSupported IsAssetSupported;
		static UE_API FMakeDescFromAsset MakeDescFromAsset;

		/** Shows the author a notification that the factory refused Asset after the asset filter let it through. Once per action. */
		static UE_API FSpawnAssetRefusedNotification SpawnAssetRefusedNotification;

		/** Why the factory refuses Asset in a graph, for the drag tooltip. Empty text when it gives no specific reason. */
		static UE_API FGetAssetRefusedReason GetAssetRefusedReason;

		/**
		 * Whether a node can be built for this asset: the factory knows its class and allows the asset in a graph. A
		 * rig module, for one, has a registered class and makes no node. False when nothing has bound the bridge.
		 */
		static UE_API bool CanMakeNodeFromAsset(const UObject* Asset);

		/**
		 * A descriptor for Asset, keeping any settings from CurrentDesc that still apply.
		 * Returns an invalid descriptor when the asset has no registered factory, or when the factory refuses it.
		 */
		static UE_API TInstancedStruct<FUAFAnimNodeDesc> MakeDesc(UObject* Asset, const TInstancedStruct<FUAFAnimNodeDesc>& CurrentDesc);
	};

	/** Why CompileGraphToNodeDesc runs. */
	enum class ECompileReason : uint8
	{
		/**
		 * A compile job, or a direct call of CompileGraphToNodeDesc.
		 * A compile job rebuilds the editor preview when it finishes, and a direct call does not.
		 */
		Compile,

		/**
		 * The bake in PreSave, before the save writes the package.
		 * An autosave does not write the asset registry tags.
		 */
		Save,
	};

	/**
	 * Editor-side presentation hooks, bound by UAFAnimNodeEditor on startup.
	 */
	struct FUAFAnimTreeGraphEditorHooks
	{
		DECLARE_DELEGATE_OneParam(FOnCompilerMessagesChanged, const UUAFAnimTreeEdGraph&);
		DECLARE_DELEGATE_OneParam(FLayoutGraph, UUAFAnimTreeEdGraph&);
		DECLARE_DELEGATE_OneParam(FLayoutSubtreeInPlace, UEdGraphNode&);
		DECLARE_MULTICAST_DELEGATE_TwoParams(FOnInputKindChanged, UUAFAnimTree&, ECompileReason);

		/** Called after a compile has replaced every node's messages. */
		static UE_API FOnCompilerMessagesChanged OnCompilerMessagesChanged;

		/**
		 * Called when CompileGraphToNodeDesc finds a new input kind.
		 * The kind is new when it differs from the previous kind of the anim tree, or from the kind in its asset registry tag.
		 * UUAFAnimTree::InputKind holds the new kind, and the compile can also have reported errors.
		 * The reason tells a listener whether a save is about to write the package.
		 * Broadcast on the game thread only.
		 */
		static UE_API FOnInputKindChanged OnInputKindChanged;

		/**
		 * The auto layout, which measures node widgets and so lives in the editor module. The schema's context menu
		 * entries call these. LayoutGraph arranges every node reachable from the output node; LayoutSubtreeInPlace
		 * arranges everything feeding a node, leaving the node itself where it is.
		 */
		static UE_API FLayoutGraph LayoutGraph;
		static UE_API FLayoutSubtreeInPlace LayoutSubtreeInPlace;

		DECLARE_DELEGATE_RetVal_TwoParams(bool, FGetSelectionBounds, const UEdGraph&, FSlateRect&);

		/**
		 * The bounds of the nodes selected in the panel showing a graph, padded to suit a comment box around them.
		 * Selection belongs to the panel, so this lives in the editor module. False when nothing is selected or the
		 * graph is not open.
		 */
		static UE_API FGetSelectionBounds GetSelectionBounds;

		DECLARE_DELEGATE_RetVal_TwoParams(bool, FGetSelectedNodes, const UEdGraph&, TArray<UEdGraphNode*>&);
		DECLARE_DELEGATE_RetVal_TwoParams(bool, FFocusNodes, const UEdGraph&, TConstArrayView<UEdGraphNode*>);

		/**
		 * The selection in the panels showing a graph, and framing nodes in them, for scripts.
		 * Selection belongs to the panels, so these live in the editor module.
		 * GetSelectedNodes reads the selection the panel in use last reported, and is false when no panel has reported one.
		 * FocusNodes selects and frames the nodes in every workspace panel showing the graph, and is false when there is none.
		 */
		static UE_API FGetSelectedNodes GetSelectedNodes;
		static UE_API FFocusNodes FocusNodes;

		DECLARE_DELEGATE_RetVal_TwoParams(bool, FGetMeasuredNodeSize, const UEdGraphNode&, FVector2f&);

		/**
		 * A node's size as its widget draws it, for a layout run from outside the graph editor. False when the node has
		 * no widget that has been measured, such as when the graph is not open; the layout then estimates the size.
		 */
		static UE_API FGetMeasuredNodeSize GetMeasuredNodeSize;

		DECLARE_DELEGATE_RetVal_OneParam(FString, FExportNodesToText, const TSet<UObject*>&);
		DECLARE_DELEGATE_RetVal_FourParams(FGraphBuildResult, FPasteText, UUAFAnimTreeEdGraph&, const FVector2f&, const FString&, bool);

		/**
		 * The clipboard format, which lives in the editor module with the copy and paste commands. ExportNodesToText
		 * serialises nodes and the links between them; PasteText turns that text - or a copied descriptor, or asset
		 * references - back into nodes around a location.
		 * PasteText's bool asks for the layout to run again on later frames, once new nodes have been measured.
		 * A script passes false, so the positions are final when the paste returns.
		 */
		static UE_API FExportNodesToText ExportNodesToText;
		static UE_API FPasteText PasteText;
	};

	/**
	 * Turns a FUAFAnimNodeDesc and everything it references into graph nodes
	 */
	UE_API FGraphBuildResult BuildNodesFromDesc(UUAFAnimTreeEdGraph& Graph, const TInstancedStruct<FUAFAnimNodeDesc>& Desc);

	/**
	 * Turns a FUAFAnimNodeDescEx and everything it references into graph nodes
	 * This is the shared entry point for migrating pre-graph assets and for pasting a copied FUAFAnimNodeDescEx.
	 *
	 * Reads the baked node, in which the modifiers are already nested one inside the next, so a modifier stack falls
	 * out as a chain of single-child nodes without being flattened explicitly.
	 */
	UE_API FGraphBuildResult BuildNodesFromDescEx(UUAFAnimTreeEdGraph& Graph, const FUAFAnimNodeDescEx& DescEx);

	/**
	 * The descriptor RootNode and everything feeding it compile to, with each pose input holding its child, which
	 * BuildNodesFromDesc turns back into the same nodes. A FUAFAnimNodeDescEx input holds its child as its base only, with
	 * no baked copy. A disabled node is an error, since the descriptor would hold only its first input and replacing the
	 * subtree with it would lose the rest. Changes nothing in the graph, and badges no node: what a compile would report as
	 * an error is added to OutErrors instead.
	 */
	TInstancedStruct<FUAFAnimNodeDesc> ReadSubtreeAsDesc(UUAFAnimTreeEdGraphNode& RootNode, TArray<FString>& OutErrors);

	/**
	 * Upgrade old content creating graph nodes from the NodeDescEx and linking the output node.
	 * Nodes are created with no positions of their own; the editor lays the graph out after migrating.
	 */
	UE_API void InitializeGraphFromNodeDesc(UUAFAnimTreeEdGraph& Graph, const UUAFAnimTree& Asset);

	/**
	 * Removes Node from its graph and breaks its links. Every removal goes through here, so that a removed node's name is
	 * free to take: a removed node keeps its name until it is collected, and the undo buffer keeps it alive, so it moves to
	 * the transient package. An undo puts it back in the graph under its name.
	 */
	UE_API void RemoveNodeFromGraph(UEdGraphNode& Node);

	/** Removes Node from its graph as RemoveNodeFromGraph does, joining its first child to whatever was consuming its pose. */
	UE_API void RemoveNodePreservingConnections(UUAFAnimTreeEdGraphNode& Node);

	/**
	 * Replaces Node's descriptor with Desc, which can be of another type.
	 *
	 * A new type can declare different child node entries, so the pins are rebuilt and the graph notified; links on pins
	 * the new type keeps survive, as ReconstructNode describes. Calls Modify on the node and marks the graph for compile,
	 * but opens no transaction: the caller decides that.
	 *
	 * @return false, leaving the node unchanged, when Desc is invalid.
	 */
	UE_API bool ApplyNodeDesc(UUAFAnimTreeEdGraphNode& Node, const TInstancedStruct<FUAFAnimNodeDesc>& Desc);

	/** Builds a node for an asset that has a registered descriptor factory, or returns null if it has none. */
	UE_API UUAFAnimTreeEdGraphNode* CreateNodeForAsset(UUAFAnimTreeEdGraph& Graph, UObject* Asset, const FVector2f& Location);

	/**
	 * Builds a node that holds Desc, or returns null when Desc is invalid. Lets a caller make every descriptor before it
	 * opens a transaction, so that an action whose assets are all refused changes nothing.
	 */
	UE_API UUAFAnimTreeEdGraphNode* CreateNodeForDesc(UUAFAnimTreeEdGraph& Graph, const TInstancedStruct<FUAFAnimNodeDesc>& Desc, const FVector2f& Location);

	/**
	 * What the asset owning Graph is allowed to reference - an asset in an unrelated game feature plugin is not.
	 *
	 * Built once and handed to CanReferenceAsset per candidate, since building it is not free and both dropping and
	 * pasting handle several assets at a time. Null where there is no editor or no graph to build one from, which
	 * CanReferenceAsset reads as no restriction.
	 */
	UE_API TSharedPtr<IAssetReferenceFilter> MakeGraphReferenceFilter(const UEdGraph* Graph);

	/**
	 * Whether Filter allows a reference to AssetData, which every path that brings an asset into a graph - dropping,
	 * pasting, the node's own asset selector - has to agree on. OutFailureReason takes the filter's explanation of why
	 * not, for the drag tooltip.
	 */
	UE_API bool CanReferenceAsset(const TSharedPtr<IAssetReferenceFilter>& Filter, const FAssetData& AssetData, FText* OutFailureReason = nullptr);

	/**
	 * Replaces the graph editor's selection with Nodes, so nodes that were just created come up selected and can be
	 * dragged straight into place. Does nothing when the graph is not open in a panel.
	 */
	UE_API void SelectNodes(UUAFAnimTreeEdGraph& Graph, const TArray<UUAFAnimTreeEdGraphNode*>& Nodes);

	/**
	 * Bakes the graph into the asset's NodeDesc, which is what the runtime reads.
	 *
	 * Problems are reported to Log against the offending node and mirrored onto the node itself so it shows a badge.
	 * A partial tree is still written on failure.
	 *
	 * Also sets the input kind of Asset from its Modifier Input nodes, even on failure, because the nodes that play the tree check the kind again.
	 * On the game thread, broadcasts FUAFAnimTreeGraphEditorHooks::OnInputKindChanged with Reason when the kind changes, or when the asset registry tag holds another kind.
	 *
	 * @return true if the graph compiled without errors.
	 */
	UE_API bool CompileGraphToNodeDesc(UUAFAnimTreeEdGraph& Graph, UUAFAnimTree& Asset, FCompilerResultsLog& Log, ECompileReason Reason);

	/**
	 * Returns true if the asset registry entry of Asset holds another input kind than Asset.
	 * Returns false off the game thread, for an object that is not an asset, and for an asset that the registry does not know yet.
	 */
	UE_API bool IsRegistryInputKindStale(const UUAFAnimTree& Asset);
}

#undef UE_API
