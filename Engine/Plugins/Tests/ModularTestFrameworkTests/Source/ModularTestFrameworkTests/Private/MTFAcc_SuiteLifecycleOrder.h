// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularTest.h"
#include "ModularSpec.h"
#include "ModularTestSuite.h"
#include "MTFAcc_SuiteLifecycleOrder.generated.h"

/** Process-lifetime event log shared by the fixture and verifier suites. */
struct FMTFLifecycleOrderRecorder
{
	static TArray<FString>& Get();
};

/** Fixture that records its lifecycle/hook/test events. Its name sorts before the verifier's at the
 *  name tie, which the verifier's assertions rely on - rename both together or not at all. */
UCLASS()
class UMTFAcc_LifecycleOrderFixtureSuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	FText GetDisplayName_Implementation() const override;
	void SetupTestSuite_Implementation() override;
	void TeardownTestSuite_Implementation() override;
	virtual void OnBeforeTest(UModularTest* Test) override;
	virtual void OnAfterTest(UModularTest* Test) override;
};

UCLASS()
class UMTFAcc_LifecycleOrderPlainTest : public UModularTest
{
	GENERATED_BODY()

public:
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

/** Spec sibling: a SuiteSetup leaf must dispatch before this spec parent, which holds only under the priority-first comparator. */
UCLASS()
class UMTFAcc_LifecycleOrderSpec : public UModularSpec
{
	GENERATED_BODY()

public:
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	void Define() override;
};

/** A real test named 'SuiteSetup': the path collides, so lifecycle synthesis must fall back to lazy lifecycle, leaving this test green. */
UCLASS()
class UMTFAcc_LifecycleCollisionSuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	FText GetDisplayName_Implementation() const override;
};

UCLASS()
class UMTFAcc_LifecycleCollisionNamedSetupTest : public UModularTest
{
	GENERATED_BODY()

public:
	FText GetDisplayName_Implementation() const override;
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFAcc_LifecycleOrderVerifySuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	FText GetDisplayName_Implementation() const override;
	void SetupTestSuite_Implementation() override;
};

UCLASS()
class UMTFAcc_LifecycleOrderVerifySpec : public UModularSpec
{
	GENERATED_BODY()

public:
	TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	void Define() override;
};
