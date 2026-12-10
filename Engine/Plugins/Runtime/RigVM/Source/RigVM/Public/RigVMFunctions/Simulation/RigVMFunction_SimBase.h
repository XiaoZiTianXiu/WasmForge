// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigVMCore/RigVMStruct.h"
#include "RigVMFunction_SimBase.generated.h"

/*
 * The base class for all pure simulation nodes
 */
USTRUCT(meta=(Abstract, Category = "Simulation", NodeColor = "0.25 0.05 0.05", DocumentationPolicy = "Strict"))
struct FRigVMFunction_SimBase : public FRigVMStruct
{
	GENERATED_BODY()
};

/*
 * The base class for all mutable simulation nodes
 */
USTRUCT(meta=(Abstract, Category = "Simulation", NodeColor = "0.25 0.05 0.05", DocumentationPolicy = "Strict"))
struct FRigVMFunction_SimBaseMutable : public FRigVMStructMutable
{
	GENERATED_BODY()
};
