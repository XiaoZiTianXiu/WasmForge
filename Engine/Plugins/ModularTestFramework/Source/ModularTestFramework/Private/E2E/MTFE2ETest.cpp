// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFE2ETest.h"

#include "E2E/MTFEnv.h"
#include "E2E/MTFOpRegistry.h"
#include "E2E/MTFRoles.h"
#include "E2E/ModularTestE2ESuite.h"

void UMTFE2ETest::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	AddError(TEXT("UMTFE2ETest::RunTest_E2E must be overridden"));
}

void UMTFE2ETest::RunTest_Implementation(UModularTestSuite* /*Suite*/)
{
	TEST_REQUIRE_TRUE(TEXT("E2E Env available"), ResolvedEnv != nullptr);

	UMTFServerRole* Server = ResolvedEnv->GetServer();
	TEST_REQUIRE_TRUE(TEXT("Server role exists"), Server != nullptr);

	UMTFClientRole* Client = nullptr;
	if (ResolvedEnv->GetClientCount() > 0)
	{
		Client = ResolvedEnv->GetClient(0);
		TEST_REQUIRE_TRUE(TEXT("Client role at index 0 exists"), Client != nullptr);
	}

	RunTest_E2E(ResolvedEnv, Server, Client);
}

void UMTFE2ETest::Setup_E2E_Implementation(UMTFEnv* /*Env*/, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
}

bool UMTFE2ETest::IsSetupComplete_E2E_Implementation(UMTFEnv* /*Env*/, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
	return true;
}

void UMTFE2ETest::Teardown_E2E_Implementation(UMTFEnv* /*Env*/, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
}

bool UMTFE2ETest::IsTeardownComplete_E2E_Implementation(UMTFEnv* /*Env*/, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
	return true;
}

void UMTFE2ETest::Setup_Implementation(UModularTestSuite* Suite)
{
	ResolvedEnv = UE2EModularTestSuite::GetEnv(Suite);
	if (ResolvedEnv == nullptr)
	{
		return;
	}

	UMTFServerRole* Server = ResolvedEnv->GetServer();
	UMTFClientRole* Client = ResolvedEnv->GetClientCount() > 0 ? ResolvedEnv->GetClient(0) : nullptr;

	Setup_E2E(ResolvedEnv, Server, Client);
}

bool UMTFE2ETest::IsSetupComplete_Implementation()
{
	if (ResolvedEnv == nullptr)
	{
		return true;
	}

	UMTFServerRole* Server = ResolvedEnv->GetServer();
	UMTFClientRole* Client = ResolvedEnv->GetClientCount() > 0 ? ResolvedEnv->GetClient(0) : nullptr;

	return IsSetupComplete_E2E(ResolvedEnv, Server, Client);
}

void UMTFE2ETest::Teardown_Implementation(UModularTestSuite* /*Suite*/)
{
	if (ResolvedEnv == nullptr)
	{
		return;
	}

	UMTFServerRole* Server = ResolvedEnv->GetServer();
	UMTFClientRole* Client = ResolvedEnv->GetClientCount() > 0 ? ResolvedEnv->GetClient(0) : nullptr;

	Teardown_E2E(ResolvedEnv, Server, Client);
}

bool UMTFE2ETest::IsTeardownComplete_Implementation()
{
	if (ResolvedEnv == nullptr)
	{
		return true;
	}

	UMTFServerRole* Server = ResolvedEnv->GetServer();
	UMTFClientRole* Client = ResolvedEnv->GetClientCount() > 0 ? ResolvedEnv->GetClient(0) : nullptr;

	const bool bComplete = IsTeardownComplete_E2E(ResolvedEnv, Server, Client);
	if (bComplete)
	{
		ResolvedEnv = nullptr;
	}
	return bComplete;
}

UMTFServerOpHandler* UMTFE2ETest::RequireServerOpsByClass(UMTFServerRole* Server, TSubclassOf<UMTFServerOpHandler> HandlerClass)
{
	if (Server == nullptr)
	{
		RequireIsValid(TEXT("server role passed to RequireServerOpsByClass"), nullptr);
		return nullptr;
	}

	if (!HandlerClass)
	{
		RequireIsValid(TEXT("handler class passed to RequireServerOpsByClass"), nullptr);
		return nullptr;
	}

	UMTFServerOpHandler* Ops = Server->GetOpsByClass(HandlerClass);
	if (Ops == nullptr)
	{
		RequireIsValid(FString::Printf(TEXT("server ops handler %ls"), *HandlerClass->GetName()), nullptr);
	}
	return Ops;
}

UMTFClientOpHandler* UMTFE2ETest::RequireClientOpsByClass(UMTFClientRole* Client, TSubclassOf<UMTFClientOpHandler> HandlerClass)
{
	if (Client == nullptr)
	{
		RequireIsValid(TEXT("client role passed to RequireClientOpsByClass"), nullptr);
		return nullptr;
	}

	if (!HandlerClass)
	{
		RequireIsValid(TEXT("handler class passed to RequireClientOpsByClass"), nullptr);
		return nullptr;
	}

	UMTFClientOpHandler* Ops = Client->GetOpsByClass(HandlerClass);
	if (Ops == nullptr)
	{
		RequireIsValid(FString::Printf(TEXT("client ops handler %ls"), *HandlerClass->GetName()), nullptr);
	}
	return Ops;
}
