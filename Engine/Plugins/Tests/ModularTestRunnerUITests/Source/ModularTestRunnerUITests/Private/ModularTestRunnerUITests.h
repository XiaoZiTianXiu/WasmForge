// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "E2E/ModularTestE2ESuite.h"
#include "ModularSpec.h"
#include "ModularTest.h"
#include "ModularTestSuite.h"
#include "ModularTestRunnerUITests.generated.h"

UCLASS()
class UModularTestRunnerUISuite : public UEditorTestSuite
{
	GENERATED_BODY()
};

UCLASS()
class UModularTestRunnerUISmokeTest : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS(Abstract)
class UModularTestRunnerUITaggedSmoke : public UModularTest
{
	GENERATED_BODY()

public:
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS(Abstract)
class UModularTestRunnerUITaggedSlow : public UModularTest
{
	GENERATED_BODY()

public:
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS(Abstract)
class UModularTestRunnerUITaggedSmokeFast : public UModularTest
{
	GENERATED_BODY()

public:
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UModularTestRunnerUIClassificationSpec : public UModularSpec
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void Define() override;
};

UCLASS()
class UModularTestRunnerUIStateSpec : public UModularSpec
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void Define() override;
};

UCLASS()
class UModularTestRunnerUIFilterSpec : public UModularSpec
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void Define() override;
};

UCLASS()
class UModularTestRunnerUICheckSpec : public UModularSpec
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void Define() override;
};

// Abstract keeps this fixture out of test discovery; the count specs read it only as a CDO for a suite the InProcess backend cannot run.
UCLASS(Abstract)
class UModularTestRunnerUICountMultiProcessOnlySuite : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
};

// Abstract keeps these opt-out fixtures out of test discovery; the specs read them only as CDOs.
UCLASS(Abstract)
class UModularTestRunnerUIOptOutTest : public UModularTest
{
	GENERATED_BODY()

public:
	virtual bool ShouldRunByDefault_Implementation() const override;
};

UCLASS(Abstract)
class UModularTestRunnerUIOptOutSuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	virtual bool ShouldRunByDefault_Implementation() const override;
};

UCLASS()
class UModularTestRunnerUIRoutingSpec : public UModularSpec
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void Define() override;
};

UCLASS()
class UModularTestRunnerUIRunSpec : public UModularSpec
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void Define() override;
};

UCLASS()
class UModularTestRunnerUILiveSpec : public UModularSpec
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void Define() override;
};

UCLASS()
class UModularTestRunnerUILiveStatusSpec : public UModularSpec
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void Define() override;
};
