// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Delegates/Delegate.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "Widgets/ModelessPaletteTree.h"

#include "ModelessToolPaletteContextObject.generated.h"

struct FKey;
class FModifierKeysState;

/**
 * Context object stored in a modeless UEdModeInteractiveToolsContext's
 * ContextObjectStore. Owns the canonical declaration of the modeless palette
 * as a tree of FModelessPaletteNode -- one top-level entry per tab, recursive
 * children for sections.
 *
 * Created automatically when the modeless tools context is initialized
 * (FEditorModeTools::InitializeModelessToolsContext). Discoverable via the
 * FModelessToolsContext TEDS column: walk to the context's ContextObjectStore
 * and FindContext<UModelessToolPaletteContextObject>().
 *
 * Multiple factories may contribute tabs to the same palette. Each
 * contributor adds/removes tabs by stable FName key (eg
 * "MeshPartition.Create", "TangentSpline"). Insertion order is preserved
 * across AddTab/RemoveTab so the palette tab strip renders deterministically.
 *
 * The factories that drive palette state (eg UMeshPartitionModelessToolsFactory,
 * TangentSpline tool wiring) build their per-tab FModelessPaletteNode at the
 * same point they register FToolGroups with the manager and push tabs here via
 * AddTab() (or remove via RemoveTab()). The palette widget subscribes to
 * OnTreeChanged and walks the tree to render. No UToolGroupManager
 * consultation, no per-FName action registry, no manager-side hierarchy.
 */
UCLASS(MinimalAPI, Transient)
class UModelessToolPaletteContextObject : public UObject
{
	GENERATED_BODY()

public:

	/**
	 * Add or replace a tab with the given stable key. If a tab with Key
	 * already exists, its slot is overwritten in place (insertion order
	 * preserved). Otherwise the tab is appended to the end of the tab list.
	 * Broadcasts OnTreeChanged.
	 */
	MODELESSTOOLS_API void AddTab(FName Key, UE::ModelessTools::FModelessPaletteNode Node);

	/**
	 * Remove the tab with the given key. No-op if no tab with that key is
	 * present. Broadcasts OnTreeChanged on actual removal.
	 */
	MODELESSTOOLS_API void RemoveTab(FName Key);

	/**
	 * Read-only iteration of all current tabs in insertion order. The
	 * underlying storage is index-stable across AddTab/RemoveTab so the
	 * palette tab strip renders deterministically. Each entry is an
	 * unparented tab (no synthetic root) -- when the user activates a tab,
	 * its subtree is in scope.
	 */
	const TArray<UE::ModelessTools::FModelessPaletteNode>& GetTabs() const { return TopLevelTabs; }

	/**
	 * Set the active tab index. Hotkey routing only walks the active tab's
	 * subtree. INDEX_NONE means no active tab. Clamped silently to a valid
	 * range (or INDEX_NONE if the tab list is empty). Does NOT broadcast --
	 * the palette widget owns active-tab state and updates this back-channel
	 * for hotkey scoping.
	 */
	MODELESSTOOLS_API void SetActiveTabIndex(int32 InIndex);

	/** Active tab index, or INDEX_NONE if no tab is active. */
	int32 GetActiveTabIndex() const { return ActiveTabIndex; }

	/**
	 * BFS-walk the active tab's subtree, calling
	 * Node.CommandList->ProcessCommandBindings on each. Returns on first
	 * handled hit. Non-active tab hotkeys do not fire. Returns false if
	 * there is no active tab.
	 */
	MODELESSTOOLS_API bool ProcessCommandBindings(const FKey& Key, const FModifierKeysState& ModifierKeys, bool bRepeat) const;

	DECLARE_MULTICAST_DELEGATE(FOnTreeChanged);

	/** Broadcast after AddTab inserts/replaces or RemoveTab removes a tab. */
	FOnTreeChanged OnTreeChanged;

private:

	/**
	 * Top-level tab list. Each entry IS a tab -- there is no synthetic root
	 * node above them. The palette widget renders one tab toggle per entry.
	 * Order is insertion order across AddTab/RemoveTab calls.
	 */
	TArray<UE::ModelessTools::FModelessPaletteNode> TopLevelTabs;

	/**
	 * Stable-key -> TopLevelTabs index. Lets multiple contributors
	 * add/remove tabs by name without colliding. Rebuilt to stay in sync on
	 * every RemoveTab (since indices shift after array removal).
	 */
	TMap<FName, int32> TabKeyToIndex;

	/** Active tab tracked here so ProcessCommandBindings knows which subtree to walk. */
	int32 ActiveTabIndex = INDEX_NONE;
};
