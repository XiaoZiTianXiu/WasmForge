// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "E2EAcceptanceTests.h"

#include "MTFAcc_SuiteHooks.generated.h"

UCLASS()
class UMTFAcc_SuiteHooks_Suite : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;

	virtual FString GetExtraServerCmdlineArgs_Implementation() const override;
	virtual FString GetExtraClientCmdlineArgs_Implementation(int32 ClientIndex) const override;
	virtual FGuid GetWorkerConfigurationGuid_Implementation() const override;

	virtual bool ShouldRunByDefault_Implementation() const override;
};

UCLASS()
class UMTFAcc_SuiteHooks_EnvelopeReachesServer : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual FString GetTags_Implementation() const override;
	virtual bool ShouldRunByDefault_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_SuiteHooks_EnvelopeReachesClient : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual FString GetTags_Implementation() const override;
	virtual bool ShouldRunByDefault_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};
