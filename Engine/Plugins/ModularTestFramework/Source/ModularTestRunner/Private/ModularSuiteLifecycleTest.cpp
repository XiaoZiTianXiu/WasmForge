// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularSuiteLifecycleTest.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ModularSuiteLifecycleTest)

void UModularSuiteLifecycleTest::InitializeLifecycle(EModularSuiteLifecyclePhase InPhase, const FString& InBucketKey, const FString& InTags, EMTFTestContext InRequiredContext)
{
	Phase = InPhase;
	BucketKey = InBucketKey;
	CachedTags = InTags;
	CachedRequiredContext = InRequiredContext;
}

EModularSuiteLifecyclePhase UModularSuiteLifecycleTest::GetLifecyclePhase() const
{
	return Phase;
}

const FString& UModularSuiteLifecycleTest::GetBucketKey() const
{
	return BucketKey;
}

FText UModularSuiteLifecycleTest::GetDisplayName_Implementation() const
{
	return Phase == EModularSuiteLifecyclePhase::SuiteSetup ? NSLOCTEXT("ModularTest", "SuiteSetup", "SuiteSetup") : NSLOCTEXT("ModularTest", "SuiteTeardown", "SuiteTeardown");
}

FString UModularSuiteLifecycleTest::GetTags_Implementation() const
{
	return CachedTags;
}

EMTFTestContext UModularSuiteLifecycleTest::GetRequiredContext_Implementation() const
{
	return CachedRequiredContext;
}
