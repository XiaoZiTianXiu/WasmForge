// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/CommonTypes.h"
#include "UObject/ObjectMacros.h"

#include "TypedElementUIColumns.generated.h"

/**
 * Tag to indicate that this row should not show up in any TEDS UI that displays rows (e.g table viewer)
 */
USTRUCT(meta = (DisplayName = "Hide row from UI"))
struct FHideRowFromUITag final : public FEditorDataStorageTag
{
	GENERATED_BODY()
};

/**
 * Tag on to indicate that this row should be expanded in the UI
 */
USTRUCT(meta = (DisplayName = "Expanded item"))
struct FExpandedInUITag : public FEditorDataStorageTag
{
	GENERATED_BODY()
};