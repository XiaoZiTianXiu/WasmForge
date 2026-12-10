// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/Handles.h"
#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "UObject/ObjectMacros.h"

#include "InstanceDataObjectFixupToolTedsQueries.generated.h"

UCLASS()
class UInstanceDataObjectFixupToolTedsQueryFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	~UInstanceDataObjectFixupToolTedsQueryFactory() override = default;

	void RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;

private:
	static void ShowFixUpToolForPlaceholders(UE::Editor::DataStorage::RowHandle Row);
	static void ShowFixUpToolForLooseProperties(UE::Editor::DataStorage::RowHandle Row);
	static void ShowFixUpTool(UE::Editor::DataStorage::RowHandle Row, bool bRecurseIntoObject);
};
