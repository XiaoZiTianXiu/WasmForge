// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFSmokeConnectTest.h"

#include "E2E/MTFEnv.h"
#include "E2E/MTFRoles.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "HAL/PlatformTime.h"
#include "MTFTimeoutTypes.h"

namespace MTFConnectFailFastPrivate
{
	static const TCHAR* InjectedError = TEXT("MTF fixture: injected pending-connection failure");
	static constexpr double LatchDeadlineSeconds = 30.0;
}

void UMTFSmoke_Suite::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer();
	Builder.RequireClient();
}

TSubclassOf<UModularTestSuite> UMTFSmoke_ClientServerConnect::GetTestSuite_Implementation() const
{
	return UMTFSmoke_Suite::StaticClass();
}

FString UMTFSmoke_ClientServerConnect::GetTags_Implementation() const
{
	return TEXT("[Smoke]");
}

void UMTFSmoke_ClientServerConnect::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const bool bConnected = Env->TickUntilRolesReady();
	TEST_REQUIRE_TRUE(TEXT("Server ready and client connected"), bConnected);
}

TSubclassOf<UModularTestSuite> UMTFSmoke_LiveStatusNamesReadyRoles::GetTestSuite_Implementation() const
{
	return UMTFSmoke_Suite::StaticClass();
}

void UMTFSmoke_LiveStatusNamesReadyRoles::RunTest_Implementation(UModularTestSuite* Suite)
{
	TEST_REQUIRE_VALID(TEXT("Suite supplied to the test body"), Suite);

	const FString LiveStatus = Suite->GetLiveStatusText();
	const FString AssertMsg = FString::Printf(TEXT("Completed setup reports a ready server, got '%ls'"), *LiveStatus);

	TEST_ASSERT_TRUE(*AssertMsg, LiveStatus.Contains(TEXT("server-ready=1")));
}

void UMTFAcc_ConnectFailFastSuite::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer();
	Builder.RequireClient();
	Builder.RequireBackend(EMTFBackend::InProcess);
}

bool UMTFAcc_ConnectFailFastSuite::ShouldRunByDefault_Implementation() const
{
	return false;
}

bool UMTFAcc_ConnectFailFastSuite::IsSetupTestSuiteComplete_Implementation()
{
	// Backend-mismatch skips complete setup without ever creating an Env; Super owns that path.
	UMTFEnv* SuiteEnv = GetEnv();
	if (SuiteEnv == nullptr)
	{
		return Super::IsSetupTestSuiteComplete_Implementation();
	}

	if (SuiteEnv->IsBackendInitSkipped())
	{
		return Super::IsSetupTestSuiteComplete_Implementation();
	}

	// Handle the injected failure before Super records it as a suite setup error.
	if (SuiteEnv->IsBackendInitFailed())
	{
		const FString Reason = SuiteEnv->GetBackendInitFailureReason();

		if (!bInjectedFailure)
		{
			AddError(FString::Printf(TEXT("Backend failed before the fixture injected: %s"), *Reason));
		}
		else if (!Reason.Contains(MTFConnectFailFastPrivate::InjectedError))
		{
			AddError(FString::Printf(TEXT("Setup failed with an unexpected reason: %s"), *Reason));
		}
		else
		{
			SetShouldSkipTests(true, TEXT("Connect-failure fail-fast verified during suite setup"));
		}

		return true;
	}

	const bool bSuperComplete = Super::IsSetupTestSuiteComplete_Implementation();

	if (!bInjectedFailure)
	{
		UMTFClientRole* Client = SuiteEnv->GetClient(0);
		if (Client == nullptr)
		{
			return false;
		}

		if (Client->IsConnected() || bSuperComplete)
		{
			AddError(TEXT("Client connected before the fixture could inject the connect failure"));
			return true;
		}

		// Null World/NetDriver: the backend latch accepts unattributed failures (the production shape) while engine and game listeners no-op on them.
		GEngine->BroadcastNetworkFailure(nullptr, nullptr, ENetworkFailure::PendingConnectionFailure, MTFConnectFailFastPrivate::InjectedError);
		bInjectedFailure = true;
		InjectTimeSeconds = FPlatformTime::Seconds();
		return false;
	}

	if (bSuperComplete)
	{
		AddError(TEXT("Setup completed after the injected connect failure instead of failing fast"));
		return true;
	}

	const double ScaledLatchDeadlineSeconds = MTFConnectFailFastPrivate::LatchDeadlineSeconds * UE::MTF::GetEffectiveTimeoutScale();

	if (!UE::MTF::AreTimeoutsSuppressed() && FPlatformTime::Seconds() - InjectTimeSeconds > ScaledLatchDeadlineSeconds)
	{
		AddError(FString::Printf(TEXT("Backend did not latch the injected connect failure within %.0fs"), ScaledLatchDeadlineSeconds));
		return true;
	}

	return false;
}

void UMTFAcc_ConnectFailFastSuite::TeardownTestSuite_Implementation()
{
	Super::TeardownTestSuite_Implementation();

	bInjectedFailure = false;
	InjectTimeSeconds = 0.0;
}

TSubclassOf<UModularTestSuite> UMTFAcc_ConnectFailFastVictimTest::GetTestSuite_Implementation() const
{
	return UMTFAcc_ConnectFailFastSuite::StaticClass();
}

bool UMTFAcc_ConnectFailFastVictimTest::ShouldRunByDefault_Implementation() const
{
	return false;
}

void UMTFAcc_ConnectFailFastVictimTest::RunTest_Implementation(UModularTestSuite* Suite)
{
	AddError(TEXT("Victim body must never run when the fixture fails suite setup"));
}
