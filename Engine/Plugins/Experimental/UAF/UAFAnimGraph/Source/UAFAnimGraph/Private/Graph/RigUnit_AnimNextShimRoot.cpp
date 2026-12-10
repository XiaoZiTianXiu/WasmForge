// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/RigUnit_AnimNextShimRoot.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_AnimNextShimRoot)

FName FRigUnit_AnimNextShimRoot::EventName = TEXT("Execute");

FRigUnit_AnimNextShimRoot_Execute()
{
	// This RigUnit is a no-op entry point, it simply forwards execution to the real entry point
	// @see FRigUnit_AnimNextRuntimeRoot
}
