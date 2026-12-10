// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/RigUnit_AnimNextBase.h"
#include "RigUnit_CopyModuleProxyVariables.generated.h"

#define UE_API UAF_API

/** Synthetic node injected by the compiler to copy proxy variables to a module instance, not user instantiated */
USTRUCT(Experimental, meta=(DisplayName = "Copy Proxy Variables", Category="Internal"))
struct FRigUnit_CopyModuleProxyVariables : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	FRigUnit_CopyModuleProxyVariables() = default;

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	// The execution result
	UPROPERTY(EditAnywhere, DisplayName = "Execute", Category = "Events", meta = (Input, Output))
	FAnimNextExecuteContext ExecuteContext;
};

#undef UE_API
