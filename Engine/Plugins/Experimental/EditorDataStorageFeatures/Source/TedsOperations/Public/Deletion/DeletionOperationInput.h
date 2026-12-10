// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/CommonTypes.h"

#include "DeletionOperationInput.generated.h"

USTRUCT(meta = (DisplayName = "Force Deletion"))
struct FDeletionOperationForceTag final : public FEditorDataStorageTag
{
	GENERATED_BODY()
};
namespace UE::Editor::DataStorage::Operations
{
	/** Tag to notify the deletion operation that the input should be force deleted, i.e. regardless of restrictions. */
	using FDeletionForceTag = FDeletionOperationForceTag;
}
