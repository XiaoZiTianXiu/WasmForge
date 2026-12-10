// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugViewCheatExtension.h"

#include "CoreGlobals.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "LiveDebugViewSubsystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LiveDebugViewCheatExtension)

namespace UE::LiveDebugView::Private
{

// Heap-allocated so a registration still alive at exit isn't torn down during static destruction, after the cheat manager's delegate may be gone.
FCheatManagerExtensionRegistration* GCheatExtensionRegistration = nullptr;

} // namespace UE::LiveDebugView::Private

void ULiveDebugViewCheatExtension::Register()
{
	using namespace UE::LiveDebugView::Private;

	check(IsInGameThread());
	if (GCheatExtensionRegistration == nullptr)
	{
		GCheatExtensionRegistration = new FCheatManagerExtensionRegistration();
		GCheatExtensionRegistration->Register<ULiveDebugViewCheatExtension>();
	}
}

void ULiveDebugViewCheatExtension::Unregister()
{
	using namespace UE::LiveDebugView::Private;

	check(IsInGameThread());
	delete GCheatExtensionRegistration;
	GCheatExtensionRegistration = nullptr;
}

void ULiveDebugViewCheatExtension::LiveDebugViewConnect()
{
	APlayerController* PlayerController = GetPlayerController();
	const UWorld* World = GetWorld();
	if (PlayerController == nullptr || World == nullptr || World->GetNetMode() == NM_Client)
	{
		return;
	}

	if (ULiveDebugViewSubsystem* Subsystem = World->GetSubsystem<ULiveDebugViewSubsystem>())
	{
		Subsystem->RequestReplicator(PlayerController);
	}
}
