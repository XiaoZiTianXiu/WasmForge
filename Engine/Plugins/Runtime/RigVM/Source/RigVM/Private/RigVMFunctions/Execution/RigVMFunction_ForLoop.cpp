// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMFunctions/Execution/RigVMFunction_ForLoop.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMFunction_ForLoop)

FRigVMFunction_ForLoopCount_Execute()
{
	if(BlockToRun.IsNone())
	{
		Index = 0;
		BlockToRun = ExecutePinName;
	}
	else if(BlockToRun == ExecutePinName)
	{
		Index++;
	}

	if(Index == Count)
	{
		BlockToRun = ControlFlowCompletedName;
	}

	Ratio = GetRatioFromIndex(Index, Count);
}

