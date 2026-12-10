// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Math/Box2D.h"
#include "Math/MathFwd.h"
#include "Math/Vector2D.h"

struct FCommonUIFocusState;
struct FCommonUITreeSnapshot;

/**
 * How a node relates to CommonUI's activation state, least to most noteworthy.
 * Focus ownership and active root are flags, not states: they compose with any of these.
 */
enum class ECommonUITreeGraphNodeState : uint8
{
	Deactivated,
	/** Activated, but under a root other than the active one, so its bindings are unreachable. */
	ActivatedOutsideActiveRoot,
	Activated,
	/** The node CommonUI currently routes input and focus through. */
	Leafmost
};

const TCHAR* LexToString(ECommonUITreeGraphNodeState State);

/** Whether a root comes from the legacy root list or an action domain. */
enum class ECommonUITreeGraphRootKind : uint8
{
	Standard,
	ActionDomain
};

const TCHAR* LexToString(ECommonUITreeGraphRootKind Kind);

/** Main axis of the layout; the cross axis is the other one. */
enum class ECommonUITreeGraphOrientation : uint8
{
	TopDown,
	LeftToRight
};

/** "td" / "lr"; also the spelling used in config and the dump. */
const TCHAR* LexToString(ECommonUITreeGraphOrientation Orientation);

/** Returns false and leaves OutOrientation untouched for anything but "td" / "lr". */
bool LexTryParseString(ECommonUITreeGraphOrientation& OutOrientation, const TCHAR* Buffer);

/** One action binding under a node, from a "-<action>: Owner [..]" dump line. */
struct FCommonUITreeGraphBinding
{
	FString ActionName;
	/** Game, Menu or All. */
	FString InputMode;
	bool bDisplayInActionBar = false;
};

/** One activatable in the tree. Indices refer to FCommonUITreeGraph::Nodes. */
struct FCommonUITreeGraphNode
{
	/** Object name; the focus state and snapshot key on it too. Not unique within a tree. */
	FString WidgetName;
	/** MakeNodeKey result, assigned by BuildGraphFromSnapshot; the identity to hold across polls. */
	FString Key;
	bool bIsActivated = false;
	bool bSupportsActivationFocus = false;
	/** Placeholder for a node that outlived its widget; only NumBindings is meaningful. */
	bool bIsInvalid = false;
	/** Slate layer id of the cached widget; INDEX_NONE if none. */
	int32 PaintLayer = INDEX_NONE;
	/** Bindings the node holds, including any whose handle no longer resolves, so it can exceed Bindings.Num(). */
	int32 NumBindings = 0;
	int32 Depth = 0;
	int32 Parent = INDEX_NONE;
	TArray<int32> Children;
	TArray<FCommonUITreeGraphBinding> Bindings;

	ECommonUITreeGraphNodeState State = ECommonUITreeGraphNodeState::Deactivated;
	bool bIsActiveRootNode = false;
	bool bOwnsFocus = false;
	/** Focus matched by class name rather than object name, so only a guess. */
	bool bFocusMatchedByClass = false;
	/** The focused widget inside this activatable; empty unless bOwnsFocus. */
	FString FocusCaption;
};

struct FCommonUITreeGraphRoot
{
	int32 NodeIndex = INDEX_NONE;
	ECommonUITreeGraphRootKind Kind = ECommonUITreeGraphRootKind::Standard;
	/** Empty for a Standard root. */
	FString DomainName;
	bool bIsActiveRoot = false;
};

struct FCommonUITreeGraph
{
	TArray<FCommonUITreeGraphNode> Nodes;
	TArray<FCommonUITreeGraphRoot> Roots;
};

/** Slate focus as ClassifyNodes needs it, resolved from FCommonUIFocusState. */
struct FCommonUITreeGraphFocusInput
{
	/** Object name of the activatable owning focus. */
	FString OwnerName;
	/** Fallback when OwnerName matches no node. */
	FString OwnerClass;
	/** Output of CommonUITreeGraph::MakeFocusCaption. */
	FString Caption;
};

