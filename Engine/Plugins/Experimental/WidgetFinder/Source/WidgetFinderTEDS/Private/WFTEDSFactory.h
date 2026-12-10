// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "UObject/NameTypes.h"
#include "WFTEDSFactory.generated.h"

namespace UE::WidgetFinderTEDS::Private
{
	// Shared names the backend resolves by (FindTable, FindHierarchyByName) and maps its rows under.
	inline const FLazyName WidgetTableName = "WidgetFinder_Widgets";
	inline const FLazyName ParentChildHierarchyName = "WidgetFinder_ParentChild";
	inline const FLazyName MappingDomain = "WidgetFinder";
}

/**
 * Discovered automatically as a factory CDO, so it runs once a session whether or not the TEDS backend is
 * ever selected, which is cheap while the table stays empty.
 */
UCLASS()
class UWidgetFinderTEDSFactory final : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	//~ Begin UEditorDataStorageFactory
	virtual void RegisterTables(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;
	virtual void RegisterHierarchies(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;
	//~ End UEditorDataStorageFactory
};
