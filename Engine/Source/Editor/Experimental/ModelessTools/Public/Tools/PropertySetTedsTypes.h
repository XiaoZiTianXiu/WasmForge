// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "DataStorage/CommonTypes.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

#include "PropertySetTedsTypes.generated.h"

class SWidget;
class UInteractiveTool;
class UObject;

/**
 * Result of a per-property widget override generator.
 *
 * Widget is the slate widget the override produced. bIsWholeRow chooses how
 * the consuming surface lays it out:
 *
 *   - true  -> the widget replaces the whole row (spans both name and value
 *              columns of an IDetailsView, or the entire row in the
 *              hand-rolled QS bar where there is no name/value split).
 *   - false -> the widget replaces only the value column. The name column
 *              continues to use the engine-default name widget (label,
 *              tooltip, edit-condition checkbox, reset-to-default arrow).
 *
 * Surfaces without a name/value column distinction (e.g. the QS bar) treat
 * bIsWholeRow=true as the canonical shape and ignore the false case.
 */
struct FModelessPropertyOverride
{
	TSharedRef<SWidget> Widget;
	bool bIsWholeRow = true;
};

/**
 * Tag marking a TEDS row as the carrier for a single tool property-set UObject.
 *
 * The ModelessTools TEDS data-storage factory observes the addition of this
 * tag and populates the row's quick-settings list and property-override map
 * columns from the ground-truth FPropertyOverrideRegistry.
 */
USTRUCT(meta = (DisplayName = "ModelessTools property-set tag"))
struct FPropertySetObjectTag final : public FEditorDataStorageTag
{
	GENERATED_BODY()
};

/**
 * Curated list of UPROPERTY names exposed in the QuickSettings bar for the
 * property-set on this row.
 *
 * Populated at row-tag time by walking the property-set UStruct for properties
 * marked with meta=(ModelingQuickSettings). MakeQuickSettingsView iterates exactly this
 * set.
 */
USTRUCT(meta = (DisplayName = "ModelessTools quick-settings property list"))
struct FQuickSettingsPropertyListColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()

	TArray<FName> PropertyNames;
};

/**
 * Per-property widget override map for one TEDS row.
 *
 * Keys are composed FNames in the form "OwnerClass.PropertyName.Purpose". The
 * map is a snapshot taken from the ground-truth FPropertyOverrideRegistry at
 * row-tag time; modifications to the registry after that point do not
 * retroactively update this column. The composition helpers in
 * PropertySetViews.h look up keys composed from the property's owning class
 * plus the active purpose to find a generator; a miss falls through to the
 * default IPropertyRowGenerator path.
 */
USTRUCT(meta = (DisplayName = "ModelessTools property override map"))
struct FPropertyOverrideMapColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()

	using FGenerator = TFunction<TOptional<FModelessPropertyOverride>(UObject*, UInteractiveTool*)>;

	TMap<FName, FGenerator> Generators;
};

/**
 * Weak pointer to the UInteractiveTool that owns this property-set row.
 *
 * Carried alongside the propset so per-property widget overrides that need
 * tool-side state (registered falloff types, etc.) can reach the tool without
 * walking the propset's outer chain. Most overrides ignore it.
 */
USTRUCT(meta = (DisplayName = "ModelessTools owner tool"))
struct FOwnerToolColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()

	TWeakObjectPtr<UInteractiveTool> Tool;
};
