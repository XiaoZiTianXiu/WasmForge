// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestToolset.h"
#include "ModularTestToolsetTypes.h"
#include "AsyncFunctionResult/AsyncFunctionResultBool.h"
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "ModularTestRunner.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "ModularTest.h"
#include "ModularTestRunnerUITests.h"
#include "ModularTestSuite.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

#if WITH_MODULAR_TEST_RUNNER

namespace
{
	// RefreshTests never unregisters a Python-generated UClass, so a fixed fixture name would collide
	// with its own still-registered class on a rerun in the same editor session; suffix it unique instead.
	FString MakeUniqueFixtureSuffix()
	{
		return FGuid::NewGuid().ToString(EGuidFormats::Digits);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestResolveFullPath,
	"ModularTestFramework.ModularTestToolset.GetTestClassApi.ResolveFullPath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestResolveFullPath::RunTest(const FString& UnusedParameters)
{
	const FModularTestFrameworkClassApi Api =
		UModularTestToolset::GetTestClassApi(UModularTestSuite::StaticClass()->GetPathName());
	TestTrue("Resolved by full path", Api.Class == UModularTestSuite::StaticClass());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestResolveShortName,
	"ModularTestFramework.ModularTestToolset.GetTestClassApi.ResolveShortName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestResolveShortName::RunTest(const FString& UnusedParameters)
{
	const FModularTestFrameworkClassApi Api = UModularTestToolset::GetTestClassApi(TEXT("ModularTestSuite"));
	TestTrue("Resolved by un-prefixed short name", Api.Class == UModularTestSuite::StaticClass());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestResolvePrefixedShortName,
	"ModularTestFramework.ModularTestToolset.GetTestClassApi.ResolvePrefixedShortName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestResolvePrefixedShortName::RunTest(const FString& UnusedParameters)
{
	const FModularTestFrameworkClassApi Api = UModularTestToolset::GetTestClassApi(TEXT("UModularTestSuite"));
	TestTrue("Resolved by U-prefixed short name", Api.Class == UModularTestSuite::StaticClass());
	return true;
}

// The ambiguous-short-name case (two loaded classes sharing a short name) needs a fixture that
// pollutes the global class table for other tests if built as a static test class; not covered here.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestNotFound,
	"ModularTestFramework.ModularTestToolset.GetTestClassApi.NotFound",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestNotFound::RunTest(const FString& UnusedParameters)
{
	FModularTestFrameworkClassApi Api;
	UE::ToolsetRegistry::FToolCallExceptionHandler Handler;

	Handler.CaptureErrorsIn([&Api]()
	{
		Api = UModularTestToolset::GetTestClassApi(TEXT("ThisClassDoesNotExistAnywhere"));
	});

	TestTrue("Raised 'not found'", Handler.GetException().Contains(TEXT("not found")));
	TestNull("No class resolved", Api.Class.Get());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestRejectsNonMTFClass,
	"ModularTestFramework.ModularTestToolset.GetTestClassApi.RejectsNonMTFClass",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestRejectsNonMTFClass::RunTest(const FString& UnusedParameters)
{
	FModularTestFrameworkClassApi Api;
	UE::ToolsetRegistry::FToolCallExceptionHandler Handler;

	Handler.CaptureErrorsIn([&Api]()
	{
		Api = UModularTestToolset::GetTestClassApi(TEXT("Actor"));
	});

	TestTrue("Raised 'not a UModularTest or UModularTestSuite subclass'",
		Handler.GetException().Contains(TEXT("not a UModularTest or UModularTestSuite subclass")));
	TestNull("Non-MTF class rejected", Api.Class.Get());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestCreateTestRejectsBadIdentifier,
	"ModularTestFramework.ModularTestToolset.CreateTest.RejectsBadIdentifier",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestCreateTestRejectsBadIdentifier::RunTest(const FString& UnusedParameters)
{
	FString Path;
	UE::ToolsetRegistry::FToolCallExceptionHandler Handler;

	Handler.CaptureErrorsIn([&Path]()
	{
		Path = UModularTestToolset::CreateTest(TEXT("SomePlugin"), TEXT("ModularTestSuite"), TEXT("Not A Valid Name"), FString());
	});

	TestTrue("Raised 'not a valid identifier'", Handler.GetException().Contains(TEXT("not a valid identifier")));
	TestTrue("Empty path on invalid identifier", Path.IsEmpty());
	return true;
}

// "ModularTest" itself already resolves (it's the base class); reusing it as the new name must be rejected before any write.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestCreateTestRejectsClassNameCollision,
	"ModularTestFramework.ModularTestToolset.CreateTest.RejectsClassNameCollision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestCreateTestRejectsClassNameCollision::RunTest(const FString& UnusedParameters)
{
	FString Path;
	UE::ToolsetRegistry::FToolCallExceptionHandler Handler;

	Handler.CaptureErrorsIn([&Path]()
	{
		Path = UModularTestToolset::CreateTest(TEXT("SomePlugin"), TEXT("ModularTestSuite"), TEXT("ModularTest"), FString());
	});

	TestTrue("Raised 'already resolves'", Handler.GetException().Contains(TEXT("already resolves")));
	TestTrue("Empty path on class-name collision", Path.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestCreateTestRejectsBadDisplayName,
	"ModularTestFramework.ModularTestToolset.CreateTest.RejectsBadDisplayName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestCreateTestRejectsBadDisplayName::RunTest(const FString& UnusedParameters)
{
	const TArray<FString> UnsafeDisplayNames =
	{
		TEXT("Has a \" quote"),
		TEXT("Has a \\ backslash"),
		TEXT("Has a \n newline"),
		TEXT("Has a \r carriage return"),
	};

	for (const FString& UnsafeDisplayName : UnsafeDisplayNames)
	{
		FString Path;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;

		Handler.CaptureErrorsIn([&Path, &UnsafeDisplayName]()
		{
			Path = UModularTestToolset::CreateTest(TEXT("SomePlugin"), TEXT("ModularTestSuite"), TEXT("SomeNewTestName"), UnsafeDisplayName);
		});

		TestTrue("Raised 'must not contain a quote'", Handler.GetException().Contains(TEXT("must not contain a quote")));
		TestTrue("Empty path on unsafe DisplayName", Path.IsEmpty());
	}

	return true;
}

// ModularTestFramework itself is real and always loaded here, but its own descriptor is not bExplicitlyLoaded and does not list itself as a dependency - it fails IsTestCompanionPlugin.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestCreateTestRejectsNonCompanionPlugin,
	"ModularTestFramework.ModularTestToolset.CreateTest.RejectsNonCompanionPlugin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestCreateTestRejectsNonCompanionPlugin::RunTest(const FString& UnusedParameters)
{
	FString Path;
	UE::ToolsetRegistry::FToolCallExceptionHandler Handler;

	Handler.CaptureErrorsIn([&Path]()
	{
		Path = UModularTestToolset::CreateTest(TEXT("ModularTestFramework"), TEXT("ModularTestSuite"), TEXT("SomeNewTestName"), FString());
	});

	TestTrue("Raised 'is not a test companion plugin'", Handler.GetException().Contains(TEXT("is not a test companion plugin")));
	TestTrue("Empty path on non-companion plugin", Path.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestCreateTestRejectsUnknownPlugin,
	"ModularTestFramework.ModularTestToolset.CreateTest.RejectsUnknownPlugin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestCreateTestRejectsUnknownPlugin::RunTest(const FString& UnusedParameters)
{
	FString Path;
	UE::ToolsetRegistry::FToolCallExceptionHandler Handler;

	Handler.CaptureErrorsIn([&Path]()
	{
		Path = UModularTestToolset::CreateTest(TEXT("ThisPluginDoesNotExistAnywhere"), TEXT("ModularTestSuite"), TEXT("SomeNewTestName"), FString());
	});

	TestTrue("Raised 'not found'", Handler.GetException().Contains(TEXT("not found")));
	TestTrue("Empty path on unknown plugin", Path.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestCreateTestUnknownSuite,
	"ModularTestFramework.ModularTestToolset.CreateTest.UnknownSuite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestCreateTestUnknownSuite::RunTest(const FString& UnusedParameters)
{
	FString Path;
	UE::ToolsetRegistry::FToolCallExceptionHandler Handler;

	// A real companion plugin name isolates this to the suite-lookup failure; "SomePlugin" would also raise a textually-similar "not found" error.
	Handler.CaptureErrorsIn([&Path]()
	{
		Path = UModularTestToolset::CreateTest(TEXT("ModularTestRunnerUITests"), TEXT("ThisSuiteDoesNotExist"), TEXT("SomeNewTestName"), FString());
	});

	TestTrue("Raised 'not found'", Handler.GetException().Contains(TEXT("not found")));
	TestTrue("Empty path on unknown suite", Path.IsEmpty());
	return true;
}

// Targets ModularTestRunnerUITests itself (this plugin) as the companion - already a real, loaded TestConfig companion, so no disposable fixture plugin is needed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestCreateTestWritesResolvableTest,
	"ModularTestFramework.ModularTestToolset.CreateTest.WritesResolvableTest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestCreateTestWritesResolvableTest::RunTest(const FString& UnusedParameters)
{
	const FString NewTestClassName = FString::Printf(TEXT("ModularTestToolsetCreateTestFixtureTest_%s"), *MakeUniqueFixtureSuffix());
	const FString DisplayName = TEXT("Create Test Fixture");
	const FString CompanionPluginName = TEXT("ModularTestRunnerUITests");
	// A non-base suite so the assertion below can't pass on a hardcoded-base-class bug.
	const FString SuiteClassName = UModularTestRunnerUISuite::StaticClass()->GetPathName();

	// CreateTest calls RefreshTests internally, re-registering this plugin's tests with the Automation Controller as a real, process-global side effect.
	const FString Path = UModularTestToolset::CreateTest(CompanionPluginName, SuiteClassName, NewTestClassName, DisplayName);

	ON_SCOPE_EXIT
	{
		if (!Path.IsEmpty())
		{
			IFileManager::Get().Delete(*Path);
		}
	};

	TestTrue("Returned a non-empty path", !Path.IsEmpty());
	TestTrue("File exists on disk", FPaths::FileExists(Path));

	FString FileContents;
	TestTrue("File was readable", FFileHelper::LoadFileToString(FileContents, *Path));
	TestTrue("File declares the new class", FileContents.Contains(NewTestClassName));
	TestTrue("File's get_test_suite returns the requested suite", FileContents.Contains(FString::Printf(TEXT("return unreal.load_class(None, \"%s\")"), *UModularTestRunnerUISuite::StaticClass()->GetPathName())));
	TestTrue("File's get_display_name returns the requested display name", FileContents.Contains(FString::Printf(TEXT("return \"%s\""), *DisplayName)));

	const FModularTestFrameworkClassApi Api = UModularTestToolset::GetTestClassApi(NewTestClassName);
	TestTrue("New class became resolvable after RefreshTests", Api.Class != nullptr);

	return true;
}

// Python-generated suites are never reachable as unreal.<Name> (PyWrapperTypeRegistry early-outs for classes
// already in PythonWrappedClasses), unlike WritesResolvableTest's native ModularTestSuite; this exercises the
// load_class path against a real Python-generated suite instead.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestCreateTestThenReferencesGeneratedSuite,
	"ModularTestFramework.ModularTestToolset.CreateTest.ThenReferencesGeneratedSuite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestCreateTestThenReferencesGeneratedSuite::RunTest(const FString& UnusedParameters)
{
	const FString UniqueSuffix = MakeUniqueFixtureSuffix();
	const FString NewSuiteClassName = FString::Printf(TEXT("ModularTestToolsetCreateTestReferencesSuiteFixtureSuite_%s"), *UniqueSuffix);
	const FString NewTestClassName = FString::Printf(TEXT("ModularTestToolsetCreateTestReferencesSuiteFixtureTest_%s"), *UniqueSuffix);
	const FString CompanionPluginName = TEXT("ModularTestRunnerUITests");

	const FString SuitePath = UModularTestToolset::CreateTestSuite(CompanionPluginName, NewSuiteClassName, FString());

	ON_SCOPE_EXIT
	{
		if (!SuitePath.IsEmpty())
		{
			IFileManager::Get().Delete(*SuitePath);
		}
	};

	TestTrue("Suite fixture returned a non-empty path", !SuitePath.IsEmpty());

	const FModularTestFrameworkClassApi SuiteApi = UModularTestToolset::GetTestClassApi(NewSuiteClassName);
	TestTrue("Generated suite became resolvable after RefreshTests", SuiteApi.Class != nullptr);

	const FString TestPath = UModularTestToolset::CreateTest(CompanionPluginName, NewSuiteClassName, NewTestClassName, FString());

	ON_SCOPE_EXIT
	{
		if (!TestPath.IsEmpty())
		{
			IFileManager::Get().Delete(*TestPath);
		}
	};

	TestTrue("Test fixture returned a non-empty path", !TestPath.IsEmpty());

	FString FileContents;
	TestTrue("Test fixture file was readable", FFileHelper::LoadFileToString(FileContents, *TestPath));
	TestTrue("get_test_suite uses load_class, not the unreachable unreal.<Name> form", FileContents.Contains(TEXT("unreal.load_class(None, \"")));

	// CreateTest's own RefreshTests reloads every Python file in the plugin, including the suite fixture written above,
	// so the suite class must be re-resolved here rather than reusing the (now potentially re-instanced) SuiteApi above.
	const FModularTestFrameworkClassApi ResolvedSuiteApi = UModularTestToolset::GetTestClassApi(NewSuiteClassName);
	TestTrue("Generated suite remained resolvable after the new test's own RefreshTests", ResolvedSuiteApi.Class != nullptr);

	if (ResolvedSuiteApi.Class)
	{
		TestTrue("get_test_suite targets the generated suite's full path", FileContents.Contains(ResolvedSuiteApi.Class->GetPathName()));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestCreateTestSuiteRejectsBadIdentifier,
	"ModularTestFramework.ModularTestToolset.CreateTestSuite.RejectsBadIdentifier",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestCreateTestSuiteRejectsBadIdentifier::RunTest(const FString& UnusedParameters)
{
	FString Path;
	UE::ToolsetRegistry::FToolCallExceptionHandler Handler;

	Handler.CaptureErrorsIn([&Path]()
	{
		Path = UModularTestToolset::CreateTestSuite(TEXT("SomePlugin"), TEXT("Not A Valid Name"), FString());
	});

	TestTrue("Raised 'not a valid identifier'", Handler.GetException().Contains(TEXT("not a valid identifier")));
	TestTrue("Empty path on invalid identifier", Path.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestCreateTestSuiteRejectsBadDisplayName,
	"ModularTestFramework.ModularTestToolset.CreateTestSuite.RejectsBadDisplayName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestCreateTestSuiteRejectsBadDisplayName::RunTest(const FString& UnusedParameters)
{
	const TArray<FString> UnsafeDisplayNames =
	{
		TEXT("Has a \" quote"),
		TEXT("Has a \\ backslash"),
		TEXT("Has a \n newline"),
		TEXT("Has a \r carriage return"),
	};

	for (const FString& UnsafeDisplayName : UnsafeDisplayNames)
	{
		FString Path;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;

		Handler.CaptureErrorsIn([&Path, &UnsafeDisplayName]()
		{
			Path = UModularTestToolset::CreateTestSuite(TEXT("SomePlugin"), TEXT("SomeNewSuiteName"), UnsafeDisplayName);
		});

		TestTrue(FString::Printf(TEXT("Raised 'must not contain a quote' for %s"), *UnsafeDisplayName), Handler.GetException().Contains(TEXT("must not contain a quote")));
		TestTrue(FString::Printf(TEXT("Empty path on unsafe DisplayName for %s"), *UnsafeDisplayName), Path.IsEmpty());
	}

	return true;
}

// "ModularTestSuite" itself already resolves (it's the base class); reusing it as the new name must be rejected before any write.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestCreateTestSuiteRejectsClassNameCollision,
	"ModularTestFramework.ModularTestToolset.CreateTestSuite.RejectsClassNameCollision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestCreateTestSuiteRejectsClassNameCollision::RunTest(const FString& UnusedParameters)
{
	FString Path;
	UE::ToolsetRegistry::FToolCallExceptionHandler Handler;

	Handler.CaptureErrorsIn([&Path]()
	{
		Path = UModularTestToolset::CreateTestSuite(TEXT("SomePlugin"), TEXT("ModularTestSuite"), FString());
	});

	TestTrue("Raised 'already resolves'", Handler.GetException().Contains(TEXT("already resolves")));
	TestTrue("Empty path on class-name collision", Path.IsEmpty());
	return true;
}

// ModularTestFramework itself is real and always loaded here, but its own descriptor is not bExplicitlyLoaded and does not list itself as a dependency - it fails IsTestCompanionPlugin.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestCreateTestSuiteRejectsNonCompanionPlugin,
	"ModularTestFramework.ModularTestToolset.CreateTestSuite.RejectsNonCompanionPlugin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestCreateTestSuiteRejectsNonCompanionPlugin::RunTest(const FString& UnusedParameters)
{
	FString Path;
	UE::ToolsetRegistry::FToolCallExceptionHandler Handler;

	Handler.CaptureErrorsIn([&Path]()
	{
		Path = UModularTestToolset::CreateTestSuite(TEXT("ModularTestFramework"), TEXT("SomeNewSuiteName"), FString());
	});

	TestTrue("Raised 'is not a test companion plugin'", Handler.GetException().Contains(TEXT("is not a test companion plugin")));
	TestTrue("Empty path on non-companion plugin", Path.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestCreateTestSuiteRejectsUnknownPlugin,
	"ModularTestFramework.ModularTestToolset.CreateTestSuite.RejectsUnknownPlugin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestCreateTestSuiteRejectsUnknownPlugin::RunTest(const FString& UnusedParameters)
{
	FString Path;
	UE::ToolsetRegistry::FToolCallExceptionHandler Handler;

	Handler.CaptureErrorsIn([&Path]()
	{
		Path = UModularTestToolset::CreateTestSuite(TEXT("ThisPluginDoesNotExistForSuites"), TEXT("SomeNewSuiteName"), FString());
	});

	TestTrue("Raised 'not found'", Handler.GetException().Contains(TEXT("not found")));
	TestTrue("Empty path on unknown plugin", Path.IsEmpty());
	return true;
}

// Targets ModularTestRunnerUITests itself (this plugin) as the companion - already a real, loaded TestConfig companion, so no disposable fixture plugin is needed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestCreateTestSuiteWritesResolvableSuite,
	"ModularTestFramework.ModularTestToolset.CreateTestSuite.WritesResolvableSuite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestCreateTestSuiteWritesResolvableSuite::RunTest(const FString& UnusedParameters)
{
	const FString NewSuiteClassName = FString::Printf(TEXT("ModularTestToolsetCreateTestSuiteFixtureSuite_%s"), *MakeUniqueFixtureSuffix());
	const FString DisplayName = TEXT("Create Test Suite Fixture");
	const FString CompanionPluginName = TEXT("ModularTestRunnerUITests");

	// CreateTestSuite calls RefreshTests internally, re-registering this plugin's tests with the Automation Controller as a real, process-global side effect.
	const FString Path = UModularTestToolset::CreateTestSuite(CompanionPluginName, NewSuiteClassName, DisplayName);

	ON_SCOPE_EXIT
	{
		if (!Path.IsEmpty())
		{
			IFileManager::Get().Delete(*Path);
		}
	};

	TestTrue("Returned a non-empty path", !Path.IsEmpty());
	TestTrue("File exists on disk", FPaths::FileExists(Path));

	FString FileContents;
	TestTrue("File was readable", FFileHelper::LoadFileToString(FileContents, *Path));
	TestTrue("File declares the new class", FileContents.Contains(NewSuiteClassName));
	TestTrue("File's get_display_name returns the requested display name", FileContents.Contains(FString::Printf(TEXT("return \"%s\""), *DisplayName)));

	const FModularTestFrameworkClassApi Api = UModularTestToolset::GetTestClassApi(NewSuiteClassName);
	TestTrue("New class became resolvable after RefreshTests", Api.Class != nullptr);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestListPluginsFilterMatchesCompanion,
	"ModularTestFramework.ModularTestToolset.ListPlugins.FilterMatchesCompanionName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestListPluginsFilterMatchesCompanion::RunTest(const FString& UnusedParameters)
{
	const TArray<FModularTestFrameworkPluginInfo> AllPlugins = UModularTestToolset::ListPlugins();

	// Needs a companion the owner's name lacks, or an owner-only filter would pass this too.
	FString CompanionName;
	FString DeclaringOwnerName;

	for (const FModularTestFrameworkPluginInfo& Info : AllPlugins)
	{
		for (const FString& Candidate : Info.TestCompanionNames)
		{
			if (!Info.OwningPluginName.Contains(Candidate, ESearchCase::IgnoreCase))
			{
				CompanionName = Candidate;
				DeclaringOwnerName = Info.OwningPluginName;
				break;
			}
		}

		if (!CompanionName.IsEmpty())
		{
			break;
		}
	}

	if (!TestFalse("A companion the owner's name does not contain is present to filter on", CompanionName.IsEmpty()))
	{
		return false;
	}

	const TArray<FModularTestFrameworkPluginInfo> Filtered = UModularTestToolset::ListPlugins(CompanionName);

	const bool bDeclaringOwnerKept = Filtered.ContainsByPredicate(
		[&DeclaringOwnerName](const FModularTestFrameworkPluginInfo& Info)
		{
			return Info.OwningPluginName == DeclaringOwnerName;
		});

	TestTrue("Filtering by a companion name keeps the owner that declares it", bDeclaringOwnerKept);

	// Widening the filter to match everything would also satisfy the assertion above.
	bool bEveryEntryMatchesFilter = true;
	for (const FModularTestFrameworkPluginInfo& Info : Filtered)
	{
		const bool bOwnerMatches = Info.OwningPluginName.Contains(CompanionName, ESearchCase::IgnoreCase);
		const bool bCompanionMatches = Info.TestCompanionNames.ContainsByPredicate(
			[&CompanionName](const FString& Candidate)
			{
				return Candidate.Contains(CompanionName, ESearchCase::IgnoreCase);
			});

		if (!bOwnerMatches && !bCompanionMatches)
		{
			bEveryEntryMatchesFilter = false;
			break;
		}
	}

	TestTrue("Filtering still drops entries matching neither owner nor companion", bEveryEntryMatchesFilter);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestToolsetTestRefreshCompletesWhenSuperseded,
	"ModularTestFramework.ModularTestToolset.RefreshTests.CompletesWhenDiscoverySuperseded",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestToolsetTestRefreshCompletesWhenSuperseded::RunTest(const FString& UnusedParameters)
{
	IConsoleVariable* DeferCompletion = IConsoleManager::Get().FindConsoleVariable(TEXT("ModularTest.LocalResolver.DeferCompletion"));
	if (DeferCompletion == nullptr)
	{
		AddError(TEXT("ModularTest.LocalResolver.DeferCompletion is gone, so the in-flight discovery this test needs cannot be staged."));
		return false;
	}

	const bool bPreviousDefer = DeferCompletion->GetBool();
	DeferCompletion->Set(true);
	ON_SCOPE_EXIT{ DeferCompletion->Set(bPreviousDefer); };

	const FString CompanionName = TEXT("ModularTestRunnerUITests");

	TStrongObjectPtr<UAsyncFunctionResultBool> Result(UModularTestToolset::RefreshTests(CompanionName));
	if (!TestFalse("A deferred refresh is still in flight on return", Result->bIsComplete))
	{
		return false;
	}

	// Any other registrar releases this one, which cancels it without user action.
	FModularTestRunParams SupersedingParams;
	SupersedingParams.PluginNames = { FModularTestUnresolvedPluginRef(CompanionName) };
	FModularTestRunner::RegisterWithAutomation(MoveTemp(SupersedingParams));

	for (int32 TickIndex = 0; TickIndex < 16 && !Result->bIsComplete; ++TickIndex)
	{
		FTSTicker::GetCoreTicker().Tick(0.1f);
	}

	TestTrue("A superseded refresh completes rather than leaving the caller pending", Result->bIsComplete);
	TestFalse("A superseded refresh says why instead of reporting success", Result->Error.IsEmpty());

	// The superseding discovery queued its own deferred delivery, so settling it is a matter of ticking.
	for (int32 TickIndex = 0; TickIndex < 32 && FModularTestRunner::IsDiscovering(); ++TickIndex)
	{
		FTSTicker::GetCoreTicker().Tick(0.1f);
	}

	TestFalse("The superseding discovery settles rather than leaking into a later test", FModularTestRunner::IsDiscovering());

	return true;
}

#endif // WITH_MODULAR_TEST_RUNNER
