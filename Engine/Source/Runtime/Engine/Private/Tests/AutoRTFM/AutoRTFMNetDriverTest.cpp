// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "AutoRTFM.h"
#include "Engine/ActorChannel.h"
#include "Engine/DemoNetDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoRTFMNetDriverTests, "AutoRTFM + FTraceFilter", EAutomationTestFlags::EngineFilter | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::CommandletContext)

bool FAutoRTFMNetDriverTests::RunTest(const FString & Parameters)
{
	if (!AutoRTFM::ForTheRuntime::IsAutoRTFMRuntimeEnabled())
	{
		ExecutionInfo.AddEvent(FAutomationEvent(EAutomationEventType::Info, TEXT("SKIPPED 'FAutoRTFMNetDriverTests' test. AutoRTFM disabled.")));
		return true;
	}

	UNetDriver* const Driver = NewObject<UDemoNetDriver>();

	UNetConnection* const Connection = NewObject<UDemoNetConnection>();
	Connection->Driver = Driver;
	Driver->AddClientConnection(Connection);

	UActorChannel* const ActorChannel = NewObject<UActorChannel>();
	ActorChannel->OpenedLocally = true;
	ActorChannel->Connection = Connection;
	Connection->Channels.Add(ActorChannel);
	Connection->OpenChannels.Add(ActorChannel);

	FString Description;

	AutoRTFM::ETransactionResult Result = AutoRTFM::Transact([&]
		{
			Description = ActorChannel->Describe();
			AutoRTFM::AbortTransaction();
		});

	TestTrueExpr(AutoRTFM::ETransactionResult::AbortedByRequest == Result);
	TestTrueExpr(Description.IsEmpty());

	Result = AutoRTFM::Transact([&]
		{
			Description = ActorChannel->Describe();
		});

	TestTrueExpr(AutoRTFM::ETransactionResult::Committed == Result);
	TestFalseExpr(Description.IsEmpty());

	return true;
}

#endif //WITH_DEV_AUTOMATION_TESTS
