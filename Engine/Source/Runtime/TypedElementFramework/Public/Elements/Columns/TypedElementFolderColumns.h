// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageInterface.h"

#include "TypedElementFolderColumns.generated.h"

/**
 * Column that signifies this row is for a folder
 */
USTRUCT(meta = (DisplayName = "Folder"))
struct FFolderTag final : public FEditorDataStorageTag
{
	GENERATED_BODY()
};