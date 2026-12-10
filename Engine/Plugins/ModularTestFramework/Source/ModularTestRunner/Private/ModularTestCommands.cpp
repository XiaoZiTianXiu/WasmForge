// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// Console commands and command-line bootstrap for the Modular Test Framework.
//
// Run tests. The host mode is whatever the test under test requires:
//   (no -game)         editor host - the default; loads /Engine/Maps/Entry (InProcess PIE requires the editor)
//   -game              game host - only for tests that need the project's GameMode, default map, or boot flow
//   -run=ModularTest   commandlet host - tests that need IsRunningCommandlet() == true
//                      (e.g. Editor modules that must handle commandlet startup safely)
//
//   UnrealEditor-Cmd.exe <Project>.uproject -ModularTest.Run=<Plugin> [options]
//   UnrealEditor-Cmd.exe <Project>.uproject -game -ModularTest.Run=<Plugin> [options]
//   UnrealEditor-Cmd.exe <Project>.uproject -run=ModularTest -ModularTest.Run=<Plugin> [options]
//
// Run flags:
//   -ModularTest.Run=<Plugin>               Run one plugin's tests via FAutomation
//   -ModularTest.Run=<A>+<B>                Run multiple plugins
//   -ModularTest.RunAll                     Run all discovered tests
//
// Mount only (register for Session Frontend without running):
//   -ModularTest.Mount=<Plugin>             Mount and register one plugin
//   -ModularTest.MountAll                   Mount and register all
//
// Unmount (console command; unregister a parent's tests and unmount companions no remaining parent needs):
//   ModularTest.Unmount <P1> [P2 ...]       Unregister the listed parents and drop unneeded companions
//
// Debug:
//   -ModularTest.ListLoadedTests            Log every registered path after Mount/Run finishes
//   -ModularTest.ListTestOrder              Log the resolved dispatch order and skip execution (exits under -Unattended)
//                                           (Spec inner paths flagged inline)
//
// Options:
//   -ModularTest.TestDependencies           Run dependency plugins first, skip target if dep fails
//   -ModularTest.Filter=<sub>               Only run tests whose name contains <sub>
//   -TagFilter="<expr>"                     Epic-standard tag filter (e.g. "[Smoke] AND NOT [Slow]")
//                                           Read from CVar Automation.TestTagGlobalFilter
//   -ModularTest.RunCount=<N>               Run the same set N times in the same process
//
// Rendering modes (pick one; tests behave differently per mode):
//   -RenderOffScreen                        Headless with GPU (recommended - supports all tests)
//   -NullRHI                                No GPU (fastest, but rendering tests will skip/fail)
//   (neither)                               Windowed with GPU
//
// Examples:
//   UnrealEditor-Cmd.exe <Project>.uproject -ModularTest.RunAll -RenderOffScreen -NoSound -Unattended -log
//   UnrealEditor-Cmd.exe <Project>.uproject -ModularTest.Run=MyPlugin+OtherPlugin -ModularTest.TestDependencies -log

#include "Modules/ModuleManager.h"

#if WITH_MODULAR_TEST_RUNNER

#include "ModularTestRunner.h"
#include "LocalModularTestResolver.h"
#include "ModularTestConfigRegistry.h"
#include "ModularTestDiscovery.h"
#include "ModularTestLog.h"
#include "ModularTestRegistry.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Engine/Engine.h"
#include "Misc/CoreDelegates.h"
#include "HAL/PlatformTime.h"
#include "ModularTest.h"
#include "E2E/MTFE2EWarmPool.h"
#include "Templates/SharedPointer.h"

static FTSTicker::FDelegateHandle GBootstrapTickerHandle;

static constexpr const TCHAR* CmdRunAll = TEXT("ModularTest.RunAll");
static constexpr const TCHAR* CmdRun = TEXT("ModularTest.Run");
static constexpr const TCHAR* CmdRunValueParam = TEXT("ModularTest.Run=");

