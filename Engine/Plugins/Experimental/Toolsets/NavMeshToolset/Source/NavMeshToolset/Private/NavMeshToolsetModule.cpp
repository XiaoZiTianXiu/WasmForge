// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavMeshToolsetModule.h"

#include "Modules/ModuleManager.h"
#include "NavMeshToolset.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

DEFINE_LOG_CATEGORY(LogNavMeshToolset);

void FNavMeshToolsetModule::StartupModule()
{
	// Never register the toolset in Shipping, whatever a target enables. Recast-less
	// targets compile stubs only.
#if WITH_RECAST && !UE_BUILD_SHIPPING
	UToolsetRegistry::RegisterToolsetClass(UNavMeshToolset::StaticClass());
#elif !WITH_RECAST
	UE_LOGF(LogNavMeshToolset, Display,
		"NavMeshToolset tools are unavailable: this target was built without Recast (bCompileRecast=false).");
#endif
}

void FNavMeshToolsetModule::ShutdownModule()
{
#if WITH_RECAST && !UE_BUILD_SHIPPING
	UToolsetRegistry::UnregisterToolsetClass(UNavMeshToolset::StaticClass());
#endif
}

// Defined here rather than in a NavMeshToolset_*.cpp because those only compile with Recast, while
// the class (and this virtual) exists on every target.
bool UNavMeshToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}

IMPLEMENT_MODULE(FNavMeshToolsetModule, NavMeshToolset);
