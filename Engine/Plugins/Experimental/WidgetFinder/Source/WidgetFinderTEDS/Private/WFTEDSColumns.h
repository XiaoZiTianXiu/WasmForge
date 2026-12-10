// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "DataStorage/CommonTypes.h"
#include "UObject/ObjectMacros.h"
#include "WFTEDSColumns.generated.h"

/** Marks a row as owned by the Widget Finder, isolating it in the shared editor data storage. */
USTRUCT(meta = (DisplayName = "Widget Finder"))
struct FWidgetFinderTag final : public FEditorDataStorageTag
{
	GENERATED_BODY()
};

/**
 * Who the widget is.
 * Every field here follows from the selector path, so none can change without the row being re-identified under a new StableId.
 */
USTRUCT(meta = (DisplayName = "Widget Finder Identity"))
struct FWidgetFinderIdentityColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()

	/** Structural, frame-stable identity. The store's primary key and the mapped-row key. */
	UPROPERTY(meta = (Searchable))
	uint64 StableId = 0;

	/** StableId of the parent widget, or zero for a window root: the foreign key to the primary key above. */
	UPROPERTY(meta = (Searchable))
	uint64 ParentId = 0;

	/** Title of the window this widget is rooted under, which is also the selector's root segment. */
	UPROPERTY(meta = (Searchable, Sortable))
	FString WindowTitle;

	UPROPERTY(meta = (Searchable))
	FString Type;

	UPROPERTY(meta = (Searchable, Sortable))
	FString Name;

	UPROPERTY(meta = (Searchable))
	FString Path;

	/** The SNew/SAssignNew call site as "<absolute path>:line". Empty in Shipping/Test. */
	UPROPERTY(meta = (Searchable))
	FString SourceLocation;
};

/**
 * Where the widget sits among its siblings in the tree.
 */
USTRUCT(meta = (DisplayName = "Widget Finder Position"))
struct FWidgetFinderPositionColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()

	UPROPERTY(meta = (Sortable))
	int32 Depth = 0;

	UPROPERTY()
	int32 SiblingIndex = INDEX_NONE;

	UPROPERTY()
	int32 TypeIndex = INDEX_NONE;
};

/** What the widget is right now. Flips constantly, hover and focus most of all. */
USTRUCT(meta = (DisplayName = "Widget Finder State"))
struct FWidgetFinderStateColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()

	UPROPERTY()
	bool bVisible = false;

	UPROPERTY()
	bool bEnabled = false;

	UPROPERTY()
	bool bHovered = false;

	UPROPERTY()
	bool bFocused = false;

	/** Not attached to a visible top-level window (inactive dock tab, dismissed popup). */
	UPROPERTY()
	bool bDetached = false;
};

/** What the widget can be, as opposed to what it is. Fixed by widget type, so written once in practice. */
USTRUCT(meta = (DisplayName = "Widget Finder Capability"))
struct FWidgetFinderCapabilityColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()

	UPROPERTY()
	bool bFocusable = false;

	UPROPERTY()
	bool bHoverable = false;

	UPROPERTY()
	bool bHasCustomNav = false;
};

/** Cached geometry, refreshed on every layout pass, plus the frame the widget was last seen on. */
USTRUCT(meta = (DisplayName = "Widget Finder Geometry"))
struct FWidgetFinderGeometryColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()

	UPROPERTY()
	float PosX = 0.0f;

	UPROPERTY()
	float PosY = 0.0f;

	UPROPERTY()
	float SizeX = 0.0f;

	UPROPERTY()
	float SizeY = 0.0f;

	UPROPERTY()
	float AbsSizeX = 0.0f;

	UPROPERTY()
	float AbsSizeY = 0.0f;

	UPROPERTY()
	int64 LastSeenFrame = 0;
};

/**
 * One trait meta value, added as a dynamic column keyed by the trait name (eg: text, brushname). The
 * generated column's presence makes "has this trait" a native TEDS composition query.
 */
USTRUCT(meta = (DisplayName = "Widget Finder Meta", EditorDataStorage_DynamicColumnTemplate))
struct FWidgetFinderMetaValueColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()

	UPROPERTY(meta = (Searchable))
	FString Value;
};