static bool IsModularTestRunRequested()
{
	FString Unused;
	return FParse::Param(FCommandLine::Get(), CmdRunAll)
		|| FParse::Value(FCommandLine::Get(), CmdRunValueParam, Unused)
		// E2E workers spawn with -MTF.E2EWorker= but no -ModularTest.Run flags; they still need the same plugin filter the controller gets.
		|| FParse::Value(FCommandLine::Get(), TEXT("MTF.E2EWorker="), Unused);
}

static void LogRunRequestedAtStartup()
{
	FString RunValue;
	const bool bRun = FParse::Value(FCommandLine::Get(), CmdRunValueParam, RunValue);
	const bool bRunAll = FParse::Param(FCommandLine::Get(), CmdRunAll);

	if (!bRun && !bRunAll)
	{
		return;
	}

	UE_LOGF(LogModularTest, Display, "[ModularTestRunner] Run requested: %ls - runner starts after engine init.", bRunAll ? TEXT("RunAll") : *RunValue);
}

struct FParsedRunOptions
{
	FString TestNameFilter;
};

static FParsedRunOptions ParseRunParams(FModularTestRunParams& Params, const TArray<FString>& Args)
{
	FParsedRunOptions Options;

	for (const FString& Arg : Args)
	{
		if (Arg == TEXT("-ModularTest.TestDependencies"))
		{
			Params.bTestDependencies = true;
		}
		else if (Arg == TEXT("-ModularTest.ListTestOrder"))
		{
			Params.bListTestOrder = true;
		}
		else if (Arg.StartsWith(TEXT("-ModularTest.Filter=")))
		{
			FString Key, Value;
			Arg.Split(TEXT("="), &Key, &Value);
			Options.TestNameFilter = Value;
		}
		else if (Arg.StartsWith(TEXT("-ModularTest.RunCount=")))
		{
			FString Key, Value;
			Arg.Split(TEXT("="), &Key, &Value);
			Params.RunCount = FMath::Max(1, FCString::Atoi(*Value));
		}
		else if (Arg.StartsWith(TEXT("-")))
		{
			UE_LOGF(LogModularTest, Warning, "[ModularTestRunner] Unknown flag '%ls' - ignoring", *Arg);
		}
		else
		{
			Params.PluginNames.Add(FModularTestUnresolvedPluginRef(Arg));
		}
	}

	return Options;
}

// A mount has no dispatch order to report and still has to register, so listing would leave it doing neither.
static void DropListTestOrderForMount(FModularTestRunParams& Params)
{
	if (!Params.bListTestOrder)
	{
		return;
	}

	UE_LOGF(LogModularTest, Warning, "[ModularTestRunner] -ModularTest.ListTestOrder applies to a run; ignoring it for this mount.");
	Params.bListTestOrder = false;
}

static FParsedRunOptions ParseSharedOptionsFromCmdline(const TCHAR* Cmdline, FModularTestRunParams& Params)
{
	FParsedRunOptions Options;

	Params.bTestDependencies = FParse::Param(Cmdline, TEXT("ModularTest.TestDependencies"));
	Params.bListTestOrder = FParse::Param(Cmdline, TEXT("ModularTest.ListTestOrder"));

	FParse::Value(Cmdline, TEXT("ModularTest.Filter="), Options.TestNameFilter);

	int32 RunCount = 1;
	FParse::Value(Cmdline, TEXT("ModularTest.RunCount="), RunCount);
	Params.RunCount = FMath::Max(1, RunCount);

	return Options;
}

static void ApplyFilterAndRunMode(FModularTestRunParams& Params, const FParsedRunOptions& Options, bool bIsRunAll)
{
	Params.bRunAll = bIsRunAll;
	Params.TestFilter = FModularTestRunParams::CreateNameFilter(Options.TestNameFilter, bIsRunAll);
}

