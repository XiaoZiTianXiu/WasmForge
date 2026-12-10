// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "ISkeletalMeshGeometryIsolationAwareTool.generated.h"


UINTERFACE(MinimalAPI)
class USkeletalMeshGeometryIsolationAwareTool :
	public UInterface
{
	GENERATED_BODY()
};


class ISkeletalMeshGeometryIsolationAwareTool : public IInterface
{
	GENERATED_BODY()

public:
	virtual bool IsInputIsolationValidOnOutput() const = 0;
};
