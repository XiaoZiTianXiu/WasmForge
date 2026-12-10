// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/Handles.h"
#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "Engine/World.h"

#include "ActorFolderTypedElementFactory.generated.h"

namespace UE::Editor::DataStorage
{
	struct IQueryContext;
}

class IEditorDataStorageProvider;
class UWorld;
struct FFolder;
class UActorFolder;

/*
 * Factory that manages the registration of folders into the typed elements system
 */
UCLASS()
class UTedsActorFolderTypedElementFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	virtual ~UTedsActorFolderTypedElementFactory() override = default;

	virtual void PreRegister(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;
	virtual void RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;
	
protected:
	void OnEnginePreExit();
};
