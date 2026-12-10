// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestToolset.h"

#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"

#if WITH_MODULAR_TEST_RUNNER

#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "E2E/MTFE2ETest.h"
#include "ModularTest.h"
#include "ModularTestDiscovery.h"
#include "ModularTestLiveStatus.h"
#include "ModularTestRunner.h"
#include "ModularTestSuite.h"
#include "MTFPluginMount.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectIterator.h"

namespace
{
	bool WasRunRequestedOnCommandLine()
	{
		FString RunValue;

		return FParse::Value(FCommandLine::Get(), TEXT("ModularTest.Run="), RunValue) || FParse::Param(FCommandLine::Get(), TEXT("ModularTest.RunAll"));
	}

	int32 CountRegisteredEntries()
	{
		TArray<FAutomationTestInfo> TestInfos;
		FAutomationTestFramework::Get().GetValidTestNames(TestInfos);

		int32 Count = 0;
		for (const FAutomationTestInfo& TestInfo : TestInfos)
		{
			if (TestInfo.GetFullTestPath().StartsWith(TEXT("ModularTest.")))
			{
				++Count;
			}
		}

		return Count;
	}

	FModularTestFrameworkClassApi BuildClassApi(UClass* Class)
	{
		FModularTestFrameworkClassApi Result;
		if (!Class)
		{
			return Result;
		}

		Result.Class = Class;

		constexpr EFunctionFlags RequiredFlags = FUNC_BlueprintEvent | FUNC_Native;

		for (TFieldIterator<UFunction> FunctionIterator(Class, EFieldIterationFlags::IncludeSuper); FunctionIterator; ++FunctionIterator)
		{
			const UFunction* Func = *FunctionIterator;
			if ((Func->FunctionFlags & RequiredFlags) != RequiredFlags)
			{
				continue;
			}

			FModularTestFrameworkOverridableMethod Method;
			Method.Name = Func->GetName();
			Method.Description = Func->GetMetaData(TEXT("ToolTip"));

			Method.ReturnType = TEXT("void");
			for (TFieldIterator<FProperty> PropertyIterator(Func); PropertyIterator; ++PropertyIterator)
			{
				if (PropertyIterator->HasAllPropertyFlags(CPF_ReturnParm))
				{
					Method.ReturnType = PropertyIterator->GetCPPType();
					break;
				}
			}

			Result.OverridableMethods.Add(MoveTemp(Method));
		}

		return Result;
	}

	enum class EMTFClassResolution : uint8
	{
		Found,
		NotFound,
		Ambiguous
	};

	// TryFindTypeSlow misses short names carrying the U/A type prefix, so fall back to a stripped-prefix linear scan.
	EMTFClassResolution ResolveMTFClassByName(const FString& ClassPathOrName, UClass*& OutClass, TArray<FString>& OutAmbiguousPaths)
	{
		OutClass = nullptr;
		OutAmbiguousPaths.Reset();

		if (UClass* Found = UClass::TryFindTypeSlow<UClass>(ClassPathOrName))
		{
			OutClass = Found;
			return EMTFClassResolution::Found;
		}

		FString UnprefixedName = ClassPathOrName;
		if (UnprefixedName.Len() > 1 && (UnprefixedName[0] == TEXT('U') || UnprefixedName[0] == TEXT('A')))
		{
			UnprefixedName.RemoveAt(0);
		}

		TArray<UClass*> Matches;
		for (TObjectIterator<UClass> ClassIterator; ClassIterator; ++ClassIterator)
		{
			if (ClassIterator->GetName() == UnprefixedName)
			{
				Matches.Add(*ClassIterator);
			}
		}

		if (Matches.Num() == 1)
		{
			OutClass = Matches[0];
			return EMTFClassResolution::Found;
		}

		if (Matches.Num() > 1)
		{
			for (UClass* Match : Matches)
			{
				OutAmbiguousPaths.Add(Match->GetPathName());
			}
			return EMTFClassResolution::Ambiguous;
		}

		return EMTFClassResolution::NotFound;
	}

	bool IsValidPythonIdentifier(const FString& Name)
	{
		if (Name.IsEmpty() || FChar::IsDigit(Name[0]))
		{
			return false;
		}

		for (const TCHAR Character : Name)
		{
			if (!FChar::IsAlnum(Character) && Character != TEXT('_'))
			{
				return false;
			}
		}

		return true;
	}

	// Guards the double-quoted Python string literal generated for get_display_name().
	bool IsSafeDisplayName(const FString& DisplayName)
	{
		return !DisplayName.Contains(TEXT("\"")) && !DisplayName.Contains(TEXT("\\")) && !DisplayName.Contains(TEXT("\n")) && !DisplayName.Contains(TEXT("\r"));
	}

