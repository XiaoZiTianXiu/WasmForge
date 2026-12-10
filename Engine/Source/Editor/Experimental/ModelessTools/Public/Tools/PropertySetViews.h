// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "DataStorage/Handles.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class SWidget;
class UInteractiveTool;
class UObject;

namespace UE::Editor::DataStorage
{
	class ICoreProvider;
}

DECLARE_MULTICAST_DELEGATE(FOnModelessQuickSettingsListChanged);

/**
 * Composition helpers backing the modeless property-set surfaces.
 *
 * Each TEDS row tagged FPropertySetObjectTag carries a property-set UObject
 * column, an FQuickSettingsPropertyListColumn, an FOwnerToolColumn, and an
 * FPropertyOverrideMapColumn snapshotted from FPropertyOverrideRegistry at
 * row-tag time.
 *
 * The Sectioned view is the engine IDetailsView wired through
 * SModelessSectionedDetailsView -- per-property widget overrides are injected
 * via FModelessSectionedDetailCustomization (RegisterInstancedCustomPropertyLayout).
 *
 * The QS bar is hand-rolled here in MakeQuickSettingsView because its
 * horizontal layout has no name/value column distinction the engine
 * IDetailsView could honor.
 */
namespace UE::ModelessTools
{
	/**
	 * Synchronously populates a freshly-allocated TEDS row to represent a
	 * tool property-set UObject. Adds, in order:
	 *   - FTypedElementUObjectColumn pointing at PropertySet.
	 *   - FOwnerToolColumn carrying the owning tool.
	 *   - FQuickSettingsPropertyListColumn populated from
	 *     meta=(ModelingQuickSettings).
	 *   - FPropertyOverrideMapColumn snapshotted from FPropertyOverrideRegistry
	 *     for the Full / Sectioned / QS purposes.
	 *   - FPropertySetObjectTag (added last so any tag-add observer sees a
	 *     fully-populated row).
	 * Broadcasts OnQuickSettingsListChanged after populating.
	 */
	MODELESSTOOLS_API void PopulatePropertySetRow(
		UE::Editor::DataStorage::ICoreProvider& Storage,
		UE::Editor::DataStorage::RowHandle Row,
		UObject* PropertySet,
		UInteractiveTool* OwnerTool);

	/**
	 * Process-global multicast that fires when a property-set row's
	 * FQuickSettingsPropertyListColumn changes (population, mutation, removal).
	 * Surfaces that render QS rows bind here to rebuild on the broadcast.
	 */
	MODELESSTOOLS_API FOnModelessQuickSettingsListChanged& OnQuickSettingsListChanged();

	/**
	 * Horizontal flow of QS-purpose override widgets across all rows. Properties
	 * marked meta=(ModelingQuickSettings) without a registered QS-purpose
	 * override are skipped (no default fallback shape is appropriate for the
	 * horizontal QS bar).
	 */
	MODELESSTOOLS_API TSharedRef<SWidget> MakeQuickSettingsView(
		UE::Editor::DataStorage::ICoreProvider& Storage);

	/**
	 * Returns the (lazily-registered, cached) TEDS query that enumerates every
	 * row tagged FPropertySetObjectTag. Shared so the property-set surfaces
	 * register the query once rather than each defining its own copy.
	 */
	MODELESSTOOLS_API UE::Editor::DataStorage::QueryHandle GetEnumerateRowsQuery(
		UE::Editor::DataStorage::ICoreProvider& Storage);
}