/** User settings plus the window state persisted with them. Clamp enforces each range. */
struct FCommonUITreeGraphPrefs
{
	ECommonUITreeGraphOrientation Orientation = ECommonUITreeGraphOrientation::TopDown;
	float NodeWidth = 200.0f;
	float NodeHeight = 46.0f;
	/** Distance between one depth and the next along the main axis. */
	float LevelGap = 48.0f;
	/** Distance between neighboring leaves along the cross axis. */
	float SiblingGap = 18.0f;
	/** Extra cross-axis distance between one root's subtree and the next. */
	float RootGap = 72.0f;
	/** Fraction of the level gap the connector control points sit at; 0 draws straight lines. */
	float Curve = 0.55f;
	int32 PollMs = 500;
	bool bShowDeactivated = true;
	bool bShowBindings = false;
	bool bShowLayer = false;
	/** Deepest depth shown, counting roots as depth 1; 0 shows everything. */
	int32 MaxDepth = 0;
	bool bDimUnmatched = true;

	/** Width of the details pane in pixels. */
	float DetailsWidth = 320.0f;
	/** Player the graph last showed; INDEX_NONE before any read. */
	int32 ActivePlayer = INDEX_NONE;

	void Clamp();

	/** Overlays the section's keys on the current values, then clamps. */
	void Load(const TCHAR* Section = ConfigSection);
	void Save(const TCHAR* Section = ConfigSection) const;

	static const TCHAR* const ConfigSection;
};

/** Nodes passing the visibility filters, in pre-order, with layout positions. */
struct FCommonUITreeGraphVisible
{
	struct FEntry
	{
		/** Index into FCommonUITreeGraph::Nodes. */
		int32 Source = INDEX_NONE;
		int32 Depth = 0;
		/** Slot of the parent entry in List, INDEX_NONE for a root. */
		int32 Parent = INDEX_NONE;
		/** Slots of the child entries in List. */
		TArray<int32> Children;
		/** Has a child the filters allow to be shown; draws the chevron. */
		bool bHasChildren = false;
		/** In the Collapsed set; selects the chevron glyph. */
		bool bCollapsed = false;
		/** Children not shown: all of them when collapsed, otherwise those cut by MaxDepth or the deactivated filter. */
		int32 HiddenChildren = 0;
		/** Top-left corner in graph space, set by LayoutTree. */
		float X = 0.0f;
		float Y = 0.0f;
	};

	TArray<FEntry> List;
	/** Node index -> slot in List. */
	TMap<int32, int32> ByIndex;
};

/** Pan and zoom of the canvas. Canvas = Graph * Scale + Offset. */
struct FCommonUITreeGraphView
{
	FVector2f Offset = FVector2f(40.0f, 40.0f);
	float Scale = 1.0f;

	/** Frames Bounds inside CanvasSize. */
	void Fit(const FBox2f& Bounds, const FVector2f& CanvasSize);

	/** One wheel notch; the graph point under Cursor stays put. */
	void ZoomAt(const FVector2f& Cursor, float WheelDelta);

	/** Centers NodeRect (graph space) in the canvas. */
	void CenterOn(const FBox2f& NodeRect, const FVector2f& CanvasSize);

	FVector2f GraphToCanvas(const FVector2f& GraphPoint) const;
	FVector2f CanvasToGraph(const FVector2f& CanvasPoint) const;
};

/**
 * Remembers each node's state across polls so the canvas can pulse the ones that changed.
 * Keyed by MakeNodeKey, so a tree rebuilt in another order does not read as a change; same-named
 * siblings that swap places do, since their ordinals are positional.
 */
struct FCommonUITreeGraphChangeTracker
{
	/** Stamps every node whose state differs from the last note with Now. */
	void Note(const FCommonUITreeGraph& Graph, double Now);
	void Reset();

	/** True for FreshSeconds after the node's last change. */
	bool IsFresh(int32 NodeIndex, double Now) const;

	/** 1 at the change, fading linearly to 0 at FreshSeconds. */
	float GetFreshAlpha(int32 NodeIndex, double Now) const;

	bool HasAnyFresh(double Now) const;

	static constexpr double FreshSeconds = 1.4;

private:
	TMap<FString, ECommonUITreeGraphNodeState> PreviousStates;
	TMap<FString, double> ChangedAt;
	/** Keys of the last noted graph, by node index. */
	TArray<FString> NodeKeys;
};

/** Input to FormatGraphDump. A null Graph prints no nodes; a null Visible prints Shown: 0 and no [HIDDEN] tags; null Prefs or View print their defaults. */
struct FCommonUITreeGraphDumpInput
{
	const FCommonUITreeGraph* Graph = nullptr;
	const FCommonUITreeGraphVisible* Visible = nullptr;
	const FCommonUITreeGraphPrefs* Prefs = nullptr;
	const FCommonUITreeGraphView* View = nullptr;
	const TSet<FString>* Collapsed = nullptr;

