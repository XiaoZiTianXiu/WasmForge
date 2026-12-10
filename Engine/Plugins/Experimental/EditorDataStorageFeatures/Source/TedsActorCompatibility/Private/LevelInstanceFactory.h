// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "LevelInstance/ILevelInstanceEditorModule.h"
#include "Elements/Interfaces/TypedElementDataStorageCompatibilityInterface.h"
#include "LevelInstanceFactory.generated.h"

class IEditorDataStorageProvider;


UCLASS()
class UTedsLevelInstanceFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()
public:
	virtual ~UTedsLevelInstanceFactory() override = default;
	virtual void PreRegister(UE::Editor::DataStorage::ICoreProvider& InDataStorage) override;
	virtual void PreShutdown(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;
	virtual void RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;

private:
	void LevelInstanceEditModeChanged(ILevelInstanceInterface* LevelInstanceInterface, ILevelInstanceEditorModule::ELevelInstanceEditMode LevelInstanceEditMode) const;

	UE::Editor::DataStorage::ICoreProvider* DataStorage;
	UE::Editor::DataStorage::ICompatibilityProvider* CompatibilityProvider;
};
