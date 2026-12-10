// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularTest.h"
#include "MTFTestContext.h"
#include "ModularSuiteLifecycleTest.generated.h"

enum class EModularSuiteLifecyclePhase : uint8
{
	SuiteSetup,
	SuiteTeardown,
};

/** Synthesized per bucket to surface SetupTestSuite/TeardownTestSuite as first-class FAutomation results.
 *  Dispatched through a dedicated flow, so this class's per-test Setup/RunTest/Teardown phases never run. */
UCLASS()
class UModularSuiteLifecycleTest : public UModularTest
{
	GENERATED_BODY()

public:
	void InitializeLifecycle(EModularSuiteLifecyclePhase InPhase, const FString& InBucketKey, const FString& InTags, EMTFTestContext InRequiredContext);

	EModularSuiteLifecyclePhase GetLifecyclePhase() const;
	const FString& GetBucketKey() const;

	FText GetDisplayName_Implementation() const override;
	FString GetTags_Implementation() const override;
	EMTFTestContext GetRequiredContext_Implementation() const override;

private:
	EModularSuiteLifecyclePhase Phase = EModularSuiteLifecyclePhase::SuiteSetup;
	FString BucketKey;
	FString CachedTags;
	EMTFTestContext CachedRequiredContext = EMTFTestContext::None;
};
