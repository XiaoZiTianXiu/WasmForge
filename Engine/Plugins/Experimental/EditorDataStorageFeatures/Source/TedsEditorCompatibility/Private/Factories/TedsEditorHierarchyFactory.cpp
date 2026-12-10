// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factories/TedsEditorHierarchyFactory.h"

#include "Elements/Interfaces/TypedElementDataStorageInterface.h"

FName UTedsEditorHierarchyFactory::EditorObjectHierarchyName("EditorObjectHierarchy");

void UTedsEditorHierarchyFactory::RegisterHierarchies(UE::Editor::DataStorage::ICoreProvider& DataStorage)
{
	using namespace UE::Editor::DataStorage;
	
	UE::Editor::DataStorage::FHierarchyRegistrationParams WorldHierarchyParams
	{
		.Name = EditorObjectHierarchyName, 
		.bEnableParentChangedColumn = true
	};
	
	DataStorage.RegisterHierarchy(WorldHierarchyParams);
}