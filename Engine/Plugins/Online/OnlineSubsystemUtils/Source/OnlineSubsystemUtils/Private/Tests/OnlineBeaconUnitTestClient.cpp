// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OnlineBeaconUnitTestClient.h"
#include "Tests/OnlineBeaconUnitTestUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(OnlineBeaconUnitTestClient)

AOnlineBeaconUnitTestClient::AOnlineBeaconUnitTestClient(const FObjectInitializer& ObjectInitializer) :
	Super(ObjectInitializer)
{
}

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

void AOnlineBeaconUnitTestClient::OnConnected()
{
	if (BeaconUnitTest::FTestStats* TestStats = BeaconUnitTest::FTestPrerequisites::GetActiveTestStats())
	{
		++TestStats->Client.OnConnected.InvokeCount;
	}

	Super::OnConnected();


	if (const BeaconUnitTest::FTestConfig* TestConfig = BeaconUnitTest::FTestPrerequisites::GetActiveTestConfig())
	{
		if (TestConfig->Client.OnConnected.Callback)
		{
			TestConfig->Client.OnConnected.Callback();
		}
	}
}

void AOnlineBeaconUnitTestClient::OnFailure()
{
	if (BeaconUnitTest::FTestStats* TestStats = BeaconUnitTest::FTestPrerequisites::GetActiveTestStats())
	{
		++TestStats->Client.OnFailure.InvokeCount;
	}

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	Super::OnFailure();
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

#endif /* WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR */
