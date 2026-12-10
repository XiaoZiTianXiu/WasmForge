// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/Handles.h"
#include "Elements/Interfaces/TypedElementDataStorageFactory.h"

#include "ActorDescPackagePathToColumnQueries.generated.h"

namespace UE::Editor::DataStorage
{
	class ICoreProvider;
} // namespace UE::Editor::DataStorage

UCLASS()
class UTypedElementActorDescPackagePathFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	~UTypedElementActorDescPackagePathFactory() override = default;

	void RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;

private:
	UE::Editor::DataStorage::QueryHandle SyncActorDescPackageInfo = UE::Editor::DataStorage::InvalidQueryHandle;
	UE::Editor::DataStorage::QueryHandle ResolveActorDescPackageRef = UE::Editor::DataStorage::InvalidQueryHandle;
};
