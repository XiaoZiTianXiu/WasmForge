// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMFunctions/Animation/RigVMFunction_TimeConversion.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMFunction_TimeConversion)

FRigVMFunction_FramesToSeconds_Execute()
{
    if(ExecuteContext.GetFramesPerSecond() > UE_SMALL_NUMBER)
    {
		Seconds = Frames / ExecuteContext.GetFramesPerSecond<float>();
	}
	else
	{
		Seconds = 0.f;
	}
}

FRigVMFunction_SecondsToFrames_Execute()
{
    if(ExecuteContext.GetFramesPerSecond() > UE_SMALL_NUMBER)
    {
		Frames = Seconds * ExecuteContext.GetFramesPerSecond<float>();
	}
	else
	{
		Frames = 0.f;
	}
}