	int32 PlayerIndex = INDEX_NONE;
	FString InputMode;
	FString LeafmostName;
	/** FocusedWidgetDebugName, or FocusedSlateWidgetType when that is empty. */
	FString FocusedWidgetName;
	FString FocusOwnerName;
	bool bPolling = false;
	bool bTracing = false;
	/** Printed as its own line only when non-empty. */
	FString Error;
	FString SelectedName;
	FString FilterText;
};

/** The pure model behind the Tree Graph tab: no Slate, world or router access. */
namespace CommonUITreeGraph
{
	/** Stands in for the name of a node that outlived the widget it represented. */
	extern const TCHAR* const InvalidNodeName;

	/**
	 * Builds the graph from the router's structured tree (FCommonUITreeSnapshot::TreeNodes and
	 * TreeRoots), assigning every node its Key. The active root is the one the router named, so no
	 * name matching is involved. Returns an empty graph when the snapshot carries no tree.
	 */
	FCommonUITreeGraph BuildGraphFromSnapshot(const FCommonUITreeSnapshot& Snapshot);

	/**
	 * Identifies a node across polls by its path from the root, "#<ordinal>" on same-named siblings,
	 * and "<domain>:" in front under an action-domain root so a domain never reads as a widget name.
	 * Empty for an invalid index.
	 */
	FString MakeNodeKey(const FCommonUITreeGraph& Graph, int32 NodeIndex);

	/** "UMGName (UMGClass)", then "UMGClass", then "SlateType (Slate)", then empty. */
	FString MakeFocusCaption(const FCommonUIFocusState& FocusState);

	FCommonUITreeGraphFocusInput MakeFocusInput(const FCommonUIFocusState& FocusState);

	/**
	 * Assigns every node's State and focus/active-root flags. The leafmost name and the focus owner
	 * each resolve to one node: an activated match under the active root wins, then any under it,
	 * then an activated match anywhere, then any. Focus falls back to a class-name match, flagged
	 * bFocusMatchedByClass.
	 */
	void ClassifyNodes(FCommonUITreeGraph& Graph, const FString& LeafmostName, const FCommonUITreeGraphFocusInput& Focus);

	/** Case-insensitive substring test; an empty filter matches everything. */
	bool MatchesFilter(const FString& WidgetName, const FString& FilterText);

	/** Walks every root, applying bShowDeactivated, MaxDepth and Collapsed, a set of node keys. */
	FCommonUITreeGraphVisible BuildVisibleNodes(const FCommonUITreeGraph& Graph, const FCommonUITreeGraphPrefs& Prefs, const TSet<FString>& Collapsed);

	/** Tidy layout in O(n): leaves take consecutive slots, parents center over their children. Returns the bounds of all node rects. */
	FBox2f LayoutTree(FCommonUITreeGraphVisible& Visible, const FCommonUITreeGraphPrefs& Prefs);

	/** Node rect in graph space for a laid-out entry. */
	FBox2f MakeNodeRect(const FCommonUITreeGraphVisible::FEntry& Entry, const FCommonUITreeGraphPrefs& Prefs);

	/** Removes every ancestor of NodeIndex from Collapsed, by node key; returns whether anything was removed. */
	bool RevealAncestors(const FCommonUITreeGraph& Graph, int32 NodeIndex, TSet<FString>& Collapsed);

	/** Collapses every non-root node with children, by node key. */
	void CollapseAll(const FCommonUITreeGraph& Graph, TSet<FString>& Collapsed);

	/** Slot of the visible entry whose rect contains GraphPoint, INDEX_NONE when none does. */
	int32 HitTestNode(const FCommonUITreeGraphVisible& Visible, const FCommonUITreeGraphPrefs& Prefs, const FVector2f& GraphPoint);

	/** Whether GraphPoint is on the entry's collapse chevron; false for nodes without children. */
	bool HitTestChevron(const FCommonUITreeGraphVisible::FEntry& Entry, const FCommonUITreeGraphPrefs& Prefs, const FVector2f& GraphPoint);

	/** The snapshot for ActivePlayer, or the first one (rewriting ActivePlayer) when that player is absent. Null when there are none. */
	const FCommonUITreeSnapshot* PickSnapshot(TArrayView<const FCommonUITreeSnapshot> Snapshots, int32& ActivePlayer);

	/**
	 * The tool's state as text, for the console dump command and automated tests. Culture-invariant;
	 * floats print with trailing zeros trimmed. Header lines first, then one line per node.
	 */
	TArray<FString> FormatGraphDump(const FCommonUITreeGraphDumpInput& Input);
}
