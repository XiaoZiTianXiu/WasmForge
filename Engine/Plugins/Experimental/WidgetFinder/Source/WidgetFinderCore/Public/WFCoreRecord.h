// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Misc/CoreMiscDefines.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "UObject/NameTypes.h"
#include "WFCoreTypes.h"

namespace UE::WidgetFinder
{
	/**
	 * Meta vocabulary shared by the two halves of a trait: an extractor writes a key/value pair into a
	 * record's Meta, and a query term of the SAME name reads it back by key. Both sides use these constants
	 * because a spelling mismatch makes the term silently match nothing. FName, the type a term's own name
	 * already has, so the two are comparable directly and case-insensitively.
	 */
	namespace Meta
	{
		inline const FName DisplayText(TEXT("displaytext")); // display text in the view
		inline const FName SourceText(TEXT("sourcetext")); // culture invariant source text
		inline const FName Color(TEXT("color"));
		inline const FName Tint(TEXT("tint"));
		inline const FName BrushName(TEXT("brushname"));
		inline const FName BrushPath(TEXT("brushpath"));
		inline const FName StyleName(TEXT("stylename"));
		inline const FName StyleSetName(TEXT("stylesetname"));
		inline const FName StyleType(TEXT("styletype"));
		inline const FName Tag(TEXT("tag"));
		inline const FName IsA(TEXT("isa"));
		inline const FName TooltipType(TEXT("tooltiptype"));
		inline const FName TooltipText(TEXT("tooltiptext"));
		inline const FName RowCount(TEXT("rowcount"));
		inline const FName LayerNum(TEXT("layernum"));
		inline const FName Pressed(TEXT("pressed"));
		inline const FName Checked(TEXT("checked"));

		/**
		 * Which FName number a brush field's key carries at this layer, so a layered image's overlays reuse the
		 * keys above (brushname, brushname_1, ...). Layer 0 is the widget's own image, so its number is none
		 * rather than zero, and the number is FName's internal form: convert here, or shift every layer.
		 */
		inline int32 LayerKeyNumber(int32 Layer)
		{
			return Layer > 0 ? NAME_EXTERNAL_TO_INTERNAL(Layer) : NAME_NO_NUMBER_INTERNAL;
		}

		/**
		 * Joins a list-like meta value's elements (a widget's isa class chain, its tags). Multi-value terms
		 * split on it and match each element, so isa(SImage) needs no glob. Chosen to not occur in Slate type
		 * names or tags.
		 *
		 * Repeating the key instead, which the array below allows, has nowhere to land: a stored row is a key
		 * to value map, TEDS holding each key as one dynamic column. Layer keys number instead (brushname_1),
		 * a layer carrying several fields no separator could express.
		 */
		inline constexpr const TCHAR* MultiValueSeparator = TEXT(" | ");
	}

	/**
	 * One stored row of widget metadata.
	 *
	 * Only scalars copied out of a live SWidget, never a widget pointer, so a record stays valid after its
	 * source widget dies. The cache keeps the weak pointers that resolve a record back to a widget.
	 */
	struct FRecord
	{
		/** Structural, frame-stable identity (see WFIdentity). Primary key in the store. */
		FWidgetId StableId;

		/** StableId of the parent widget, or invalid for a window root. */
		FWidgetId ParentId;

		/** Title of the owning top-level window. */
		FString WindowTitle;

		/** Concrete Slate type from SWidget::GetType (eg: SButton). */
		FString Type;

		/** Friendly name from FReflectionMetaData when present, else the type. */
		FString Name;

		/** Canonical absolute selector path: readable, unique, and a valid query on its own. */
		FString Path;

		/**
		 * State flags (what the widget is right now) and capability flags (what it can be).
		 */
		bool bVisible = false;       // state:      GetVisibility().IsVisible()
		bool bEnabled = false;       // state:      IsEnabled()
		bool bHovered = false;       // state:      IsHovered()
		bool bFocused = false;       // state:      HasAnyUserFocus().IsSet()
		/**
		 * state: not attached to a visible top-level window (an inactive dock tab's content, a dismissed popup).
		 * Stored, not derived like `navigable`, because it comes from tree position, which no other record field carries.
		 */
		bool bDetached = false;
		bool bFocusable = false;     // capability: SupportsKeyboardFocus()
		bool bHoverable = false;     // capability: GetVisibility().IsHitTestVisible()
		bool bHasCustomNav = false;  // capability: FNavigationMetaData present

		/** Navigability test, derived rather than stored so it cannot drift from its inputs. */
		bool IsNavigable() const { return bFocusable && bHoverable && bEnabled; }

		/** Depth from the window root, which is 0. */
		int32 Depth = 0;

		/** Position among the parent's reflector children, and the sibling-order sort key. */
		int32 SiblingIndex = INDEX_NONE;

		/** Position among the parent's children *of the same type*. */
		int32 TypeIndex = INDEX_NONE;

		/**
		 * Geometry from the last paint. Pos is the absolute (DPI-scaled) top-left in desktop space. Size is
		 * the widget's *local* unscaled size, what designers reason about and what `size` matches. AbsSize is
		 * that size scaled into Pos's space, so Pos..Pos+AbsSize is the rect `position` hit-tests.
		 */
		float PosX = 0.0f;
		float PosY = 0.0f;
		float SizeX = 0.0f;
		float SizeY = 0.0f;
		float AbsSizeX = 0.0f;
		float AbsSizeY = 0.0f;

		/**
		 * SNew/SAssignNew call site that created this widget, as "<absolute path>:line": Slate records the
		 * compiler's __FILE__, so the path is the full one, not a leaf filename. Empty in Shipping/Test,
		 * where Slate records no creation location.
		 */
		FString SourceLocation;

		/** Flush frame index this record was last refreshed in, for diagnostics. */
		int64 LastSeenFrame = 0;

		/**
		 * Extensible, type-specific data emitted by traits (eg: text, Save).
		 *
		 * An array, not a map: every backend and the details panel iterate all of it, and the one keyed read
		 * (Matcher::Meta) scans a handful of entries, so a map would only cost more to build and copy on the
		 * records QueryRows materializes in bulk. Keys are unique by convention, a list-like value joining its
		 * elements with MultiValueSeparator rather than repeating a key.
		 */
		TArray<TPair<FName, FString>> Meta;
	};

	using FRecordPtr = TSharedPtr<FRecord>;
}