	// The framework does not couple file names to class names, so only internal consistency matters here.
	FString ToSnakeCase(const FString& PascalCaseName)
	{
		FString Result;

		for (int32 Index = 0; Index < PascalCaseName.Len(); ++Index)
		{
			const TCHAR Character = PascalCaseName[Index];
			const bool bPrecededByLowerOrDigit = Index > 0
				&& (FChar::IsLower(PascalCaseName[Index - 1]) || FChar::IsDigit(PascalCaseName[Index - 1]));

			if (FChar::IsUpper(Character) && bPrecededByLowerOrDigit)
			{
				Result.AppendChar(TEXT('_'));
			}

			Result.AppendChar(FChar::ToLower(Character));
		}

		return Result;
	}

	FString BuildDisplayNameOverrideSnippet(const FString& DisplayName)
	{
		if (DisplayName.IsEmpty())
		{
			return FString();
		}

		return FString::Printf(
			TEXT("\n    @unreal.ufunction(override=True)\n    def get_display_name(self):\n        return \"%s\"\n"),
			*DisplayName);
	}

	// Shared identifier/display-name validation for CreateTest and CreateTestSuite. Raises the
	// appropriate script error and returns false on failure.
	bool ValidateFixtureIdentifierAndDisplayName(const FString& NewClassName, const FString& DisplayName)
	{
		if (!IsValidPythonIdentifier(NewClassName))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' is not a valid identifier."), *NewClassName));
			return false;
		}

		if (!IsSafeDisplayName(DisplayName))
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("DisplayName must not contain a quote, backslash, newline, or carriage return."));
			return false;
		}

		return true;
	}

	// Shared collision/plugin/run-state checks and file-path setup for CreateTest and CreateTestSuite.
	// Raises the appropriate script error and returns false on failure; populates OutFilePath on success.
	bool ResolveFixtureWriteTarget(const FString& TestCompanionPluginName, const FString& NewClassName, FString& OutFilePath)
	{
		// A class of this name must not already resolve anywhere - that would recreate the short-name ambiguity GetTestClassApi exists to reject.
		UClass* ExistingClass = nullptr;
		TArray<FString> AmbiguousPaths;
		if (ResolveMTFClassByName(NewClassName, ExistingClass, AmbiguousPaths) != EMTFClassResolution::NotFound)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' already resolves to an existing class."), *NewClassName));
			return false;
		}

		const FModularTestFrameworkPluginLayout Layout = UModularTestToolset::GetPluginLayout(TestCompanionPluginName);
		if (!Layout.bFound)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Plugin '%s' not found."), *TestCompanionPluginName));
			return false;
		}

		const TSharedPtr<IPlugin> CompanionPlugin = IPluginManager::Get().FindPlugin(TestCompanionPluginName);
		if (!CompanionPlugin.IsValid() || !FModularTestRunner::IsTestCompanionPlugin(*CompanionPlugin))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' is not a test companion plugin."), *TestCompanionPluginName));
			return false;
		}

		// IsRunning() alone goes false before final suite teardown finishes; GetLiveRunStatus().bRunning stays true through that window.
		if (FModularTestRunner::GetLiveRunStatus().bRunning || FModularTestRunner::IsDiscovering())
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("A test run or discovery is already in progress; try again after it completes."));
			return false;
		}

		IFileManager::Get().MakeDirectory(*Layout.PythonTestsDir, /*Tree=*/true);

		const FString FileName = ToSnakeCase(NewClassName) + TEXT(".py");
		OutFilePath = FPaths::Combine(Layout.PythonTestsDir, FileName);
		if (FPaths::FileExists(OutFilePath))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' already exists."), *OutFilePath));
			return false;
		}

		return true;
	}

	// Shared write/refresh/resolve-or-rollback tail for CreateTest and CreateTestSuite.
	FString WriteFixtureAndResolve(const FString& TestCompanionPluginName, const FString& NewClassName, const FString& FilePath, const FString& FileContents)
	{
		if (!FFileHelper::SaveStringToFile(FileContents, *FilePath))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to write '%s'."), *FilePath));
			return FString();
		}

		UModularTestToolset::RefreshTests(TestCompanionPluginName);

		// RefreshTests resolves synchronously today (the default resolver completes inline); a class
		// that isn't resolvable immediately after it is a genuine failure, not a timing gap.
		UClass* ResolvedClass = nullptr;
		TArray<FString> ResolvedAmbiguousPaths;
		if (ResolveMTFClassByName(NewClassName, ResolvedClass, ResolvedAmbiguousPaths) == EMTFClassResolution::Found)
		{
			return FilePath;
		}

		const bool bDeleted = IFileManager::Get().Delete(*FilePath);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("'%s' was written to '%s' but did not become resolvable after RefreshTests.%s"),
			*NewClassName, *FilePath, bDeleted ? TEXT("") : TEXT(" The file could not be deleted.")));
		return FString();
	}

}

