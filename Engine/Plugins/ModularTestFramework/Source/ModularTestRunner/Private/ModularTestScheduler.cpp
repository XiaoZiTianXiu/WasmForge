// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestScheduler.h"

#if WITH_MODULAR_TEST_RUNNER

#include "ModularTest.h"
#include "ModularTestConfigRegistry.h"
#include "ModularTestLog.h"
#include "ModularTestSuite.h"
#include "UObject/Package.h"

TArray<FModularTestBucket> FModularTestScheduler::BuildBuckets(const TArray<FString>& FilterPlugins)
{
	return BuildBuckets(FilterPlugins, FModularTestConfigRegistry::Get().AllByParent());
}

TArray<FModularTestBucket> FModularTestScheduler::BuildBuckets(const TArray<FString>& FilterPlugins, const TMap<FString, FModularTestConfig>& Configs)
{
	// Outer for NewObject calls. Test/suite instances are transient (kept alive by
	// TStrongObjectPtr, not by package ownership). If a custom suite ever needs a
	// specific outer, this would need to become a parameter again.
	UObject* Outer = GetTransientPackage();

	// Keyed by "PluginName|SuiteClassName". BucketInsertionOrder tracks
	// first-seen order so the output preserves the caller's plugin ordering.
	TMap<FString, FModularTestBucket> BucketMap;
	TArray<FString> BucketInsertionOrder;

	// When FilterPlugins is provided (e.g. from -TestDependencies topo sort),
	// iterate in that order so bucket insertion order respects dependency ordering.
	TArray<const FModularTestRegistration*> OrderedRegs;
	if (FilterPlugins.Num() > 0)
	{
		for (const FString& PluginName : FilterPlugins)
		{
			if (const FModularTestRegistration* Reg = FModularTestRegistry::Get().FindRegistration(PluginName))
			{
				OrderedRegs.Add(Reg);
			}
		}
	}
	else
	{
		for (const TPair<FString, FModularTestRegistration>& Pair : FModularTestRegistry::Get().GetAllRegistrations())
		{
			OrderedRegs.Add(&Pair.Value);
		}
	}

	for (const FModularTestRegistration* RegPtr : OrderedRegs)
	{
		const FModularTestRegistration& Reg = *RegPtr;

		TArray<TPair<FString, TStrongObjectPtr<UModularTest>>> AllTests;
		for (const FRegisteredTestClass& RegisteredEntry : Reg.TestClasses)
		{
			UClass* TestClass = RegisteredEntry.TestClass.Get();
			if (!TestClass || TestClass->HasAnyClassFlags(CLASS_Abstract))
			{
				continue;
			}

			UModularTest* Prototype = NewObject<UModularTest>(Outer, TestClass);
			TArray<FName> ParamNames = Prototype->GetParameterNames();

			if (ParamNames.IsEmpty())
			{
				Prototype->SetPluginName(Reg.PluginName);
				AllTests.Emplace(RegisteredEntry.TestCompanion, TStrongObjectPtr<UModularTest>(Prototype));
			}
			else
			{
				for (const FName& ParamName : ParamNames)
				{
					UModularTest* Instance = (ParamName == ParamNames[0])
						? Prototype
						: NewObject<UModularTest>(Outer, TestClass);
					Instance->SetPluginName(Reg.PluginName);
					Instance->SetParameterName(ParamName);
					AllTests.Emplace(RegisteredEntry.TestCompanion, TStrongObjectPtr<UModularTest>(Instance));
				}
			}
		}

		for (TPair<FString, TStrongObjectPtr<UModularTest>>& TestEntry : AllTests)
		{
			TStrongObjectPtr<UModularTest>& Test = TestEntry.Value;
			if (!Test.IsValid())
			{
				continue;
			}

			const FString& TestCompanion = TestEntry.Key;

			TSubclassOf<UModularTestSuite> SuiteClass = Test->GetTestSuite();
			if (!SuiteClass)
			{
				SuiteClass = UDefaultModularTestSuite::StaticClass();
			}

			if (SuiteClass->HasAnyClassFlags(CLASS_Abstract))
			{
				UE_LOGF(LogModularTest, Error, "[Scheduler] Test '%ls' names abstract suite class '%ls'; declare and return a concrete subclass. Skipping test.", *Test->GetClass()->GetName(), *SuiteClass->GetName());
				continue;
			}

			const FString SuiteClassName = SuiteClass->GetName();
			const FString Key = FModularTestBucket::MakeKey(Reg.PluginName, TestCompanion, SuiteClassName);

			if (!BucketMap.Contains(Key))
			{
				BucketInsertionOrder.Add(Key);

				FModularTestBucket& NewBucket = BucketMap.Add(Key);
				NewBucket.Suite = TStrongObjectPtr<UModularTestSuite>(
					NewObject<UModularTestSuite>(Outer, SuiteClass));
				NewBucket.PluginName = Reg.PluginName;
				NewBucket.TestCompanion = TestCompanion;

				const FModularTestConfig* Config = Configs.Find(Reg.PluginName);
				const FString Owner = Config && !Config->OwnerPlugin.IsEmpty() ? Config->OwnerPlugin.ToString() : Reg.PluginName;
				NewBucket.Suite->SetTestConfigOwner(Owner);
			}

			FModularTestBucket& Bucket = BucketMap.FindChecked(Key);
			Bucket.Tests.Add(MoveTemp(Test));
		}
	}

	// Preserve deterministic bucket ordering via BucketInsertionOrder
	TArray<FModularTestBucket> Result;
	Result.Reserve(BucketInsertionOrder.Num());
	for (const FString& Key : BucketInsertionOrder)
	{
		if (FModularTestBucket* Bucket = BucketMap.Find(Key))
		{
			Result.Add(MoveTemp(*Bucket));
		}
	}
	return Result;
}

FString FModularTestBucket::MakeKey() const
{
	const FString SuiteClassName = Suite.IsValid() ? Suite->GetClass()->GetName() : TEXT("Default");
	return MakeKey(PluginName, TestCompanion, SuiteClassName);
}

FString FModularTestBucket::MakeKey(const FString& PluginName, const FString& TestCompanion, const FString& SuiteClassName)
{
	return PluginName + TEXT("|") + TestCompanion + TEXT("|") + SuiteClassName;
}

void FModularTestScheduler::RebuildBucket(FModularTestBucket& Bucket)
{
	UObject* Outer = GetTransientPackage();

	if (UClass* SuiteClass = Bucket.Suite.IsValid() ? Bucket.Suite->GetClass() : nullptr)
	{
		const FString Owner = Bucket.Suite->GetTestConfigOwner();
		Bucket.Suite = TStrongObjectPtr<UModularTestSuite>(
			NewObject<UModularTestSuite>(Outer, SuiteClass));
		Bucket.Suite->SetTestConfigOwner(Owner);
	}

	for (TStrongObjectPtr<UModularTest>& TestSlot : Bucket.Tests)
	{
		UModularTest* OldTest = TestSlot.Get();
		if (!OldTest)
		{
			continue;
		}

		UClass* TestClass = OldTest->GetClass();
		FName ParameterName = OldTest->GetParameterName();
		FString PluginName = OldTest->GetPluginName();

		UModularTest* FreshTest = NewObject<UModularTest>(Outer, TestClass);
		FreshTest->SetPluginName(PluginName);
		FreshTest->SetParameterName(ParameterName);

		TestSlot = TStrongObjectPtr<UModularTest>(FreshTest);
	}
}

#endif // WITH_MODULAR_TEST_RUNNER
