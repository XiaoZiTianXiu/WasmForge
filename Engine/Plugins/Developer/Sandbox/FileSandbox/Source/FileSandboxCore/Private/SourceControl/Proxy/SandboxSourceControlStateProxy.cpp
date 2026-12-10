// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SandboxSourceControlStateProxy.h"

#include "HAL/IConsoleManager.h"

namespace UE::FileSandboxCore
{
enum EIsLocalOverrideMode
{
	NoOverride,
	ForceLocal,
	ForceNonLocal
};
static TAutoConsoleVariable<int32> CVarOverrideIsLocal(
	TEXT("Sandbox.IsLocalOverrideMode"), 
	EIsLocalOverrideMode::NoOverride, 
	TEXT("Debug util for ISourceControlState::IsLocal while in sandbox.\n0 - No override (return what SC says),\n1 - Force IsLocal() == true,\n2 - Force IsLocal() == false")
	);
	
bool FSandboxSourceControlStateProxy::IsLocal() const
{
	switch (CVarOverrideIsLocal.GetValueOnAnyThread())
	{
	case EIsLocalOverrideMode::ForceLocal: return true;
	case EIsLocalOverrideMode::ForceNonLocal: return false;
	case EIsLocalOverrideMode::NoOverride: [[fallthrough]];
	default: return Config.IsLocalOverride ? *Config.IsLocalOverride : Super::IsLocal();
	}
}
}
