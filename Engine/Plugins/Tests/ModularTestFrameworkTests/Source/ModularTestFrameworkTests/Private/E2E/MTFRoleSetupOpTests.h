// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "E2EAcceptanceTests.h"
#include "ModularTest.h"

#include "MTFRoleSetupOpTests.generated.h"

UCLASS()
class UMTFRoleSetupOp_ServerSpecCapture : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFRoleSetupOp_ClientSpecCapture : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFRoleSetupOp_SpecCleanupCapture : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFRoleSetupOp_BackendVirtualFallback : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFRoleSetupOp_JIPInitOpFiresOnWorker : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFRoleSetupOp_JIPInitOpFiresAfterWarmRetain : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFRoleSetupOp_JIPAbandonFreesServerSlot : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFRoleSetupOp_JIPAbandonPendingBeforeReady : public UMTFAcc_InProcessTestBase
{
	GENERATED_BODY()

public:
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFRoleSetupOp_JIPAbandonPendingBeforeReady_MP : public UMTFAcc_MultiProcessTestBase
{
	GENERATED_BODY()

public:
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFRoleSetupOp_JIPReclaimedClientServesOps : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFRoleSetupOp_JIPEndTestTrimFreesServerSlot : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFRoleSetupOp_JIPAbandonReusesSlot : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFRoleSetupOp_JIPAbandonReusesSlotWithInitOp : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFRoleSetupOp_JIPEndTestKeepsMultiClientBaseline : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFRoleSetupOp_JIPEndTestDrainCompletesInsideReset : public UMTFAcc_InProcessTestBase
{
	GENERATED_BODY()

public:
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};
