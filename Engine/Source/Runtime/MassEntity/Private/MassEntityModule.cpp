// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Features/IModularFeatures.h"
#include "MassDebugger.h"
#include "MassElement.h"
#include "MassEntityTypes.h"
#include "MassProcessingTypes.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Relations/MassChildOf.h"
#include "RewindDebuggerRuntimeInterface/IRewindDebuggerRuntimeExtension.h"
#include "Trace/MassRewindDebuggerIntegration.h"

#define LOCTEXT_NAMESPACE "Mass"

class FMassEntityModule : public IModuleInterface
{
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	//~ RewindDebugger integration
	TUniquePtr<FMassRewindDebuggerRuntimeExtension> RuntimeExtension;
};

IMPLEMENT_MODULE(FMassEntityModule, MassEntity)

void FMassEntityModule::StartupModule()
{
#if WITH_UNREAL_DEVELOPER_TOOLS
	FModuleManager::Get().LoadModule("MassEntityTestSuite");
#endif // WITH_UNREAL_DEVELOPER_TOOLS

#if MASS_DO_PARALLEL
	UE_LOGF(LogMass, Log, "MassEntity running with MULTITHREADING support.");
#else
	UE_LOGF(LogMass, Log, "MassEntity running in game thread.");
#endif // MASS_DO_PARALLEL

	RuntimeExtension = MakeUnique<FMassRewindDebuggerRuntimeExtension>();

	IModularFeatures& ModularFeatures = IModularFeatures::Get();
	ModularFeatures.RegisterModularFeature(IRewindDebuggerRuntimeExtension::ModularFeatureName, RuntimeExtension.Get());


	UE::Mass::Relations::RegisterChildOfRelation();
	UE::Mass::FElementBitSet::OnModuleInitialized();
}

void FMassEntityModule::ShutdownModule()
{
	// Unregister RewindDebugger integration
	if (RuntimeExtension.IsValid())
	{
		IModularFeatures& ModularFeatures = IModularFeatures::Get();
		ModularFeatures.UnregisterModularFeature(IRewindDebuggerRuntimeExtension::ModularFeatureName, RuntimeExtension.Get());
		RuntimeExtension.Reset();
	}

#if WITH_MASSENTITY_DEBUG
	FMassDebugger::ShutdownDebugger();
#endif
	UE::Mass::FElementBitSet::OnModuleShutdown();
}

#undef LOCTEXT_NAMESPACE
