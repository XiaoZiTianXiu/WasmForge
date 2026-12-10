// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "ChaosVDCustomIconDataStorageFactory.generated.h"

/**
 * 
 */
UCLASS()
class UChaosVDCustomIconDataStorageFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()
	
	virtual ~UChaosVDCustomIconDataStorageFactory() override = default;

	virtual void RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;
};
