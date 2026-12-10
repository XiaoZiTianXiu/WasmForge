// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMFunctions/Execution/RigVMFunction_ContinueLoop.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMFunction_ContinueLoop)

/**
 * Intentionally empty. ContinueLoop's skip behaviour is a compiler artifact:
 * a JumpForward instruction emitted after the CallExtern bypasses the remaining
 * loop body nodes. No runtime state modification is needed.
 */
FRigVMFunction_ContinueLoop_Execute()
{
}
