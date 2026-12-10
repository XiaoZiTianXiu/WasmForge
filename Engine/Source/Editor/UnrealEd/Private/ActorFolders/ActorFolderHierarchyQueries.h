// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/Handles.h"
#include "Elements/Interfaces/TypedElementDataStorageFactory.h"

#include "ActorFolderHierarchyQueries.generated.h"

/*
 * Factory that contains queries that are related to hierarchies for folders
 */
UCLASS()
class UTedsActorFolderHierarchyFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	virtual ~UTedsActorFolderHierarchyFactory() override = default;
	virtual void RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;

protected:
	void RegisterWorldFolderHierarchyQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage);
	void RegisterFolderHierarchyQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage);
};


