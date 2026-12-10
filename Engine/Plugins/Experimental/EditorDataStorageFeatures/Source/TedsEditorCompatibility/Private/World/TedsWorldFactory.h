// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/Handles.h"
#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "Engine/World.h"

#include "TedsWorldFactory.generated.h"

UCLASS()
class UTedsWorldFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	~UTedsWorldFactory() override = default;

	virtual void RegisterTables(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;
	virtual void PreRegister(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;
	virtual void PreShutdown(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;
	virtual void RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;

private:

	void PostWorldInitialized(UWorld* InWorld, const UWorld::InitializationValues IVS) const;
	void OnPreWorldFinishDestroy(UWorld* World) const;

private:
	UE::Editor::DataStorage::ICompatibilityProvider* DataStorageCompat;
};