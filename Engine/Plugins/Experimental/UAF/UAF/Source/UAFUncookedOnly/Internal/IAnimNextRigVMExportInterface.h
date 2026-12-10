// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "IAnimNextRigVMExportInterface.generated.h"

struct FAnimNextParamType;

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UUAFRigVMExportInterface : public UInterface
{
	GENERATED_BODY()
};

class IUAFRigVMExportInterface
{
	GENERATED_BODY()

public:
	// Get the export type
	virtual FAnimNextParamType GetExportType() const = 0;

	// Get the export name (e.g. asset path + entry name)
	virtual FName GetExportName() const = 0;
};
