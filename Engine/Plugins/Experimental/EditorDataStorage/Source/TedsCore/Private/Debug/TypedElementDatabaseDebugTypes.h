// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/CommonTypes.h"
#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/ObjectMacros.h"

#include "TypedElementDatabaseDebugTypes.generated.h"

UENUM()
enum class ETedsDebugEnum : int8
{
	Red,
	Blue,
	Green,
	Yellow,
	Black,
	Pink,
	Orange,
	Purple
};

USTRUCT(meta=(EditorDataStorage_DynamicColumnTemplate))
struct FTestDynamicColumn : public FEditorDataStorageColumn
{
	GENERATED_BODY()

	// Note: Not trivial type to check that non-default move/copying works
	// Should work regardless of UPROPERTY
	TArray<int32> IntArray;
};

USTRUCT(meta=(EditorDataStorage_DynamicColumnTemplate))
struct FTestDynamicTag : public FEditorDataStorageTag
{
	GENERATED_BODY()
};
