// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "UObject/ObjectMacros.h"

#include "GeneralWidgetRegistrationFactory.generated.h"

#define UE_API TEDSUI_API

UCLASS(MinimalAPI)
class UGeneralWidgetRegistrationFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	static UE_API const FName LargeCellPurpose;
	static UE_API const FName HeaderPurpose;

	~UGeneralWidgetRegistrationFactory() override = default;

	UE_API void RegisterWidgetPurposes(UE::Editor::DataStorage::IUiProvider& DataStorageUi) const override;
};

#undef UE_API
