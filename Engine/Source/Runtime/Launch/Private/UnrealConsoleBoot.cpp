// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// A custom fast boot path for UnrealEditor.exe, reached via the -unrealconsole command-line switch
// that allows modular editor builds to act like UnrealConsole.exe. It loads fewer modules, does
// not start up GEngine/GEditor/GUnrealEd, and generally skips a lot of initialization and loading.
// It allows for editor code to be ready run in a couple of seconds.
// It is only used in editor builds, so we wrap it all in WITH_EDITOR, and shares most startup code
// with UnrealConsole, but there are some differences for modular/monolithic, etc. See:
//   UE::UnrealConsole::BringUpUnrealConsole

#if WITH_EDITOR

#include "CoreMinimal.h"

#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "Interfaces/IProjectManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Paths.h"
#include "Misc/UProjectInfo.h"
#include "Modules/ModuleManager.h"

#include "IUnrealConsoleRuntimeModule.h"
#include "UnrealConsolePrologue.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealConsoleBoot, Log, All);

// returns true when a project file path is set AND the .uproject actually exists on disk. 
static bool UnrealConsoleHasValidProjectFile()
{
	return FPaths::IsProjectFilePathSet()
		&& FPaths::FileExists(FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath()));
}

int32 RunUnrealConsoleBoot(const TCHAR* InCmdLine)
{
	const double BootStart = FPlatformTime::Seconds();
	auto LogTime = [BootStart](const TCHAR* Phase)
	{
		UE_LOGF(LogUnrealConsoleBoot, Display, ":::::: [%ls] +%.1fms", Phase, (FPlatformTime::Seconds() - BootStart) * 1000.0);
	};

	// Publish the command line first. Resolving a short project name below goes through
	// FUProjectDictionary, which reads a file, which constructs an FScopedLoadingState, which calls
	// FCommandLine::Get() - fatal while it is unset, and fatal before logging exists, so the process
	// exits having written nothing. BringUpUnrealConsole sets the identical string again.
	FCommandLine::Set(*UE::UnrealConsole::BuildUnrealConsoleCommandLine(
		UE::UnrealConsole::EUnrealConsoleBootMode::EditorHost, InCmdLine));

	// set the GameName - it must be here, not in the shared code, because this is Launch module code that the
	// shared code can't call
	{
		extern bool LaunchSetGameName(const TCHAR* InCmdLine, FString& OutGameProjectFilePathUnnormalized);
		FString ProjectFilePathUnnormalized;
		LaunchSetGameName(InCmdLine, ProjectFilePathUnnormalized);

		// handle short game names, like Lyra, and find the project file
		if (FApp::HasProjectName() && !UnrealConsoleHasValidProjectFile())
		{
			const FString ResolvedProjectFile = FUProjectDictionary::GetDefault().GetRelativeProjectPathForGame(
				FApp::GetProjectName(), FPlatformProcess::BaseDir());
			if (!ResolvedProjectFile.IsEmpty())
			{
				FPaths::SetProjectFilePath(ResolvedProjectFile);
			}
		}
	}

	// run the shared UnrealConsole startup functionality
	// since a failed pak layer is non-fatal (the in-tree tree always has loose files to fall back on), and there is no 
	// need for foreign-content remap, the hook function is empty
	// this is in a header so we don't have to load a module too early
	UE::UnrealConsole::FPrologueParams PrologueParams{ /*CommandLine*/ InCmdLine, /*OnPostCoreUObjectLoaded*/ {} };
	UE::UnrealConsole::BringUpUnrealConsole(UE::UnrealConsole::EUnrealConsoleBootMode::EditorHost, PrologueParams, LogTime);

	// now that logging is active, handle bad project errors
	if (FApp::HasProjectName() && !UnrealConsoleHasValidProjectFile())
	{
		UE_LOGF(LogUnrealConsoleBoot, Error, "Could not resolve project '%ls' to a .uproject (checked the command line and every .uprojectdirs root). Pass the full path to the .uproject, or verify Engine/*.uprojectdirs.", 
			FApp::GetProjectName());
		GLog->Flush();
		RequestEngineExit(TEXT("UnrealConsole: unresolved project"));
		return 1;
	}

	// Plugin discovery reads the current project's AdditionalPluginDirectories (e.g. Lyra's
	// ext-ue-polyspatial plugins), but it already ran without one: FPluginManager's constructor discovers
	// on the first IPluginManager use, somewhere in the low-level bring-up above, and this boot never
	// loads the project descriptor. Load it now and re-discover so those plugins exist for the content
	// mounts and -EnablePlugins handling in FUnrealConsole::Startup.
	if (UnrealConsoleHasValidProjectFile())
	{
		// FProjectManager::LoadProjectFile pops a modal FMessageDialog on failure, which would hang a boot
		// that exists to be non-interactive. FMessageDialog only skips it when FApp::IsUnattended() or
		// GIsRunningUnattendedScript, and neither is implied here - the standalone mode's
		// WindowsPlatform.DisableMessageBox governs the OS box on check/ensure, not this dialog. The
		// descriptor failing is recoverable for our purposes, so take the dialog out of the picture rather
		// than the load. It already logs the reason at Error; the Warning below adds what it costs us.
		TGuardValue<bool> UnattendedScope(GIsRunningUnattendedScript, true);

		if (IProjectManager::Get().LoadProjectFile(FPaths::GetProjectFilePath()))
		{
			IPluginManager::Get().RefreshPluginsList();
		}
		else
		{
			UE_LOGF(LogUnrealConsoleBoot, Warning, "Project file '%ls' did not load (reason logged above); plugins in its additional plugin directories will not be discovered.",
				*FPaths::GetProjectFilePath());
		}
	}
	LogTime(TEXT("project plugins"));

	// register every discovered plugin's binaries directory on the DLL search path BEFORE loading the UnrealConsole runtime
	// module, so its DLL (and the plugin DLLs it load-time-links), resolve.
	// Except a directory whose module manifest comes from another build: FModuleManager never loads a module from it,
	// but on the search path it lets the loader resolve another DLL's import to a stale copy there, such as one left
	// behind when a module moved to a different plugin.
	for (const TSharedRef<IPlugin>& Plugin : IPluginManager::Get().GetDiscoveredPlugins())
	{
		const FString PluginBinaries = FPaths::Combine(Plugin->GetBaseDir(), TEXT("Binaries"), FPlatformProcess::GetBinariesSubdirectory());
		const bool bIsGameDirectory = Plugin->GetLoadedFrom() == EPluginLoadedFrom::Project;
		// UE 5.9: only directories that exist; most plugins have no Binaries, and the check below reads a manifest
		if (FPaths::DirectoryExists(PluginBinaries) && !FModuleManager::Get().IsBinariesDirectoryFromOtherBuild(*PluginBinaries, bIsGameDirectory))
		{
			FModuleManager::Get().AddBinariesDirectory(*PluginBinaries, bIsGameDirectory);
		}
	}

	// The project's own Binaries directory too: UBT routes some project-plugin DLLs there rather than to
	// the plugin's Binaries (e.g. Lyra's PolySpatial), and both LoadModule resolution and ModuleExists'
	// manifest lookup need the directory registered.
	if (FApp::HasProjectName())
	{
		const FString ProjectBinaries = FPaths::Combine(FPaths::ProjectDir(), TEXT("Binaries"), FPlatformProcess::GetBinariesSubdirectory());
		if (FPaths::DirectoryExists(ProjectBinaries))
		{
			FModuleManager::Get().AddBinariesDirectory(*ProjectBinaries, /*bIsGameDirectory*/ true);

			// The OS has to find game DLLs by name when they import each other (some game modules do): with
			// a cycle, neither can be preloaded first by path. FEngineLoop does the same through SetGameBinariesDirectory.
			FPlatformProcess::PushDllDirectory(*ProjectBinaries);
		}
	}
	LogTime(TEXT("plugin binaries dirs"));

	// now perform the actual UnrealConsole run, which lives in the Runtime module
	if (IUnrealConsoleRuntimeModule* Runtime = FModuleManager::LoadModulePtr<IUnrealConsoleRuntimeModule>(TEXT("UnrealConsoleRuntime")))
	{
		const int32 RunResult = Runtime->RunConsole(FCommandLine::Get(), UE::UnrealConsole::EUnrealConsoleBootMode::EditorHost);
		RequestEngineExit(TEXT("UnrealConsole run complete"));
		return RunResult;
	}

	UE_LOGF(LogUnrealConsoleBoot, Warning, "UnrealConsoleRuntime module not available — nothing to run");
	RequestEngineExit(TEXT("UnrealConsole complete, no UnrealConsoleRuntime available"));
	return 1;
}

#endif // WITH_EDITOR
