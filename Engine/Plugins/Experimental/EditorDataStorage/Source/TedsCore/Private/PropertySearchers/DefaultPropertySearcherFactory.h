// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageFactory.h"

#include "DefaultPropertySearcherFactory.generated.h"

/**
 * Factory used to register searcher for text properties.
 */
UCLASS(Transient)
class UDefaultPropertySearcherFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	virtual void RegisterPropertySearchers(UE::Editor::DataStorage::IUiProvider& DataStorageUi) const override;
};
