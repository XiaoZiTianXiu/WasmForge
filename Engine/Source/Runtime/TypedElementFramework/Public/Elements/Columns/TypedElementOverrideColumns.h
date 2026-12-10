// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/CommonTypes.h"
#include "UObject/OverridableManager.h"

#include "TypedElementOverrideColumns.generated.h"

// Whether the object has an override on the base
USTRUCT(meta = (DisplayName = "Override"))
struct FObjectOverrideColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()

	EOverriddenState OverriddenState;
};