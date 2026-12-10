// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "E2E/MTFE2ETest.h"
#include "E2E/ModularTestE2ESuite.h"
#include "ModularTest.h"

#include "MTFSmokeConnectTest.generated.h"

UCLASS()
class UMTFSmoke_Suite : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;

	// The smoke's connect coverage only exists on a full boundary; an inherited session would pass it vacuously.
	virtual bool AllowSharedEnvBoundary_Implementation() const override { return false; }
};

UCLASS()
class UMTFSmoke_ClientServerConnect : public UMTFE2ETest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFSmoke_LiveStatusNamesReadyRoles : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Injects a pending-connection failure during the connect wait and verifies setup fails fast through the backend init-failed channel.
UCLASS()
class UMTFAcc_ConnectFailFastSuite : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
	virtual bool ShouldRunByDefault_Implementation() const override;
	virtual bool IsSetupTestSuiteComplete_Implementation() override;
	virtual void TeardownTestSuite_Implementation() override;

	// The injected connect-wait failure only exists on a full boundary.
	virtual bool AllowSharedEnvBoundary_Implementation() const override { return false; }

private:
	bool bInjectedFailure = false;
	double InjectTimeSeconds = 0.0;
};

UCLASS()
class UMTFAcc_ConnectFailFastVictimTest : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual bool ShouldRunByDefault_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};
