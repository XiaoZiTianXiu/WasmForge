// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextExecuteContext.h"
#include "Graph/RigUnit_AnimNextBase.h"
#include "UAF/ValueRuntime/ValueBundle.h"

#include "RigUnit_UAFGetNotifyValueBundle.generated.h"

#define UE_API UAFANIMNODE_API

/**
 * Exposes the notify dispatcher's currently captured pose as a Value Bundle.
 * Use with FRigVMDispatch_GetUAFLabelValue to get label values. 
 */
USTRUCT(meta=(DisplayName="Get UAF Notify Value Bundle", Category="Animation Graph", NodeColor="0, 1, 1", Keywords="Notify,Pose,Value,Label,Bundle", RequiredComponents="UAFNotifyDispatcherComponent"))
struct FRigUnit_UAFGetNotifyValueBundle : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute();

	// The notify dispatcher's live evaluated pose as a value bundle (reference pose when none is in scope)
	UPROPERTY(EditAnywhere, DisplayName = "Value", Category = "Notify", meta = (Output))
	FUAFValueBundle Value;

	// The execution result
	UPROPERTY(EditAnywhere, DisplayName = "Execute", Category = "BeginExecution", meta = (Input, Output))
	FAnimNextExecuteContext ExecuteContext;
};

#undef UE_API
