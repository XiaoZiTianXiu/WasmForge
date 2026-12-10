// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateBindingFunction.h"

#if WITH_EDITOR
FSceneStateBindingFunction::FSceneStateBindingFunction(const UE::SceneState::FBindingFunctionInfo& InFunctionInfo)
{
	FunctionId = FGuid::NewGuid();
	Function = InFunctionInfo.FunctionTemplate;
	FunctionInstance = InFunctionInfo.InstanceTemplate;
}

bool FSceneStateBindingFunction::IsValid() const
{
	return FunctionId.IsValid() && Function.IsValid() && FunctionInstance.IsValid();
}
#endif
