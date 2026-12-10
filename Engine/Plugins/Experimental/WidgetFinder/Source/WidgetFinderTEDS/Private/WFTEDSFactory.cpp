// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WFTEDSFactory.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "WFTEDSColumns.h"

void UWidgetFinderTEDSFactory::RegisterTables(UE::Editor::DataStorage::ICoreProvider& DataStorage)
{
	using namespace UE::WidgetFinderTEDS::Private;

	// Meta lives in per-row dynamic columns, so it is not part of the seed layout.
	DataStorage.RegisterTable<
		FWidgetFinderTag,
		FWidgetFinderIdentityColumn,
		FWidgetFinderPositionColumn,
		FWidgetFinderStateColumn,
		FWidgetFinderCapabilityColumn,
		FWidgetFinderGeometryColumn>(WidgetTableName);
}

void UWidgetFinderTEDSFactory::RegisterHierarchies(UE::Editor::DataStorage::ICoreProvider& DataStorage)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::WidgetFinderTEDS::Private;

	// The Relations backend keeps each edge in its own row, so parenting churns no archetype, and registers it
	// with interval encoding for O(1) subtree questions.
	FHierarchyRegistrationParams Params;
	Params.Name = ParentChildHierarchyName;
	Params.Backend = FHierarchyRegistrationParams::EBackend::Relations;
	DataStorage.RegisterHierarchy(Params);
}
