// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/CommonTypes.h"
#include "UObject/ObjectMacros.h"

#include "TypedElementSelectionColumns.generated.h"

/**
 * Column to represent that a row is selected
 */
USTRUCT(meta = (DisplayName = "Selected"))
struct FTypedElementSelectionColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()

	// The selection set this row belongs to, empty = default selection set
	UPROPERTY()
	FName SelectionSet;
};