TArray<FModularTestFrameworkPluginInfo> UModularTestToolset::ListPlugins(const FString& NameFilter)
{
	TArray<FModularTestFrameworkPluginInfo> Result;

	const TMap<FString, FModularTestConfig> AllConfigs = FModularTestDiscovery::FindAllTestConfigs();
	IPluginManager& PluginManager = IPluginManager::Get();

	const bool bHasFilter = !NameFilter.IsEmpty();

	for (const TPair<FString, FModularTestConfig>& Pair : AllConfigs)
	{
		const FString& OwningName = Pair.Key;
		const FModularTestConfig& Config = Pair.Value;

		FModularTestFrameworkPluginInfo Info;
		Info.OwningPluginName = OwningName;

		for (const FModularTestConfigEntry& ConfigEntry : Config.Entries)
		{
			Info.TestCompanionNames.Add(ConfigEntry.TestPlugin.ToString());
		}

		// Collected before filtering so the filter can match a companion name, not just the owner.
		if (bHasFilter)
		{
			const bool bOwnerMatches = OwningName.Contains(NameFilter, ESearchCase::IgnoreCase);
			const bool bCompanionMatches = Info.TestCompanionNames.ContainsByPredicate(
				[&NameFilter](const FString& CompanionName)
				{
					return CompanionName.Contains(NameFilter, ESearchCase::IgnoreCase);
				});

			if (!bOwnerMatches && !bCompanionMatches)
			{
				continue;
			}
		}

		if (const TSharedPtr<IPlugin> OwningPlugin = PluginManager.FindPlugin(OwningName))
		{
			Info.OwningPluginBaseDir = OwningPlugin->GetBaseDir();
		}

		Result.Add(MoveTemp(Info));
	}

	return Result;
}

FModularTestFrameworkPluginLoadability UModularTestToolset::GetPluginLoadability(const FString& PluginName)
{
	const UE::MTF::FMTFLoadabilityInfo Info = UE::MTF::ComputeLoadabilityTier(PluginName);

	FModularTestFrameworkPluginLoadability Result;
	Result.ReasonText = Info.ReasonText;
	Result.RootPluginName = Info.RootPluginName;

	// Fails closed: a tier added to the framework enum and not mirrored here must not read as mountable.
	Result.Tier = EModularTestFrameworkLoadabilityTier::Unavailable;

	switch (Info.Tier)
	{
	case UE::MTF::EMTFLoadabilityTier::MountNow:
		Result.Tier = EModularTestFrameworkLoadabilityTier::MountNow;
		break;

	case UE::MTF::EMTFLoadabilityTier::RelaunchWithChunk:
		Result.Tier = EModularTestFrameworkLoadabilityTier::RelaunchWithChunk;
		break;

	case UE::MTF::EMTFLoadabilityTier::NeedsProjectBoot:
		Result.Tier = EModularTestFrameworkLoadabilityTier::NeedsProjectBoot;
		break;

	case UE::MTF::EMTFLoadabilityTier::Unavailable:
		Result.Tier = EModularTestFrameworkLoadabilityTier::Unavailable;
		break;
	}

	return Result;
}

FModularTestFrameworkPluginLayout UModularTestToolset::GetPluginLayout(const FString& TestCompanionPluginName)
{
	FModularTestFrameworkPluginLayout Layout;
	Layout.PluginName = TestCompanionPluginName;

	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TestCompanionPluginName);
	if (!Plugin.IsValid())
	{
		return Layout;
	}

	Layout.bFound = true;
	Layout.BaseDir = Plugin->GetBaseDir();
	Layout.UPluginPath = Plugin->GetDescriptorFileName();
	Layout.ContentDir = FPaths::Combine(Layout.BaseDir, TEXT("Content"));
	Layout.PythonTestsDir = FPaths::Combine(Layout.ContentDir, TEXT("Python"), TEXT("Tests"));
	Layout.VerseTestsDir = FPaths::Combine(Layout.ContentDir, TEXT("Tests"));

	return Layout;
}

