// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestAIContext.h"

#if WITH_MODULAR_TEST_RUNNER

#include "ModularTestToolset.h"
#include "ModularTestToolsetTypes.h"
#include "TestItems.h"

namespace
{
	FString DescribeOverridableMethods(const FModularTestFrameworkClassApi& Api)
	{
		TArray<FString> Names;
		for (const FModularTestFrameworkOverridableMethod& Method : Api.OverridableMethods)
		{
			Names.Add(Method.Name);
		}
		return FString::Join(Names, TEXT(", "));
	}

	FString DescribeSiblingNames(const FTestItemBase& Item)
	{
		TArray<FString> Names;
		for (const TSharedPtr<FTestItemBase>& Child : Item.GetChildren())
		{
			Names.Add(Child->GetDisplayName());
		}
		return FString::Join(Names, TEXT(", "));
	}
}

FString ModularTestAIContext::BuildContextForNewSuite(const FPluginItem& Plugin)
{
	const FModularTestFrameworkClassApi SuiteApi = UModularTestToolset::GetModularTestSuiteApi();

	return FString::Printf(
		TEXT("This request targets the Modular Test Framework (MTF). The target plugin is '%s'. ")
		TEXT("It already declares these suites: %s. UModularTestSuite's overridable lifecycle ")
		TEXT("methods are: %s."),
		*Plugin.GetDisplayName(),
		*DescribeSiblingNames(Plugin),
		*DescribeOverridableMethods(SuiteApi));
}

// Class-path context lets EDA target CreateTest correctly even when DisplayName differs from the class name.
FString ModularTestAIContext::BuildContextForNewTest(const FSuiteItem& Suite)
{
	const UClass* SuiteClass = Suite.GetClass();
	const FModularTestFrameworkClassApi SuiteApi = SuiteClass
		? UModularTestToolset::GetTestClassApi(SuiteClass->GetPathName())
		: FModularTestFrameworkClassApi();
	const FString SuiteClassPath = SuiteClass ? SuiteClass->GetPathName() : FString();

	return FString::Printf(
		TEXT("This request targets the Modular Test Framework (MTF). The target suite is '%s' ")
		TEXT("(class: '%s') in plugin '%s'. Use the class value, not the display name, as CreateTest's ")
		TEXT("SuiteClassPathOrName. It already contains these tests: %s. This suite's own overridable ")
		TEXT("methods are: %s."),
		*Suite.GetDisplayName(),
		*SuiteClassPath,
		*Suite.GetPluginName(),
		*DescribeSiblingNames(Suite),
		*DescribeOverridableMethods(SuiteApi));
}

#endif // WITH_MODULAR_TEST_RUNNER
