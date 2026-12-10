// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFAcc_SuiteLifecycleFailureFixtures.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MTFAcc_SuiteLifecycleFailureFixtures)

FText UMTFAcc_LifecycleSetupFailSuite::GetDisplayName_Implementation() const
{
	return NSLOCTEXT("MTFAcc", "LifecycleSetupFail", "LifecycleSetupFail");
}

bool UMTFAcc_LifecycleSetupFailSuite::ShouldRunByDefault_Implementation() const
{
	return false;
}

void UMTFAcc_LifecycleSetupFailSuite::SetupTestSuite_Implementation()
{
	AddError(TEXT("Intentional fixture setup failure"));
}

TSubclassOf<UModularTestSuite> UMTFAcc_LifecycleSetupFailVictimTest::GetTestSuite_Implementation() const
{
	return UMTFAcc_LifecycleSetupFailSuite::StaticClass();
}

bool UMTFAcc_LifecycleSetupFailVictimTest::ShouldRunByDefault_Implementation() const
{
	return false;
}

void UMTFAcc_LifecycleSetupFailVictimTest::RunTest_Implementation(UModularTestSuite* Suite)
{
	AddError(TEXT("Victim body must never run when suite setup failed"));
}

FText UMTFAcc_LifecycleTeardownFailSuite::GetDisplayName_Implementation() const
{
	return NSLOCTEXT("MTFAcc", "LifecycleTeardownFail", "LifecycleTeardownFail");
}

bool UMTFAcc_LifecycleTeardownFailSuite::ShouldRunByDefault_Implementation() const
{
	return false;
}

void UMTFAcc_LifecycleTeardownFailSuite::TeardownTestSuite_Implementation()
{
	AddError(TEXT("Intentional fixture teardown failure"));
}

TSubclassOf<UModularTestSuite> UMTFAcc_LifecycleTeardownFailInnocentTest::GetTestSuite_Implementation() const
{
	return UMTFAcc_LifecycleTeardownFailSuite::StaticClass();
}

bool UMTFAcc_LifecycleTeardownFailInnocentTest::ShouldRunByDefault_Implementation() const
{
	return false;
}

void UMTFAcc_LifecycleTeardownFailInnocentTest::RunTest_Implementation(UModularTestSuite* Suite)
{
}

FText UMTFAcc_LifecycleSelfSkipSuite::GetDisplayName_Implementation() const
{
	return NSLOCTEXT("MTFAcc", "LifecycleSelfSkip", "LifecycleSelfSkip");
}

bool UMTFAcc_LifecycleSelfSkipSuite::ShouldRunByDefault_Implementation() const
{
	return false;
}

void UMTFAcc_LifecycleSelfSkipSuite::SetupTestSuite_Implementation()
{
	SetShouldSkipTests(true, TEXT("Fixture precondition gate"));
}

TSubclassOf<UModularTestSuite> UMTFAcc_LifecycleSelfSkipTest::GetTestSuite_Implementation() const
{
	return UMTFAcc_LifecycleSelfSkipSuite::StaticClass();
}

bool UMTFAcc_LifecycleSelfSkipTest::ShouldRunByDefault_Implementation() const
{
	return false;
}

void UMTFAcc_LifecycleSelfSkipTest::RunTest_Implementation(UModularTestSuite* Suite)
{
}

FText UMTFAcc_LifecycleSetupAssertFailSuite::GetDisplayName_Implementation() const
{
	return NSLOCTEXT("MTFAcc", "LifecycleSetupAssertFail", "LifecycleSetupAssertFail");
}

bool UMTFAcc_LifecycleSetupAssertFailSuite::ShouldRunByDefault_Implementation() const
{
	return false;
}

void UMTFAcc_LifecycleSetupAssertFailSuite::SetupTestSuite_Implementation()
{
	TEST_ASSERT_FALSE(TEXT("Intentional fixture setup assertion failure"), true);
}

TSubclassOf<UModularTestSuite> UMTFAcc_LifecycleSetupAssertFailVictimTest::GetTestSuite_Implementation() const
{
	return UMTFAcc_LifecycleSetupAssertFailSuite::StaticClass();
}

bool UMTFAcc_LifecycleSetupAssertFailVictimTest::ShouldRunByDefault_Implementation() const
{
	return false;
}

void UMTFAcc_LifecycleSetupAssertFailVictimTest::RunTest_Implementation(UModularTestSuite* Suite)
{
	AddError(TEXT("Victim body must never run when a setup assertion failed"));
}

FText UMTFAcc_LifecycleTeardownAssertFailSuite::GetDisplayName_Implementation() const
{
	return NSLOCTEXT("MTFAcc", "LifecycleTeardownAssertFail", "LifecycleTeardownAssertFail");
}

bool UMTFAcc_LifecycleTeardownAssertFailSuite::ShouldRunByDefault_Implementation() const
{
	return false;
}

void UMTFAcc_LifecycleTeardownAssertFailSuite::TeardownTestSuite_Implementation()
{
	TEST_ASSERT_FALSE(TEXT("Intentional fixture teardown assertion failure"), true);
}

TSubclassOf<UModularTestSuite> UMTFAcc_LifecycleTeardownAssertFailInnocentTest::GetTestSuite_Implementation() const
{
	return UMTFAcc_LifecycleTeardownAssertFailSuite::StaticClass();
}

bool UMTFAcc_LifecycleTeardownAssertFailInnocentTest::ShouldRunByDefault_Implementation() const
{
	return false;
}

void UMTFAcc_LifecycleTeardownAssertFailInnocentTest::RunTest_Implementation(UModularTestSuite* Suite)
{
}
