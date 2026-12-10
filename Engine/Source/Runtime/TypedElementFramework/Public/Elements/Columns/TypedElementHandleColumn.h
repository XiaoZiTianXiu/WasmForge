// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/CommonTypes.h"
#include "Elements/Framework/TypedElementHandle.h"

#include "TypedElementHandleColumn.generated.h"

// A column which contains a TypedElementHandle from the TypedElementFramework
// Prefer to use the namespaced alias when referencing in code - UE::Editor::DataStorage::Compatibility::FTypedElementColumn
USTRUCT()
struct FTedsTypedElementColumn : public FEditorDataStorageColumn
{
	GENERATED_BODY()

	FTypedElementHandle Handle;
};

namespace UE::Editor::DataStorage::Compatibility
{
	using FTypedElementColumn = FTedsTypedElementColumn;
}  // namespace UE::Editor::DataStorage::Compatibility