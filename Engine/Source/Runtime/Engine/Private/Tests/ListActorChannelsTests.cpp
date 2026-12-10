// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Tests/NetTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FListActorChannelsTest, "System.Engine.Networking.ListActorChannels.Lists every client connection on a server", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FListActorChannelsTest::RunTest(const FString& Parameters)
{
	using namespace UE::Net;

	FScopedTestSettings TestSettings;
	FTestWorlds TestWorlds(EReplicationSystem::Generic);
	TestWorlds.SetDescription(GetTestFullName());
	if (!TestTrue(TEXT("First client connected"), TestWorlds.CreateAndConnectClient())
		|| !TestTrue(TEXT("Second client connected"), TestWorlds.CreateAndConnectClient()))
	{
		return false;
	}
	TestWorlds.TickAll(5);

	const UNetDriver* ServerDriver = TestWorlds.Server.GetNetDriver();
	if (!TestTrue(TEXT("Server has two client connections"), ServerDriver != nullptr && ServerDriver->ClientConnections.Num() == 2))
	{
		return false;
	}

	AddExpectedMessagePlain(TEXT("Actor channels for client connection 0:"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("Actor channels for client connection 1:"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("Actor channels for server connection"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	// Channel and per-class count lines vary with the map; any number is fine.
	AddExpectedMessage(TEXT("Chan\\[[0-9]+\\]"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessage(TEXT("^ *[0-9]+ - |-----------------------------"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);

	GEngine->Exec(TestWorlds.Server.GetWorld(), TEXT("net.ListActorChannels"));
	GEngine->Exec(TestWorlds.Clients[0].GetWorld(), TEXT("net.ListActorChannels"));

	// Without a world the command has nothing to list and must not crash.
	IConsoleManager::Get().ProcessUserConsoleInput(TEXT("net.ListActorChannels"), *GLog, nullptr);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