UAsyncFunctionResultBool* UModularTestToolset::RefreshTests(const FString& TestCompanionPluginName)
{
	using namespace UE::AsyncFunctionResult;

	// RegisterWithAutomation releases the prior registration, so refreshing mid-run abandons that run.
	if (FModularTestRunner::GetLiveRunStatus().bRunning || FModularTestRunner::IsDiscovering())
	{
		return MakeErrorResult<UAsyncFunctionResultBool>(TEXT("A test run or discovery is already in progress; try again after it completes."));
	}

	FModularTestRunParams RunParams;

	// Without this a cancelled or superseded discovery drops OnComplete, leaving this result pending forever.
	RunParams.bCompletesOnCancel = true;

	if (TestCompanionPluginName.IsEmpty())
	{
		RunParams.bRunAll = true;
	}
	else
	{
		RunParams.PluginNames = { FModularTestUnresolvedPluginRef(TestCompanionPluginName) };
	}

	UAsyncFunctionResultBool* Result = NewObject<UAsyncFunctionResultBool>();
	FModularTestRunner::RegisterWithAutomation(MoveTemp(RunParams),
		[StrongResult = TStrongObjectPtr<UAsyncFunctionResultBool>(Result)](TArray<FString> RegisteredParents)
		{
			// The resolvers' reason maps are reset by whichever registration superseded this one, so naming a
			// reason here would sometimes name another run's.
			if (RegisteredParents.IsEmpty())
			{
				StrongResult->SetError(TEXT("No test companions were registered: the refresh matched nothing, or was cancelled or superseded."));
				return;
			}

			StrongResult->SetValue(true);
		});

	return Result;
}

FModularTestFrameworkClassApi UModularTestToolset::GetModularTestSuiteApi()
{
	return BuildClassApi(UModularTestSuite::StaticClass());
}

FModularTestFrameworkClassApi UModularTestToolset::GetModularTestApi()
{
	return BuildClassApi(UModularTest::StaticClass());
}

FModularTestFrameworkClassApi UModularTestToolset::GetE2ETestApi()
{
	return BuildClassApi(UMTFE2ETest::StaticClass());
}

FModularTestFrameworkClassApi UModularTestToolset::GetTestClassApi(const FString& ClassPathOrName)
{
	UClass* Class = nullptr;
	TArray<FString> AmbiguousPaths;
	const EMTFClassResolution Resolution = ResolveMTFClassByName(ClassPathOrName, Class, AmbiguousPaths);

	if (Resolution == EMTFClassResolution::NotFound)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Class '%s' not found."), *ClassPathOrName));
		return {};
	}

	if (Resolution == EMTFClassResolution::Ambiguous)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' is ambiguous; matches: %s"), *ClassPathOrName, *FString::Join(AmbiguousPaths, TEXT(", "))));
		return {};
	}

	if (!Class->IsChildOf(UModularTest::StaticClass()) && !Class->IsChildOf(UModularTestSuite::StaticClass()))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' is not a UModularTest or UModularTestSuite subclass."), *ClassPathOrName));
		return {};
	}

	return BuildClassApi(Class);
}

FString UModularTestToolset::CreateTest(const FString& TestCompanionPluginName, const FString& SuiteClassPathOrName, const FString& NewTestClassName, const FString& DisplayName)
{
	if (!ValidateFixtureIdentifierAndDisplayName(NewTestClassName, DisplayName))
	{
		return FString();
	}

	const FModularTestFrameworkClassApi SuiteApi = GetTestClassApi(SuiteClassPathOrName);
	if (!SuiteApi.Class || !SuiteApi.Class->IsChildOf(UModularTestSuite::StaticClass()))
	{
		// GetTestClassApi already raised a "not found"/"not a subclass" error.
		return FString();
	}

	FString FilePath;
	if (!ResolveFixtureWriteTarget(TestCompanionPluginName, NewTestClassName, FilePath))
	{
		return FString();
	}

	const FString FileContents = FString::Printf(
		TEXT("# Copyright Epic Games, Inc. All Rights Reserved.\n\n")
		TEXT("import unreal\n\n")
		TEXT("@unreal.uclass()\n")
		TEXT("class %s(unreal.ModularTest):\n")
		TEXT("    @unreal.ufunction(override=True)\n")
		TEXT("    def get_test_suite(self):\n")
		TEXT("        return unreal.load_class(None, \"%s\")\n")
		TEXT("%s")
		TEXT("\n    @unreal.ufunction(override=True)\n")
		TEXT("    def run_test(self, suite):\n")
		TEXT("        pass  # TODO\n"),
		*NewTestClassName,
		*SuiteApi.Class->GetPathName(),
		*BuildDisplayNameOverrideSnippet(DisplayName));

	return WriteFixtureAndResolve(TestCompanionPluginName, NewTestClassName, FilePath, FileContents);
}

