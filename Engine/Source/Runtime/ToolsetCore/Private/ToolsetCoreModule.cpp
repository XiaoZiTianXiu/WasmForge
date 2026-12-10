// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetCore/ToolsetCoreLog.h"
#include "ToolsetCore/ToolsetRegistrar.h"

#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, ToolsetCore);
DEFINE_LOG_CATEGORY(LogToolsetCore);

namespace UE::Toolset
{
	// Lives here rather than in the plugin implementation: a TOOLSETCORE_API static data member
	// can only be defined where the macro expands to dllexport, which is inside this module.
	const FName IToolsetRegistrar::ModularFeatureName(TEXT("ToolsetRegistrar"));
}
