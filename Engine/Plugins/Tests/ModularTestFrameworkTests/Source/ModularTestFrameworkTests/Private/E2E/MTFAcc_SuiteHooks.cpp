// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFAcc_SuiteHooks.h"

#include "E2E/MTFEnv.h"
#include "E2E/MTFRoles.h"
#include "Misc/CommandLine.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MTFAcc_SuiteHooks)

static const TCHAR* GServerSentinel = TEXT("-MTF.SuiteHooksServerSentinel=SRV4F32A7C1");
static const TCHAR* GServerSentinelToken = TEXT("MTF.SuiteHooksServerSentinel=SRV4F32A7C1");
static const TCHAR* GClientSentinel = TEXT("-MTF.SuiteHooksClientSentinel=CLI8B61D094");
static const TCHAR* GClientSentinelToken = TEXT("MTF.SuiteHooksClientSentinel=CLI8B61D094");

void UMTFAcc_SuiteHooks_Suite::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer();
	Builder.RequireClient();

	// The sentinel args only exist on spawned worker command lines; InProcess has no process to carry them.
	Builder.RequireBackend(EMTFBackend::MultiProcess);
}

FString UMTFAcc_SuiteHooks_Suite::GetExtraServerCmdlineArgs_Implementation() const
{
	return FString(GServerSentinel);
}

FString UMTFAcc_SuiteHooks_Suite::GetExtraClientCmdlineArgs_Implementation(int32 ClientIndex) const
{
	return FString(GClientSentinel);
}

FGuid UMTFAcc_SuiteHooks_Suite::GetWorkerConfigurationGuid_Implementation() const
{
	return FGuid(0xDEADBEEF, 0x12345678, 0x9ABCDEF0, 0xFEDCBA98);
}

bool UMTFAcc_SuiteHooks_Suite::ShouldRunByDefault_Implementation() const
{
	return false;
}

TSubclassOf<UModularTestSuite> UMTFAcc_SuiteHooks_EnvelopeReachesServer::GetTestSuite_Implementation() const
{
	return UMTFAcc_SuiteHooks_Suite::StaticClass();
}

FString UMTFAcc_SuiteHooks_EnvelopeReachesServer::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

bool UMTFAcc_SuiteHooks_EnvelopeReachesServer::ShouldRunByDefault_Implementation() const
{
	return false;
}

void UMTFAcc_SuiteHooks_EnvelopeReachesServer::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const FString ServerCmdline = Server->RunInline(MTF_OP(TEXT("ReadServerCommandLine")),
		[](UWorld* World) -> FString
		{
			return FString(FCommandLine::Get());
		});

	const FString AssertMsg = FString::Printf(TEXT("Server cmdline contains '%ls' (got: %ls)"), GServerSentinelToken, *ServerCmdline);
	TEST_ASSERT_TRUE(*AssertMsg, ServerCmdline.Contains(GServerSentinelToken));
}

TSubclassOf<UModularTestSuite> UMTFAcc_SuiteHooks_EnvelopeReachesClient::GetTestSuite_Implementation() const
{
	return UMTFAcc_SuiteHooks_Suite::StaticClass();
}

FString UMTFAcc_SuiteHooks_EnvelopeReachesClient::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

bool UMTFAcc_SuiteHooks_EnvelopeReachesClient::ShouldRunByDefault_Implementation() const
{
	return false;
}

void UMTFAcc_SuiteHooks_EnvelopeReachesClient::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const FString ClientCmdline = Client->RunInline(MTF_OP(TEXT("ReadClientCommandLine")),
		[](UWorld* World) -> FString
		{
			return FString(FCommandLine::Get());
		});

	const FString AssertMsg = FString::Printf(TEXT("Client cmdline contains '%ls' (got: %ls)"), GClientSentinelToken, *ClientCmdline);
	TEST_ASSERT_TRUE(*AssertMsg, ClientCmdline.Contains(GClientSentinelToken));
}
