// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorAppMain.h"

#include "RequiredProgramMainCPPInclude.h"

#include "EditorAppMainFrame.h"

#include "Editor.h"
#include "GenericPlatform/GenericPlatformMisc.h"
#include "HAL/PlatformMisc.h"
#include "Interfaces/IMainFrameModule.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreDelegates.h"
#include "Misc/MountPoint.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UnrealEdGlobals.h"
#include "UObject/SoftObjectPath.h"

DEFINE_LOG_CATEGORY_STATIC(LogEditorApp, Log, All);

FEngineLoop GEngineLoop;

namespace UE::EditorApp::Private
{

/** The app's own settings: section [EditorApp] of its project's Config/DefaultEditor.ini. */
struct FAppSettings
{
	FString Title;
	FString LayoutName;
	TArray<FString> RequiredTabs;
	int32 MaxFPS = 60;
	FString MainMenu;
};

/**
 * The app's own project: <AppName>/<AppName>.uproject in the engine's Source/Programs folder or a restricted
 * one, where AppName is the executable's name without its platform and configuration suffix. Empty if none.
 */
static FString FindOwnProjectFilePath()
{
	const FString AppName = FApp::GetName();
	const FPaths::EGetExtensionDirsFlags Flags = FPaths::EGetExtensionDirsFlags::WithBase | FPaths::EGetExtensionDirsFlags::WithRestricted;

	for (const FString& ProgramsDir : FPaths::GetExtensionDirs(FPaths::EngineDir(), TEXT("Source/Programs"), Flags))
	{
		const FString Candidate = FPaths::Combine(ProgramsDir, AppName, AppName + TEXT(".uproject"));
		if (FPaths::FileExists(Candidate))
		{
			return Candidate;
		}
	}

	return FString();
}

/**
 * Reads the app's settings from its own project folder rather than GEditorIni, which belongs to whatever project is
 * open: with an outside project the app would otherwise lose its title, layout and required tabs.
 */
static FAppSettings ReadAppSettings(const FString& OwnProjectFilePath)
{
	static const TCHAR* Section = TEXT("EditorApp");

	FAppSettings Settings;
	if (!OwnProjectFilePath.IsEmpty())
	{
		// Combine, not Read: Read keeps '+RequiredTabs' as a literal key instead of adding to the array.
		FConfigFile File;
		File.Combine(FPaths::Combine(FPaths::GetPath(OwnProjectFilePath), TEXT("Config/DefaultEditor.ini")), /*bHandleSymbolCommands*/ true);
		File.GetString(Section, TEXT("Title"), Settings.Title);
		File.GetString(Section, TEXT("LayoutName"), Settings.LayoutName);
		File.GetArray(Section, TEXT("RequiredTabs"), Settings.RequiredTabs);
		File.GetInt(Section, TEXT("MaxFPS"), Settings.MaxFPS);
		File.GetString(Section, TEXT("MainMenu"), Settings.MainMenu);
	}

	if (Settings.Title.IsEmpty())
	{
		Settings.Title = FApp::GetName();
	}
	// Layouts are also saved per user under their name for every editor, so each app needs a name of its own.
	if (Settings.LayoutName.IsEmpty())
	{
		Settings.LayoutName = FString::Printf(TEXT("%ls_Layout_v1.0"), *FApp::GetName());
	}
	return Settings;
}

/** Gives a -MountContent root the leading and trailing slashes the package system expects. */
static FString NormalizeMountRoot(FString RootPath)
{
	RootPath.TrimStartAndEndInline();

	if (!RootPath.StartsWith(TEXT("/")))
	{
		RootPath.InsertAt(0, TEXT("/"));
	}
	if (!RootPath.EndsWith(TEXT("/")))
	{
		RootPath.AppendChar(TEXT('/'));
	}

	return RootPath;
}

/**
 * Registers the -MountContent= roots, a ';' separated list of <Root>=<ContentDir> pairs with absolute content dirs.
 * Mounting a content tree this way brings in its packages without enabling the plugin or project that owns them,
 * so none of their modules load. Assets whose class lives in an unloaded module still list in the content
 * browser -- the asset registry reads class names out of package headers -- but fail to load.
 *
 * A plugin that keeps content beside a mounted root reacts to
 * FPackageName::OnContentPathMounted rather than this launcher knowing about it. Runs after PreInit.
 * Registering earlier forces the package path singleton to build itself before the project named on the
 * command line is known, which leaves that project's own content root unregistered and makes any later
 * filename-to-package lookup under it fatal.
 */
static void MountContentRootsFromCommandLine(const TCHAR* CommandLine)
{
	FString MountList;
	if (!FParse::Value(CommandLine, TEXT("-MountContent="), MountList))
	{
		return;
	}

	TArray<FString> Pairs;
	MountList.ParseIntoArray(Pairs, TEXT(";"));

	for (const FString& Pair : Pairs)
	{
		FString RootPath;
		FString ContentDir;
		if (!Pair.Split(TEXT("="), &RootPath, &ContentDir))
		{
			UE_LOGF(LogEditorApp, Error, "-MountContent entry '%ls' is not <Root>=<ContentDir>.", *Pair);
			continue;
		}

		RootPath = NormalizeMountRoot(MoveTemp(RootPath));
		if (RootPath.Len() < 3)
		{
			// An empty root normalizes to "/", which would mount the directory over the whole package namespace.
			UE_LOGF(LogEditorApp, Error, "-MountContent entry '%ls' has no root name.", *Pair);
			continue;
		}

		ContentDir.TrimStartAndEndInline();
		ContentDir.TrimQuotesInline();
		FPaths::NormalizeDirectoryName(ContentDir);

		if (FPaths::IsRelative(ContentDir) || !FPaths::DirectoryExists(ContentDir))
		{
			UE_LOGF(LogEditorApp, Error, "-MountContent root '%ls' needs an existing absolute directory, got '%ls'.", *RootPath, *ContentDir);
			continue;
		}

		const TRefCountPtr<UE::PackageName::IMountPoint> Existing = FPackageName::FindMountPointByRootPackageName(RootPath);
		const bool bRootWasMounted = Existing && Existing->IsMounted();

		// The new mount goes first, so the root is never left unmounted and whoever owns the old mount can step aside
		// on the broadcast.
		const TRefCountPtr<UE::PackageName::IMountPoint> Mounted = FPackageName::RegisterMountPoint(RootPath, ContentDir);
		if (!Mounted.IsValid())
		{
			// The package system logged why; the root keeps what it had.
			UE_LOGF(LogEditorApp, Error, "-MountContent could not mount '%ls' at '%ls'.", *RootPath, *ContentDir);
			continue;
		}

		// A root keeps one mount where it can: two share the asset registry's entries and directory watcher for the root,
		// and removing either later drops both. Removing the old one drops the new tree's entries too, so the new mount
		// is registered again for the registry to rescan it. The project's own /Game/ is fixed, so a /Game/ remount sits
		// on top of it: package names resolve to the new tree, files left in the app's own Content still map to /Game/,
		// and the new tree gets no directory watcher.
		if (bRootWasMounted && Existing.GetReference() != Mounted.GetReference() && Existing->IsMounted())
		{
			const FString ExistingDir(Existing->GetLocalPathStandard());
			if (Existing->IsRemovable())
			{
				FPackageName::UnRegisterMountPoint(Existing);
				FPackageName::RegisterMountPoint(RootPath, ContentDir);
				UE_LOGF(LogEditorApp, Display, "-MountContent root '%ls' replaces its mount at '%ls'.", *RootPath, *ExistingDir);
			}
			else
			{
				UE_LOGF(LogEditorApp, Warning, "-MountContent root '%ls' is fixed at '%ls'; the new tree takes over its package names, and files left in the old one still map to it.",
					*RootPath, *ExistingDir);
			}
		}
		UE_LOGF(LogEditorApp, Display, "Mounted '%ls' -> '%ls'.", *RootPath, *ContentDir);
	}
}

/** Resolves an -OpenAsset= value, which is a .uasset file path, a package name, or a full object path. */
static bool ResolveAssetObjectPath(const FString& Request, FString& OutObjectPath)
{
	FString PackageName;
	FString ObjectName;

	// PreInit moved the working directory to the executable's, so a relative file path is taken from where the app was launched.
	const FString RequestFile = FPaths::IsRelative(Request) ? FPaths::Combine(FPlatformMisc::LaunchDir(), Request) : Request;
	if (FPaths::FileExists(RequestFile))
	{
		FString FailureReason;
		if (!FPackageName::TryConvertFilenameToLongPackageName(RequestFile, PackageName, &FailureReason))
		{
			UE_LOGF(LogEditorApp, Error, "-OpenAsset '%ls' is not under a mounted content root: %ls", *Request, *FailureReason);
			return false;
		}
	}
	else
	{
		// A full object path keeps the object it names; a package name alone gets the default below.
		PackageName = FPackageName::ObjectPathToPackageName(Request);
		if (PackageName != Request)
		{
			ObjectName = FPackageName::ObjectPathToObjectName(Request);
		}
	}

	if (!FPackageName::IsValidLongPackageName(PackageName))
	{
		UE_LOGF(LogEditorApp, Error, "-OpenAsset '%ls' is neither an existing file nor a valid package name.", *Request);
		return false;
	}

	// Most assets are single-asset packages, whose object shares the package's short name.
	if (ObjectName.IsEmpty())
	{
		ObjectName = FPackageName::GetShortName(PackageName);
	}

	OutObjectPath = FString::Printf(TEXT("%ls.%ls"), *PackageName, *ObjectName);
	return true;
}

static void OpenAssetRequestedOnCommandLine()
{
	FString Request;
	if (!FParse::Value(FCommandLine::Get(), TEXT("-OpenAsset="), Request))
	{
		return;
	}

	Request.TrimStartAndEndInline();
	Request.TrimQuotesInline();

	FString ObjectPath;
	if (!ResolveAssetObjectPath(Request, ObjectPath))
	{
		return;
	}

	UObject* Asset = FSoftObjectPath(ObjectPath).TryLoad();
	if (Asset == nullptr)
	{
		UE_LOGF(LogEditorApp, Error, "-OpenAsset '%ls' resolved to '%ls', which failed to load.", *Request, *ObjectPath);
		return;
	}

	GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Asset);
}

} // namespace UE::EditorApp::Private

