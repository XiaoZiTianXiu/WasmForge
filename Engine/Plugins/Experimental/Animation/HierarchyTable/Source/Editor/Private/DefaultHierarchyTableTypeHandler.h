// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HierarchyTableTypeHandler.h"

#include "DefaultHierarchyTableTypeHandler.generated.h"

UCLASS()
class UHierarchyTable_TableTypeHandler_Default final : public UHierarchyTable_TableTypeHandler
{
	GENERATED_BODY()

public:
	virtual void ConstructHierarchy() override;

	virtual bool FactoryConfigureProperties(FInstancedStruct& TableType) const override;
};