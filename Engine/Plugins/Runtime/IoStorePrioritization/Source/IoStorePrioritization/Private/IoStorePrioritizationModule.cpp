// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IoStorePrioritizationSystem.h"
#include "IO/HttpIoDispatcher.h"
#include "IO/IoChunkMetadataSink.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

namespace UE::IoStore
{

class FIoStorePrioritizationModule final
	: public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	// TSharedPtr (not TUniquePtr) so the same instance can be handed to
	// FHttpIoDispatcher::SetPrioritizer with shared ownership. That gives the
	// HTTP backend a strong reference for the duration of any in-flight
	// GetPriority call, closing the use-after-free window during plugin
	// shutdown.
	TSharedPtr<FIoStorePrioritizationSystem> PrioritizationSystem;
};

IMPLEMENT_MODULE(UE::IoStore::FIoStorePrioritizationModule, IoStorePrioritization);

void FIoStorePrioritizationModule::StartupModule()
{
	// Initialize the system, then publish it: the HTTP backend reads its
	// prioritizer via FHttpIoDispatcher::SetPrioritizer, and the producer-side
	// chunk metadata API forwards through IIoChunkMetadataSink::Set.
	// SetPrioritizer is safe to call before FHttpIoDispatcher::Initialize —
	// the facade holds the pointer and applies it on demand.
	PrioritizationSystem = MakeShared<FIoStorePrioritizationSystem>();
	PrioritizationSystem->Initialize();
	UE::FHttpIoDispatcher::SetPrioritizer(PrioritizationSystem);
	IIoChunkMetadataSink::Set(PrioritizationSystem.Get());
}

void FIoStorePrioritizationModule::ShutdownModule()
{
	// Drop the facade's strong reference first so no NEW IssueRequest /
	// Tick callers can pick the system up. Any in-flight caller holds its
	// own TSharedPtr from a prior GetPrioritizer() and will keep the system
	// alive until that handle goes out of scope.
	UE::FHttpIoDispatcher::SetPrioritizer(nullptr);
	if (IIoChunkMetadataSink::Get() == PrioritizationSystem.Get())
	{
		IIoChunkMetadataSink::Set(nullptr);
	}

	if (PrioritizationSystem)
	{
		PrioritizationSystem->Shutdown();
		PrioritizationSystem.Reset();
	}
}

} // namespace UE::IoStore