FString UModularTestToolset::CreateTestSuite(const FString& TestCompanionPluginName, const FString& NewSuiteClassName, const FString& DisplayName)
{
	if (!ValidateFixtureIdentifierAndDisplayName(NewSuiteClassName, DisplayName))
	{
		return FString();
	}

	FString FilePath;
	if (!ResolveFixtureWriteTarget(TestCompanionPluginName, NewSuiteClassName, FilePath))
	{
		return FString();
	}

	const FString FileContents = FString::Printf(
		TEXT("# Copyright Epic Games, Inc. All Rights Reserved.\n\n")
		TEXT("import unreal\n\n")
		TEXT("@unreal.uclass()\n")
		TEXT("class %s(unreal.ModularTestSuite):\n")
		TEXT("%s")
		TEXT("    pass  # TODO\n"),
		*NewSuiteClassName,
		*BuildDisplayNameOverrideSnippet(DisplayName));

	return WriteFixtureAndResolve(TestCompanionPluginName, NewSuiteClassName, FilePath, FileContents);
}

FModularTestFrameworkRunState UModularTestToolset::GetRunState()
{
	const FModularTestLiveStatus LiveStatus = FModularTestRunner::GetLiveRunStatus();
	const double NowSeconds = FPlatformTime::Seconds();

	FModularTestFrameworkRunState State;
	State.bRunRequestedOnCommandLine = WasRunRequestedOnCommandLine();
	State.RegisteredEntries = CountRegisteredEntries();

	State.bRunning = LiveStatus.bRunning;
	State.CompletedTests = LiveStatus.CompletedTests;
	State.ReportedOutcomes = LiveStatus.ReportedOutcomes;
	State.TotalTests = LiveStatus.TotalTests;
	State.CompletedPasses = LiveStatus.CompletedPasses;

	State.CurrentTestPath = LiveStatus.CurrentTestPath;
	State.PhaseDisplayName = LiveStatus.PhaseDisplayName;
	State.SuiteDisplayName = LiveStatus.SuiteDisplayName;
	State.DetailText = LiveStatus.DetailText;

	// Absolute platform seconds are meaningless to another process. The status is served from a short
	// cache, so a start stamp can briefly postdate the sample.
	State.PhaseElapsedSeconds = LiveStatus.PhaseStartSeconds > 0.0 ? FMath::Max(0.0, NowSeconds - LiveStatus.PhaseStartSeconds) : 0.0;
	State.PhaseBudgetSeconds = LiveStatus.PhaseBudgetSeconds;

	// The run start stamp is never cleared, so an ungated elapsed would keep climbing after the run ends.
	State.RunElapsedSeconds = LiveStatus.bRunning && LiveStatus.RunStartSeconds > 0.0 ? FMath::Max(0.0, NowSeconds - LiveStatus.RunStartSeconds) : 0.0;

	return State;
}

#else

TArray<FModularTestFrameworkPluginInfo> UModularTestToolset::ListPlugins(const FString&) { return {}; }
FModularTestFrameworkPluginLayout UModularTestToolset::GetPluginLayout(const FString&) { return {}; }

FModularTestFrameworkPluginLoadability UModularTestToolset::GetPluginLoadability(const FString&)
{
	FModularTestFrameworkPluginLoadability Result;
	Result.Tier = EModularTestFrameworkLoadabilityTier::Unavailable;
	Result.ReasonText = TEXT("cannot be mounted because the Modular Test Runner is not compiled into this build.");

	return Result;
}

// Errored rather than default-constructed: an awaitable that never completes would hang its caller.
UAsyncFunctionResultBool* UModularTestToolset::RefreshTests(const FString&)
{
	using namespace UE::AsyncFunctionResult;

	return MakeErrorResult<UAsyncFunctionResultBool>(TEXT("The Modular Test Runner is not compiled into this build."));
}

FModularTestFrameworkClassApi UModularTestToolset::GetModularTestSuiteApi() { return {}; }
FModularTestFrameworkClassApi UModularTestToolset::GetModularTestApi() { return {}; }
FModularTestFrameworkClassApi UModularTestToolset::GetE2ETestApi() { return {}; }
FModularTestFrameworkClassApi UModularTestToolset::GetTestClassApi(const FString&) { return {}; }
FString UModularTestToolset::CreateTest(const FString&, const FString&, const FString&, const FString&) { return FString(); }
FString UModularTestToolset::CreateTestSuite(const FString&, const FString&, const FString&) { return FString(); }
FModularTestFrameworkRunState UModularTestToolset::GetRunState() { return {}; }

#endif // WITH_MODULAR_TEST_RUNNER

bool UModularTestToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}