int32 RunEditorApp(const TCHAR* CommandLine)
{
	using namespace UE::EditorApp::Private;

	FTaskTagScope Scope(ETaskTag::EGameThread);

	// Same as the stock GuardedMain: installs the crash and abort handlers before the engine starts.
	FCoreDelegates::GetPreMainInitDelegate().Broadcast();

	FCommandLine::Set(CommandLine);

	const double BootStartSeconds = FPlatformTime::Seconds();

	// Used by Live Coding, among other things.
	FPlatformMisc::SetUBTTargetName(*FApp::GetName());

#if !UE_BUILD_SHIPPING
	if (FParse::Param(CommandLine, TEXT("WaitForDebugger")) || FParse::Param(CommandLine, TEXT("waitforattach")))
	{
		while (!FPlatformMisc::IsDebuggerPresent())
		{
			FPlatformProcess::Sleep(0.1f);
		}
		UE_DEBUG_BREAK();
	}
#endif

	// Stock editor semantics: a project named on the command line passes straight through to PreInit.
	// Without one the app opens its own project, found from the executable's name. Engines without the
	// executable handoff gate (UE_ALLOW_EDITOR_EXECUTABLE_HANDOFF) hand an outside project to UnrealEditor.exe.
	const FString OwnProjectFilePath = FindOwnProjectFilePath();
	FString RequestedProjectFilePath;
	FString RequestedGameName;
	FString PreInitCommandLine(CommandLine);
	if (!ParseGameProjectFromCommandLine(CommandLine, RequestedProjectFilePath, RequestedGameName))
	{
		if (OwnProjectFilePath.IsEmpty())
		{
			// Logging is not up before PreInit, so the message box is the only place this can be read.
			const FString AppName = FApp::GetName();
			const FString Message = FString::Printf(
				TEXT("%ls found no %ls/%ls.uproject in the engine's Source/Programs folders. Pass a project on the command line."),
				*AppName, *AppName, *AppName);
			FPlatformMisc::MessageBoxExt(EAppMsgType::Ok, *Message, *AppName);
			return 1;
		}

		PreInitCommandLine = FString::Printf(TEXT("\"%ls\" %ls"), *OwnProjectFilePath, CommandLine);
	}

	int32 Result = GEngineLoop.PreInit(*PreInitCommandLine);

	ON_SCOPE_EXIT
	{
		// Early returns reach here with the flag unset, and shutdown paths poll it to stop work.
		RequestEngineExit(TEXT("EditorApp shutdown"));
		GEngineLoop.Exit();
	};

	if (Result != 0)
	{
		UE_LOGF(LogEditorApp, Error, "EngineLoop PreInit failed (%d).", Result);
		return Result;
	}

	if (IsEngineExitRequested())
	{
		return Result;
	}

	// -game, -server and the like clear GIsEditor in PreInit; everything below needs an editor engine.
	if (!GIsEditor)
	{
		UE_LOGF(LogEditorApp, Error, "%ls only runs as an editor; drop -game, -server and similar switches.", *FApp::GetName());
		return 1;
	}

	const FAppSettings Settings = ReadAppSettings(OwnProjectFilePath);
	UE_LOGF(LogEditorApp, Display, "App settings: title '%ls', layout '%ls', required tabs [%ls], max FPS %d, main menu '%ls'.",
		*Settings.Title, *Settings.LayoutName, *FString::Join(Settings.RequiredTabs, TEXT(", ")), Settings.MaxFPS, *Settings.MainMenu);

	// The scope in the title is the only way to tell two windows of the same app apart on a taskbar.
	const FText AppTitle = FText::FromString(Settings.Title);
	const FText ScopeTitle = RequestedGameName.IsEmpty()
		? AppTitle
		: FText::Format(NSLOCTEXT("EditorApp", "AppTitleProject", "{0} - {1}"), AppTitle, FText::FromString(RequestedGameName));

	MountContentRootsFromCommandLine(CommandLine);

	// Registered before EditorInit so the stock boot seeds the app's root window instead of the level editor layout.
	FEditorAppMainFrame MainFrameProvider(ScopeTitle, FName(*Settings.LayoutName), Settings.RequiredTabs, FName(*Settings.MainMenu), Settings.Title);

	// No level editor means a startup map is pure boot cost, and it is a crash vector besides: a map
	// belonging to a scoped project pulls in classes from modules this target never builds.
	FEditorDelegates::OnEditorLoadDefaultStartupMap.AddLambda([](FCanLoadMap& CanLoadMap)
	{
		CanLoadMap.SetFalse();
	});

	// The stock editor boot: every editor-global registration lands in the engine's own order.
	Result = EditorInit(GEngineLoop);

	// EditorExit tears down what a booted editor set up, so it runs whenever GEditor exists, as in the stock GuardedMain.
	// This guard runs before the one above, so it raises the exit flag itself: teardown polls it, as after the tick loop.
	ON_SCOPE_EXIT
	{
		if (GEditor != nullptr)
		{
			RequestEngineExit(TEXT("EditorApp shutdown"));
			EditorExit();
		}
	};

	if (Result != 0)
	{
		UE_LOGF(LogEditorApp, Error, "EditorInit failed (%d).", Result);
		return Result;
	}

	// EditorInit returns 0 when the inner engine init fails, often after GEditor exists, so an exit request during
	// boot cannot be told apart from a failure. Report it as one: a launcher script should never see success here.
	if (IsEngineExitRequested())
	{
		UE_LOGF(LogEditorApp, Error, "EditorInit requested exit before the app was up.");
		return 1;
	}

	if (Settings.MaxFPS > 0)
	{
		GEditor->SetMaxFPS(Settings.MaxFPS);
	}

	if (!MainFrameProvider.InstallLayout().IsValid())
	{
		UE_LOGF(LogEditorApp, Error, "Main frame layout failed to spawn; exiting.");
		return 1;
	}

	// MainFrame titles the window after the loaded level, which this app never has one of.
	IMainFrameModule::Get().SetApplicationTitleOverride(ScopeTitle);

	OpenAssetRequestedOnCommandLine();

	UE_LOGF(LogEditorApp, Display, "%ls interactive %.2fs after launch.", *FApp::GetName(), FPlatformTime::Seconds() - BootStartSeconds);

	while (!IsEngineExitRequested())
	{
		GEngineLoop.Tick();
	}

	return Result;
}
