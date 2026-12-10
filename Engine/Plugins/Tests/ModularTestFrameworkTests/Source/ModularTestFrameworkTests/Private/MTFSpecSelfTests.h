// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularSpec.h"
#include "ModularTest.h"
#include "MTFSpecSelfTests.generated.h"

UCLASS()
class USpecSelfTestFixture : public UModularSpec
{
	GENERATED_BODY()

public:
	UPROPERTY(Transient)
	TArray<FString> ExecutionTrace;

	virtual bool ShouldRunByDefault_Implementation() const override;

	virtual void Define() override;
};

UCLASS()
class USpecMultiBeforeFixture : public UModularSpec
{
	GENERATED_BODY()

public:
	UPROPERTY(Transient)
	TArray<FString> ExecutionTrace;

	virtual bool ShouldRunByDefault_Implementation() const override;

	virtual void Define() override;
};

UCLASS()
class UMTFSpecTest_DiscoveryEnumeratesAllPaths : public UModularTest
{
	GENERATED_BODY()

public:
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFSpecTest_BeforeEachAndAfterEachOrder : public UModularTest
{
	GENERATED_BODY()

public:
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFSpecTest_ScopePoppingDoesNotLeak : public UModularTest
{
	GENERATED_BODY()

public:
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFSpecTest_ReentrantDefineIsDeterministic : public UModularTest
{
	GENERATED_BODY()

public:
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFSpecTest_StateResetBetweenDispatches : public UModularTest
{
	GENERATED_BODY()

public:
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFSpecTest_MultipleBeforeEachInOneDescribe : public UModularTest
{
	GENERATED_BODY()

public:
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Default-on so CI exercises the full executor pipeline; UMTFSpecTest_* above only cover in-memory mechanics.
UCLASS()
class USpecPipelineFixture : public UModularSpec
{
	GENERATED_BODY()

public:
	virtual void Define() override;

	// Its share this spec object, so the leak check needs to know the It that requests the skip already ran.
	UPROPERTY(Transient)
	bool bSkipRequestItDispatched = false;
};

UCLASS()
class USpecExample : public UModularSpec
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void Define() override;
};
