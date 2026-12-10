// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "IOptimusDeformerAssetPathAccessor.generated.h"


class UOptimusDeformerInstance;
struct FTopLevelAssetPath;

UINTERFACE(MinimalAPI)
class UOptimusDeformerAssetPathAccessor :
	public UInterface
{
	GENERATED_BODY()
};


class IOptimusDeformerAssetPathAccessor
{
	GENERATED_BODY()

public:
	virtual void SetOptimusDeformerAssetPath(const FTopLevelAssetPath& InPath) = 0;
};