// Console: ModularTest.Run [Plugin1 Plugin2 ...] [-flags]
// All dispatch flows through FModularTestRunner::RunTests -> FModularTestExecutor via FAutomation.
static FAutoConsoleCommand GModularTestRunCmd(
	CmdRun,
	TEXT("Run plugin tests via FAutomation. Usage: ModularTest.Run [Plugin1 Plugin2 ...]"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		FModularTestRunParams Params;
		const FParsedRunOptions Options = ParseRunParams(Params, Args);
		ApplyFilterAndRunMode(Params, Options, /*bIsRunAll=*/Params.PluginNames.IsEmpty());
		Params.bExitOnEmpty = true;
		FModularTestRunner::RunTests(MoveTemp(Params));
	}));

// Console: ModularTest.RunAll [-flags]
static FAutoConsoleCommand GModularTestRunAllCmd(
	CmdRunAll,
	TEXT("Run all plugin tests via FAutomation. Usage: ModularTest.RunAll"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		FModularTestRunParams Params;
		const FParsedRunOptions Options = ParseRunParams(Params, Args);
		Params.PluginNames.Reset();
		ApplyFilterAndRunMode(Params, Options, /*bIsRunAll=*/true);
		Params.bExitOnEmpty = true;
		FModularTestRunner::RunTests(MoveTemp(Params));
	}));

static FAutoConsoleCommand GModularTestMountCmd(
	TEXT("ModularTest.Mount"),
	TEXT("Mount test companion plugin(s) and register with FAutomation. Usage: ModularTest.Mount <PluginName> [PluginName2 ...]"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		FModularTestRunParams Params;
		const FParsedRunOptions Options = ParseRunParams(Params, Args);
		DropListTestOrderForMount(Params);
		ApplyFilterAndRunMode(Params, Options, /*bIsRunAll=*/false);
		FModularTestRunner::RegisterWithAutomation(MoveTemp(Params));
	}));

static FAutoConsoleCommand GModularTestMountAllCmd(
	TEXT("ModularTest.MountAll"),
	TEXT("Mount all test companion plugins and register with FAutomation."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		FModularTestRunParams Params;
		const FParsedRunOptions Options = ParseRunParams(Params, Args);
		Params.PluginNames.Reset();
		DropListTestOrderForMount(Params);
		ApplyFilterAndRunMode(Params, Options, /*bIsRunAll=*/true);
		FModularTestRunner::RegisterWithAutomation(MoveTemp(Params));
	}));

static FAutoConsoleCommand GModularTestUnmountCmd(
	TEXT("ModularTest.Unmount"),
	TEXT("Unregister plugin tests and unmount companion plugins no remaining parent needs. Usage: ModularTest.Unmount <PluginName> [PluginName2 ...]"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		TArray<FModularTestUnresolvedPluginRef> ParentRefs;
		Algo::Transform(Args, ParentRefs, [](const FString& PluginName) { return FModularTestUnresolvedPluginRef(PluginName); });

		FModularTestRunner::UnmountPlugins(MoveTemp(ParentRefs), [](FModularTestUnmountResult Result)
		{
			for (const FModularTestUnmountParentResult& ParentResult : Result.ParentResults)
			{
				const TCHAR* Outcome = TEXT("Unknown");
				switch (ParentResult.Outcome)
				{
				case EModularTestUnmountOutcome::Unmounted: Outcome = TEXT("Unmounted"); break;
				case EModularTestUnmountOutcome::Refused: Outcome = TEXT("Refused"); break;
				case EModularTestUnmountOutcome::NotRegistered: Outcome = TEXT("NotRegistered"); break;
				case EModularTestUnmountOutcome::UnmountFailed: Outcome = TEXT("UnmountFailed"); break;
				}

				UE_LOGF(LogModularTest, Display, "[ModularTest.Unmount] %ls: %ls%ls%ls", *ParentResult.ParentRef.ToString(), Outcome, ParentResult.Reason.IsEmpty() ? TEXT("") : TEXT(" - "), *ParentResult.Reason);
			}
		});
	}));

static FAutoConsoleCommand GModularTestListLoadedTestsCmd(
	TEXT("ModularTest.ListLoadedTests"),
	TEXT("Log every registered test path. Spec inner paths are flagged inline. Run after Mount/MountAll/Run/RunAll."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		FModularTestRunner::ListLoadedTests();
	}));

