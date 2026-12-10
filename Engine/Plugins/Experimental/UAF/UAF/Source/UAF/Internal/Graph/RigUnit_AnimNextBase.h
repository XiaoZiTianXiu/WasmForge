// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RigVMCore/RigVMStruct.h"
#include "AnimNextExecuteContext.h"
#include "RigUnit_AnimNextBase.generated.h"

/*
 * base class for all UAF rigvm nodes
 */
USTRUCT(meta=(ExecuteContext="FAnimNextExecuteContext", DocumentationPolicy = "Strict"))
struct FRigUnit_AnimNextBase : public FRigVMStruct
{
	GENERATED_BODY()
};
