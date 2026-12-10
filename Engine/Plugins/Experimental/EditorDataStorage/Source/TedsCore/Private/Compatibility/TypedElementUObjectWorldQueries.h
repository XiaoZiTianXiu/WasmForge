// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "UObject/ObjectMacros.h"

#include "TypedElementUObjectWorldQueries.generated.h"

UCLASS()
class UObjectWorldDataStorageFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	~UObjectWorldDataStorageFactory() override = default;

	void RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;

private:
	/**
	 * Checks rows with UObjects that don't have a world column yet if one needs to be added whenever
	 * the row is marked for updates.
	 */
	void RegisterAddWorldColumn(UE::Editor::DataStorage::ICoreProvider& DataStorage) const;
	/**
	 * Updates the world column with the world in the UObject or removes it if there's no world associated
	 * with the UObject anymore.
	 */
	void RegisterUpdateOrRemoveWorldColumn(UE::Editor::DataStorage::ICoreProvider& DataStorage) const;
	
	void RegisterPIEWorldSyncQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage) const;
};
