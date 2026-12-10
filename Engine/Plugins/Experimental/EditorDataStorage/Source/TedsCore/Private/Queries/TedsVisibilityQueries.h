// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "UObject/ObjectMacros.h"

#include "TedsVisibilityQueries.generated.h"

/**
 * Removes all FVisibilityChangeTag at the end of an update cycle.
 */
UCLASS()
class UTedsVisibilityFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	~UTedsVisibilityFactory() override = default;

	void RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;
};
