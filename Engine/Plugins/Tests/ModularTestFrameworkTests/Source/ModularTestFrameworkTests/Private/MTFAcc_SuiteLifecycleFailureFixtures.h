// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularTest.h"
#include "ModularTestSuite.h"
#include "MTFAcc_SuiteLifecycleFailureFixtures.generated.h"

/** Opt-out fixture: setup always fails. Run only via explicit -ModularTest.Filter. */
UCLASS()
class UMTFAcc_LifecycleSetupFailSuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	FText GetDisplayName_Implementation() const override;
	bool ShouldRunByDefault_Implementation() const override;
	void SetupTestSuite_Implementation() override;
};

UCLASS()
class UMTFAcc_LifecycleSetupFailVictimTest : public UModularTest
{
	GENERATED_BODY()

public:
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	bool ShouldRunByDefault_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

/** Opt-out fixture: teardown always fails. */
UCLASS()
class UMTFAcc_LifecycleTeardownFailSuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	FText GetDisplayName_Implementation() const override;
	bool ShouldRunByDefault_Implementation() const override;
	void TeardownTestSuite_Implementation() override;
};

UCLASS()
class UMTFAcc_LifecycleTeardownFailInnocentTest : public UModularTest
{
	GENERATED_BODY()

public:
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	bool ShouldRunByDefault_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

/** Opt-out fixture: suite self-skips during setup (precondition gate). */
UCLASS()
class UMTFAcc_LifecycleSelfSkipSuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	FText GetDisplayName_Implementation() const override;
	bool ShouldRunByDefault_Implementation() const override;
	void SetupTestSuite_Implementation() override;
};

UCLASS()
class UMTFAcc_LifecycleSelfSkipTest : public UModularTest
{
	GENERATED_BODY()

public:
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	bool ShouldRunByDefault_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

/** Opt-out fixture: setup fails via TEST_ASSERT (routed to the SuiteSetup entry), not AddError. */
UCLASS()
class UMTFAcc_LifecycleSetupAssertFailSuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	FText GetDisplayName_Implementation() const override;
	bool ShouldRunByDefault_Implementation() const override;
	void SetupTestSuite_Implementation() override;
};

UCLASS()
class UMTFAcc_LifecycleSetupAssertFailVictimTest : public UModularTest
{
	GENERATED_BODY()

public:
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	bool ShouldRunByDefault_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

/** Opt-out fixture: teardown fails via TEST_ASSERT (routed to the SuiteTeardown entry), not AddError. */
UCLASS()
class UMTFAcc_LifecycleTeardownAssertFailSuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	FText GetDisplayName_Implementation() const override;
	bool ShouldRunByDefault_Implementation() const override;
	void TeardownTestSuite_Implementation() override;
};

UCLASS()
class UMTFAcc_LifecycleTeardownAssertFailInnocentTest : public UModularTest
{
	GENERATED_BODY()

public:
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	bool ShouldRunByDefault_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};
