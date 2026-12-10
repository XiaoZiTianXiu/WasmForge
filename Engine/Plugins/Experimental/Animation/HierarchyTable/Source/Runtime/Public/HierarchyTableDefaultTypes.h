// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HierarchyTableType.h"

#include "HierarchyTableDefaultTypes.generated.h"

USTRUCT(DisplayName = "Float")
struct FHierarchyTable_ElementType_Float final : public FHierarchyTable_ElementType
{
	GENERATED_BODY()

	FHierarchyTable_ElementType_Float()
		: Value(0.0)
	{
	}

	UPROPERTY()
	float Value;
};