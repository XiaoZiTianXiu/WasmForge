// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/CommonTypes.h"
#include "DataStorage/Handles.h"
#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "UObject/ObjectMacros.h"

#include "TedsEditorHierarchyFactory.generated.h"

UCLASS()
class UTedsEditorHierarchyFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	~UTedsEditorHierarchyFactory() override = default;
	
	// Hierarchy for objects in the editor (e.g UWorld, ULevel, AActor)
	TEDSEDITORCOMPATIBILITY_API static FName EditorObjectHierarchyName;

	TEDSEDITORCOMPATIBILITY_API virtual void RegisterHierarchies(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;
};