// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMFunctions/Execution/RigVMFunction_Context.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMFunction_Context)

FRigVMFunction_IsHostBeingDebugged_Execute()
{
#if WITH_EDITOR
	Result = ExecuteContext.IsHostBeingDebugged();
#else
	Result = false;
#endif
}


