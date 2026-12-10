// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Framework/Commands/UIAction.h"
#include "Internationalization/Text.h"
#include "Misc/Attribute.h"
#include "Styling/SlateTypes.h"
#include "Templates/SharedPointer.h"
#include "Textures/SlateIcon.h"
#include "UObject/NameTypes.h"

class FUICommandInfo;
class FUICommandList;

namespace UE::ModelessTools
{

/**
 * One palette button. Carries the FUICommandInfo for visuals (label / tooltip
 * / icon / chord) and the bound delegates that fire when the button is clicked
 * or the chord is pressed.
 *
 * For default-start tools the ExecuteAction lambda just calls
 * Context->StartTool(ToolName). For deferred-start tools (sculpt + future
 * Mesh Partition / MeshInspector / AttributeEditor work) the lambda contains
 * the shift-click + WriteModifierFilter logic that previously lived in the
 * FUIAction override registry.
 */
struct FModelessPaletteEntry
{
	/**
	 * Stable FName identifier for this entry. Required to be non-NAME_None and
	 * unique across all entries registered on the owning palette context (see
	 * UModelessToolPaletteContextObject::AddTab). Populated at construction
	 * time by the contributing factory and used as the addressable key for
	 * MCP-driven palette automation (eg ModelessToolsToolset::InvokeTool).
	 */
	FName Id;

	/** The command this entry represents. Carries label / tooltip / icon / default chord. */
	TSharedPtr<FUICommandInfo> Command;

	/** Bound action that fires on click and on chord. */
	FExecuteAction ExecuteAction;

	/** Optional gate. Default-true if not set. */
	FCanExecuteAction CanExecuteAction;

	/**
	 * Optional checked-state attribute, used by tools that have a persistent
	 * toggle state (sculpt brush types). Renderer reads this directly; not
	 * routed through FUICommandList.
	 */
	TAttribute<ECheckBoxState> CheckState;
};

/**
 * Recursive palette node. Top-level nodes render as tabs; nested nodes render
 * as collapsible section headers. Renders Entries first, then Children
 * (sections recurse for arbitrary depth, practically tab > section).
 */
struct FModelessPaletteNode
{
	/**
	 * Stable FName identifier for this node. For top-level tabs added through
	 * UModelessToolPaletteContextObject::AddTab, this is set automatically to
	 * the AddTab Key. For child section nodes attached directly to Children at
	 * construction, the contributing factory assigns a stable string Id (eg
	 * "MeshPartition.Sculpt.VSculpt"). Used as the addressable key for the
	 * MCP-driven palette toolset.
	 */
	FName Id;

	/** Display label rendered as the tab toggle (top-level) or section header (nested). */
	FText DisplayName;

	/** Tooltip on the tab toggle / section header. */
	FText Tooltip;

	/** Icon shown on the tab toggle (top-level only). Sections do not show icons. */
	FSlateIcon Icon;

	/**
	 * Commands at this level. Order = render order. Single source of truth for
	 * "what is at this node". Each entry is self-contained: command + bound
	 * delegates + optional check state.
	 */
	TArray<FModelessPaletteEntry> Entries;

	/**
	 * FUICommandList built ONCE from Entries at node construction. Used only
	 * for ProcessCommandBindings (keyboard chord dispatch). Not the source of
	 * truth -- the renderer reads Entries directly for buttons.
	 */
	TSharedPtr<FUICommandList> CommandList;

	/**
	 * Recursive children. A tab's children = sections; sections can have
	 * further children for arbitrary depth.
	 */
	TArray<FModelessPaletteNode> Children;
};

/**
 * Build a fresh FUICommandList from an entry array. Maps each entry's
 * Command -> (ExecuteAction, CanExecuteAction). CheckState is intentionally
 * NOT mapped through the command list -- the renderer reads Entry.CheckState
 * directly so per-entry attributes survive without needing the command list
 * to wrap them.
 */
MODELESSTOOLS_API TSharedPtr<FUICommandList> BuildCommandList(const TArray<FModelessPaletteEntry>& Entries);

} // namespace UE::ModelessTools