static void WarnIfMalformedCommandLine(const TCHAR* Cmdline)
{
	// Some shells split unquoted dotted flags at the dot (PowerShell notably): -ModularTest.Run=X arrives as "-ModularTest" ".Run=X".
	// Token-pair match, not substring: quoted values or paths that merely contain the text must not trigger an -Unattended exit.
	const TCHAR* Cursor = Cmdline;
	FString PreviousToken;
	FString Token;

	while (FParse::Token(Cursor, Token, /*bUseEscape=*/false))
	{
		const bool bPreviousIsBareMTFPrefix = PreviousToken.Equals(TEXT("-ModularTest"), ESearchCase::IgnoreCase) || PreviousToken.Equals(TEXT("-MTF"), ESearchCase::IgnoreCase);

		if (bPreviousIsBareMTFPrefix && Token.StartsWith(TEXT(".")))
		{
			const FString Suggested = PreviousToken + Token;

			UE_LOGF(LogModularTest, Warning, "[ModularTestRunner] Malformed command line: '%ls %ls' - a dotted flag was likely split by the shell (PowerShell does this to unquoted flags); did you mean '%ls'? Quote the flag to fix. cmdline='%ls'", *PreviousToken, *Token, *Suggested, Cmdline);

			if (FParse::Param(Cmdline, TEXT("Unattended")))
			{
				FPlatformMisc::RequestExitWithStatus(true, 1);
			}

			return;
		}

		PreviousToken = Token;
	}
}

static void BootstrapFromCommandLine()
{
	check(GEngine);

	if (IsRunningCommandlet())
	{
		return;
	}

	const TCHAR* Cmdline = FCommandLine::Get();

	// Run is a superset of Mount (mount + discover + dispatch), so Run takes precedence when both flags are present.
	FString RunValue;
	const bool bRunAll = FParse::Param(Cmdline, CmdRunAll);
	const bool bRun = FParse::Value(Cmdline, CmdRunValueParam, RunValue);
	if (bRunAll || bRun)
	{
		FModularTestRunParams Params;
		bool bLoadFailed = false;

		if (bRun)
		{
			if (RunValue.EndsWith(TEXT(".testconfig.json"), ESearchCase::IgnoreCase))
			{
				TOptional<FModularTestConfig> FileConfig = FModularTestDiscovery::LoadTestConfigFromFile(RunValue);
				if (FileConfig.IsSet())
				{
					FModularTestRunner::ApplyTestConfigFileToRunParams(MoveTemp(*FileConfig), Params);

					UE_LOGF(LogModularTest, Display, "[ModularTest.Run] Expanded %ls to %d target(s).", *RunValue, Params.PluginNames.Num());
				}
				else
				{
					UE_LOGF(LogModularTest, Error, "[ModularTest.Run] Could not load %ls", *RunValue);
					bLoadFailed = true;
				}
			}
			else
			{
				TArray<FString> PluginNames;
				RunValue.ParseIntoArray(PluginNames, TEXT("+"));
				Algo::Transform(PluginNames, Params.PluginNames, [](const FString& PluginName) { return FModularTestUnresolvedPluginRef(PluginName); });
			}
		}

		if (bLoadFailed)
		{
			if (IsRunningCommandlet() || FParse::Param(Cmdline, TEXT("Unattended")))
			{
				FPlatformMisc::RequestExitWithStatus(true, 1);
			}
		}
		else
		{
			const FParsedRunOptions Options = ParseSharedOptionsFromCmdline(Cmdline, Params);
			const bool bIsRunAll = bRunAll || Params.PluginNames.IsEmpty();
			ApplyFilterAndRunMode(Params, Options, bIsRunAll);
			Params.bExitOnEmpty = true;

			FModularTestRunner::RunTests(MoveTemp(Params));
		}
	}
	else
	{
		FString MountValue;
		if (FParse::Value(Cmdline, TEXT("ModularTest.Mount="), MountValue))
		{
			TArray<FString> PluginNames;
			MountValue.ParseIntoArray(PluginNames, TEXT("+"));
			
			FModularTestRunParams Params;
			Algo::Transform(PluginNames, Params.PluginNames, [](const FString& PluginName) { return FModularTestUnresolvedPluginRef(PluginName); });
			const FParsedRunOptions Options = ParseSharedOptionsFromCmdline(Cmdline, Params);
			DropListTestOrderForMount(Params);
			ApplyFilterAndRunMode(Params, Options, /*bIsRunAll=*/false);
			FModularTestRunner::RegisterWithAutomation(MoveTemp(Params));
		}
		else if (FParse::Param(Cmdline, TEXT("ModularTest.MountAll")))
		{
			FModularTestRunParams Params;
			const FParsedRunOptions Options = ParseSharedOptionsFromCmdline(Cmdline, Params);
			DropListTestOrderForMount(Params);
			ApplyFilterAndRunMode(Params, Options, /*bIsRunAll=*/true);
			FModularTestRunner::RegisterWithAutomation(MoveTemp(Params));
		}
		else
		{
			WarnIfMalformedCommandLine(Cmdline);
		}
	}

	if (FParse::Param(Cmdline, TEXT("ModularTest.ListLoadedTests")))
	{
		FModularTestRunner::ListLoadedTests();
	}
}

class FModularTestRunnerModule : public IModuleInterface
{
public:
	void StartupModule() override
	{
		LocalResolver = MakeShared<FLocalModularTestResolver>();
		IModularFeatures::Get().RegisterModularFeature(IModularTestResolver::FeatureName, LocalResolver.Get());

		SetTagFilterFromCommandLine();

		LogRunRequestedAtStartup();

		BootstrapHandle = FCoreDelegates::GetOnPostEngineInit().AddStatic(&OnPostEngineInitBootstrap);
	}

	void ShutdownModule() override
	{
		FModularTestRunner::CancelTests();

		IModularFeatures::Get().UnregisterModularFeature(IModularTestResolver::FeatureName, LocalResolver.Get());
		LocalResolver.Reset();

		FModularTestRegistry::Get().Clear();
		UE::MTF::ClearActiveTestCompanionPlugins();

		FModularTestRunner::UnregisterFromAutomation();
		FCoreDelegates::GetOnPostEngineInit().Remove(BootstrapHandle);
		FTSTicker::GetCoreTicker().RemoveTicker(GBootstrapTickerHandle);
	}

private:
	static void SetTagFilterFromCommandLine()
	{
		FString TagFilterValue;
		if (!FParse::Value(FCommandLine::Get(), TEXT("TagFilter="), TagFilterValue, /*bShouldStopOnSeparator=*/false))
		{
			return;
		}

		TagFilterValue.TrimQuotesInline();

		IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Automation.TestTagGlobalFilter"));
		if (CVar == nullptr)
		{
			UE_LOGF(LogModularTest, Warning, "[ModularTestRunner] -TagFilter= ignored: Automation.TestTagGlobalFilter CVar not registered");
			return;
		}

		CVar->Set(*TagFilterValue);
		UE_LOGF(LogModularTest, Log, "[ModularTestRunner] Set Automation.TestTagGlobalFilter='%ls' from -TagFilter=", *TagFilterValue);
	}

	// PythonScriptPlugin configures during OnPostEngineInit; defer one tick so it's ready before discovery.
	static void OnPostEngineInitBootstrap()
	{
		GBootstrapTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float DeltaSeconds) -> bool
		{
			BootstrapFromCommandLine();
			return false;
		}));
	}

	FDelegateHandle BootstrapHandle;
	TSharedPtr<FLocalModularTestResolver> LocalResolver;
};

IMPLEMENT_MODULE(FModularTestRunnerModule, ModularTestRunner)

#else // !WITH_MODULAR_TEST_RUNNER

IMPLEMENT_MODULE(FDefaultModuleImpl, ModularTestRunner)

#endif // WITH_MODULAR_TEST_RUNNER
