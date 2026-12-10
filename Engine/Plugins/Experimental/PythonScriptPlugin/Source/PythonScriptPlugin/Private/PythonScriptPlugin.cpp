// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PythonScriptPlugin.h"
#include "PythonScriptPluginSettings.h"
#include "PythonScriptPluginStyle.h"
#include "PythonScriptRemoteExecution.h"
#include "PythonAdditionalPaths.h"
#include "PyGIL.h"
#include "PyCore.h"
#include "PySlate.h"
#include "PyEngine.h"
#include "PyEditor.h"
#include "PyConstant.h"
#include "PyConversion.h"
#include "PyMethodWithClosure.h"
#include "PyReferenceCollector.h"
#include "PyUtil.h"
#include "PyWrapperBase.h"
#include "PyWrapperObject.h"
#include "PyWrapperTypeRegistry.h"
#include "EngineAnalytics.h"
#include "Interfaces/IAnalyticsProvider.h"
#include "Interfaces/IPluginManager.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Blueprint/BlueprintSupport.h"
#include "Logging/MessageLog.h"
#include "Modules/ModuleManager.h"
#include "UObject/PackageReload.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Char.h"
#include "Misc/CString.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/MountPoint.h"
#include "Containers/Map.h"
#include "Templates/RefCounting.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "Misc/PathViews.h"
#include "Misc/SourceLocationUtils.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedSlowTask.h"
#include "Misc/StringBuilder.h"
#include "HAL/FileManager.h"
#include "HAL/LowLevelMemTracker.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "UObject/Stack.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UObjectHash.h"
#include "UObject/GarbageCollection.h"
#include "UObject/UObjectThreadContext.h"
#include "HAL/PlatformProcess.h"
#include "Containers/Ticker.h"
#include "Features/IModularFeatures.h"
#include "ProfilingDebugging/ScopedTimers.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Stats/Stats.h"
#include "String/Find.h"

#if WITH_EDITOR
#include "Editor.h"
#include "Editor/EditorEngineDelegates.h"
#include "EditorSupportDelegates.h"
#include "PackageTools_Private.h"
#include "EditorUtilities/EditorPythonExecuter.h"
#include "DesktopPlatformModule.h"
#include "Styling/AppStyle.h"
#include "Engine/Blueprint.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "ToolMenus.h"
#include "Misc/ConfigCacheIni.h"
#include "Tasks/Task.h"
#include "Misc/MessageDialog.h"
#include "AssetViewUtils.h"
#include "IAssetTools.h"
#include "IContentBrowserDataModule.h"
#include "ContentBrowserDataSubsystem.h"
#include "ContentBrowserFileDataCore.h"
#include "ContentBrowserFileDataSource.h"
#include "PythonScriptContentBrowserHooks.h"
#include "UObject/StructOnScope.h"
#include "Toolkits/GlobalEditorCommonCommands.h"
#include "Misc/FeedbackContext.h"
#include "IPipInstall.h"
#include "PipInstallLauncher.h"
#endif	// WITH_EDITOR

#if PLATFORM_WINDOWS
	#include <stdio.h>
	#include <fcntl.h>
	#include <io.h>
#endif	// PLATFORM_WINDOWS
#if PLATFORM_MAC
	#include <errno.h>
	#include <fcntl.h>
	#include <sys/stat.h>
	#include <unistd.h>
#endif	// PLATFORM_MAC
#include <locale.h>

#define LOCTEXT_NAMESPACE "PythonScriptPlugin"

#if WITH_PYTHON

#if PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 11
	PyUtil::FPyApiBuffer FPythonScriptPlugin::Utf8String= PyUtil::TCHARToPyApiBuffer(TEXT("utf-8"));
#endif

#if UE59_COMPAT
// UE59 (5.9-new; no UE6 CL): where CPython writes compiled bytecode. Empty (the default, 5.8's
// behaviour) leaves sys.pycache_prefix unset: __pycache__ beside each .py, or PYTHONPYCACHEPREFIX if the user set it.
// "auto" is <Project or Engine>/Intermediate/PythonCache, so no __pycache__ folders appear next to engine, plugin or
// project sources (one large project saw 32 rewritten Perforce-tracked .pyc files); a project opts in with
// [ConsoleVariables] Engine.Python.PycachePrefix=auto in its DefaultEngine.ini, or -PythonPycachePrefix=auto.
// Read once, when the interpreter starts.
static TAutoConsoleVariable<FString> CVarUE59PycachePrefix(
	TEXT("Engine.Python.PycachePrefix"),
	TEXT(""),
	TEXT("Folder for compiled Python bytecode (sys.pycache_prefix). Empty (default) = 5.8 behaviour: __pycache__ next to the "
		"sources, or PYTHONPYCACHEPREFIX; 'auto' = <Project or Engine>/Intermediate/PythonCache. Read when Python initializes."),
	ECVF_ReadOnly);

static FString UE59GetPycachePrefix()
{
	FString Prefix = CVarUE59PycachePrefix.GetValueOnAnyThread();
	FParse::Value(FCommandLine::Get(), TEXT("-PythonPycachePrefix="), Prefix);
	if (Prefix.Equals(TEXT("auto"), ESearchCase::IgnoreCase))
	{
		const FString Intermediate = FApp::HasProjectName() ? FPaths::ProjectIntermediateDir() : FPaths::EngineIntermediateDir();
		Prefix = FPaths::ConvertRelativePathToFull(Intermediate / TEXT("PythonCache"));
	}
	return Prefix;
}
#endif // UE59_COMPAT

namespace UE::Python::Private
{

static PyUtil::FPyApiBuffer NullPyArg = PyUtil::TCHARToPyApiBuffer(TEXT(""));
static PyUtil::FPyApiChar* NullPyArgPtrs[] = { NullPyArg.GetData() };

FPyObjectPtr MakeEmptyArgvList()
{
	// Make a list = [""]
	FPyObjectPtr PyArgvList = FPyObjectPtr::StealReference(PyList_New(1));
	PyList_SetItem(PyArgvList.Get(), 0, PyUnicode_FromString(""));

	return PyArgvList;
}

static bool bIsPythonLifeCycleDynamic = false;
static FAutoConsoleVariableRef CVarIsPythonLifeCycleDynamic(TEXT("Engine.Python.IsPythonLifeCycleDynamic"), bIsPythonLifeCycleDynamic, TEXT("If true python will not be initialized on boot in the editor. This allow the project to control when python should be initialized or not."), ECVF_ReadOnly);

static bool bIsPythonInRestrictiveMode = false;
static FAutoConsoleVariableRef CVarIsPythonInRestrictiveMode(TEXT("Engine.Python.IsPythonInRestrictiveMode"), bIsPythonInRestrictiveMode, TEXT("If true python will be initialized in the restrive mode of the editor. This allow the project to control what is acessible to Python and is still a work in progress."));

static bool bIsEnabledByDefault = true;
static FAutoConsoleVariableRef CVarIsPythonEnabledByDefault(TEXT("Engine.Python.IsEnabledByDefault"), bIsEnabledByDefault, TEXT("True if Python is enabled by default (after checking any command line overrides), or False if it should be considered disabled. This must be set prior to OnPostEngineInit."));

static bool bIsContentBrowserIntegrationEnabledByDefault = false;
static FAutoConsoleVariableRef CVarIsContentBrowserIntegrationEnabledByDefault(TEXT("Engine.Python.IsContentBrowserIntegrationEnabledByDefault"), bIsContentBrowserIntegrationEnabledByDefault, TEXT("True if Python scripts are available in the Content Browser by default, unless overridden by PythonScriptPluginUserSettings. This must be set before Python is initialized."));

#if WITH_EDITOR
bool IsContentBrowserIntegrationEnabled()
{
	switch (GetDefault<UPythonScriptPluginUserSettings>()->EnableContentBrowserIntegrationOverride)
	{
		case EPythonContentBrowserIntegrationOverrideState::Enable:
			return true;

		case EPythonContentBrowserIntegrationOverrideState::Disable:
			return false;

		default:
			break;
	}

	return bIsContentBrowserIntegrationEnabledByDefault;
}
#endif	// WITH_EDITOR

bool IsPythonEnabled()
{
	if (FParse::Param(FCommandLine::Get(), TEXT("ForceEnablePython")))
	{
		UE_LOGF(LogPython, Log, "Python enabled via command-line flag '-ForceEnablePython'");
		return true;
	}

	if (FParse::Param(FCommandLine::Get(), TEXT("DisablePython")))
	{
		UE_LOGF(LogPython, Log, "Python disabled via command-line flag '-DisablePython'");
		return false;
	}

	if (IsRunningCommandlet())
	{
		TArray<FString> DisablePythonForCommandlets;
		GConfig->GetArray(TEXT("PythonScriptPlugin"), TEXT("DisablePythonForCommandlet"), DisablePythonForCommandlets, GEditorIni);

		FString RunningCommandletName;
		if (!DisablePythonForCommandlets.IsEmpty() && FParse::Value(FCommandLine::Get(), TEXT("-run="), RunningCommandletName))
		{
			auto CleanCommandletName = [](FString& InOutCommandletName)
			{
				const FStringView CommandletSuffix = TEXTVIEW("Commandlet");
				if (InOutCommandletName.EndsWith(CommandletSuffix))
				{
					InOutCommandletName.LeftChopInline(CommandletSuffix.Len(), EAllowShrinking::No);
				}
			};

			CleanCommandletName(RunningCommandletName);
			for (FString& DisablePythonForCommandlet : DisablePythonForCommandlets)
			{
				CleanCommandletName(DisablePythonForCommandlet);
				if (DisablePythonForCommandlet == RunningCommandletName)
				{
					UE_LOGF(LogPython, Log, "Python disabled via config setting 'DisablePythonForCommandlet'");
					return false;
				}
			}
		}
	}

	if (FParse::Param(FCommandLine::Get(), TEXT("EnablePython")))
	{
		UE_LOGF(LogPython, Log, "Python enabled via command-line flag '-EnablePython'");
		return true;
	}

	switch (GetDefault<UPythonScriptPluginUserSettings>()->EnablePythonOverride)
	{
		case EPythonEnabledOverrideState::Enable:
			UE_LOGF(LogPython, Log, "Python enabled via PythonScriptPluginUserSettings");
			return true;

		case EPythonEnabledOverrideState::Disable:
			UE_LOGF(LogPython, Log, "Python disabled via PythonScriptPluginUserSettings");
			return false;

		default:
			break;
	}

	if (UE::Python::Private::bIsEnabledByDefault)
	{
		UE_LOGF(LogPython, Log, "Python enabled via CVar 'Engine.Python.IsEnabledByDefault'");
		return true;
	}

	UE_LOGF(LogPython, Log, "Python disabled via CVar 'Engine.Python.IsEnabledByDefault'");
	return false;
}

void ShowPythonDisabledNotification()
{
	FMessageLog MessageLog("EditorErrors");
	MessageLog.SetCurrentPage(LOCTEXT("MessageLogPage", "Python"));
	
	const FText ErrorMessage = LOCTEXT("PythonCouldNotBeInitialized_Text", "Python could not be initialized and was disabled");

	MessageLog.Error(ErrorMessage);
	MessageLog.Info(LOCTEXT("PythonCouldNotBeInitialized_SubText", "See OutputLog for more information"));
	MessageLog.Notify(ErrorMessage, EMessageSeverity::Error, true /*bForce*/);
}

/**
 * Outside an editor process (a -game run, say), a plugin that declares modules but has none that auto-load in this process has none of the
 * code its Python startup script was written against, so the script can only fail. Editor-flavored processes (including commandlets
 * and cooked editors) always run theirs: nothing here changes what they did.
 * Plugins that declare no modules, or that are unknown to the plugin manager (a project's own content mount), always run theirs.
 */
static bool ShouldRunContentModuleStartupScript(const FString& InContentModuleName)
{
	if (GIsEditor)
	{
		return true;
	}

	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(InContentModuleName);
	// FindPlugin also returns discovered-but-disabled plugins; a content mount sharing such a name is not that plugin's content
	if (!Plugin || !Plugin->IsEnabled())
	{
		return true;
	}

	const TArray<FModuleDescriptor>& Modules = Plugin->GetDescriptor().Modules;
	return Modules.IsEmpty() || Modules.ContainsByPredicate([](const FModuleDescriptor& Module)
	{
		// LoadingPhase=None modules are never auto-loaded, so being eligible to load here says nothing about being loaded: only
		// count them if something has explicitly loaded them. Every other phase is loaded by the plugin manager when eligible.
		if (Module.LoadingPhase == ELoadingPhase::None)
		{
			return FModuleManager::Get().IsModuleLoaded(Module.Name);
		}
		return Module.IsLoadedInCurrentConfiguration();
	});
}

} // namespace UE::Python::Private

/** Util struct to set the sys.argv data for Python when executing a file with arguments */
struct FPythonScopedArgv
{
	FPythonScopedArgv(const TCHAR* InArgs)
	{
		if (InArgs && *InArgs)
		{
#if PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 11
			// Moved argv changes to direct sys.argv object access since PySys_SetArgv is deprecated
			// Make new list and set it to sys.argv
			FPyObjectPtr PyArgvList = FPyObjectPtr::StealReference(PyList_New(0));
			FString NextToken;
			while (FParse::Token(InArgs, NextToken, false))
			{
				FPyObjectPtr PyArg;
				PyConversion::Pythonize(NextToken, PyArg.Get(), PyConversion::ESetErrorState::No);
				PyList_Append(PyArgvList.Get(), PyArg.Get());
			}

			PySys_SetObject("argv", PyArgvList.Get());
#else
			FString NextToken;
			while (FParse::Token(InArgs, NextToken, false))
			{
				PyCommandLineArgs.Add(PyUtil::TCHARToPyApiBuffer(*NextToken));
			}

			PyCommandLineArgPtrs.Reserve(PyCommandLineArgs.Num());
			for (PyUtil::FPyApiBuffer& PyCommandLineArg : PyCommandLineArgs)
			{
				PyCommandLineArgPtrs.Add(PyCommandLineArg.GetData());
			}

			PySys_SetArgvEx(PyCommandLineArgPtrs.Num(), PyCommandLineArgPtrs.GetData(), 0);
#endif 
		}
	}

	~FPythonScopedArgv()
	{
#if PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 11
		FPyObjectPtr PyArgvList = UE::Python::Private::MakeEmptyArgvList();
		PySys_SetObject("argv", PyArgvList.Get());
#else
		PySys_SetArgvEx(1, UE::Python::Private::NullPyArgPtrs, 0);
#endif
	}

	TArray<PyUtil::FPyApiBuffer> PyCommandLineArgs;
	TArray<PyUtil::FPyApiChar*> PyCommandLineArgPtrs;
};

struct FScopedEncodingGuard
{
	FScopedEncodingGuard()
	{
		// Python 3 changes the console mode from O_TEXT to O_BINARY which affects other uses of the console
		// So change the console mode back to its current setting after Py_Initialize has been called
#if PLATFORM_WINDOWS
		// We call _setmode here to cache the current state
		CA_SUPPRESS(6031)
		fflush(stdin);
		StdInMode = _setmode(_fileno(stdin), _O_TEXT);
		CA_SUPPRESS(6031)
		fflush(stdout);
		StdOutMode = _setmode(_fileno(stdout), _O_TEXT);
		CA_SUPPRESS(6031)
		fflush(stderr);
		StdErrMode = _setmode(_fileno(stderr), _O_TEXT);
#endif	// PLATFORM_WINDOWS

#if PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 7
		// Python 3.7+ changes the C locale which affects functions using C string APIs
		// So change the C locale back to its current setting after Py_Initialize has been called
		if (const char* CurrentLocalePtr = setlocale(LC_ALL, nullptr))
		{
			CurrentLocale = ANSI_TO_TCHAR(CurrentLocalePtr);
		}
#endif	// PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 7
	}

	~FScopedEncodingGuard()
	{
#if PLATFORM_WINDOWS
		// We call _setmode here to restore the previous state
		if (StdInMode != -1)
		{
			CA_SUPPRESS(6031)
				fflush(stdin);
			CA_SUPPRESS(6031)
				_setmode(_fileno(stdin), StdInMode);
		}
		if (StdOutMode != -1)
		{
			CA_SUPPRESS(6031)
				fflush(stdout);
			CA_SUPPRESS(6031)
				_setmode(_fileno(stdout), StdOutMode);
		}
		if (StdErrMode != -1)
		{
			CA_SUPPRESS(6031)
				fflush(stderr);
			CA_SUPPRESS(6031)
				_setmode(_fileno(stderr), StdErrMode);
		}
#endif	// PLATFORM_WINDOWS

#if PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 7
		// We call setlocale here to restore the previous state
		if (!CurrentLocale.IsEmpty())
		{
			setlocale(LC_ALL, TCHAR_TO_ANSI(*CurrentLocale));
		}
#endif	// PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 7
	}

private:
	FString CurrentLocale;
#if PLATFORM_WINDOWS
	int StdErrMode = -1;
	int StdOutMode = -1;
	int StdInMode = -1;
#endif	// PLATFORM_WINDOWS
};

FPythonCommandExecutor::FPythonCommandExecutor(IPythonScriptPlugin* InPythonScriptPlugin)
	: PythonScriptPlugin(InPythonScriptPlugin)
{
}

FName FPythonCommandExecutor::StaticName()
{
	static const FName CmdExecName = TEXT("Python");
	return CmdExecName;
}

FName FPythonCommandExecutor::GetName() const
{
	return StaticName();
}

FText FPythonCommandExecutor::GetDisplayName() const
{
	return LOCTEXT("PythonCommandExecutorDisplayName", "Python");
}

FText FPythonCommandExecutor::GetDescription() const
{
	return LOCTEXT("PythonCommandExecutorDescription", "Execute Python scripts (including files)");
}

FText FPythonCommandExecutor::GetHintText() const
{
	return LOCTEXT("PythonCommandExecutorHintText", "Enter Python script or a filename");
}

void FPythonCommandExecutor::GetSuggestedCompletions(const TCHAR* Input, TArray<FConsoleSuggestion>& Out)
{
}

void FPythonCommandExecutor::GetExecHistory(TArray<FString>& Out)
{
	IConsoleManager::Get().GetConsoleHistory(TEXT("Python"), Out);
}

bool FPythonCommandExecutor::Exec(const TCHAR* Input)
{
	IConsoleManager::Get().AddConsoleHistoryEntry(TEXT("Python"), Input);

	UE_LOGF(LogPython, Log, "%ls", Input);

	PythonScriptPlugin->ExecPythonCommand(Input);

	return true;
}

bool FPythonCommandExecutor::AllowHotKeyClose() const
{
	return true;
}

bool FPythonCommandExecutor::AllowMultiLine() const
{
	return true;
}

FInputChord FPythonCommandExecutor::GetHotKey() const
{
#if WITH_EDITOR
	return FGlobalEditorCommonCommands::Get().OpenConsoleCommandBox->GetActiveChord(EMultipleKeyBindingIndex::Primary).Get();
#else
	return FInputChord();
#endif
}

FInputChord FPythonCommandExecutor::GetIterateExecutorHotKey() const
{
#if WITH_EDITOR
	return FGlobalEditorCommonCommands::Get().SelectNextConsoleExecutor->GetActiveChord(EMultipleKeyBindingIndex::Primary).Get();
#else
	return FInputChord();
#endif
}

FPythonREPLCommandExecutor::FPythonREPLCommandExecutor(IPythonScriptPlugin* InPythonScriptPlugin)
	: PythonScriptPlugin(InPythonScriptPlugin)
{
}

FName FPythonREPLCommandExecutor::StaticName()
{
	static const FName CmdExecName = TEXT("PythonREPL");
	return CmdExecName;
}

FName FPythonREPLCommandExecutor::GetName() const
{
	return StaticName();
}

FText FPythonREPLCommandExecutor::GetDisplayName() const
{
	return LOCTEXT("PythonREPLCommandExecutorDisplayName", "Python (REPL)");
}

FText FPythonREPLCommandExecutor::GetDescription() const
{
	return LOCTEXT("PythonREPLCommandExecutorDescription", "Execute a single Python statement and show its result");
}

FText FPythonREPLCommandExecutor::GetHintText() const
{
	return LOCTEXT("PythonREPLCommandExecutorHintText", "Enter a Python statement");
}

void FPythonREPLCommandExecutor::GetSuggestedCompletions(const TCHAR* Input, TArray<FConsoleSuggestion>& Out)
{
}

void FPythonREPLCommandExecutor::GetExecHistory(TArray<FString>& Out)
{
	IConsoleManager::Get().GetConsoleHistory(TEXT("PythonREPL"), Out);
}

bool FPythonREPLCommandExecutor::Exec(const TCHAR* Input)
{
	IConsoleManager::Get().AddConsoleHistoryEntry(TEXT("PythonREPL"), Input);

	UE_LOGF(LogPython, Log, "%ls", Input);

	FPythonCommandEx PythonCommand;
	PythonCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteStatement;
	PythonCommand.Command = Input;
	PythonScriptPlugin->ExecPythonCommandEx(PythonCommand);

	return true;
}

bool FPythonREPLCommandExecutor::AllowHotKeyClose() const
{
	return true;
}

bool FPythonREPLCommandExecutor::AllowMultiLine() const
{
	return true;
}

FInputChord FPythonREPLCommandExecutor::GetHotKey() const
{
#if WITH_EDITOR
	return FGlobalEditorCommonCommands::Get().OpenConsoleCommandBox->GetActiveChord(EMultipleKeyBindingIndex::Primary).Get();
#else
	return FInputChord();
#endif
}

FInputChord FPythonREPLCommandExecutor::GetIterateExecutorHotKey() const
{
#if WITH_EDITOR
	return FGlobalEditorCommonCommands::Get().SelectNextConsoleExecutor->GetActiveChord(EMultipleKeyBindingIndex::Primary).Get();
#else
	return FInputChord();
#endif
}

#if WITH_EDITOR
class FPythonCommandMenuImpl : public IPythonCommandMenu
{
public:
	FPythonCommandMenuImpl()
		: bRecentsFilesDirty(false)
	{
	}

	virtual void OnStartupMenu() override
	{
		LoadConfig();

		RegisterMenus();
	}

	virtual void OnShutdownMenu() override
	{
		UToolMenus::UnregisterOwner(this);

		// Write to file
		if (bRecentsFilesDirty)
		{
			SaveConfig();
			bRecentsFilesDirty = false;
		}
	}

	virtual void OnRunFile(const FString& InFile, bool bAdd) override
	{
		if (bAdd)
		{
			int32 Index = RecentsFiles.Find(InFile);
			if (Index != INDEX_NONE)
			{
				// If already in the list but not at the last position
				if (Index != RecentsFiles.Num() - 1)
				{
					RecentsFiles.RemoveAt(Index);
					RecentsFiles.Add(InFile);
					bRecentsFilesDirty = true;
				}
			}
			else
			{
				if (RecentsFiles.Num() >= MaxNumberOfFiles)
				{
					RecentsFiles.RemoveAt(0);
				}
				RecentsFiles.Add(InFile);
				bRecentsFilesDirty = true;
			}
		}
		else
		{
			if (RecentsFiles.RemoveSingle(InFile) > 0)
			{
				bRecentsFilesDirty = true;
			}
		}
	}

private:
	const TCHAR* STR_ConfigSection = TEXT("Python");
	const TCHAR* STR_ConfigDirectoryKey = TEXT("LastDirectory");
	const FName NAME_ConfigRecentsFilesyKey = TEXT("RecentsFiles");
	static const int32 MaxNumberOfFiles = 10;

	void LoadConfig()
	{
		RecentsFiles.Reset();

		GConfig->GetString(STR_ConfigSection, STR_ConfigDirectoryKey, LastDirectory, GEditorPerProjectIni);

		TArray<FString> List;
		GConfig->GetArray(STR_ConfigSection, *NAME_ConfigRecentsFilesyKey.ToString(), List, GEditorPerProjectIni);

		int32 ListNum = FMath::Min(List.Num(), MaxNumberOfFiles);

		RecentsFiles.Reserve(ListNum);
		// GetArray returns file order, with most recent first, but we want to insert oldest first
		for (int32 Index = 0; Index < ListNum; ++Index)
		{
			RecentsFiles.Add(List[ListNum - 1 - Index]);
		}
	}

	void SaveConfig() const
	{
		GConfig->SetString(STR_ConfigSection, STR_ConfigDirectoryKey, *LastDirectory, GEditorPerProjectIni);

		GConfig->RemoveKeyFromSection(STR_ConfigSection, NAME_ConfigRecentsFilesyKey, GEditorPerProjectIni);
		for (int32 Index = RecentsFiles.Num() - 1; Index >= 0; --Index)
		{
			GConfig->AddToSection(STR_ConfigSection, NAME_ConfigRecentsFilesyKey, RecentsFiles[Index], GEditorPerProjectIni);
		}

		GConfig->Flush(false);
	}

	void MakeRecentPythonScriptMenu(UToolMenu* InMenu)
	{
		FToolMenuOwnerScoped OwnerScoped(this);
		FToolMenuSection& Section = InMenu->AddSection("Files");
		for (int32 Index = RecentsFiles.Num() - 1; Index >= 0; --Index)
		{
			Section.AddMenuEntry(
				NAME_None,
				FText::FromString(RecentsFiles[Index]),
				FText::GetEmpty(),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateRaw(this, &FPythonCommandMenuImpl::Menu_ExecutePythonRecent, Index))
			);
		}

		FToolMenuSection& ClearSection = InMenu->AddSection("Clear");
		// Re-resolve "Files": the AddSection above can reallocate Sections and dangle the earlier ref.
		InMenu->FindOrAddSection("Files").AddMenuEntry(
			"ClearRecentPython",
			LOCTEXT("ClearRecentPython", "Clear Recent Python Scripts"),
			FText::GetEmpty(),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateRaw(this, &FPythonCommandMenuImpl::Menu_ClearRecentPython))
		);
	}

	void RegisterMenus()
	{
		FToolMenuOwnerScoped OwnerScoped(this);
		UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools");
		FToolMenuSection& Section = Menu->FindOrAddSection("Python", LOCTEXT("Python", "Python"));//, FToolMenuInsert("FileLoadAndSave", EToolMenuInsertType::After));
		Section.AddMenuEntry(
			"OpenPython",
			LOCTEXT("OpenPython", "Execute Python Script..."),
			LOCTEXT("OpenPythonTooltip", "Open a Python Script file and Execute it."),
			FSlateIcon(FPythonScriptPluginEditorStyle::Get().GetStyleSetName(), "Icons.PythonExecute"),
			FUIAction(FExecuteAction::CreateRaw(this, &FPythonCommandMenuImpl::Menu_ExecutePython))
		);
		Section.AddSubMenu(
			"RecentPythonsSubMenu",
			LOCTEXT("RecentPythonsSubMenu", "Recent Python Scripts"),
			LOCTEXT("RecentPythonsSubMenu_ToolTip", "Select a recent Python Script file and Execute it."),
			FNewToolMenuDelegate::CreateRaw(this, &FPythonCommandMenuImpl::MakeRecentPythonScriptMenu), false,
			FSlateIcon(FPythonScriptPluginEditorStyle::Get().GetStyleSetName(), "Icons.PythonRecent")
		);
	}

	void Menu_ExecutePythonRecent(int32 Index)
	{
		if (RecentsFiles.IsValidIndex(Index))
		{
			FString PyCopied = RecentsFiles[Index];
			GEngine->Exec(NULL, *FString::Printf(TEXT("py \"%s\""), *PyCopied));
		}
	}

	void Menu_ClearRecentPython()
	{
		if (RecentsFiles.Num() > 0)
		{
			RecentsFiles.Reset();
			bRecentsFilesDirty = true;
		}
	}

	void Menu_ExecutePython()
	{
		TArray<FString> OpenedFiles;
		FString DefaultDirectory = LastDirectory;

		IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
		if (DesktopPlatform)
		{
			bool bOpened = DesktopPlatform->OpenFileDialog(
				FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
				LOCTEXT("ExecutePython", "Execute Python Script").ToString(),
				DefaultDirectory,
				TEXT(""),
				TEXT("Python files|*.py|"),
				EFileDialogFlags::None,
				OpenedFiles
			);

			if (bOpened && OpenedFiles.Num() > 0)
			{
				if (DefaultDirectory != LastDirectory)
				{
					LastDirectory = DefaultDirectory;
					bRecentsFilesDirty = true;
				}

				GEngine->Exec(NULL, *FString::Printf(TEXT("py \"%s\""), *OpenedFiles.Last()));
			}
		}
	}

private:

	TArray<FString> RecentsFiles;
	FString LastDirectory;

	bool bRecentsFilesDirty;
};
#endif // WITH_EDITOR

#endif	// WITH_PYTHON

FPythonScriptPlugin::FPythonScriptPlugin()
#if WITH_PYTHON
	: CmdExec(this)
	, CmdREPLExec(this)
#endif	// WITH_PYTHON
{
}

bool FPythonScriptPlugin::IsPythonAvailable() const
{
#if WITH_PYTHON
	return bIsEnabled;
#else
	return false;
#endif
}

bool FPythonScriptPlugin::IsPythonConfigured() const
{
#if WITH_PYTHON
	return bIsConfigured;
#else
	return false;
#endif
}

bool FPythonScriptPlugin::IsPythonInitialized() const
{
#if WITH_PYTHON
	return bIsFullyInitialized;
#else
	return false;
#endif
}

bool FPythonScriptPlugin::ForceEnablePythonAtRuntime(UE::FSourceLocation Location)
{
	return ForceEnablePythonAtRuntime(UE::SourceLocation::Full(Location).ToString());
}

bool FPythonScriptPlugin::ForceEnablePythonAtRuntime(const FString& Location)
{
#if WITH_PYTHON
	if (!bIsForceEnabledAtRuntime)
	{
		// Promote the log to a warning if called when Python is disabled by default, or was explicitly disabled by the user
		if (!UE::Python::Private::bIsEnabledByDefault || GetDefault<UPythonScriptPluginUserSettings>()->EnablePythonOverride == EPythonEnabledOverrideState::Disable)
		{
			UE_LOGF(LogPython, Warning, "Python enabled via IPythonScriptPlugin::ForceEnablePythonAtRuntime: %ls", *Location);
		}
		else
		{
			UE_LOGF(LogPython, Log, "Python enabled via IPythonScriptPlugin::ForceEnablePythonAtRuntime: %ls", *Location);
		}
		bIsForceEnabledAtRuntime = true;

		if (bIsConfigured && !bIsInterpreterInitialized)
		{
			// ForceEnablePythonAtRuntime was called after OnPostEngineInit, so re-run this now that bIsForceEnabledAtRuntime is true
			ConfigureAndInitializePython();
			if (bIsInterpreterInitialized && bHasTicked)
			{
				// If we've already ticked once, then we can also run the start-up scripts
				RunStartupScripts();
			}
		}
	}
	return true;
#else
	return false;
#endif
}

void FPythonScriptPlugin::ForceDisablePythonAtRuntime(UE::FSourceLocation Location)
{
#if WITH_PYTHON
	if (!ActiveContentModuleStack.IsEmpty() || !UnloadingPythonContentModules.IsEmpty() || bProcessingDeferredContentModuleUnloads || bProcessingDeferredPythonContentMounts || ContentModuleEventDispatchDepth > 0)
	{
		FScriptExceptionHandler::Get().HandleException(ELogVerbosity::Error, TEXT("Cannot shut down Python from an active content module lifecycle operation."), TEXT(""));
		return;
	}
	if (bIsInterpreterInitialized)
	{
		{
			FPyScopedGIL GIL;
			if (PyEval_GetFrame())
			{
				FScriptExceptionHandler::Get().HandleException(ELogVerbosity::Error, TEXT("Cannot shut down Python while a Python script is executing."), TEXT(""));
				return;
			}
		}
		const FString CallerLocation = UE::SourceLocation::Full(Location).ToString();
		if (!UE::Python::Private::bIsEnabledByDefault || !UE::Python::Private::bIsPythonLifeCycleDynamic)
		{
			UE_LOGF(LogPython, Warning, "Python disabled via IPythonScriptPlugin::DisablePythonAtRuntime: %ls", *CallerLocation);
		}
		else
		{
			UE_LOGF(LogPython, Log, "Python disabled via IPythonScriptPlugin::DisablePythonAtRuntime: %ls", *CallerLocation);
		}

		ShutdownPython();
		bIsForceEnabledAtRuntime = false;
	}
#endif
}

bool FPythonScriptPlugin::ExecPythonCommand(const TCHAR* InPythonCommand)
{
	FPythonCommandEx PythonCommand;
	PythonCommand.Command = InPythonCommand;
	return ExecPythonCommandEx(PythonCommand);
}

bool FPythonScriptPlugin::ExecPythonCommandEx(FPythonCommandEx& InOutPythonCommand)
{
#if WITH_PYTHON
	if (!IsPythonAvailable())
#endif
	{
		InOutPythonCommand.CommandResult = TEXT("Python is not available!");
		ensureAlwaysMsgf(false, TEXT("%s"), *InOutPythonCommand.CommandResult);
		return false;
	}

#if WITH_PYTHON
	if (!bIsInterpreterInitialized)
	{
		InOutPythonCommand.CommandResult =
			TEXT("Attempt to execute python command before PythonScriptPlugin is initialized. Ensure your call is after OnPythonInitialized.");

		UE_LOGF(LogPython, Warning, "%ls", *InOutPythonCommand.CommandResult);
		return false;
	}

	// Keep the script exception handler bound for the whole command, rather than per function call
	UE::Python::Private::FScriptExceptionScope ScriptExceptionScope(UE::Python::Private::FScriptExceptionScope::EMode::Bind);

	if (InOutPythonCommand.ExecutionMode == EPythonCommandExecutionMode::ExecuteFile)
	{
		// The EPythonCommandExecutionMode::ExecuteFile name is misleading as it is used to run literal code or a .py file. Detect
		// if the user supplied a .py files. The command can have the python pathname with spaces, command line parameter(s) and could be quoted.
		//   C:\My Scripts\Test.py -param1 -param2     -> Ok
		//   "C:\My Scripts\Test.py  " -param1 -param2 -> Ok
		//   "C:\My Scripts\Test.py"-param1 -param2    -> Ok
		//   C:\My Scripts\Test.py "param with spaces" -> OK
		//   C:\My Scripts\Test.py-param1 -param2      -> Error missing a space between .py and -param1
		//   "C:\My Scripts\Test.py                    -> Error missing closing quote.
		//   C:\My Scripts\Test.py  "                  -> Error missing opening quote.
		//   test_wrapper_types.py                     -> Search the 'sys.path' to find the script.
		auto TryExtractPathnameAndCommand = [&InOutPythonCommand](FString& OutExtractedFilename, FString& OutExtractedCommand) -> bool
		{
			const TCHAR* PyFileExtension = TEXT(".py");
			int32 Pos = UE::String::FindFirst(InOutPythonCommand.Command, PyFileExtension);
			if (Pos == INDEX_NONE)
			{
				return false; // no .py file extension found.
			}

			int32 EndPathnamePos = Pos + FCString::Strlen(PyFileExtension);
			OutExtractedFilename = InOutPythonCommand.Command.Left(EndPathnamePos);
			bool bCommandQuoted = false;
			
			// The caller may quote the pathname if it contains space(s). Trim a leading quote, if any. (Any trailing quote is already removed by the Left() command).
			if (OutExtractedFilename.StartsWith(TEXT("\"")))
			{
				OutExtractedFilename.RemoveAt(0);
				bCommandQuoted = true;
			}

			// If the pathname started with a quote, expect a closing quote after the .py.
			if (bCommandQuoted)
			{
				if (EndPathnamePos == InOutPythonCommand.Command.Len())
				{
					return false; // Missing the closing quote.
				}

				// Scan after the .py to find the closing quote.
				for (int32 CurrPos = EndPathnamePos; CurrPos < InOutPythonCommand.Command.Len(); ++CurrPos)
				{
					if (InOutPythonCommand.Command[CurrPos] == TEXT('\"'))
					{
						EndPathnamePos = CurrPos + 1; // +1 to put the end just after the quote like a std::end() iterator.
						break;
					}
					else if (FChar::IsWhitespace(InOutPythonCommand.Command[CurrPos]))
					{
						continue; // It is legal to have blank space after the .py.
					}
					else
					{
						return false; // Invalid character found after .py.
					}
				}
			}
			// Some characters appears after the .py
			else if (EndPathnamePos < InOutPythonCommand.Command.Len() && !FChar::IsWhitespace(InOutPythonCommand.Command[EndPathnamePos]))
			{
				return false; // Some non-blank characters are there and we don't expect a closing quote. This is not a valid command Ex: C:\MyScript.py-t
			}

			// Quote/re-quote the command. This allows Python to set sys.argv/sys.argc property if the pathname contains space. (So parts of the pathname are not interpreted as arguments)
			OutExtractedCommand = FString::Printf(TEXT("\"%s\""), *OutExtractedFilename);

			// Append the arguments (if any).
			if (EndPathnamePos < InOutPythonCommand.Command.Len())
			{
				OutExtractedCommand += InOutPythonCommand.Command.Mid(EndPathnamePos);
			}

			return true; // Pathname, command and argument were successfully parsed.
		};

		FString ExtractedFilename;
		FString ExtractedCommand;

		if (TryExtractPathnameAndCommand(ExtractedFilename, ExtractedCommand))
		{
			return RunFile(*ExtractedFilename, *ExtractedCommand, InOutPythonCommand);
		}
		else
		{
			return RunString(InOutPythonCommand);
		}
	}
	else
	{
		return RunString(InOutPythonCommand);
	}	
#endif	// WITH_PYTHON
}

FString FPythonScriptPlugin::GetInterpreterExecutablePath() const
{
#if WITH_PYTHON
	return PyUtil::GetInterpreterExecutablePath();
#else	// WITH_PYTHON
	return FString();
#endif	// WITH_PYTHON
}

FSimpleMulticastDelegate& FPythonScriptPlugin::OnPythonConfigured()
{
	return OnPythonConfiguredDelegate;
}

FSimpleMulticastDelegate& FPythonScriptPlugin::OnPythonInitialized()
{
	return OnPythonInitializedDelegate;
}

FSimpleMulticastDelegate& FPythonScriptPlugin::OnPythonShutdown()
{
	return OnPythonShutdownDelegate;
}

FOnPythonResolveMissingUnrealName& FPythonScriptPlugin::OnResolveMissingUnrealName()
{
	return OnResolveMissingUnrealNameDelegate;
}

void FPythonScriptPlugin::ReportUnresolvedMakeBreakFunctions()
{
#if WITH_PYTHON
	// A failed initialization can leave the interpreter up and the GIL held, so don't construct the registry (an FGCObject) then
	if (IsPythonAvailable())
	{
		FPyWrapperTypeRegistry::Get().ReportUnresolvedMakeBreakFuncs();
	}
#endif	// WITH_PYTHON
}

FOnPythonContentModuleEvent& FPythonScriptPlugin::OnPythonContentModuleLoaded()
{
	return OnPythonContentModuleLoadedDelegate;
}

FDelegateHandle FPythonScriptPlugin::RegisterOnPythonContentModuleLoaded(FOnPythonContentModuleEvent::FDelegate&& Callback)
{
	check(IsInGameThread());
#if WITH_PYTHON
	TArray<TPair<FString, uint64>> LoadedContentModules;
	for (const int32 ContentModuleIndex : GetPythonContentModuleIndicesInLoadOrder())
	{
		const FPythonContentModule& ContentModule = PythonContentModules[ContentModuleIndex];
		if (ContentModule.bLoaded && !ContentModule.bPendingUnload)
		{
			LoadedContentModules.Emplace(ContentModule.Info.Name, ContentModule.Generation);
		}
	}
#endif	// WITH_PYTHON

	// Replay and nested broadcasts must share the same stateful delegate instance.
	const TSharedRef<FOnPythonContentModuleEvent::FDelegate> SharedCallback = MakeShared<FOnPythonContentModuleEvent::FDelegate>(MoveTemp(Callback));
	const FDelegateHandle Handle = OnPythonContentModuleLoadedDelegate.AddLambda([SharedCallback](const FPythonContentModuleInfo& ContentModule)
	{
		SharedCallback->ExecuteIfBound(ContentModule);
	});
#if WITH_PYTHON
	for (const TPair<FString, uint64>& LoadedContentModule : LoadedContentModules)
	{
		const int32 ContentModuleIndex = FindPythonContentModuleIndex(LoadedContentModule.Key);
		if (ContentModuleIndex == INDEX_NONE)
		{
			continue;
		}
		const FPythonContentModule& ContentModule = PythonContentModules[ContentModuleIndex];
		if (ContentModule.Generation != LoadedContentModule.Value || !ContentModule.bLoaded || ContentModule.bPendingUnload)
		{
			continue;
		}

		// Nested loads can reallocate PythonContentModules while the callback is using its argument.
		const FPythonContentModuleInfo ContentModuleInfo = ContentModule.Info;
		TGuardValue<int32> DispatchGuard(ContentModuleEventDispatchDepth, ContentModuleEventDispatchDepth + 1);
		SharedCallback->ExecuteIfBound(ContentModuleInfo);
	}
#endif	// WITH_PYTHON
	return Handle;
}

FOnPythonContentModuleEvent& FPythonScriptPlugin::OnPythonContentModuleUnloading()
{
	return OnPythonContentModuleUnloadingDelegate;
}

FOnPythonContentModuleEvent& FPythonScriptPlugin::OnPythonContentModuleUnloaded()
{
	return OnPythonContentModuleUnloadedDelegate;
}

void FPythonScriptPlugin::GetPythonContentModules(TArray<FPythonContentModuleInfo>& OutContentModules) const
{
#if WITH_PYTHON
	for (const int32 ContentModuleIndex : GetPythonContentModuleIndicesInLoadOrder())
	{
		const FPythonContentModule& ContentModule = PythonContentModules[ContentModuleIndex];
		if (ContentModule.bLoaded)
		{
			OutContentModules.Add(ContentModule.Info);
		}
	}
#endif	// WITH_PYTHON
}

bool FPythonScriptPlugin::LoadPythonContentModule(const FString& InContentModuleName)
{
#if WITH_PYTHON
	check(IsInGameThread());
	if (!bIsInterpreterInitialized || !PyUtil::IsValidPythonContentModuleName(InContentModuleName)
		|| UnloadingPythonContentModules.Contains(InContentModuleName))
	{
		return false;
	}
	const int32 ContentModuleIndex = FindPythonContentModuleIndex(InContentModuleName);
	if (ContentModuleIndex != INDEX_NONE)
	{
		if (PythonContentModules[ContentModuleIndex].bPendingUnload)
		{
			return false;
		}
		if (bIsFullyInitialized)
		{
			CompletePythonContentModuleLoad(InContentModuleName, BuildStartupScriptPermissionList());
		}
		return true;
	}
	const FString MountPoint = TEXT("/") + InContentModuleName;
	if (!FPackageName::MountPointExists(MountPoint))
	{
		return false;
	}
	return RegisterPythonContentModuleFromMountPoint(MountPoint, FPackageName::LongPackageNameToFilename(MountPoint / TEXT("")));
#else
	return false;
#endif
}

bool FPythonScriptPlugin::UnloadPythonContentModule(const FString& InContentModuleName)
{
	return UnloadPythonContentModules(MakeArrayView(&InContentModuleName, 1)) > 0;
}

int32 FPythonScriptPlugin::UnloadPythonContentModules(TConstArrayView<FString> InContentModuleNames)
{
#if WITH_PYTHON
	TArray<FString> ContentModuleNames;
	ContentModuleNames.Reserve(InContentModuleNames.Num());
	for (const FString& ContentModuleName : InContentModuleNames)
	{
		if (PyUtil::IsValidPythonContentModuleName(ContentModuleName) && FindPythonContentModuleIndex(ContentModuleName) != INDEX_NONE)
		{
			ContentModuleNames.Add(ContentModuleName);
		}
	}
	return TeardownPythonContentModules(ContentModuleNames, /*bInterpreterShuttingDown*/false).Num();
#else
	return 0;
#endif
}

void FPythonScriptPlugin::StartupModule()
{
#if WITH_EDITOR
	FEditorPythonExecuter::OnStartupModule();
#endif

#if WITH_PYTHON
	LLM_SCOPE_BYNAME(TEXT("PythonScriptPlugin"));

	FCoreDelegates::GetOnPostEngineInit().AddRaw(this, &FPythonScriptPlugin::OnPostEngineInit);
	IPluginManager::Get().OnLoadingPhaseComplete().AddRaw(this, &FPythonScriptPlugin::OnLoadingPhaseComplete);
#endif	// WITH_PYTHON
}

#if WITH_PYTHON
void FPythonScriptPlugin::OnPostEngineInit()
{
	TickOnceHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float DeltaTime)
	{
		bHasTicked = true;
		return false;
	}));

#if WITH_EDITOR
	// Register a menu handler to enable Python if it is currently disabled at runtime
	if (UToolMenus::IsToolMenuUIEnabled())
	{
		static const FName MenuName = "OutputLog.ConsoleInputBox.CmdExecMenu";
		if (UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(MenuName))
		{
			Menu->AddDynamicSection("DynamicPythonInit", FNewToolMenuDelegate::CreateLambda([](UToolMenu* InMenu)
			{
				FPythonScriptPlugin* This = FPythonScriptPlugin::Get();

				if (This->IsPythonConfigured() && !This->IsPythonAvailable())
				{
					FToolMenuSection& Section = InMenu->AddSection("PythonInit");
					Section.AddMenuEntry(
						"EnablePython",
						LOCTEXT("Menu.EnablePython.Label", "Enable Python"),
						LOCTEXT("Menu.EnablePython.ToolTip", "Enable Python for the current editor session.\nTo enable Python permanently, see 'Editor Preferences -> Python -> Enable Python Override'."),
						FSlateIcon(),
						FUIAction(
							FExecuteAction::CreateLambda([This] { This->ForceEnablePythonAtRuntime(); }),
							FCanExecuteAction::CreateLambda([] { return true; })
						),
						EUserInterfaceActionType::Button
					);
				}
			}));
		}
	}
#endif

	ConfigureAndInitializePython();
}

void FPythonScriptPlugin::ConfigureAndInitializePython()
{
	LLM_SCOPE_BYNAME(TEXT("PythonScriptPlugin"));

	// Determine whether Python is enabled in OnPostEngineInit so that other things have time to override the CVar
	// IsPythonAvailable() will always return false prior to configuring bIsEnabled
	bIsEnabled = bIsForceEnabledAtRuntime || UE::Python::Private::IsPythonEnabled();
	
	bIsConfigured = true;
	OnPythonConfiguredDelegate.Broadcast();
	OnPythonConfiguredDelegate.Clear();

	if (UE::Python::Private::bIsPythonLifeCycleDynamic && !bIsForceEnabledAtRuntime)
	{
		return;
	}

	if (!IsPythonAvailable())
	{
		return;
	}

	if (!InitializePython())
	{
		bIsEnabled = false;
		UE_LOGF(LogPython, Error, "Python could not be initialized and was disabled.")
		if (!FApp::IsUnattended() && !IsRunningCommandlet() && !GIsRunningUnattendedScript)
		{
			FDelayedAutoRegisterHelper(EDelayedRegisterRunPhase::EndOfEngineInit, &UE::Python::Private::ShowPythonDisabledNotification);
		}
		return;
	}

	IModularFeatures::Get().RegisterModularFeature(IConsoleCommandExecutor::ModularFeatureName(), &CmdExec);
	IModularFeatures::Get().RegisterModularFeature(IConsoleCommandExecutor::ModularFeatureName(), &CmdREPLExec);

	check(!RemoteExecution);
	RemoteExecution = MakeUnique<FPythonScriptRemoteExecution>(this);

	FCoreDelegates::OnPreExit.AddRaw(this, &FPythonScriptPlugin::ShutdownPython);

#if WITH_EDITOR
	FPythonScriptPluginEditorStyle::Get();
	if (UToolMenus::IsToolMenuUIEnabled())
	{
		CmdMenu = MakeUnique<FPythonCommandMenuImpl>();
		CmdMenu->OnStartupMenu();

		UToolMenus::Get()->RegisterStringCommandHandler("Python", FToolMenuExecuteString::CreateLambda([this](const FString& InString, const FToolMenuContext& InContext) {
			ExecPythonCommand(*InString);
		}));
	}
#endif // WITH_EDITOR
}

#endif // WITH_PYTHON

void FPythonScriptPlugin::ShutdownModule()
{
#if WITH_EDITOR
	FEditorPythonExecuter::OnShutdownModule();
	FCoreDelegates::GetOnPostEngineInit().RemoveAll(this);
#endif

#if WITH_PYTHON
	IPluginManager::Get().OnLoadingPhaseComplete().RemoveAll(this);
	ShutdownPython();
#endif	// WITH_PYTHON
}

bool FPythonScriptPlugin::Exec_Runtime(UWorld* InWorld, const TCHAR* Cmd, FOutputDevice& Ar)
{
#if WITH_PYTHON
	if (FParse::Command(&Cmd, TEXT("PY")))
	{
		if (IsPythonInitialized())
		{
			ExecPythonCommand(Cmd);
		}
		else
		{
			DeferredCommands.Add(Cmd);
		}
		return true;
	}
#endif	// WITH_PYTHON
	return false;
}

#if WITH_EDITOR

void FPythonScriptPlugin::PreChange(const UUserDefinedEnum* Enum, FEnumEditorUtils::EEnumEditorChangeInfo Info)
{
}

void FPythonScriptPlugin::PostChange(const UUserDefinedEnum* Enum, FEnumEditorUtils::EEnumEditorChangeInfo Info)
{
#if WITH_PYTHON
	OnAssetUpdated(Enum);
#endif //WITH_PYTHON
}

void FPythonScriptPlugin::PreChange(const UUserDefinedStruct* Struct, FStructureEditorUtils::EStructureEditorChangeInfo Info)
{
#if WITH_PYTHON
	// Python structs and containers of this struct keep the layout they were created with, and the recompile reuses this struct object.
	// Release them now, while the old layout is still valid to destroy, so they cannot be read or destroyed with the new one.
	// This listener lives as long as the module, so Python may not be running. Wrappers exist as soon as the interpreter is up, before the startup scripts have finished
	if (bIsInterpreterInitialized && !bIsShuttingDown && Info != FStructureEditorUtils::EStructureEditorChangeInfo::DefaultValueChanged)
	{
		FPyScopedGIL GIL;
		FPyWrapperTypeRegistry::Get().InvalidateInstancesOfStruct(Struct);
	}
#endif //WITH_PYTHON
}

void FPythonScriptPlugin::PostChange(const UUserDefinedStruct* Struct, FStructureEditorUtils::EStructureEditorChangeInfo Info)
{
#if WITH_PYTHON
	OnAssetUpdated(Struct);
#endif //WITH_PYTHON
}

#endif // WITH_EDITOR

IPythonAdditionalPaths& FPythonScriptPlugin::GetAdditionalPathsInterface()
{
	return FPythonAdditionalPaths::Get();
}

void FPythonScriptPlugin::AddStartupScriptAllowPath(const FName Owner, const FString& Path)
{
	AddStartupScriptAllowPaths(Owner, TConstArrayView<FString>(&Path, 1));
}

void FPythonScriptPlugin::AddStartupScriptAllowPaths(const FName Owner, TConstArrayView<FString> Paths)
{
#if WITH_PYTHON
	check(IsInGameThread());
	if (Paths.IsEmpty())
	{
		return;
	}
	for (const FString& Path : Paths)
	{
		StartupScriptAllowedPaths.AddAllowListItem(Owner, Path);
	}

	AdmitPermittedPythonContentModules();
	if (bIsFullyInitialized)
	{
		RunPendingContentModuleStartupScripts();
	}
#endif	// WITH_PYTHON
}

void FPythonScriptPlugin::SetStartupScriptAllowPaths(const FName Owner, TConstArrayView<FString> Paths)
{
#if WITH_PYTHON
	check(IsInGameThread());
	StartupScriptAllowedPaths.UnregisterOwner(Owner);
	for (const FString& Path : Paths)
	{
		StartupScriptAllowedPaths.AddAllowListItem(Owner, Path);
	}
	ReconcilePythonContentModulePermissions();
#endif	// WITH_PYTHON
}

void FPythonScriptPlugin::RemoveStartupScriptAllowPath(const FName Owner)
{
#if WITH_PYTHON
	check(IsInGameThread());
	StartupScriptAllowedPaths.UnregisterOwner(Owner);
#endif	// WITH_PYTHON
}

void FPythonScriptPlugin::RegisterPythonContentAllowAllOverride(const FName Owner)
{
#if WITH_PYTHON
	check(IsInGameThread());
	StartupScriptAllowAllOwners.Add(Owner);

	AdmitPermittedPythonContentModules();
	if (bIsFullyInitialized)
	{
		RunPendingContentModuleStartupScripts();
	}
#endif	// WITH_PYTHON
}

void FPythonScriptPlugin::UnregisterPythonContentAllowAllOverride(const FName Owner)
{
#if WITH_PYTHON
	check(IsInGameThread());
	if (StartupScriptAllowAllOwners.Remove(Owner) > 0 && StartupScriptAllowAllOwners.IsEmpty())
	{
		ReconcilePythonContentModulePermissions();
	}
#endif	// WITH_PYTHON
}

#if WITH_PYTHON

bool FPythonScriptPlugin::InitializePython()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::InitializePython)

	bIsInterpreterInitialized = true;

	FScopedSlowTask SlowTask(1, LOCTEXT("InitializingPython", "Initializing Python..."));
	SlowTask.Visibility = ESlowTaskVisibility::Important; // this function can be very slow, users will benefit from our messages
	SlowTask.MakeDialog();

	const UPythonScriptPluginSettings* PythonPluginSettings = GetDefault<UPythonScriptPluginSettings>();

	// HACK: This env var must be cleared or it carries into python subprocesses and python sys.executable detection breaking venvs
	FPlatformMisc::SetEnvironmentVar(TEXT("PYTHONEXECUTABLE"),TEXT(""));

	// Set-up the correct program name
	{
		FString ProgramName = FPlatformProcess::GetCurrentWorkingDirectory() / FPlatformProcess::ExecutableName(false);
		FPaths::NormalizeFilename(ProgramName);
		PyProgramName = PyUtil::TCHARToPyApiBuffer(*ProgramName);
	}

	// Set-up the path that Python reports as sys.executable. The path names the Python interpreter, so a script, or
	// a module such as multiprocessing, that starts a child process from sys.executable runs Python
	{
		PyExecutablePath = PyUtil::TCHARToPyApiBuffer(*PyUtil::GetInterpreterExecutablePath());
	}

	// Set-up the correct home path
	{
		// Build the full Python directory (UE_PYTHON_DIR may be relative to the engine directory for portability)
		FString PythonDir = UTF8_TO_TCHAR(UE_PYTHON_DIR);
		PythonDir.ReplaceInline(TEXT("{ENGINE_DIR}"), *FPaths::EngineDir(), ESearchCase::CaseSensitive);
		FPaths::NormalizeDirectoryName(PythonDir);
		FPaths::RemoveDuplicateSlashes(PythonDir);
		PyHomePath = PyUtil::TCHARToPyApiBuffer(*PythonDir);
	}

	// Initialize the Python interpreter
	{
		static_assert(PY_MAJOR_VERSION >= 3, "Unreal Engine Python integration doesn't support versions prior to Python 3.x");
		UE_LOGF(LogPython, Log, "Using Python %d.%d.%d", PY_MAJOR_VERSION, PY_MINOR_VERSION, PY_MICRO_VERSION);

#if PLATFORM_MAC
		if (FPlatformMisc::IsDebuggerPresent())
		{
			// Mac can leave fds 0-2 attached to a revoked pty; any I/O on a revoked
			// fd (even fstat) fails with EBADF, aborting CPython's init_sys_streams. Re-point dead
			// std fds at /dev/null so Python's stream init can succeed.
			for (int32 StdFd = 0; StdFd <= 2; ++StdFd)
			{
				struct stat StdFdStat;
				if (fstat(StdFd, &StdFdStat) != 0 && errno == EBADF)
				{
					const int32 NullFd = open("/dev/null", StdFd == STDIN_FILENO ? O_RDONLY : O_WRONLY);
					if (NullFd != -1 && NullFd != StdFd)
					{
						dup2(NullFd, StdFd);
						close(NullFd);
					}
				}
			}
		}
#endif	// PLATFORM_MAC

		FScopedEncodingGuard EncodingGuard;

		// Check if the interpreter is should run in isolation mode.
		int IsolatedInterpreterFlag = PythonPluginSettings->bIsolateInterpreterEnvironment ? 1 : 0;

#if PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 11
		// Pre-initialize python with utf-8 encoding and possibly isolated mode
		PyPreConfig PreConfig;
		PyPreConfig_InitIsolatedConfig(&PreConfig);

		PreConfig.parse_argv = 0;
		PreConfig.utf8_mode = 1;
		PreConfig.isolated = IsolatedInterpreterFlag;
		PreConfig.use_environment = !IsolatedInterpreterFlag;

		if (PyStatus Status = Py_PreInitialize(&PreConfig);
			!ensure(!PyStatus_Exception(Status)))
		{
			PyUtil::LogPythonError();
			UE_LOGF(LogPython, Error, "Py_PreInitialize failed! Error: '%s'. Python will be disabled.", Status.err_msg)
			return false;
		}

		// Create empty init config
		PyConfig_InitIsolatedConfig(&ModulePyConfig);
		ModulePyConfig.use_environment = !IsolatedInterpreterFlag;
#else
		Py_IgnoreEnvironmentFlag = IsolatedInterpreterFlag; // If not zero, ignore all PYTHON* environment variables, e.g. PYTHONPATH, PYTHONHOME, that might be set.
#endif

#if PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 11
		ModulePyConfig.isolated = IsolatedInterpreterFlag;
		ModulePyConfig.stdio_encoding = Utf8String.GetData();
#elif PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 4
		Py_IsolatedFlag = IsolatedInterpreterFlag; // If not zero, sys.path contains neither the script's directory nor the user's site-packages directory.
		Py_SetStandardStreamEncoding("utf-8", nullptr);
#endif	// PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 4

#if PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 11
		ModulePyConfig.program_name = PyProgramName.GetData();
		ModulePyConfig.executable = PyExecutablePath.GetData();
		ModulePyConfig.home = PyHomePath.GetData();
		ModulePyConfig.install_signal_handlers = 0;
		ModulePyConfig.safe_path = 0;
#if UE59_COMPAT // Bytecode cache location (Engine.Python.PycachePrefix)
		static PyUtil::FPyApiBuffer PyCachePrefix;
		if (const FString Prefix = UE59GetPycachePrefix(); !Prefix.IsEmpty())
		{
			PyCachePrefix = PyUtil::TCHARToPyApiBuffer(*Prefix);
			ModulePyConfig.pycache_prefix = PyCachePrefix.GetData();
			UE_LOG(LogPython, Log, TEXT("Python bytecode cache: %s"), *Prefix);
		}
#endif

		if (PyStatus Status = Py_InitializeFromConfig(&ModulePyConfig);
			!ensure(!PyStatus_Exception(Status)))
		{
			PyUtil::LogPythonError();
			UE_LOGF(LogPython, Error, "Py_InitializeFromConfig failed! Error: '%s'. Python will be disabled.", Status.err_msg)
			return false;
		}
#else
		Py_SetProgramName(PyProgramName.GetData());
		Py_SetPythonHome(PyHomePath.GetData());
		Py_InitializeEx(0); // 0 so Python doesn't override any signal handling
#endif

#if PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION < 7
		// NOTE: Since 3.7, those functions are called by Py_InitializeEx()
		// 
		// Ensure Python supports multiple threads via the GIL, as UE GC runs over multiple threads, 
		// which may invoke FPyReferenceCollector::AddReferencedObjects on a background thread...
		if (!PyEval_ThreadsInitialized())
		{
			PyEval_InitThreads();
		}
#endif // PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION < 7
	}
	
	// Setup UE conventions for the embedded interpreter environment
	{
#if PY_MAJOR_VERSION >=3 && PY_MINOR_VERSION >= 11
		// Set default argv to [""]
		FPyObjectPtr PyArgvList = UE::Python::Private::MakeEmptyArgvList();
		if (!ensure(PySys_SetObject("argv", PyArgvList.Get()) == 0))
		{
			PyUtil::LogPythonError();
			UE_LOGF(LogPython, Error, "PySys_SetObject(\"argv\") failed! Python will be disabled.")
			return false;
		}
#else
		PySys_SetArgvEx(1, UE::Python::Private::NullPyArgPtrs, 0);
#endif

		// Enable developer warnings if requested
		if (IsDeveloperModeEnabled())
		{
			PyUtil::EnableDeveloperWarnings();
			ensure(!PyUtil::LogPythonError());
		}

		// Check if the user wants type hinting. (In the stub and/or Docstrings).
		PyGenUtil::SetTypeHintingMode(GetTypeHintingMode());

		// Initialize our custom method type as we'll need it when generating bindings
		if (!ensure(InitializePyMethodWithClosure()))
		{
			return false;
		}

		// Initialize our custom constant type as we'll need it when generating bindings
		if (!ensure(InitializePyConstant()))
		{
			return false;
		}

		// Some users have PyImport_AddModule return null below, so we want to make sure errors are cleared before calling it
		ensure(!PyUtil::LogPythonError());

		PyObject* PyMainModule = PyImport_AddModule("__main__");
		if (!ensure(PyMainModule))
		{
			PyUtil::LogPythonError();
			UE_LOGF(LogPython, Error, "Failed to initialize '__main__'! This typically means the Python SDK is missing or could not be loaded")
			return false;
		}
		PyDefaultGlobalDict = FPyObjectPtr::NewReference(PyModule_GetDict(PyMainModule));
		PyDefaultLocalDict = PyDefaultGlobalDict;

		PyConsoleGlobalDict = FPyObjectPtr::StealReference(PyDict_Copy(PyDefaultGlobalDict));
		PyConsoleLocalDict = PyConsoleGlobalDict;

#if WITH_EDITOR
		FEditorSupportDelegates::PrepareToCleanseEditorObject.AddRaw(this, &FPythonScriptPlugin::OnPrepareToCleanseEditorObject);
		UE::Editor::PIE::OnPreEnd.AddRaw(this, &FPythonScriptPlugin::OnPIEEnd);
		UE::UnrealEd::PackageTools_Private::OnUnloadPackagesDelegate.AddRaw(this, &FPythonScriptPlugin::OnUnloadPackages);
#endif	// WITH_EDITOR
	}

	// Set-up the known Python script paths
	{
		PyUtil::AddSystemPath(FPaths::ConvertRelativePathToFull(FPlatformProcess::UserDir() / FApp::GetEpicProductIdentifier() / TEXT("Python")));

		TArray<FString> RootPaths;
		FPackageName::QueryRootContentPaths(RootPaths);
		for (const FString& RootPath : RootPaths)
		{
			const FString RootFilesystemPath = FPackageName::LongPackageNameToFilename(RootPath);
			RegisterPythonContentModuleFromMountPoint(RootPath.LeftChop(1), RootFilesystemPath);
		}

		for (const FDirectoryPath& AdditionalPath : PythonPluginSettings->AdditionalPaths)
		{
			PyUtil::AddSystemPath(FPaths::ConvertRelativePathToFull(AdditionalPath.Path));
		}

		TArray<FString> SystemEnvPaths;
		FPlatformMisc::GetEnvironmentVariable(TEXT("UE_PYTHONPATH")).ParseIntoArray(SystemEnvPaths, FPlatformMisc::GetPathVarDelimiter());
		for (const FString& SystemEnvPath : SystemEnvPaths)
		{
			PyUtil::AddSystemPath(SystemEnvPath);
		}

		if (!PyUtil::InitializeContentLifecycle())
		{
			UE_LOGF(LogPython, Error, "Failed to initialize Python content lifecycle helpers. Python will be disabled.");
			return false;
		}

		FPackageName::OnContentPathMounted().AddRaw(this, &FPythonScriptPlugin::OnContentPathMounted);
		FPackageName::OnMountPointDismounted().AddRaw(this, &FPythonScriptPlugin::OnMountPointDismounted);
		FCoreUObjectDelegates::OnPackageReloaded.AddRaw(this, &FPythonScriptPlugin::OnAssetReload);

		IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
		AssetRegistry.OnAssetRenamed().AddRaw(this, &FPythonScriptPlugin::OnAssetRenamed);
		AssetRegistry.OnAssetRemoved().AddRaw(this, &FPythonScriptPlugin::OnAssetRemoved);

#if WITH_EDITOR
		if (GEditor)
		{
			// Compiling rebuilds the generated class in place, so the cached wrapper is updated accordingly
			GEditor->OnBlueprintPreCompile().AddRaw(this, &FPythonScriptPlugin::OnBlueprintPreCompile);
			GEditor->OnBlueprintReinstanced().AddRaw(this, &FPythonScriptPlugin::OnBlueprintReinstanced);
			GEditor->OnBlueprintCompiled().AddRaw(this, &FPythonScriptPlugin::OnBlueprintCompiled);
		}
#endif	// WITH_EDITOR
	}

	// Initialize the Unreal Python module
	{
		// Create the top-level "unreal" module
		PyUnrealModule = FPyObjectPtr::NewReference(PyImport_AddModule("unreal"));

		// Module-level __getattr__ (PEP 562) is only consulted for names the module doesn't have, so lookups that
		// hit pay nothing; misses wrap an already-loaded type or go to OnResolveMissingUnrealName. The hoist into
		// "unreal" skips '_' names, so nothing replaces it.
		{
			static PyMethodDef UnrealModuleMethods[] = {
				{ "__getattr__", PyCFunctionCast(&FPythonScriptPlugin::UnrealModuleGetAttr), METH_O, "__getattr__(name) -- resolve a name the unreal module doesn't have yet, or raise AttributeError" },
				{ nullptr, nullptr, 0, nullptr }
			};
			if (PyModule_AddFunctions(PyUnrealModule, UnrealModuleMethods) < 0)
			{
				UE_LOGF(LogPython, Error, "Failed to install unreal.__getattr__; unreal.<Name> misses won't be resolved on demand");
				PyErr_Clear();
			}

			// Finalizers run inside every Python collection (automatic, gc.collect(), OnPreGarbageCollect's), from
			// arbitrary allocation points; track them so misses there never start modules
			static PyMethodDef GarbageCollectionCallbackDef = { "_unreal_gc_callback", PyCFunctionCast(&FPythonScriptPlugin::OnPythonGarbageCollection), METH_VARARGS, nullptr };
			FPyObjectPtr GcModule = FPyObjectPtr::StealReference(PyImport_ImportModule("gc"));
			FPyObjectPtr GcCallbacks = GcModule ? FPyObjectPtr::StealReference(PyObject_GetAttrString(GcModule, "callbacks")) : FPyObjectPtr();
			FPyObjectPtr Callback = FPyObjectPtr::StealReference(PyCFunction_New(&GarbageCollectionCallbackDef, nullptr));
			if (!GcCallbacks || !Callback || PyList_Append(GcCallbacks, Callback) < 0)
			{
				UE_LOGF(LogPython, Error, "Failed to register a gc callback; unreal.<Name> misses may start modules from Python finalizers");
				PyErr_Clear();
			}
		}

		// Import "unreal" into the console by default
		PyDict_SetItemString(PyConsoleGlobalDict, "unreal", PyUnrealModule);

		// Initialize the "core" module
		PyCore::InitializeModule();

		// Import the "core" module
		ImportUnrealModule(TEXT("core"));

		// Initialize the and import the "slate" module
		PySlate::InitializeModule();
		ImportUnrealModule(TEXT("slate"));

		// Initialize the and import the "engine" module
		PyEngine::InitializeModule();
		ImportUnrealModule(TEXT("engine"));

#if WITH_EDITOR
		// Initialize the and import the "editor" module
		PyEditor::InitializeModule();
		ImportUnrealModule(TEXT("editor"));
#endif	// WITH_EDITOR

		FPyWrapperTypeRegistry::Get().OnModuleDirtied().AddRaw(this, &FPythonScriptPlugin::OnModuleDirtied);
		FModuleManager::Get().OnModulesChanged().AddRaw(this, &FPythonScriptPlugin::OnModulesChanged);

		IPluginManager::Get().OnPluginUnmounted().AddRaw(this, &FPythonScriptPlugin::OnPluginUnmounted);

		UE::Tasks::FTask PipTask;
		// We don't support pip installs in a restrictive environment at the moment.
		if (!UE::Python::Private::bIsPythonInRestrictiveMode)
		{
#if WITH_EDITOR
			IPipInstall& PipInstaller = IPipInstall::Get();
			PipTask =
				UE::Tasks::Launch(
					TEXT("PipInstallAsync"),
					[&PipInstaller]()
					{
						// Init PipInstall task
						PipInstaller.InitPipInstall();
					}
				);
		}
#endif // WITH_EDITOR

		// We only allow that during boot
		const bool bAllowMultithreadedGeneration = true;

		// Initialize the wrapped types
		FPyWrapperTypeRegistry::Get().GenerateWrappedTypes(bAllowMultithreadedGeneration);

#if WITH_EDITOR
		// We don't support pip installs in a restrictive environment at the moment.
		if (!UE::Python::Private::bIsPythonInRestrictiveMode)
		{
			PipTask.Wait();

			IPipInstall& PipInstaller = IPipInstall::Get();
			// Always add pip install site-package path since actual installs may be deferred
			PipInstaller.RegisterPipSitePackagesPath();

			// Check settings/cmd-line for whether pip installer is forced to run before initialization finished
			bool bPipInstallOnInit = GetDefault<UPythonScriptPluginSettings>()->bRunPipInstallOnStartup;
			bool bCmdLineForceInstall = FParse::Param(FCommandLine::Get(), TEXT("ForcePipInstallOnInit"));
			bool bForceInstall = bPipInstallOnInit || bCmdLineForceInstall;
			const int32 NumPkgs = PipInstaller.GetNumPackagesToInstall();
			if (bForceInstall && NumPkgs > 0)
			{
				// Run PipInstall (in game thread) if any of the force options are on
				PipInstallLauncher::StartSync(PipInstaller);
			}
		}
#endif

		// Initialize the tick handler
		TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float DeltaTime)
		{
			QUICK_SCOPE_CYCLE_COUNTER(STAT_FPythonScriptPlugin_Tick);
			Tick(DeltaTime);
			return true;
		}));

		if (IsRunningCommandlet())
		{
			// Commandlets in general do not tick the engine, so if the plugin is initialized, register a callback to run startup scripts 
			// before the commandlet executes. 
			// This allows, for example, creation of content validators in Python that will be executed in a commandlet. 
			FCoreDelegates::OnCommandletPreMain.AddLambda([this](){
				RunStartupScripts();
			});
		}
	}

	// Release the GIL taken by Py_Initialize now that initialization has finished, to allow other threads access to Python
	// We have to take this again prior to calling Py_Finalize, and all other code will lock on-demand via FPyScopedGIL
	PyMainThreadState = PyEval_SaveThread();

	// Hook into the UE GC so that we can clean-up Python cycles that may be keeping UObjects alive
	FCoreUObjectDelegates::GetPreGarbageCollectDelegate().AddRaw(this, &FPythonScriptPlugin::OnPreGarbageCollect);

#if WITH_EDITOR
	// Initialize the Content Browser integration
	if (GIsEditor && !IsRunningCommandlet() && UE::Python::Private::IsContentBrowserIntegrationEnabled())
	{
		ContentBrowserFileData::FFileConfigData PythonFileConfig;
		{
			auto PyItemPreview = [this](const FName InFilePath, const FString& InFilename)
			{
				RunContentBrowserPythonFile(InFilePath, InFilename);
				return true;
			};

			auto PyItemCreate = [](const FName InFilePath, const FString& InFilename, const FStructOnScope& /*InCreationConfig*/)
			{
				if (!FFileHelper::SaveStringToFile(TEXT(""), *InFilename))
				{
					return false;
				}
				PythonScriptContentBrowserHooks::OnPythonFileCreated().Broadcast(InFilePath, InFilename);
				return true;
			};

			ContentBrowserFileData::FDirectoryActions PyDirectoryActions;
			PyDirectoryActions.PassesFilter.BindStatic(&ContentBrowserFileData::FDefaultFileActions::ItemPassesFilter, false);
			PyDirectoryActions.GetAttribute.BindStatic(&ContentBrowserFileData::FDefaultFileActions::GetItemAttribute);
			PythonFileConfig.SetDirectoryActions(PyDirectoryActions);

			ContentBrowserFileData::FFileActions PyFileActions;
			PyFileActions.TypeExtension = TEXT("py");
			PyFileActions.TypeName = FTopLevelAssetPath(TEXT("/Script/Python.Python")); // Fake path to satisfy FFileActions requirements
			PyFileActions.TypeDisplayName = LOCTEXT("PythonTypeName", "Python");
			PyFileActions.TypeShortDescription = LOCTEXT("PythonTypeShortDescription", "Python Script");
			PyFileActions.TypeFullDescription = LOCTEXT("PythonTypeFullDescription", "A file used to script the editor using Python");
			PyFileActions.DefaultNewFileName = TEXT("new_python_script");
			PyFileActions.TypeColor = FColor(255, 156, 0);
			PyFileActions.PassesFilter.BindStatic(&ContentBrowserFileData::FDefaultFileActions::ItemPassesFilter, true);
			PyFileActions.GetAttribute.BindStatic(&ContentBrowserFileData::FDefaultFileActions::GetItemAttribute);
			PyFileActions.Preview.BindLambda(PyItemPreview);
			PyFileActions.Create.BindLambda(PyItemCreate);
			PythonFileConfig.RegisterFileActions(PyFileActions);
		}

		PythonFileDataSource.Reset(NewObject<UContentBrowserFileDataSource>(GetTransientPackage(), "PythonData"));
		PythonFileDataSource->Initialize(PythonFileConfig);

		// Only content roots that have a Python folder get a file mount; folders created or removed later are tracked through the asset registry (see below)
		TArray<FString> RootPaths;
		FPackageName::QueryRootContentPaths(RootPaths);
		for (const FString& RootPath : RootPaths)
		{
			SyncPythonFileMount(RootPath);
		}

		{
			FToolMenuOwnerScoped OwnerScoped(this);
			if (UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("ContentBrowser.ItemContextMenu.PythonData"))
			{
				Menu->AddDynamicSection(TEXT("DynamicSection_PythonScriptPlugin"), FNewToolMenuDelegate::CreateRaw(this, &FPythonScriptPlugin::PopulatePythonFileContextMenu));
			}
		}
	}

	// Python folders created or removed after their content root mounted still need their content modules (and any Content Browser file mounts) updated
	if (GIsEditor)
	{
		if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
		{
			AssetRegistry->OnPathsAdded().AddRaw(this, &FPythonScriptPlugin::OnAssetRegistryPathsChanged);
			AssetRegistry->OnPathsRemoved().AddRaw(this, &FPythonScriptPlugin::OnAssetRegistryPathsChanged);
		}
	}
#endif	// WITH_EDITOR
	return true;
}

void FPythonScriptPlugin::ShutdownPython()
{
	if (!bIsInterpreterInitialized || bIsShuttingDown || ContentModuleEventDispatchDepth > 0)
	{
		return;
	}

	DeferredContentModuleUnloads.Reset();
	DeferredPythonContentMounts.Reset();
	FCoreDelegates::OnPreExit.RemoveAll(this);

	RemoteExecution.Reset();

#if WITH_EDITOR
	if (CmdMenu)
	{
		CmdMenu->OnShutdownMenu();
		CmdMenu.Reset();
	}

	if (UToolMenus* ToolMenus = UToolMenus::TryGet())
	{
		ToolMenus->UnregisterStringCommandHandler("Python");
	}
#endif // WITH_EDITOR

	IModularFeatures::Get().UnregisterModularFeature(IConsoleCommandExecutor::ModularFeatureName(), &CmdExec);
	IModularFeatures::Get().UnregisterModularFeature(IConsoleCommandExecutor::ModularFeatureName(), &CmdREPLExec);


	if (PyMainThreadState)
	{
		// We need to restore the original GIL prior to calling Py_Finalize
		PyEval_RestoreThread(PyMainThreadState);
		PyMainThreadState = nullptr;
	}
	TGuardValue<bool> ShuttingDownGuard(bIsShuttingDown, true);

#if WITH_EDITOR
	// Remove the Content Browser integration
	UToolMenus::UnregisterOwner(this);
	if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
	{
		AssetRegistry->OnPathsAdded().RemoveAll(this);
		AssetRegistry->OnPathsRemoved().RemoveAll(this);
	}
	PythonFileDataSource.Reset();
#endif	// WITH_EDITOR

	// Unload every content module before the interpreter goes down, so content module listeners and teardown callbacks see the same
	// sequence whether a single content module is unloading or everything is
	{
		TArray<FString> ContentModuleNamesInReverseLoadOrder;
		const TArray<int32> OrderedIndices = GetPythonContentModuleIndicesInLoadOrder();
		ContentModuleNamesInReverseLoadOrder.Reserve(OrderedIndices.Num());
		for (int32 OrderIndex = OrderedIndices.Num() - 1; OrderIndex >= 0; --OrderIndex)
		{
			ContentModuleNamesInReverseLoadOrder.Add(PythonContentModules[OrderedIndices[OrderIndex]].Info.Name);
		}
		TeardownPythonContentModules(ContentModuleNamesInReverseLoadOrder, /*bInterpreterShuttingDown*/true);
	}
	PythonContentModules.Reset();
	PythonContentModuleIndices.Reset();
	PythonContentModuleReservations.Reset();
	PythonContentModulePackageIndex = FContentModulePathIndex();
	PythonContentModulePathIndex = FContentModulePathIndex();
	ActiveContentModuleStack.Reset();

	// Remaining callbacks may register subsystem resources, so run them before any subsystem cleanup.
	PyCore::RunRemainingContentModuleTeardownCallbacks();

	// Notify any external listeners
	OnPythonShutdownDelegate.Broadcast();
	OnPythonShutdownDelegate.Clear();

	ContentModuleConsoleExports.Reset();

	FCoreUObjectDelegates::GetPreGarbageCollectDelegate().RemoveAll(this);

	FTSTicker::RemoveTicker(TickHandle);
	FTSTicker::RemoveTicker(TickOnceHandle);
	if (ModuleDelayedHandle.IsValid())
	{
		FTSTicker::RemoveTicker(ModuleDelayedHandle);
	}

	FPyWrapperTypeRegistry::Get().OnModuleDirtied().RemoveAll(this);
	FModuleManager::Get().OnModulesChanged().RemoveAll(this);

	IPluginManager::Get().OnPluginUnmounted().RemoveAll(this);

	FPackageName::OnContentPathMounted().RemoveAll(this);
	FPackageName::OnMountPointDismounted().RemoveAll(this);
	PendingAdditionalPathPackagePurges.Reset();
	FCoreUObjectDelegates::OnPackageReloaded.RemoveAll(this);

	if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
	{
		AssetRegistry->OnAssetRenamed().RemoveAll(this);
		AssetRegistry->OnAssetRemoved().RemoveAll(this);
	}

#if WITH_EDITOR
	if (GEditor)
	{
		GEditor->OnBlueprintPreCompile().RemoveAll(this);
		GEditor->OnBlueprintReinstanced().RemoveAll(this);
		GEditor->OnBlueprintCompiled().RemoveAll(this);
	}
	BlueprintsPendingWrapperRefresh.Reset();

	FEditorSupportDelegates::PrepareToCleanseEditorObject.RemoveAll(this);
	UE::Editor::PIE::OnPreEnd.RemoveAll(this);
	UE::UnrealEd::PackageTools_Private::OnUnloadPackagesDelegate.RemoveAll(this);
#endif	// WITH_EDITOR

#if WITH_EDITOR
	PyEditor::ShutdownModule();
#endif	// WITH_EDITOR
	PyEngine::ShutdownModule();
	PySlate::ShutdownModule();
	PyCore::ShutdownModule();
	ShutdownAsyncFunctionResultAwaitHelper();

	PyUnrealModule.Reset();
	PyDefaultGlobalDict.Reset();
	PyDefaultLocalDict.Reset();
	PyConsoleGlobalDict.Reset();
	PyConsoleLocalDict.Reset();

	ShutdownPyMethodWithClosure();

	PyUtil::ShutdownContentLifecycle();

	if (Py_IsInitialized())
	{
		Py_Finalize();
	}

	ShutdownPyWrapperBase();
	ShutdownPyWrappers();
	FPyReferenceCollector::Get().Shutdown();
	FPyReferenceCollector::Get().PurgeUnrealGeneratedTypes();

	bIsInterpreterInitialized = false;
	bIsFullyInitialized = false;
	bIsForceEnabledAtRuntime = false;
	bHasTicked = false;
	bIsEnabled = false;
	bForceNextStubCodeGeneration = false;
	bIsStubFileCurrent = false;
}

void FPythonScriptPlugin::RequestStubCodeGeneration(bool bForce)
{
	// Ignore requests made before the startup scripts have ran
	if (!bIsFullyInitialized)
	{
		return;
	}

	// Every request means the API may have changed since the last write. Outside developer mode the
	// non-forced requests are skipped, which correctly leaves the stub marked out of date.
	bIsStubFileCurrent = false;

	// Sticky: if any request since the last flush wanted to bypass the developer-mode gate,
	// honor that when the ticker finally fires, even if it was rescheduled by a later,
	// non-forced request (e.g. a module load/unload).
	bForceNextStubCodeGeneration |= bForce;

	// Delay 2 seconds before generating as this may be triggered by loading several modules at once
	static const float Delay = 2.0f;

	// If there is an existing pending notification, remove it so that it can be reset
	if (ModuleDelayedHandle.IsValid())
	{
		FTSTicker::RemoveTicker(ModuleDelayedHandle);
		ModuleDelayedHandle.Reset();
	}

	// Set new tick
	ModuleDelayedHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[this](float DeltaTime)
		{
			QUICK_SCOPE_CYCLE_COUNTER(STAT_FPythonScriptPlugin_ModuleDelayed);

			// Once ticked, the delegate will be removed so reset the handle to indicate that it isn't set.
			ModuleDelayedHandle.Reset();

			// Call the event now that the delay has passed.
			GenerateStubCode();

			// Don't reschedule to run again.
			return false;
		}),
		Delay);
}

void FPythonScriptPlugin::GenerateStubCode()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::GenerateStubCode)

	const bool bForce = bForceNextStubCodeGeneration;
	bForceNextStubCodeGeneration = false;

	if ((IsDeveloperModeEnabled() || bForce) && GIsEditor && !IsRunningCommandlet())
	{
		// Generate stub code if developer mode is enabled, or an on-demand caller forced it
		bIsStubFileCurrent = FPyWrapperTypeRegistry::Get().GenerateStubCodeForWrappedTypes();
	}
}

void FPythonScriptPlugin::GetStartupScriptPaths(TArray<FString>& OutPaths) const
{
	{
		FPyScopedGIL GIL;
		OutPaths = PyUtil::GetSystemPaths();
	}

	TArray<FString> AdditionalPaths;
	FPythonAdditionalPaths::Get().GetAdditionalPaths(AdditionalPaths);
	const TSet<FString> ScriptOwnedPaths(AdditionalPaths);
	OutPaths.RemoveAll([this, &ScriptOwnedPaths](const FString& Path)
	{
		return ScriptOwnedPaths.Contains(Path) && !FindContentModuleForPythonPath(Path);
	});
}

PyObject* FPythonScriptPlugin::OnPythonGarbageCollection(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* Phase = nullptr;
	PyObject* Info = nullptr;
	// Only collections on the game thread matter: the resolver only runs there, and a worker's collection can
	// drop the GIL midway, which must not block the game thread's lookups meanwhile
	if (FPythonScriptPlugin* Plugin = FPythonScriptPlugin::Get(); Plugin && IsInGameThread() && PyArg_ParseTuple(InArgs, "OO", &Phase, &Info))
	{
		const bool bStart = PyUnicode_Check(Phase) && PyUnicode_CompareWithASCIIString(Phase, "start") == 0;
		// Both callers hold the GIL, which orders these against the check in UnrealModuleGetAttr
		Plugin->PythonGarbageCollectionDepth = bStart ? Plugin->PythonGarbageCollectionDepth + 1 : FMath::Max(0, Plugin->PythonGarbageCollectionDepth - 1);
	}
	PyErr_Clear();
	Py_RETURN_NONE;
}

PyObject* FPythonScriptPlugin::UnrealModuleGetAttr(PyObject* InSelf, PyObject* InName)
{
	// A script can call unreal.__getattr__ directly, with anything
	if (!PyUnicode_Check(InName))
	{
		PyErr_Format(PyExc_TypeError, "attribute name must be string, not '%.200s'", Py_TYPE(InName)->tp_name);
		return nullptr;
	}

	// '_' names are Python's own probes (__path__, __wrapped__...), never reflected types. The resolver may load
	// modules, so it only runs on the game thread, and the delegate is only touched there too.
	if (IsInGameThread() && PyUnicode_GetLength(InName) > 0 && PyUnicode_ReadChar(InName, 0) != '_')
	{
		// Starting a module can run arbitrary code, including more Python that misses another name; that nested
		// miss just raises rather than starting modules from inside a module's startup
		// Nor while loading a module is unsafe: Python finalizers run during garbage collection, PostLoad can run
		// script, and nothing should start once exit is underway
		static bool bResolving = false;
		const bool bSafeToLoadModules = !IsGarbageCollecting() && !FUObjectThreadContext::Get().IsRoutingPostLoad && !IsEngineExitRequested();
		FPythonScriptPlugin* Plugin = FPythonScriptPlugin::Get();
		if (!bResolving && bSafeToLoadModules && Plugin && !Plugin->bIsShuttingDown && Plugin->PythonGarbageCollectionDepth == 0)
		{
			const FString Name = PyUtil::PyObjectToUEString(InName);
			TGuardValue<bool> ResolvingGuard(bResolving, true);

			// InSelf is the live module; the plugin's cached pointer is cleared before the interpreter finalizes
			PyObject* Value = nullptr;
			auto LookUpAgain = [InSelf, InName, &Value]()
			{
				Value = PyDict_GetItemWithError(PyModule_GetDict(InSelf), InName);
				return Value != nullptr || PyErr_Occurred() != nullptr;
			};

			// The lookup is retried rather than trusting the type: it may not be exposed under this name
			bool bFound = false;
			if (Plugin->OnResolveMissingUnrealNameDelegate.IsBound())
			{
				const UField* Type = nullptr;
				Py_BEGIN_ALLOW_THREADS
				Type = Plugin->OnResolveMissingUnrealNameDelegate.Execute(Name);
				Py_END_ALLOW_THREADS
				bFound = Type && FPyWrapperTypeRegistry::Get().GenerateWrappedTypeOnDemand(Type) && LookUpAgain();
			}

			if (bFound)
			{
				Py_XINCREF(Value);
				return Value;
			}
		}
	}

	// Same as CPython's own module AttributeError, including name and obj, which its "Did you mean" hint reads
	if (PyObject* Error = PyObject_CallFunction(PyExc_AttributeError, "N", PyUnicode_FromFormat("module 'unreal' has no attribute '%U'", InName)))
	{
		if (PyObject_SetAttrString(Error, "name", InName) == 0 && PyObject_SetAttrString(Error, "obj", InSelf) == 0)
		{
			PyErr_SetObject(PyExc_AttributeError, Error);
		}
		Py_DECREF(Error);
	}
	return nullptr;
}

int32 FPythonScriptPlugin::FindPythonContentModuleIndexForStartupPath(const FString& InPath) const
{
	check(IsInGameThread());
	FString FullPath = FPaths::ConvertRelativePathToFull(InPath);
	FPaths::RemoveDuplicateSlashes(FullPath);
	int32 Result = INDEX_NONE;
	const auto FindRoot = [this, &FullPath, &Result](const FString& RootKey)
	{
		if (const FString* NameKey = PythonContentModulePathIndex.RootOwners.Find(RootKey))
		{
			if (const int32* Index = PythonContentModuleIndices.Find(*NameKey))
			{
				if ((Result == INDEX_NONE || *Index < Result)
					&& FPaths::IsSamePath(PythonContentModules[*Index].Info.PythonPath, FullPath))
				{
					Result = *Index;
				}
			}
		}
	};
	const FString PathKey = MakeContentModulePathKey(FullPath);
	FindRoot(PathKey);
	// IsSamePath collapses the leading UNC separator too. Preserve its aliases and first-match order.
	if (PathKey.StartsWith(TEXT("/")))
	{
		FindRoot(TEXT("/") + PathKey);
	}
	return Result;
}

void FPythonScriptPlugin::RunStartupScripts()
{
	LLM_SCOPE_BYNAME(TEXT("PythonScriptPlugin"));
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::RunStartupScripts)

	if (bIsFullyInitialized || !bIsInterpreterInitialized || bRunningStartupScripts)
	{
		return;
	}
	TGuardValue<bool> StartupGuard(bRunningStartupScripts, true);

#if WITH_EDITOR
	UE_LOGF(LogPython, Log, "Python startup permissions: restrictive=%d, dynamic lifecycle compatibility=%d",
		UE::Python::Private::bIsPythonInRestrictiveMode, UE::Python::Private::bIsPythonLifeCycleDynamic);
#endif	// WITH_EDITOR

	AdmitPermittedPythonContentModules();
	TArray<FString> ContentModuleNames;
	for (const FPythonContentModule& ContentModule : PythonContentModules)
	{
		ContentModuleNames.Add(ContentModule.Info.Name);
	}
	// Initialize admitted site packages before taking the snapshot: .pth files can add more startup script paths.
	for (const FString& ContentModuleName : ContentModuleNames)
	{
		InitializePythonContentModuleSitePackages(ContentModuleName, BuildStartupScriptPermissionList());
	}

	TArray<FString> PySysPaths;
	GetStartupScriptPaths(PySysPaths);

	FScopedSlowTask Progress(PySysPaths.Num() + GetDefault<UPythonScriptPluginSettings>()->StartupScripts.Num(), LOCTEXT("PythonScriptPluginInitScripts", "Running Python start-up scripts..."), true);
	Progress.MakeDialogDelayed(0.1f);
	for (const FString& PySysPath : PySysPaths)
	{
		const int32 ContentModuleIndex = FindPythonContentModuleIndexForStartupPath(PySysPath);
		if (ContentModuleIndex != INDEX_NONE)
		{
			const FString ContentModuleName = PythonContentModules[ContentModuleIndex].Info.Name;
			Progress.EnterProgressFrame();
			CompletePythonContentModuleLoad(ContentModuleName, BuildStartupScriptPermissionList());
			continue;
		}

		const FString PotentialFilePath = PySysPath / TEXT("init_unreal.py");
		const bool bPermittedByAllowPaths = IsStartupScriptPermitted(PotentialFilePath, BuildStartupScriptPermissionList());
		if ((bPermittedByAllowPaths || !StartupScriptAllowAllOwners.IsEmpty()) && FPaths::FileExists(PotentialFilePath))
		{
			Progress.EnterProgressFrame(1.0f, FText::Format(LOCTEXT("PythonScriptPluginInitScripts_Running", "Running start-up script {0}..."), FText::FromString(PotentialFilePath)));
			Progress.ForceRefresh();

			RunStartupScript(PySysPath, nullptr);
		}
		else
		{
			Progress.EnterProgressFrame();
		}
	}

	for (const FString& StartupScript : GetDefault<UPythonScriptPluginSettings>()->StartupScripts)
	{
		if (!StartupScriptAllowAllOwners.IsEmpty() || IsStartupScriptPermitted(StartupScript, BuildStartupScriptPermissionList()))
		{
			FText StartupScriptInfoText = FText::Format(LOCTEXT("PythonScriptPluginInitScripts_Running", "Running start-up script {0}..."), FText::FromString(StartupScript));
			Progress.EnterProgressFrame(1.0f, StartupScriptInfoText);

			double UnusedTotalTime = 0.0;
			FScopedDurationTimeCustomLogger TimeLogger(*StartupScriptInfoText.ToString(), UnusedTotalTime, [](const TCHAR* Msg) { UE_LOGF(LogPython, Display, "%ls", Msg) });
			ExecPythonCommand(*StartupScript);
		}
	}

	// Run any deferred commands now
	for (const FString& DeferredCommand : DeferredCommands)
	{
		ExecPythonCommand(*DeferredCommand);
	}
	DeferredCommands.Reset();

	bIsFullyInitialized = true;
	bRunningStartupScripts = false;
	if (bPendingContentModulePermissionReconciliation)
	{
		ReconcilePythonContentModulePermissions();
	}

	// Notify any external listeners
	OnPythonInitializedDelegate.Broadcast();
	OnPythonInitializedDelegate.Clear();

	// The content modules mounted before start-up had their scripts run by the sys.path loop above; anything a script mounted
	// since is still pending. Either way, this settles which content modules are loaded and broadcasts them in load order.
	RunPendingContentModuleStartupScripts();

#if WITH_EDITOR
	// Activate the Content Browser integration (now that editor subsystems are available)
	if (PythonFileDataSource)
	{
		UContentBrowserDataSubsystem* ContentBrowserData = IContentBrowserDataModule::Get().GetSubsystem();
		ContentBrowserData->ActivateDataSource("PythonData");
	}

	// Register to generate stub code after a short delay
	RequestStubCodeGeneration();
#endif	// WITH_EDITOR
}

void FPythonScriptPlugin::Tick(const float InDeltaTime)
{
	bHasTicked = true;

	// Keep the script exception handler bound for the whole tick, rather than per function call
	UE::Python::Private::FScriptExceptionScope ScriptExceptionScope(UE::Python::Private::FScriptExceptionScope::EMode::Bind);

	RunStartupScripts();
	if (bPendingContentModulePermissionReconciliation)
	{
		ReconcilePythonContentModulePermissions();
	}
	ProcessDeferredContentModuleUnloads();
	ProcessDeferredPythonContentMounts();

	RemoteExecution->Tick(InDeltaTime);

	FPyWrapperTypeReinstancer::Get().ProcessPending();

	PyCore::TickTickerCallbacks(InDeltaTime);
}

void FPythonScriptPlugin::SyncRemoteExecutionToSettings()
{
	RemoteExecution->SyncToSettings();
}

void FPythonScriptPlugin::ImportUnrealModule(const TCHAR* InModuleName)
{
	TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(*FString::Printf(TEXT("FPythonScriptPlugin::ImportUnrealModule %s"), InModuleName));

	const FString PythonModuleName = FString::Printf(TEXT("unreal_%s"), InModuleName);
	const FString NativeModuleName = FString::Printf(TEXT("_unreal_%s"), InModuleName);

	FPyScopedGIL GIL;

	const TCHAR* ModuleNameToImport = nullptr;
	PyObject* ModuleToReload = nullptr;
	if (PyUtil::IsModuleAvailableForImport(*PythonModuleName, &PyUtil::GetOnDiskUnrealModulesCache()))
	{
		// Python modules that are already loaded should be reloaded if we're requested to import them again
		if (!PyUtil::IsModuleImported(*PythonModuleName, &ModuleToReload))
		{
			ModuleNameToImport = *PythonModuleName;
		}
	}
	else if (PyUtil::IsModuleAvailableForImport(*NativeModuleName, &PyUtil::GetOnDiskUnrealModulesCache()))
	{
		ModuleNameToImport = *NativeModuleName;
	}

	FPyObjectPtr PyModule;
	if (ModuleToReload)
	{
		PyModule = FPyObjectPtr::StealReference(PyImport_ReloadModule(ModuleToReload));
	}
	else if (ModuleNameToImport)
	{
		PyModule = FPyObjectPtr::StealReference(PyImport_ImportModule(TCHAR_TO_UTF8(ModuleNameToImport)));
	}

	if (PyModule)
	{
		check(PyUnrealModule);
		PyObject* PyUnrealModuleDict = PyModule_GetDict(PyUnrealModule);

		// Hoist every public symbol from this module into the top-level "unreal" module
		{
			PyObject* PyModuleDict = PyModule_GetDict(PyModule);

			PyObject* PyObjKey = nullptr;
			PyObject* PyObjValue = nullptr;
			Py_ssize_t ModuleDictIndex = 0;
			while (PyDict_Next(PyModuleDict, &ModuleDictIndex, &PyObjKey, &PyObjValue))
			{
				if (PyObjKey)
				{
					const FString Key = PyUtil::PyObjectToUEString(PyObjKey);
					if (Key.Len() > 0 && Key[0] != TEXT('_'))
					{
						PyDict_SetItem(PyUnrealModuleDict, PyObjKey, PyObjValue);
					}
				}
			}
		}
	}
	else
	{
		PyUtil::LogPythonError(nullptr, /*bInteractive*/true);
	}
}

PyObject* FPythonScriptPlugin::EvalString(const TCHAR* InStr, const TCHAR* InContext, const int InMode)
{
	return EvalString(InStr, InContext, InMode, PyConsoleGlobalDict, PyConsoleLocalDict);
}

PyObject* FPythonScriptPlugin::EvalString(const TCHAR* InStr, const TCHAR* InContext, const int InMode, PyObject* InGlobalDict, PyObject* InLocalDict)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::EvalString)

	FPyObjectPtr PyCodeObj = FPyObjectPtr::StealReference(Py_CompileString(TCHAR_TO_UTF8(InStr), TCHAR_TO_UTF8(InContext), InMode));
	if (!PyCodeObj)
	{
		return nullptr;
	}

	FScopedEncodingGuard EncodingGuard;
	TGuardValue<bool> IsRunningUserScriptGuard(UE::Python::Private::GIsRunningUserScript, true);
	PyUtil::FEvalStack::Get().PushContext(PyUtil::FEvalStack::FEvalContext{ InContext, InGlobalDict, InLocalDict});
	PyObject* PyEvalResult = PyEval_EvalCode((PyUtil::FPyCodeObjectType*)PyCodeObj.Get(), InGlobalDict, InLocalDict);
	PyUtil::FEvalStack::Get().PopContext();

	return PyEvalResult;
}

bool FPythonScriptPlugin::RunString(FPythonCommandEx& InOutPythonCommand)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::RunString)

	// Execute Python code within this block
	{
		FPyScopedGIL GIL;
		TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, GIsRunningUnattendedScript || EnumHasAnyFlags(InOutPythonCommand.Flags, EPythonCommandFlags::Unattended));

		int PyExecMode = 0;
		switch (InOutPythonCommand.ExecutionMode)
		{
		case EPythonCommandExecutionMode::ExecuteFile:
			PyExecMode = Py_file_input;
			break;
		case EPythonCommandExecutionMode::ExecuteStatement:
			PyExecMode = Py_single_input;
			break;
		case EPythonCommandExecutionMode::EvaluateStatement:
			PyExecMode = Py_eval_input;
			break;
		default:
			checkf(false, TEXT("Invalid EPythonCommandExecutionMode!"));
			break;
		}

		FDelegateHandle LogCaptureHandle = PyCore::GetPythonLogCapture().AddLambda([&InOutPythonCommand](EPythonLogOutputType InLogType, const TCHAR* InLogString) { InOutPythonCommand.LogOutput.Add(FPythonLogOutputEntry{ InLogType, InLogString }); });
		FPyObjectPtr PyResult = FPyObjectPtr::StealReference(EvalString(*InOutPythonCommand.Command, TEXT("<string>"), PyExecMode));
		PyCore::GetPythonLogCapture().Remove(LogCaptureHandle);
		
		if (PyResult)
		{
			InOutPythonCommand.CommandResult = PyUtil::PyObjectToUEStringRepr(PyResult);
		}
		else if (PyUtil::LogPythonError(&InOutPythonCommand.CommandResult))
		{
			return false;
		}
	}

	FPyWrapperTypeReinstancer::Get().ProcessPending();
	return true;
}

bool FPythonScriptPlugin::RunFile(
	const TCHAR* InFile,
	const TCHAR* InArgs,
	FPythonCommandEx& InOutPythonCommand,
	PyObject* InModuleGlobals)
{
	TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(*FString::Printf(TEXT("FPythonScriptPlugin::RunFile(%s)"), InFile ? InFile : TEXT("null")));

	auto ResolveFilePath = [InFile]() -> FString
	{
		// Normalize paths to prevent this from breaking on Unix when Windows style directory separators are added to config.
		FString NormalizedFile = InFile;
		FPaths::NormalizeFilename(NormalizedFile);

		// Favor the CWD
		if (FPaths::FileExists(NormalizedFile))
		{
			return FPaths::ConvertRelativePathToFull(NormalizedFile);
		}

		// Execute Python code within this block
		{
			FPyScopedGIL GIL;

			// Then test against each system path in order (as Python would)
			const TArray<FString> PySysPaths = PyUtil::GetSystemPaths();
			for (const FString& PySysPath : PySysPaths)
			{
				const FString PotentialFilePath = PySysPath / NormalizedFile;
				if (FPaths::FileExists(PotentialFilePath))
				{
					return PotentialFilePath;
				}
			}
		}

		// Didn't find a match... we know this file doesn't exist, but we'll use this path in the error reporting
		return FPaths::ConvertRelativePathToFull(NormalizedFile);
	};

	const FString ResolvedFilePath = ResolveFilePath();
	if (!IsPythonFileRunPermitted(ResolvedFilePath))
	{
		InOutPythonCommand.CommandResult = FString::Printf(TEXT("Cannot execute Python file '%s': Python content in this location is not allowed to run."), *ResolvedFilePath);
		UE_LOGF(LogPython, Error, "%ls", *InOutPythonCommand.CommandResult);
		return false;
	}

	{
		FPyScopedGIL GIL;
		if (!DeferredContentModuleUnloads.IsEmpty() || bProcessingDeferredContentModuleUnloads)
		{
			const FPythonContentModuleInfo* ContentModule = FindContentModuleForFilename(ResolvedFilePath);
			if (ContentModule && IsPythonContentModuleUnloadPending(ContentModule->Name))
			{
				InOutPythonCommand.CommandResult = FString::Printf(TEXT("Cannot execute Python file '%s': content module '%s' is unloading."), *ResolvedFilePath, *ContentModule->Name);
				UE_LOGF(LogPython, Error, "%ls", *InOutPythonCommand.CommandResult);
				return false;
			}
		}
	}

	FString FileStr;
	bool bLoaded = FFileHelper::LoadFileToString(FileStr, *ResolvedFilePath);
#if WITH_EDITOR
	// We don't want to update the menu entries for the recent files when running the startups scripts
	if (CmdMenu && bIsFullyInitialized)
	{
		CmdMenu->OnRunFile(ResolvedFilePath, bLoaded);
	}
#endif // WITH_EDITOR

	if (!bLoaded)
	{
		InOutPythonCommand.CommandResult = FString::Printf(TEXT("Could not load Python file '%s' (resolved from '%s')"), *ResolvedFilePath, InFile);
		UE_LOGF(LogPython, Error, "%ls", *InOutPythonCommand.CommandResult);
		return false;
	}

	// Execute Python code within this block
	double ElapsedSeconds = 0.0;
	{
		FPyScopedGIL GIL;
		TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, GIsRunningUnattendedScript || EnumHasAnyFlags(InOutPythonCommand.Flags, EPythonCommandFlags::Unattended));

		FPyObjectPtr PyFileGlobalDict = PyConsoleGlobalDict;
		FPyObjectPtr PyFileLocalDict = PyConsoleLocalDict;
		if (InModuleGlobals)
		{
			PyFileGlobalDict = FPyObjectPtr::NewReference(InModuleGlobals);
			PyFileLocalDict = PyFileGlobalDict;
		}
		else if (InOutPythonCommand.FileExecutionScope == EPythonFileExecutionScope::Private)
		{
			PyFileGlobalDict = FPyObjectPtr::StealReference(PyDict_Copy(PyDefaultGlobalDict));
			PyFileLocalDict = PyFileGlobalDict;
		}
		{
			FPyObjectPtr PyResolvedFilePath;
			if (PyConversion::Pythonize(ResolvedFilePath, PyResolvedFilePath.Get(), PyConversion::ESetErrorState::No))
			{
				PyDict_SetItemString(PyFileGlobalDict, "__file__", PyResolvedFilePath);
			}
		}

		FPyObjectPtr PyResult;
		{
			FScopedDurationTimer Timer(ElapsedSeconds);
			FPythonScopedArgv ScopedArgv(InArgs);

			FDelegateHandle LogCaptureHandle = PyCore::GetPythonLogCapture().AddLambda([&InOutPythonCommand](EPythonLogOutputType InLogType, const TCHAR* InLogString) { InOutPythonCommand.LogOutput.Add(FPythonLogOutputEntry{ InLogType, InLogString }); });
			PyResult = FPyObjectPtr::StealReference(EvalString(*FileStr, *ResolvedFilePath, Py_file_input, PyFileGlobalDict, PyFileLocalDict)); // We can't just use PyRun_File here as Python isn't always built against the same version of the CRT as UE, so we get a crash at the CRT layer
			PyCore::GetPythonLogCapture().Remove(LogCaptureHandle);
		}

		if (!InModuleGlobals)
		{
			PyDict_DelItemString(PyFileGlobalDict, "__file__");
		}

		if (PyResult)
		{
			InOutPythonCommand.CommandResult = PyUtil::PyObjectToUEStringRepr(PyResult);
		}
		else if (PyUtil::LogPythonError(&InOutPythonCommand.CommandResult))
		{
			TArray<FString> ErrorLines;
			InOutPythonCommand.CommandResult.ParseIntoArrayLines(ErrorLines);

			for (const FString& ErrorLine : ErrorLines)
			{
				InOutPythonCommand.LogOutput.Add(FPythonLogOutputEntry{ EPythonLogOutputType::Error, ErrorLine });
			}
			return false;
		}
	}

	FPyWrapperTypeReinstancer::Get().ProcessPending();

	if (FEngineAnalytics::IsAvailable())
	{
		TArray<FAnalyticsEventAttribute> EventAttributes;
		EventAttributes.Add(FAnalyticsEventAttribute(TEXT("Duration"), ElapsedSeconds));
		FEngineAnalytics::GetProvider().RecordEvent(TEXT("PythonScriptPlugin"), EventAttributes);
	}

	return true;
}

void FPythonScriptPlugin::OnModuleDirtied(FName InModuleName)
{
	ImportUnrealModule(*InModuleName.ToString());
}

void FPythonScriptPlugin::OnLoadingPhaseComplete(ELoadingPhase::Type InLoadingPhase, bool bInPhaseSuccessful)
{
	// The last phase boot loads: a make/break function whose module loads by then was resolved as it loaded
	if (InLoadingPhase == ELoadingPhase::PostEngineInit)
	{
		ReportUnresolvedMakeBreakFunctions();
	}
}

void FPythonScriptPlugin::OnModulesChanged(FName InModuleName, EModuleChangeReason InModuleChangeReason)
{
	LLM_SCOPE_BYNAME(TEXT("PythonScriptPlugin"));
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::OnModulesChanged)

	switch (InModuleChangeReason)
	{
	case EModuleChangeReason::ModuleLoaded:
		FPyWrapperTypeRegistry::Get().GenerateWrappedTypesForModule(InModuleName);
#if WITH_EDITOR
		// Register to generate stub code after a short delay
		RequestStubCodeGeneration();
#endif	// WITH_EDITOR
		break;

	case EModuleChangeReason::ModuleUnloaded:
		FPyWrapperTypeRegistry::Get().OrphanWrappedTypesForModule(InModuleName);
#if WITH_EDITOR
		// Register to generate stub code after a short delay
		RequestStubCodeGeneration();
#endif	// WITH_EDITOR
		break;

	default:
		break;
	}
}

void FPythonScriptPlugin::OnPluginUnmounted(IPlugin& Plugin)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::OnPluginUnmounted)

	if (!IsEngineExitRequested())
	{
		FPythonAdditionalPaths& AdditionalPaths = FPythonAdditionalPaths::Get();
		const FName Owner(*Plugin.GetName());
		TArray<FString> PackageRoots;
		AdditionalPaths.GetAdditionalPathPackageRoots(Owner, PackageRoots);
		if (!PackageRoots.IsEmpty() && !bIsShuttingDown)
		{
			TRefCountPtr<UE::PackageName::IMountPoint> Producer = FPackageName::FindMountPoint(Plugin.GetMountedAssetPath(), Plugin.GetContentDir());
			if (Producer && Producer->IsMounted())
			{
				const FString PluginPythonRoot = Plugin.GetMountedAssetPath() / TEXT("Python");
				for (const FString& PackageRoot : PackageRoots)
				{
					// An owner name does not grant permission to purge packages outside this plugin's Python subtree.
					if (FPathViews::IsParentPathOf(PluginPythonRoot, PackageRoot))
					{
						PendingAdditionalPathPackagePurges.FindOrAdd(Producer).AddUnique(PackageRoot);
					}
				}
			}
		}
		AdditionalPaths.RemoveAdditionalPaths(Owner);
	}
}

void FPythonScriptPlugin::OnMountPointDismounted(const TRefCountPtr<UE::PackageName::IMountPoint>& MountPoint)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::OnMountPointDismounted)

	TArray<FString> PackageRoots;
	if (PendingAdditionalPathPackagePurges.RemoveAndCopyValue(MountPoint, PackageRoots)
		&& bIsInterpreterInitialized && !bIsShuttingDown && !IsEngineExitRequested())
	{
		// Content-managed roots are left to their own teardown, including deferred and reentrant unloads.
		PackageRoots.RemoveAll([this](const FString& PackageRoot)
		{
			return HasPythonPackageRootProducer(PackageRoot);
		});
		if (!PackageRoots.IsEmpty())
		{
			FPyReferenceCollector::Get().PurgeUnrealGeneratedTypesForPaths(PackageRoots);
		}
	}

	const FString AssetPath(MountPoint->GetLongPackageName());
	const FString ContentMountPoint = AssetPath.LeftChop(1);
	const FString ContentModuleName = ContentMountPoint.RightChop(1);
	const int32 ContentModuleIndex = FindPythonContentModuleIndex(ContentModuleName);
	if (ContentModuleIndex != INDEX_NONE)
	{
		const FPythonContentModuleInfo& ContentModule = PythonContentModules[ContentModuleIndex].Info;
		// Rejected content mounts never acquire ownership of another producer's paths or content module.
		if (ContentModule.PackageRoot == ContentMountPoint / TEXT("Python")
			&& FPaths::IsSamePath(ContentModule.PythonPath, FString(MountPoint->GetLocalPathAbsolute()) / TEXT("Python")))
		{
			TeardownPythonContentModules(MakeArrayView(&ContentModuleName, 1), /*bInterpreterShuttingDown*/IsEngineExitRequested());
		}
	}

#if WITH_EDITOR
	// The content root is still resolvable while it dismounts, so remove its file mount directly rather than syncing it
	if (PythonFileDataSource)
	{
		const FName PythonMountPath(AssetPath / TEXT("Python"));
		if (PythonFileDataSource->HasFileMount(PythonMountPath))
		{
			PythonFileDataSource->RemoveFileMount(PythonMountPath);
		}
	}
#endif	// WITH_EDITOR
}

bool FPythonScriptPlugin::HasPythonPackageRootProducer(FStringView PackageRoot) const
{
	if (FPythonAdditionalPaths::Get().HasAdditionalPathPackageRootOverlap(PackageRoot))
	{
		return true;
	}
	for (const FPythonContentModule& ContentModule : PythonContentModules)
	{
		if (PyUtil::DoPythonContentModulePathsOverlap(PackageRoot, ContentModule.Info.PackageRoot))
		{
			return true;
		}
	}
	for (const TPair<FString, FPythonContentModuleInfo>& ContentModule : UnloadingPythonContentModules)
	{
		if (PyUtil::DoPythonContentModulePathsOverlap(PackageRoot, ContentModule.Value.PackageRoot))
		{
			return true;
		}
	}

	// Enumerate mounted roots: a lookup can return an allocated but unmounted override instead of a surviving mount.
	TArray<FString> MountedRoots;
	FPackageName::QueryRootContentPaths(MountedRoots, /*bIncludeReadOnlyRoots*/true);
	for (const FString& MountedRoot : MountedRoots)
	{
		if (PyUtil::DoPythonContentModulePathsOverlap(PackageRoot, MountedRoot))
		{
			return true;
		}
	}
	return false;
}

void FPythonScriptPlugin::OnContentPathMounted(const FString& InAssetPath, const FString& InFilesystemPath)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::OnContentPathMounted)

#if WITH_EDITOR
	SyncPythonFileMount(InAssetPath);
#endif	// WITH_EDITOR

	if (bIsShuttingDown || IsEngineExitRequested())
	{
		return;
	}
	const FString MountPoint = InAssetPath.EndsWith(TEXT("/")) ? InAssetPath.LeftChop(1) : InAssetPath;
	{
		FPythonContentModuleInfo ContentModule = { MountPoint.RightChop(1), MountPoint / TEXT("Python"), FPaths::ConvertRelativePathToFull(InFilesystemPath / TEXT("Python")) };
		if (PyUtil::IsValidPythonContentModuleName(ContentModule.Name) && PyUtil::NormalizePythonPath(ContentModule.PythonPath)
			&& IsPythonContentModuleRegistrationDeferred(ContentModule))
		{
			TRefCountPtr<UE::PackageName::IMountPoint> Producer = FPackageName::FindMountPointByRootPackageName(MountPoint / TEXT(""));
			if (Producer && Producer->IsMounted()
				&& FPaths::IsSamePath(FString(Producer->GetLocalPathAbsolute()), FPaths::ConvertRelativePathToFull(InFilesystemPath)))
			{
				DeferredPythonContentMounts.AddUnique(MoveTemp(Producer));
			}
			return;
		}
	}
	RegisterPythonContentModuleFromMountPoint(MountPoint, InFilesystemPath);
}

bool FPythonScriptPlugin::IsPythonContentModuleRegistrationDeferred(const FPythonContentModuleInfo& InContentModule) const
{
	if (CanRegisterPythonContentModule(InContentModule))
	{
		return false;
	}
	for (const FPythonContentModule& ContentModule : PythonContentModules)
	{
		if (ContentModule.bPendingUnload && PyUtil::DoPythonContentModulesConflict(InContentModule, ContentModule.Info))
		{
			return true;
		}
	}
	for (const TPair<FString, FPythonContentModuleInfo>& ContentModule : UnloadingPythonContentModules)
	{
		if (PyUtil::DoPythonContentModulesConflict(InContentModule, ContentModule.Value))
		{
			return true;
		}
	}
	return false;
}

void FPythonScriptPlugin::ProcessDeferredPythonContentMounts()
{
	if (bProcessingDeferredPythonContentMounts || DeferredPythonContentMounts.IsEmpty() || !UnloadingPythonContentModules.IsEmpty()
		|| !bIsInterpreterInitialized || bIsShuttingDown || IsEngineExitRequested())
	{
		return;
	}

	TGuardValue<bool> ProcessingMountsGuard(bProcessingDeferredPythonContentMounts, true);
	TArray<TRefCountPtr<UE::PackageName::IMountPoint>> Producers = MoveTemp(DeferredPythonContentMounts);
	for (const TRefCountPtr<UE::PackageName::IMountPoint>& Producer : Producers)
	{
		const FString MountPoint(Producer->GetLongPackageName());
		if (Producer->IsMounted() && FPackageName::FindMountPointByRootPackageName(MountPoint) == Producer)
		{
			const FString FilesystemPath(Producer->GetLocalPathAbsolute());
			const FString ContentMountPoint = MountPoint.LeftChop(1);
			FPythonContentModuleInfo ContentModule = { ContentMountPoint.RightChop(1), ContentMountPoint / TEXT("Python"), FPaths::ConvertRelativePathToFull(FilesystemPath / TEXT("Python")) };
			if (PyUtil::NormalizePythonPath(ContentModule.PythonPath) && IsPythonContentModuleRegistrationDeferred(ContentModule))
			{
				// A tick can retry the mount before the old Python frame has unwound.
				DeferredPythonContentMounts.AddUnique(Producer);
				continue;
			}
			RegisterPythonContentModuleFromMountPoint(ContentMountPoint, FilesystemPath);
		}
	}
}

bool FPythonScriptPlugin::RegisterPythonContentModuleFromMountPoint(const FString& InMountPoint, const FString& InFilesystemPath)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::RegisterPythonContentModuleFromMountPoint)

	FPythonContentModuleInfo ContentModule = { InMountPoint.RightChop(1), InMountPoint / TEXT("Python"), FPaths::ConvertRelativePathToFull(InFilesystemPath / TEXT("Python")) };
	if (!PyUtil::NormalizePythonPath(ContentModule.PythonPath) || !IFileManager::Get().DirectoryExists(*ContentModule.PythonPath))
	{
		return false;
	}
	return RegisterPythonContentModule(ContentModule);
}

bool FPythonScriptPlugin::RegisterPythonContentModule(const FPythonContentModuleInfo& InContentModule, const bool bRunStartupScripts)
{
	if (bIsShuttingDown || IsEngineExitRequested())
	{
		return false;
	}
	if (!CanRegisterPythonContentModule(InContentModule))
	{
		UE_LOGF(LogPython, Verbose, "Python Content Module '%ls' rejected because its roots overlap an existing content module", *InContentModule.Name);
		return false;
	}

	TrackPythonContentModule(InContentModule.Name, InContentModule.PackageRoot, InContentModule.PythonPath);
	AdmitPermittedPythonContentModules();
	if (bRunStartupScripts && bIsFullyInitialized)
	{
		CompletePythonContentModuleLoad(InContentModule.Name, BuildStartupScriptPermissionList());
	}
	return !IsPythonContentModuleUnloadPending(InContentModule.Name) && FindPythonContentModuleIndex(InContentModule.Name) != INDEX_NONE;
}

void FPythonScriptPlugin::AdmitPermittedPythonContentModules()
{
	if (!bIsInterpreterInitialized || bIsShuttingDown)
	{
		return;
	}
	FPyScopedGIL GIL;
	const FPathPermissionList PermissionList = BuildStartupScriptPermissionList();
	for (FPythonContentModule& ContentModule : PythonContentModules)
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (PermissionTestContentModules && !PermissionTestContentModules->Contains(ContentModule.Info.Name))
		{
			continue;
		}
#endif
		if (!ContentModule.bPythonPathRegistered && !ContentModule.bPendingUnload
			&& (!StartupScriptAllowAllOwners.IsEmpty() || IsStartupScriptPermitted(ContentModule.Info.PythonPath / TEXT("init_unreal.py"), PermissionList)))
		{
			ContentModule.bPythonPathRegistered = true;
			RegisterPythonPath(ContentModule.Info.PythonPath);
		}
	}
}

void FPythonScriptPlugin::RegisterPythonPath(const FString& InPythonPath)
{
	PyUtil::AddSystemPath(InPythonPath);

	for (const FString& SitePkgDir : PyUtil::GetSitePackageSubdirs())
	{
		const FString CheckSubdir = InPythonPath / SitePkgDir;
		PyUtil::AddSystemPath(CheckSubdir);
	}

	PyUtil::GetOnDiskUnrealModulesCache().AddModules(*InPythonPath);
}

void FPythonScriptPlugin::UnregisterModulePaths(const FString& InPythonPath, const TSet<FString>& InAdditionalPaths)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::UnregisterModulePaths)

	if (!InAdditionalPaths.Contains(InPythonPath))
	{
		PyUtil::RemoveSystemPath(InPythonPath);
	}

	for (const FString& SitePkgDir : PyUtil::GetSitePackageSubdirs())
	{
		const FString CheckSubdir = InPythonPath / SitePkgDir;
		if (!InAdditionalPaths.Contains(CheckSubdir))
		{
			PyUtil::RemoveSystemPath(CheckSubdir);
		}
	}

	PyUtil::GetOnDiskUnrealModulesCache().RemoveModules(*InPythonPath);
}

void FPythonScriptPlugin::TrackPythonContentModule(const FString& InContentModuleName, const FString& InPackageRoot, const FString& InPythonPath)
{
	{
		FPyScopedGIL GIL;
		if (UnloadingPythonContentModules.Contains(InContentModuleName) || FindPythonContentModuleIndex(InContentModuleName) != INDEX_NONE)
		{
			return;
		}

		FPythonContentModule& ContentModule = PythonContentModules.AddDefaulted_GetRef();
		ContentModule.Generation = NextContentModuleGeneration++;
		ContentModule.Info.Name = InContentModuleName;
		ContentModule.Info.PackageRoot = InPackageRoot;
		ContentModule.Info.PythonPath = InPythonPath;
		PythonContentModuleIndices.Add(InContentModuleName, PythonContentModules.Num() - 1);
		ReservePythonContentModule(ContentModule.Info);

		UE_LOGF(LogPython, Verbose, "Python Content Module '%ls' tracked for '%ls'", *InContentModuleName, *InPythonPath);
	}
}

FString FPythonScriptPlugin::MakeContentModulePathKey(FStringView InPath)
{
	while (FPathViews::HasRedundantTerminatingSeparator(InPath))
	{
		InPath.RemoveSuffix(1);
	}
	FString Key(InPath);
	Key.ReplaceCharInline(TEXT('\\'), TEXT('/'));
	return Key;
}

TArray<FString> FPythonScriptPlugin::GetContentModulePathPrefixes(FStringView InPath)
{
	const FString Key = MakeContentModulePathKey(InPath);
	TArray<FString> Prefixes;
	if (Key.IsEmpty())
	{
		return Prefixes;
	}
	Prefixes.Add(Key);
	for (int32 Index = 0; Index < Key.Len(); ++Index)
	{
		if (Key[Index] == TEXT('/'))
		{
			// Include volume roots with and without their slash, while keeping / distinct from //.
			for (int32 Length = Index; Length <= Index + 1; ++Length)
			{
				FString Prefix = MakeContentModulePathKey(FStringView(Key).Left(Length));
				if (!Prefix.IsEmpty() && Prefix.Len() < Key.Len() && Prefix != Prefixes.Last()
					&& FPathViews::IsParentPathOf(Prefix, Key))
				{
					Prefixes.Add(MoveTemp(Prefix));
				}
			}
		}
	}
	return Prefixes;
}

void FPythonScriptPlugin::FContentModulePathIndex::Add(FStringView InPath, const FString& InOwner)
{
	RootOwners.Add(MakeContentModulePathKey(InPath), InOwner);
	for (const FString& Prefix : GetContentModulePathPrefixes(InPath))
	{
		++AncestorCounts.FindOrAdd(Prefix);
	}
}

void FPythonScriptPlugin::FContentModulePathIndex::Remove(FStringView InPath)
{
	RootOwners.Remove(MakeContentModulePathKey(InPath));
	for (const FString& Prefix : GetContentModulePathPrefixes(InPath))
	{
		int32& Count = AncestorCounts.FindChecked(Prefix);
		if (--Count == 0)
		{
			AncestorCounts.Remove(Prefix);
		}
	}
}

bool FPythonScriptPlugin::FContentModulePathIndex::Overlaps(FStringView InPath) const
{
	if (AncestorCounts.Contains(MakeContentModulePathKey(InPath)))
	{
		return true;
	}
	for (const FString& Prefix : GetContentModulePathPrefixes(InPath))
	{
		if (RootOwners.Contains(Prefix))
		{
			return true;
		}
	}
	return false;
}

void FPythonScriptPlugin::ReservePythonContentModule(const FPythonContentModuleInfo& InContentModule)
{
	check(PyGILState_Check());
	const FString& NameKey = InContentModule.Name;
	FContentModuleReservation& Reservation = PythonContentModuleReservations.FindOrAdd(NameKey);
	if (Reservation.References++ == 0)
	{
		Reservation.Info = InContentModule;
		PythonContentModulePackageIndex.Add(InContentModule.PackageRoot, NameKey);
		PythonContentModulePathIndex.Add(InContentModule.PythonPath, NameKey);
	}
}

void FPythonScriptPlugin::ReleasePythonContentModule(const FPythonContentModuleInfo& InContentModule)
{
	check(PyGILState_Check());
	const FString& NameKey = InContentModule.Name;
	FContentModuleReservation& Reservation = PythonContentModuleReservations.FindChecked(NameKey);
	if (--Reservation.References == 0)
	{
		PythonContentModulePackageIndex.Remove(InContentModule.PackageRoot);
		PythonContentModulePathIndex.Remove(InContentModule.PythonPath);
		PythonContentModuleReservations.Remove(NameKey);
	}
}

bool FPythonScriptPlugin::CanRegisterPythonContentModule(const FPythonContentModuleInfo& InContentModule) const
{
	check(IsInGameThread());
	return PyUtil::IsValidPythonContentModuleName(InContentModule.Name)
		&& !PythonContentModuleReservations.Contains(InContentModule.Name)
		&& !PythonContentModulePackageIndex.Overlaps(InContentModule.PackageRoot)
		&& !PythonContentModulePathIndex.Overlaps(InContentModule.PythonPath);
}

const FPythonContentModuleInfo* FPythonScriptPlugin::GetActiveContentModule() const
{
	check(IsInGameThread() || PyGILState_Check());
	// Initialization runs on the game thread; Python workers must resolve ownership from their own code.
	return IsInGameThread() && !ActiveContentModuleStack.IsEmpty() ? &ActiveContentModuleStack.Last() : nullptr;
}

const FPythonContentModuleInfo* FPythonScriptPlugin::FindContentModuleForPythonPath(FStringView InPath) const
{
	check(IsInGameThread() || PyGILState_Check());
	const FString PathKey = MakeContentModulePathKey(InPath);
	const auto FindOwner = [this](const FString& RootKey) -> const FPythonContentModuleInfo*
	{
		if (const FString* NameKey = PythonContentModulePathIndex.RootOwners.Find(RootKey))
		{
			const FPythonContentModuleInfo& Info = PythonContentModuleReservations.FindChecked(*NameKey).Info;
			if (PythonContentModuleIndices.Contains(*NameKey) || UnloadingPythonContentModules.Contains(Info.Name))
			{
				return &Info;
			}
		}
		return nullptr;
	};
	if (const FPythonContentModuleInfo* Owner = FindOwner(PathKey))
	{
		return Owner;
	}
	for (const FString& SiteDirectory : PyUtil::GetSitePackageSubdirs())
	{
		const int32 SuffixStart = PathKey.Len() - SiteDirectory.Len();
		if (SuffixStart > 0 && PathKey[SuffixStart - 1] == TEXT('/')
			&& FStringView(PathKey).Right(SiteDirectory.Len()).Equals(SiteDirectory, ESearchCase::IgnoreCase))
		{
			if (const FPythonContentModuleInfo* Owner = FindOwner(MakeContentModulePathKey(FStringView(PathKey).Left(SuffixStart))))
			{
				return Owner;
			}
		}
	}
	return nullptr;
}

const FPythonContentModuleInfo* FPythonScriptPlugin::FindContentModuleForFilename(FStringView InFilename) const
{
	check(IsInGameThread() || PyGILState_Check());
	if (InFilename.IsEmpty())
	{
		return nullptr;
	}

	FString NormalizedFilename(InFilename);
	FPaths::NormalizeFilename(NormalizedFilename);

	NormalizedFilename = FPaths::ConvertRelativePathToFull(MoveTemp(NormalizedFilename));

	// Content module roots are already absolute and normalized at registration.
	const auto MatchesFilename = [&NormalizedFilename](FStringView PythonPath)
	{
		if (PythonPath.EndsWith(TEXT("/")))
		{
			PythonPath.RemoveSuffix(1);
		}
#if PLATFORM_MICROSOFT
		constexpr ESearchCase::Type SearchCase = ESearchCase::IgnoreCase;
#else
		constexpr ESearchCase::Type SearchCase = ESearchCase::CaseSensitive;
#endif
		return FStringView(NormalizedFilename).StartsWith(PythonPath, SearchCase)
			&& (NormalizedFilename.Len() == PythonPath.Len() || NormalizedFilename[PythonPath.Len()] == TEXT('/'));
	};
	for (const FString& Prefix : GetContentModulePathPrefixes(NormalizedFilename))
	{
		if (const FString* NameKey = PythonContentModulePathIndex.RootOwners.Find(Prefix))
		{
			const FPythonContentModuleInfo& Info = PythonContentModuleReservations.FindChecked(*NameKey).Info;
			if (MatchesFilename(Info.PythonPath))
			{
				return &Info;
			}
		}
	}
	return nullptr;
}

bool FPythonScriptPlugin::IsPythonContentModuleUnloadPending(const FString& InContentModuleName) const
{
	check(IsInGameThread() || PyGILState_Check());
	const int32 ContentModuleIndex = FindPythonContentModuleIndex(InContentModuleName);
	return ContentModuleIndex != INDEX_NONE && PythonContentModules[ContentModuleIndex].bPendingUnload;
}

bool FPythonScriptPlugin::IsPythonContentModuleUnloading(const FString& InContentModuleName) const
{
	check(IsInGameThread() || PyGILState_Check());
	return UnloadingPythonContentModules.Contains(InContentModuleName) || IsPythonContentModuleUnloadPending(InContentModuleName);
}

bool FPythonScriptPlugin::AreContentModulesInitializing(TConstArrayView<FString> InContentModuleNames) const
{
	for (const FPythonContentModuleInfo& ContentModule : ActiveContentModuleStack)
	{
		if (InContentModuleNames.Contains(ContentModule.Name))
		{
			return true;
		}
	}
	return false;
}

TArray<PyThreadState*> FPythonScriptPlugin::FindThreadsExecutingContentModules(TConstArrayView<FString> InContentModuleNames) const
{
	TArray<PyThreadState*> Threads;
	if (InContentModuleNames.IsEmpty())
	{
		return Threads;
	}
	const auto IsContentModuleFilename = [this, InContentModuleNames](PyObject* Filename)
	{
		if (!Filename || !PyUnicode_Check(Filename))
		{
			return false;
		}
		const FString Path = PyUtil::PyStringToUEString(Filename);
		if (Path.IsEmpty() || Path.StartsWith(TEXT("<")))
		{
			return false;
		}
		for (const FString& ContentModuleName : InContentModuleNames)
		{
			const int32 ContentModuleIndex = FindPythonContentModuleIndex(ContentModuleName);
			if (ContentModuleIndex != INDEX_NONE && FPaths::IsUnderDirectory(Path, PythonContentModules[ContentModuleIndex].Info.PythonPath))
			{
				return true;
			}
		}
		return false;
	};

	bool bCurrentThreadOwnsContentModule = AreContentModulesInitializing(InContentModuleNames);
	for (const FFrame* Frame = FFrame::GetThreadLocalTopStackFrame(); Frame && !bCurrentThreadOwnsContentModule; Frame = Frame->PreviousTrackingFrame)
	{
		for (const FString& ContentModuleName : InContentModuleNames)
		{
			const int32 ContentModuleIndex = FindPythonContentModuleIndex(ContentModuleName);
			if (ContentModuleIndex != INDEX_NONE)
			{
				const FString& PackageRoot = PythonContentModules[ContentModuleIndex].Info.PackageRoot;
				bCurrentThreadOwnsContentModule = (Frame->Node && FPathViews::IsParentPathOf(PackageRoot, Frame->Node->GetPackage()->GetName()))
					|| (Frame->Object && FPathViews::IsParentPathOf(PackageRoot, Frame->Object->GetClass()->GetPackage()->GetName()));
				if (bCurrentThreadOwnsContentModule)
				{
					break;
				}
			}
		}
	}

	PyThreadState* CurrentThread = PyThreadState_Get();
	for (PyThreadState* Thread = PyInterpreterState_ThreadHead(PyThreadState_GetInterpreter(CurrentThread)); Thread; Thread = PyThreadState_Next(Thread))
	{
		FPyObjectPtr Frame = FPyObjectPtr::StealReference(reinterpret_cast<PyObject*>(PyThreadState_GetFrame(Thread)));
		bool bMatches = Frame && Thread == CurrentThread && bCurrentThreadOwnsContentModule;
		while (Frame && !bMatches)
		{
			PyFrameObject* PyFrame = reinterpret_cast<PyFrameObject*>(Frame.Get());
			FPyObjectPtr Code = FPyObjectPtr::StealReference(reinterpret_cast<PyObject*>(PyFrame_GetCode(PyFrame)));
			PyObject* Filename = reinterpret_cast<PyCodeObject*>(Code.Get())->co_filename;
			bMatches = IsContentModuleFilename(Filename);
			if (!bMatches && PyUtil::PyObjectToUEString(Filename).StartsWith(TEXT("<")))
			{
				FPyObjectPtr Globals = FPyObjectPtr::StealReference(PyFrame_GetGlobals(PyFrame));
				bMatches = IsContentModuleFilename(PyDict_GetItemString(Globals.Get(), "__file__"));
			}
			Frame = FPyObjectPtr::StealReference(reinterpret_cast<PyObject*>(PyFrame_GetBack(PyFrame)));
		}
		if (bMatches)
		{
			Threads.Add(Thread);
		}
	}
	return Threads;
}

TArray<FString> FPythonScriptPlugin::FindPythonContentModulesAffectedByUnload(TConstArrayView<FString> InContentModuleNames) const
{
	TArray<int32> AffectedContentModuleIndices;
	for (const FString& ContentModuleName : InContentModuleNames)
	{
		const int32 ContentModuleIndex = FindPythonContentModuleIndex(ContentModuleName);
		if (ContentModuleIndex != INDEX_NONE)
		{
			AffectedContentModuleIndices.AddUnique(ContentModuleIndex);
		}
	}
	if (AffectedContentModuleIndices.IsEmpty())
	{
		return {};
	}

	TMap<const UClass*, int32> GeneratedClassOwners;
	ForEachObjectOfClass(UPythonGeneratedClass::StaticClass(), [this, &GeneratedClassOwners](UObject* InObject)
	{
		const UClass* GeneratedClass = CastChecked<UPythonGeneratedClass>(InObject);
		const FString PackageName = GeneratedClass->GetPackage()->GetName();
		for (const FString& Prefix : GetContentModulePathPrefixes(PackageName))
		{
			if (const FString* NameKey = PythonContentModulePackageIndex.RootOwners.Find(Prefix))
			{
				if (const int32* ContentModuleIndex = PythonContentModuleIndices.Find(*NameKey))
				{
					if (FPathViews::IsParentPathOf(PythonContentModules[*ContentModuleIndex].Info.PackageRoot, PackageName))
					{
						GeneratedClassOwners.Add(GeneratedClass, *ContentModuleIndex);
						break;
					}
				}
			}
		}
	}, false, RF_ClassDefaultObject, EInternalObjectFlags::Native);

	TArray<TArray<int32>> DependentContentModuleIndices;
	DependentContentModuleIndices.SetNum(PythonContentModules.Num());
	for (const TPair<const UClass*, int32>& GeneratedClassOwner : GeneratedClassOwners)
	{
		for (const UClass* SuperClass = GeneratedClassOwner.Key->GetSuperClass(); SuperClass; SuperClass = SuperClass->GetSuperClass())
		{
			const int32* SuperClassOwner = GeneratedClassOwners.Find(SuperClass);
			if (SuperClassOwner && *SuperClassOwner != GeneratedClassOwner.Value)
			{
				DependentContentModuleIndices[*SuperClassOwner].AddUnique(GeneratedClassOwner.Value);
			}
		}
	}

	// Unloading a dependent module also removes its unrelated classes, which can have dependents of their own.
	for (int32 AffectedIndex = 0; AffectedIndex < AffectedContentModuleIndices.Num(); ++AffectedIndex)
	{
		const int32 ContentModuleIndex = AffectedContentModuleIndices[AffectedIndex];
		for (const int32 DependentContentModuleIndex : DependentContentModuleIndices[ContentModuleIndex])
		{
			if (!AffectedContentModuleIndices.Contains(DependentContentModuleIndex))
			{
				AffectedContentModuleIndices.Add(DependentContentModuleIndex);
				UE_LOGF(LogPython, Warning,
					"Python Content Module '%ls' is also being unloaded because its generated classes depend on content module '%ls'. Include dependent modules in the unload batch to avoid implicit unloads.",
					*PythonContentModules[DependentContentModuleIndex].Info.Name, *PythonContentModules[ContentModuleIndex].Info.Name);
			}
		}
	}

	TArray<FString> AffectedContentModuleNames;
	AffectedContentModuleNames.Reserve(AffectedContentModuleIndices.Num());
	for (const int32 ContentModuleIndex : AffectedContentModuleIndices)
	{
		AffectedContentModuleNames.Add(PythonContentModules[ContentModuleIndex].Info.Name);
	}
	return AffectedContentModuleNames;
}

bool FPythonScriptPlugin::QueueContentModuleUnloadIfBusy(TConstArrayView<FString> InContentModuleNames, FDeferredContentModuleUnload& Request)
{
	if (InContentModuleNames.IsEmpty() || !bIsInterpreterInitialized)
	{
		return false;
	}
	{
		FPyScopedGIL GIL;
		TArray<PyThreadState*> Threads = FindThreadsExecutingContentModules(InContentModuleNames);
		// Pending teardown callbacks and loaded listeners may still depend on these content modules.
		if (Threads.IsEmpty() && !AreContentModulesInitializing(InContentModuleNames) && UnloadingPythonContentModules.IsEmpty() && ContentModuleEventDispatchDepth == 0)
		{
			return false;
		}

		QueueContentModuleUnload(InContentModuleNames, Request);
		UE_LOGF(LogPython, Verbose, "Deferred Python Content Module teardown until execution, active teardown, and loaded-event dispatch finish.");
	}
	return true;
}

void FPythonScriptPlugin::QueueContentModuleUnload(TConstArrayView<FString> InContentModuleNames, FDeferredContentModuleUnload& Request)
{
	{
		FPyScopedGIL GIL;
		Request.ContentModules.Reset();
		TArray<FString> NewlyPendingContentModules;
		for (const FString& ContentModuleName : InContentModuleNames)
		{
			const int32 ContentModuleIndex = FindPythonContentModuleIndex(ContentModuleName);
			if (ContentModuleIndex != INDEX_NONE)
			{
				FPythonContentModule& ContentModule = PythonContentModules[ContentModuleIndex];
				Request.ContentModules.Emplace(ContentModule.Info.Name, ContentModule.Generation);
				if (!ContentModule.bPendingUnload)
				{
					ContentModule.bPendingUnload = true;
					NewlyPendingContentModules.Add(ContentModule.Info.Name);
				}
			}
		}
		DeferredContentModuleUnloads.Add(MoveTemp(Request));
		NextDeferredContentModuleCheckTime = 0.0;

		// One cooperative interrupt per newly pending content module, never terminate a native thread or its interpreter.
		const TArray<PyThreadState*> Threads = FindThreadsExecutingContentModules(NewlyPendingContentModules);
		for (PyThreadState* Thread : Threads)
		{
			const int32 AffectedThreads = PyThreadState_SetAsyncExc(Thread->thread_id, PyExc_KeyboardInterrupt);
			if (AffectedThreads != 1)
			{
				if (AffectedThreads > 1)
				{
					PyThreadState_SetAsyncExc(Thread->thread_id, nullptr);
				}
				UE_LOGF(LogPython, Warning, "Could not request Python cancellation; content module cleanup will wait until execution finishes.");
			}
		}
	}
}

void FPythonScriptPlugin::ProcessDeferredContentModuleUnloads()
{
	if (bProcessingDeferredContentModuleUnloads || ContentModuleEventDispatchDepth > 0 || DeferredContentModuleUnloads.IsEmpty() || !UnloadingPythonContentModules.IsEmpty() || !bIsInterpreterInitialized || !PyUtil::CanTickPython()
		|| FPlatformTime::Seconds() < NextDeferredContentModuleCheckTime)
	{
		return;
	}
	TGuardValue<bool> ProcessingUnloadsGuard(bProcessingDeferredContentModuleUnloads, true);
	TArray<FDeferredContentModuleUnload> Requests = MoveTemp(DeferredContentModuleUnloads);
	for (FDeferredContentModuleUnload& Request : Requests)
	{
		TArray<FString> ContentModuleNames;
		for (const TPair<FString, uint64>& ContentModuleId : Request.ContentModules)
		{
			const int32 ContentModuleIndex = FindPythonContentModuleIndex(ContentModuleId.Key);
			if (ContentModuleIndex != INDEX_NONE && PythonContentModules[ContentModuleIndex].Generation == ContentModuleId.Value)
			{
				ContentModuleNames.AddUnique(ContentModuleId.Key);
			}
		}
		if (ContentModuleNames.IsEmpty())
		{
			continue;
		}
		ExecuteContentModuleUnloadRequest(ContentModuleNames, Request);
	}
	NextDeferredContentModuleCheckTime = FPlatformTime::Seconds() + 0.1;
}

TArray<int32> FPythonScriptPlugin::GetPythonContentModuleIndicesInLoadOrder() const
{
	TArray<int32> OrderedIndices;
	OrderedIndices.Reserve(PythonContentModules.Num());
	for (int32 ContentModuleIndex = 0; ContentModuleIndex < PythonContentModules.Num(); ++ContentModuleIndex)
	{
		OrderedIndices.Add(ContentModuleIndex);
	}
	OrderedIndices.Sort([this](const int32 LeftIndex, const int32 RightIndex)
	{
		const FPythonContentModule& Left = PythonContentModules[LeftIndex];
		const FPythonContentModule& Right = PythonContentModules[RightIndex];
		return Left.LoadOrder == Right.LoadOrder ? Left.Generation < Right.Generation : Left.LoadOrder < Right.LoadOrder;
	});
	return OrderedIndices;
}

int32 FPythonScriptPlugin::FindPythonContentModuleIndex(FStringView InContentModuleName) const
{
	const int32* Index = PythonContentModuleIndices.Find(FString(InContentModuleName));
	return Index && PythonContentModules[*Index].Info.Name == InContentModuleName ? *Index : INDEX_NONE;
}

FPathPermissionList FPythonScriptPlugin::BuildStartupScriptPermissionList() const
{
	// Boot-time interpreters use only explicit Python grants; legacy policy is applied when filtering.
	return StartupScriptAllowedPaths;
}

bool FPythonScriptPlugin::IsStartupScriptPermitted(const FString& InFilenamePath, const FPathPermissionList& InPermissionList)
{
#if WITH_EDITOR
	if (!UE::Python::Private::bIsPythonInRestrictiveMode)
	{
		return true;
	}

	const TSharedPtr<IPlugin> PythonPlugin = IPluginManager::Get().FindPlugin("PythonScriptPlugin");
	if (PythonPlugin && FPaths::IsUnderDirectory(InFilenamePath, PythonPlugin->GetContentDir() / TEXT("Python")))
	{
		return true;
	}

	// Python filenames can contain dots (eg, "my.tool.py") that are not valid in package names, but they must still be attributed
	const FPackageName::EConvertFlags ConvertFlags = FPackageName::EConvertFlags::AllowDots;

	// Temporary compatibility: dynamic-interpreter callers grant project access through asset-folder permissions.
	// Boot-time interpreters require explicit Python grants instead.
	if (UE::Python::Private::bIsPythonLifeCycleDynamic)
	{
		FPathPermissionList LegacyPermissionList = InPermissionList;
		LegacyPermissionList.Append(IAssetTools::Get().GetFolderPermissionList().Get());
		FString PackagePath;
		return FPackageName::TryConvertFilenameToLongPackageName(InFilenamePath, PackagePath, nullptr, ConvertFlags)
			&& LegacyPermissionList.PassesStartsWithFilter(PackagePath);
	}

	// Python grants use package paths. Additional paths registered with a mount point root are judged by that root, the same way their generated types are attributed.
	// An unmapped absolute filename can come back as a "package name" that is just the filename without its extension, so require a mounted root.
	FString PackagePath;
	if (!FPackageName::TryConvertFilenameToLongPackageName(InFilenamePath, PackagePath, nullptr, ConvertFlags) || FPackageName::GetPackageMountPoint(PackagePath).IsNone())
	{
		PackagePath.Reset();
		if (!FPythonAdditionalPaths::Get().TryConvertFilenameToAdditionalPathMountPoint(InFilenamePath, PackagePath))
		{
			return false;
		}
	}
	return IsStartupScriptPackagePathPermitted(PackagePath, InPermissionList);
#else	// WITH_EDITOR
	return true;
#endif	// WITH_EDITOR
}

bool FPythonScriptPlugin::IsStartupScriptPackagePathPermitted(const FString& InPackagePath, const FPathPermissionList& InPermissionList)
{
	// An empty allow list would pass everything, which is the opposite of what restrictive mode with no grants means
	return InPermissionList.HasAllowListEntries() && InPermissionList.PassesStartsWithFilter(InPackagePath);
}

bool FPythonScriptPlugin::IsPythonFileRunPermitted(const FString& InFilenamePath) const
{
#if WITH_EDITOR
	if (!StartupScriptAllowAllOwners.IsEmpty() || !UE::Python::Private::bIsPythonInRestrictiveMode)
	{
		return true;
	}

	// Collapse any ".." (eg, from a relative filename resolved against a sys.path entry), so that the file is attributed by where it really is
	FString Filename = FPaths::ConvertRelativePathToFull(InFilenamePath);
	FPaths::NormalizeFilename(Filename);

	const TSharedPtr<IPlugin> PythonPlugin = IPluginManager::Get().FindPlugin("PythonScriptPlugin");
	if (PythonPlugin && FPaths::IsUnderDirectory(Filename, PythonPlugin->GetContentDir() / TEXT("Python")))
	{
		return true;
	}

	// Attribute the file the same way PyUtil::GetGeneratedTypeOuterAndName attributes the types it declares; only Python content is restricted
	FString PackagePath;
	// An unmapped absolute filename can come back as a "package name" that is just the filename without its extension, so require a mounted root.
	// Python filenames can contain dots (eg, "my.tool.py") that are not valid in package names, but they must still be attributed.
	if (FPackageName::TryConvertFilenameToLongPackageName(Filename, PackagePath, nullptr, FPackageName::EConvertFlags::AllowDots))
	{
		if (const FName MountPoint = FPackageName::GetPackageMountPoint(PackagePath, /*InWithoutSlashes*/false); !MountPoint.IsNone())
		{
			// Python content lives in a content root's top-level Python folder, eg "/MyPlugin/Python/my_script"; the root may span several path components
			if (!FStringView(PackagePath).RightChop(MountPoint.GetStringLength()).StartsWith(TEXTVIEW("Python/"), ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		else
		{
			PackagePath.Reset();
		}
	}
	if (PackagePath.IsEmpty())
	{
		// A file under an additional path registered with a mount point root belongs to that root, so it needs that root's permission.
		// Those mappings can only be queried on the game thread, so a file run from another thread is attributed by its mount alone.
		if (!IsInGameThread() || !FPythonAdditionalPaths::Get().TryConvertFilenameToAdditionalPathMountPoint(Filename, PackagePath))
		{
			return true;
		}
	}

	// The legacy dynamic-lifecycle rules also consult the asset folder permissions
	if (UE::Python::Private::bIsPythonLifeCycleDynamic)
	{
		return IsStartupScriptPermitted(Filename, BuildStartupScriptPermissionList());
	}

	// Check the attributed path directly, since converting the filename again could attribute it differently
	return IsStartupScriptPackagePathPermitted(PackagePath, BuildStartupScriptPermissionList());
#else	// WITH_EDITOR
	return true;
#endif	// WITH_EDITOR
}

bool FPythonScriptPlugin::RunStartupScript(const FString& InPythonPath, const FPythonContentModuleInfo* InContentModule)
{
	check(IsInGameThread());
	const FString StartupScript = InPythonPath / TEXT("init_unreal.py");
	const FText StartupScriptInfoText = FText::Format(LOCTEXT("PythonScriptPluginInitScripts_Running", "Running start-up script {0}..."), FText::FromString(StartupScript));

	double UnusedTotalTime = 0.0;
	FScopedDurationTimeCustomLogger TimeLogger(*StartupScriptInfoText.ToString(), UnusedTotalTime, [](const TCHAR* Msg) { UE_LOGF(LogPython, Display, "%ls", Msg) });

	FString ContentModuleName;
	uint64 ContentModuleGeneration = 0;
	if (InContentModule)
	{
		FPyScopedGIL GIL;
		ReservePythonContentModule(*InContentModule);
		ActiveContentModuleStack.Add(*InContentModule);
		ContentModuleName = InContentModule->Name;
		const int32 ContentModuleIndex = FindPythonContentModuleIndex(ContentModuleName);
		check(ContentModuleIndex != INDEX_NONE);
		ContentModuleGeneration = PythonContentModules[ContentModuleIndex].Generation;
	}
	ON_SCOPE_EXIT
	{
		if (InContentModule)
		{
			FPyScopedGIL GIL;
			ReleasePythonContentModule(ActiveContentModuleStack.Last());
			ActiveContentModuleStack.Pop();
		}
	};

	if (InContentModule)
	{
		UE_LOGF(LogPython, Log, "Python Content Module '%ls' loading", *ContentModuleName);
		return RunContentModuleStartupScript(StartupScript, ContentModuleName, ContentModuleGeneration);
	}

	// Paths without a content-module lifetime retain their shared console execution scope.
	FPythonCommandEx InitUnrealPythonCommand;
	InitUnrealPythonCommand.FileExecutionScope = EPythonFileExecutionScope::Public;
	RunFile(*StartupScript, *InitUnrealPythonCommand.Command, InitUnrealPythonCommand);
	return true;
}

FPyObjectPtr FPythonScriptPlugin::SelectContentModuleStartupExports(PyObject* InModule)
{
	FPyObjectPtr Names = FPyObjectPtr::StealReference(PyObject_GetAttrString(InModule, "__all__"));
	const bool bHasAll = Names.IsValid();

	if (!Names)
	{
		if (!PyErr_ExceptionMatches(PyExc_AttributeError))
		{
			return FPyObjectPtr();
		}
		PyErr_Clear();
		Names = FPyObjectPtr::StealReference(PyDict_Keys(PyModule_GetDict(InModule)));
	}

	FPyObjectPtr Exports = FPyObjectPtr::StealReference(PyDict_New());
	if (!Names || !Exports)
	{
		return FPyObjectPtr();
	}

	if (!PySequence_Check(Names))
	{
		PyErr_Format(PyExc_TypeError, "__all__ must be a sequence, not %.200s", Py_TYPE(Names.Get())->tp_name);
		return FPyObjectPtr();
	}
	FPyObjectPtr NameSequence = FPyObjectPtr::StealReference(PySequence_Fast(Names, "__all__ must be a sequence"));
	if (!NameSequence)
	{
		return FPyObjectPtr();
	}

	const Py_ssize_t NameCount = PySequence_Fast_GET_SIZE(NameSequence.Get());
	for (Py_ssize_t Index = 0; Index < NameCount; ++Index)
	{
		FPyObjectPtr Name = FPyObjectPtr::StealReference(PySequence_GetItem(NameSequence, Index));
		if (!Name)
		{
			return FPyObjectPtr();
		}
		if (!PyUnicode_Check(Name))
		{
			if (!bHasAll)
			{
				continue;
			}
			PyErr_Format(PyExc_TypeError, "__all__ must contain strings, not %.200s", Py_TYPE(Name.Get())->tp_name);
			return FPyObjectPtr();
		}
		if (!bHasAll && PyUnicode_GetLength(Name) > 0 && PyUnicode_ReadChar(Name, 0) == '_')
		{
			continue;
		}
		FPyObjectPtr Value = FPyObjectPtr::StealReference(PyObject_GetAttr(InModule, Name));
		if (!Value || PyDict_SetItem(Exports, Name, Value) != 0)
		{
			return FPyObjectPtr();
		}
	}

	return Exports;
}

bool FPythonScriptPlugin::RunContentModuleStartupScript(const FString& InFilename, const FString& InContentModuleName, const uint64 InContentModuleGeneration)
{
	const FString ModuleName = TEXT("_ue_content_init_") + InContentModuleName;
	{
		FPyScopedGIL GIL;
		FPyObjectPtr ImportUtil = FPyObjectPtr::StealReference(PyImport_ImportModule("importlib.util"));
		FPyObjectPtr ModuleSpec = ImportUtil
			? FPyObjectPtr::StealReference(PyObject_CallMethod(ImportUtil, "spec_from_file_location", "ss", TCHAR_TO_UTF8(*ModuleName), TCHAR_TO_UTF8(*InFilename)))
			: FPyObjectPtr();
		FPyObjectPtr Module = ModuleSpec
			? FPyObjectPtr::StealReference(PyObject_CallMethod(ImportUtil, "module_from_spec", "O", ModuleSpec.Get()))
			: FPyObjectPtr();
		if (!Module)
		{
			PyUtil::LogPythonError();
			return false;
		}

		PyObject* ModuleGlobals = PyModule_GetDict(Module);
		if (PyDict_SetItemString(ModuleGlobals, "__builtins__", PyEval_GetBuiltins()) != 0
			|| PyDict_SetItemString(ModuleGlobals, "unreal", PyUnrealModule) != 0)
		{
			PyUtil::LogPythonError();
			return false;
		}
		FPyObjectPtr InitialGlobals = FPyObjectPtr::StealReference(PyDict_Copy(ModuleGlobals));
		if (!InitialGlobals)
		{
			PyUtil::LogPythonError();
			return false;
		}

		PyObject* Modules = PyImport_GetModuleDict();
		if (PyDict_GetItemString(Modules, TCHAR_TO_UTF8(*ModuleName)))
		{
			UE_LOGF(LogPython, Error, "Cannot initialize '%ls': generated Python module '%ls' already exists.", *InFilename, *ModuleName);
			return false;
		}
		if (PyDict_SetItemString(Modules, TCHAR_TO_UTF8(*ModuleName), Module) != 0)
		{
			PyUtil::LogPythonError();
			return false;
		}

		FPythonCommandEx Command;
		// RunFile acquires the GIL for Python work; keep native file IO and reinstancing outside it.
		// Module retains ModuleGlobals until the GIL is reacquired below.
		Py_BEGIN_ALLOW_THREADS
		RunFile(*InFilename, *Command.Command, Command, ModuleGlobals);
		Py_END_ALLOW_THREADS

		// Export partial startup definitions only if selection succeeds; missing __all__ names prevent all exports.
		// Snapshot before touching console bindings because replacing them can run finalizers.
		FPyObjectPtr Exports = SelectContentModuleStartupExports(Module);
		if (!Exports)
		{
			PyUtil::LogPythonError();
			return true;
		}
		Py_ssize_t Position = 0;
		PyObject* Name = nullptr;
		PyObject* Value = nullptr;
		while (PyDict_Next(Exports, &Position, &Name, &Value))
		{
			if (PyDict_GetItem(InitialGlobals, Name) == Value)
			{
				continue;
			}
			const FString ExportName = PyUtil::PyObjectToUEString(Name);
			// Module metadata must stay isolated even when explicitly selected by __all__.
			if (ExportName.StartsWith(TEXT("__")) && ExportName.EndsWith(TEXT("__")))
			{
				continue;
			}

			// Hold the old binding until the ownership table is consistent with the console.
			FPyObjectPtr PreviousValue = FPyObjectPtr::NewReference(PyDict_GetItem(PyConsoleGlobalDict, Name));
			if (PyDict_SetItem(PyConsoleGlobalDict, Name, Value) != 0)
			{
				PyUtil::LogPythonError();
				continue;
			}
			FPythonConsoleExport Export;
			FPythonConsoleExport PreviousExport;
			ContentModuleConsoleExports.RemoveAndCopyValue(ExportName, PreviousExport);
			if (PreviousExport.GetValue() == Value && PreviousValue.GetPtr() == Value)
			{
				Export.ContentModuleGenerations = MoveTemp(PreviousExport.ContentModuleGenerations);
				Export.bHasExternalOwner = PreviousExport.bHasExternalOwner;
			}
			else
			{
				Export.bHasExternalOwner = PreviousValue.GetPtr() == Value;
			}
			Export.ContentModuleGenerations.Add(InContentModuleGeneration);
			Export.Name = FPyObjectPtr::NewReference(Name);
			Export.WeakValue = FPyObjectPtr::StealReference(PyWeakref_NewRef(Value, nullptr));
			if (!Export.WeakValue)
			{
				PyErr_Clear();
				Export.Value = FPyObjectPtr::NewReference(Value);
			}
			ContentModuleConsoleExports.Add(ExportName, MoveTemp(Export));
		}
	}
	return true;
}

void FPythonScriptPlugin::RemoveContentModuleConsoleExports(TConstArrayView<uint64> InContentModuleGenerations)
{
	{
		FPyScopedGIL GIL;
		TArray<FPythonConsoleExport> RemovedExports;
		for (auto It = ContentModuleConsoleExports.CreateIterator(); It; ++It)
		{
			for (const uint64 Generation : InContentModuleGenerations)
			{
				It.Value().ContentModuleGenerations.Remove(Generation);
			}
			if (It.Value().ContentModuleGenerations.IsEmpty() || !It.Value().GetValue())
			{
				RemovedExports.Add(MoveTemp(It.Value()));
				It.RemoveCurrent();
			}
		}
		for (const FPythonConsoleExport& Export : RemovedExports)
		{
			if (!Export.bHasExternalOwner && Export.GetValue() && PyDict_GetItem(PyConsoleGlobalDict, Export.Name) == Export.GetValue()
				&& PyDict_DelItem(PyConsoleGlobalDict, Export.Name) != 0)
			{
				PyUtil::LogPythonError();
			}
		}
	}
}

bool FPythonScriptPlugin::InitializePythonContentModuleSitePackages(const FString& InContentModuleName, const FPathPermissionList& InPermissionList)
{
	check(IsInGameThread());
#if WITH_DEV_AUTOMATION_TESTS
	if (PermissionTestContentModules && !PermissionTestContentModules->Contains(InContentModuleName))
	{
		return false;
	}
#endif

	if (ActiveContentModuleStack.ContainsByPredicate([&InContentModuleName](const FPythonContentModuleInfo& ContentModule) { return ContentModule.Name == InContentModuleName; }))
	{
		return false;
	}

	int32 ContentModuleIndex = FindPythonContentModuleIndex(InContentModuleName);
	if (ContentModuleIndex == INDEX_NONE || PythonContentModules[ContentModuleIndex].bPendingUnload)
	{
		return false;
	}
	const FPythonContentModuleInfo ContentModuleInfo = PythonContentModules[ContentModuleIndex].Info;
	const bool bPermittedByAllowPaths = IsStartupScriptPermitted(ContentModuleInfo.PythonPath / TEXT("init_unreal.py"), InPermissionList);
	if (!bPermittedByAllowPaths && StartupScriptAllowAllOwners.IsEmpty())
	{
		return false;
	}
	if (PythonContentModules[ContentModuleIndex].bSitePackagesInitialized)
	{
		return true;
	}
	AdmitPermittedPythonContentModules();

	{
		FPyScopedGIL GIL;
		// Mark before executing .pth imports, which can re-enter through mounts, permission changes, or unloads.
		PythonContentModules[ContentModuleIndex].bSitePackagesInitialized = true;
		ReservePythonContentModule(ContentModuleInfo);
		ActiveContentModuleStack.Add(ContentModuleInfo);
		ON_SCOPE_EXIT
		{
			ReleasePythonContentModule(ActiveContentModuleStack.Last());
			ActiveContentModuleStack.Pop();
		};
		for (const FString& SitePkgDir : PyUtil::GetSitePackageSubdirs())
		{
			PyUtil::AddSitePackagesPath(ContentModuleInfo.PythonPath / SitePkgDir);
			ContentModuleIndex = FindPythonContentModuleIndex(InContentModuleName);
			if (ContentModuleIndex == INDEX_NONE || PythonContentModules[ContentModuleIndex].bPendingUnload)
			{
				return false;
			}
		}
	}
	return true;
}

void FPythonScriptPlugin::CompletePythonContentModuleLoad(const FString& InContentModuleName, const FPathPermissionList& InPermissionList)
{
	LLM_SCOPE_BYNAME(TEXT("PythonScriptPlugin"));
#if CPUPROFILERTRACE_ENABLED
	TStringBuilder<256> TraceScopeName;
	TraceScopeName.Appendf(TEXT("FPythonScriptPlugin::CompletePythonContentModuleLoad(%s)"), *InContentModuleName);
	TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(TraceScopeName.ToString());
#endif
	ON_SCOPE_EXIT
	{
		if (bPendingContentModulePermissionReconciliation)
		{
			ReconcilePythonContentModulePermissions();
		}
	};

	if (!InitializePythonContentModuleSitePackages(InContentModuleName, InPermissionList))
	{
		return;
	}

	int32 ContentModuleIndex = FindPythonContentModuleIndex(InContentModuleName);
	if (ContentModuleIndex == INDEX_NONE || PythonContentModules[ContentModuleIndex].bPendingUnload)
	{
		return;
	}

	if (!PythonContentModules[ContentModuleIndex].bStartupScriptRun)
	{
		const FPythonContentModuleInfo ContentModuleInfo = PythonContentModules[ContentModuleIndex].Info;
		const FString StartupScript = ContentModuleInfo.PythonPath / TEXT("init_unreal.py");
		const bool bPermittedByAllowPaths = IsStartupScriptPermitted(StartupScript, BuildStartupScriptPermissionList());
		if (!bPermittedByAllowPaths && StartupScriptAllowAllOwners.IsEmpty())
		{
			return;
		}
		if (!FPaths::FileExists(StartupScript))
		{
			PythonContentModules[ContentModuleIndex].bStartupScriptRun = true;
		}
		else if (!UE::Python::Private::ShouldRunContentModuleStartupScript(ContentModuleInfo.Name))
		{
			UE_LOGF(LogPython, Log, "Skipping start-up script %ls: none of the modules of plugin '%ls' are auto-loaded in this process", *StartupScript, *ContentModuleInfo.Name);
			PythonContentModules[ContentModuleIndex].bStartupScriptRun = true;
		}
		else
		{
			// Mark before running: the script may re-enter through a mount or a permission change, and must not run twice
			PythonContentModules[ContentModuleIndex].bStartupScriptRun = true;
			const bool bStartupScriptStarted = RunStartupScript(ContentModuleInfo.PythonPath, &ContentModuleInfo);

			ContentModuleIndex = FindPythonContentModuleIndex(InContentModuleName);
			if (ContentModuleIndex == INDEX_NONE)
			{
				return;
			}
			if (!bStartupScriptStarted)
			{
				PythonContentModules[ContentModuleIndex].bStartupScriptRun = false;
				return;
			}
		}
	}

	if (!bIsFullyInitialized || PythonContentModules[ContentModuleIndex].bPendingUnload || !PythonContentModules[ContentModuleIndex].bStartupScriptRun || PythonContentModules[ContentModuleIndex].bLoaded
		|| (StartupScriptAllowAllOwners.IsEmpty() && !IsStartupScriptPermitted(PythonContentModules[ContentModuleIndex].Info.PythonPath / TEXT("init_unreal.py"), BuildStartupScriptPermissionList())))
	{
		return;
	}

	PythonContentModules[ContentModuleIndex].LoadOrder = NextContentModuleLoadOrder++;
	PythonContentModules[ContentModuleIndex].bLoaded = true;
	const FPythonContentModuleInfo LoadedContentModuleInfo = PythonContentModules[ContentModuleIndex].Info;
	TGuardValue<int32> DispatchGuard(ContentModuleEventDispatchDepth, ContentModuleEventDispatchDepth + 1);
	UE_LOGF(LogPython, Verbose, "Python Content Module '%ls' loaded", *LoadedContentModuleInfo.Name);
	OnPythonContentModuleLoadedDelegate.Broadcast(LoadedContentModuleInfo);
}

void FPythonScriptPlugin::RunPendingContentModuleStartupScripts()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::RunPendingContentModuleStartupScripts)

	AdmitPermittedPythonContentModules();

	TArray<FString> PendingContentModuleNames;
	for (const FPythonContentModule& ContentModule : PythonContentModules)
	{
		if (!ContentModule.bLoaded)
		{
			PendingContentModuleNames.Add(ContentModule.Info.Name);
		}
	}

	// A permission grant can synchronously start many content modules on the game thread.
	FScopedSlowTask Progress(PendingContentModuleNames.Num(), LOCTEXT("PythonContentModulesLoading", "Loading Python scripts..."));
	Progress.MakeDialogDelayed(0.1f);

	for (const FString& PendingContentModuleName : PendingContentModuleNames)
	{
		Progress.EnterProgressFrame(1.0f, FText::Format(LOCTEXT("PythonContentModuleLoading", "Loading Python for {0}..."), FText::FromString(PendingContentModuleName)));
		CompletePythonContentModuleLoad(PendingContentModuleName, BuildStartupScriptPermissionList());
	}
}

void FPythonScriptPlugin::ReconcilePythonContentModulePermissions()
{
	check(IsInGameThread());
	bPendingContentModulePermissionReconciliation = true;
	if (!bIsInterpreterInitialized || bIsShuttingDown || bRunningStartupScripts || bReconcilingContentModulePermissions
		|| !ActiveContentModuleStack.IsEmpty() || ContentModuleEventDispatchDepth > 0 || !UnloadingPythonContentModules.IsEmpty())
	{
		return;
	}
	TGuardValue<bool> ReconciliationGuard(bReconcilingContentModulePermissions, true);
	bPendingContentModulePermissionReconciliation = false;

	const FPathPermissionList FolderPermissionList = BuildStartupScriptPermissionList();

	TArray<FString> ContentModuleNamesToUnload;
	for (FPythonContentModule& ContentModule : PythonContentModules)
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (PermissionTestContentModules && !PermissionTestContentModules->Contains(ContentModule.Info.Name))
		{
			continue;
		}
#endif
		if (!ContentModule.bPythonPathRegistered || ContentModule.bPendingUnload)
		{
			continue;
		}

		if (StartupScriptAllowAllOwners.IsEmpty() && !IsStartupScriptPermitted(ContentModule.Info.PythonPath / TEXT("init_unreal.py"), FolderPermissionList))
		{
			ContentModuleNamesToUnload.Add(ContentModule.Info.Name);
		}
	}

	UnloadPythonContentModulesToPending(ContentModuleNamesToUnload);
	AdmitPermittedPythonContentModules();
	if (bIsFullyInitialized)
	{
		RunPendingContentModuleStartupScripts();
	}
}

FPythonScriptPlugin::FContentModuleTeardownResult FPythonScriptPlugin::ExecuteContentModuleUnloadRequest(TConstArrayView<FString> InContentModuleNames, FDeferredContentModuleUnload& Request)
{
	// A module may have generated new subclasses while this request was waiting for execution to finish.
	const TArray<FString> AffectedContentModuleNames = FindPythonContentModulesAffectedByUnload(InContentModuleNames);
	if (Request.bRestoreToPending)
	{
		for (const FString& ContentModuleName : AffectedContentModuleNames)
		{
			// Dependencies discovered after deferral need snapshots too; never replace an original snapshot.
			if (Request.ContentModuleProducers.Contains(ContentModuleName))
			{
				continue;
			}
			TRefCountPtr<UE::PackageName::IMountPoint>& Producer = Request.ContentModuleProducers.Add(ContentModuleName);
			const int32 ContentModuleIndex = FindPythonContentModuleIndex(ContentModuleName);
			if (ContentModuleIndex == INDEX_NONE)
			{
				continue;
			}
			const FPythonContentModuleInfo& ContentModule = PythonContentModules[ContentModuleIndex].Info;
			TRefCountPtr<UE::PackageName::IMountPoint> ContentMount = FPackageName::FindMountPointByRootPackageName((TEXT("/") + ContentModule.Name) / TEXT(""));
			if (ContentMount && ContentMount->IsMounted())
			{
				FString PythonPath = FString(ContentMount->GetLocalPathAbsolute()) / TEXT("Python");
				if (PyUtil::NormalizePythonPath(PythonPath) && FPathViews::Equals(PythonPath, ContentModule.PythonPath))
				{
					Producer = MoveTemp(ContentMount);
				}
			}
		}
	}
	if (QueueContentModuleUnloadIfBusy(AffectedContentModuleNames, Request))
	{
		return {};
	}

	FContentModuleTeardownResult Result = ExecutePythonContentModuleTeardown(AffectedContentModuleNames, /*bInterpreterShuttingDown*/false);
	if (Request.bRestoreToPending)
	{
		TArray<FString> RestoredContentModuleNames;
		for (const FPythonContentModuleInfo& UnloadedContentModule : Result.TornDownContentModules)
		{
			// Validate after the entire batch: a later callback can remove or replace an earlier content module's producer.
			const TRefCountPtr<UE::PackageName::IMountPoint>* Producer = Request.ContentModuleProducers.Find(UnloadedContentModule.Name);
			if (Producer && *Producer && (*Producer)->IsMounted()
				&& FPackageName::FindMountPointByRootPackageName((TEXT("/") + UnloadedContentModule.Name) / TEXT("")) == *Producer)
			{
				if (RegisterPythonContentModule(UnloadedContentModule, false))
				{
					RestoredContentModuleNames.Add(UnloadedContentModule.Name);
				}
			}
		}
		if (bIsFullyInitialized)
		{
			for (const FString& RestoredContentModuleName : RestoredContentModuleNames)
			{
				CompletePythonContentModuleLoad(RestoredContentModuleName, BuildStartupScriptPermissionList());
			}
		}
	}
	if (!Result.bSucceeded)
	{
		QueueContentModuleUnload(AffectedContentModuleNames, Request);
	}
	else if (!bIsShuttingDown && !IsEngineExitRequested())
	{
		// Teardown's import blocker and reservations are gone, and any permission-driven restoration has finished.
		TGuardValue<int32> DispatchGuard(ContentModuleEventDispatchDepth, ContentModuleEventDispatchDepth + 1);
		for (const FPythonContentModuleInfo& ContentModule : Result.TornDownContentModules)
		{
			OnPythonContentModuleUnloadedDelegate.Broadcast(ContentModule);
		}
	}
	return Result;
}

void FPythonScriptPlugin::UnloadPythonContentModulesToPending(TConstArrayView<FString> InContentModuleNames)
{
	FDeferredContentModuleUnload Request;
	Request.bRestoreToPending = true;
	ExecuteContentModuleUnloadRequest(InContentModuleNames, Request);
}

TArray<FPythonContentModuleInfo> FPythonScriptPlugin::TeardownPythonContentModules(TConstArrayView<FString> InContentModuleNames, const bool bInterpreterShuttingDown)
{
	if (bInterpreterShuttingDown)
	{
		return ExecutePythonContentModuleTeardown(InContentModuleNames, true).TornDownContentModules;
	}

	FDeferredContentModuleUnload Request;
	return ExecuteContentModuleUnloadRequest(InContentModuleNames, Request).TornDownContentModules;
}

FPythonScriptPlugin::FContentModuleTeardownResult FPythonScriptPlugin::ExecutePythonContentModuleTeardown(TConstArrayView<FString> InContentModuleNames, const bool bInterpreterShuttingDown)
{
	LLM_SCOPE_BYNAME(TEXT("PythonScriptPlugin"));
#if CPUPROFILERTRACE_ENABLED
	TStringBuilder<256> TraceScopeName;
	if (InContentModuleNames.Num() == 1)
	{
		TraceScopeName.Appendf(TEXT("FPythonScriptPlugin::TeardownPythonContentModules(%s)"), *InContentModuleNames[0]);
	}
	else
	{
		TraceScopeName.Appendf(TEXT("FPythonScriptPlugin::TeardownPythonContentModules(%d content modules)"), InContentModuleNames.Num());
	}
	TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(TraceScopeName.ToString());
#endif

	FContentModuleTeardownResult Result;
	TArray<FPythonContentModuleInfo>& TornDownContentModules = Result.TornDownContentModules;
	if (InContentModuleNames.IsEmpty())
	{
		return Result;
	}

	// Teardown can block on whole-editor reference replacement and GC; Slate may already be gone at shutdown.
	const bool bSingleContentModule = InContentModuleNames.Num() == 1;
	FScopedSlowTask Progress(3.0f * InContentModuleNames.Num() + 1.0f, bSingleContentModule
		? FText::Format(LOCTEXT("PythonContentModuleUnloading", "Unloading Python for {0}..."), FText::FromString(InContentModuleNames[0]))
		: LOCTEXT("PythonContentModulesUnloading", "Unloading Python scripts..."));
	if (!bInterpreterShuttingDown)
	{
		Progress.MakeDialogDelayed(0.1f);
	}

	TArray<FPythonContentModule> ContentModulesToUnload;
	ContentModulesToUnload.Reserve(InContentModuleNames.Num());
	{
		FPyScopedGIL GIL;
		TSet<int32> ContentModuleIndicesToRemove;
		ContentModuleIndicesToRemove.Reserve(InContentModuleNames.Num());
		for (const FString& ContentModuleName : InContentModuleNames)
		{
			const int32 ContentModuleIndex = FindPythonContentModuleIndex(ContentModuleName);
			if (ContentModuleIndex != INDEX_NONE)
			{
				FPythonContentModule& ContentModule = ContentModulesToUnload.Add_GetRef(MoveTemp(PythonContentModules[ContentModuleIndex]));
				ContentModuleIndicesToRemove.Add(ContentModuleIndex);
				PythonContentModuleIndices.Remove(ContentModule.Info.Name);
				UnloadingPythonContentModules.Add(ContentModule.Info.Name, ContentModule.Info);
			}
		}
		if (!ContentModuleIndicesToRemove.IsEmpty())
		{
			// Preserve survivor order and update positions once for the entire batch, before callbacks can re-enter.
			int32 WriteIndex = 0;
			for (int32 ReadIndex = 0; ReadIndex < PythonContentModules.Num(); ++ReadIndex)
			{
				if (!ContentModuleIndicesToRemove.Contains(ReadIndex))
				{
					if (WriteIndex != ReadIndex)
					{
						PythonContentModules[WriteIndex] = MoveTemp(PythonContentModules[ReadIndex]);
					}
					PythonContentModuleIndices.FindChecked(PythonContentModules[WriteIndex].Info.Name) = WriteIndex;
					++WriteIndex;
				}
			}
			PythonContentModules.SetNum(WriteIndex, EAllowShrinking::No);
		}
	}
	ON_SCOPE_EXIT
	{
		{
			FPyScopedGIL GIL;
			for (FPythonContentModule& ContentModule : ContentModulesToUnload)
			{
				UnloadingPythonContentModules.Remove(ContentModule.Info.Name);
				if (!Result.bSucceeded)
				{
					ContentModule.bPendingUnload = true;
					PythonContentModuleIndices.Add(ContentModule.Info.Name, PythonContentModules.Num());
					PythonContentModules.Add(MoveTemp(ContentModule));
				}
				else
				{
					ReleasePythonContentModule(ContentModule.Info);
				}
			}
		}
		if (!bInterpreterShuttingDown)
		{
			ProcessDeferredPythonContentMounts();
		}
	};

	// Detach the whole batch before callbacks can recursively unload a later content module and purge its modules early.
	TornDownContentModules.Reserve(ContentModulesToUnload.Num());
	for (FPythonContentModule& ContentModule : ContentModulesToUnload)
	{
		TornDownContentModules.Add(ContentModule.Info);
		if (ContentModule.bTeardownCallbacksRun)
		{
			continue;
		}
		ContentModule.bTeardownCallbacksRun = true;
		Progress.EnterProgressFrame(1.0f, bSingleContentModule
			? LOCTEXT("PythonContentModuleUnloading_Scripts", "Stopping scripts...")
			: FText::Format(LOCTEXT("PythonContentModulesUnloading_Scripts", "Stopping scripts for {0}..."), FText::FromString(ContentModule.Info.Name)));

		UE_LOGF(LogPython, Log, "Python Content Module '%ls' unloading%ls", *ContentModule.Info.Name, bInterpreterShuttingDown ? TEXT(" (interpreter shutdown)") : TEXT(""));
		{
#if CPUPROFILERTRACE_ENABLED
			TStringBuilder<256> UnloadCallbacksTraceScopeName;
			UnloadCallbacksTraceScopeName.Appendf(TEXT("FPythonScriptPlugin::RunPythonContentModuleUnloadCallbacks(%s)"), *ContentModule.Info.Name);
			TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(UnloadCallbacksTraceScopeName.ToString());
#endif
			if (ContentModule.bLoaded)
			{
				OnPythonContentModuleUnloadingDelegate.Broadcast(ContentModule.Info);
			}
			PyCore::TeardownPythonContentModule(ContentModule.Info);
			PySlate::TeardownPythonContentModule(ContentModule.Info);
		}
		ContentModule.bLoaded = false;
	}

	if (bInterpreterShuttingDown || TornDownContentModules.IsEmpty())
	{
		return Result;
	}

	TArray<FString> PythonPaths;
	PythonPaths.Reserve(TornDownContentModules.Num());
	for (const FPythonContentModuleInfo& ContentModule : TornDownContentModules)
	{
		PythonPaths.Add(ContentModule.PythonPath);
	}
	// Finalizers can run during either type cleanup or module release; callbacks above still need imports.
	PyUtil::FScopedModuleImportBlocker ImportBlocker(PythonPaths);
	if (!ImportBlocker.IsActive())
	{
		UE_LOGF(LogPython, Error, "Cannot safely purge Python content modules: failed to block imports from closing roots. Cleanup remains pending.");
		Result.bSucceeded = false;
		TornDownContentModules.Reset();
		return Result;
	}

	TArray<uint64> ContentModuleGenerations;
	ContentModuleGenerations.Reserve(ContentModulesToUnload.Num());
	for (const FPythonContentModule& ContentModule : ContentModulesToUnload)
	{
		ContentModuleGenerations.Add(ContentModule.Generation);
	}
	RemoveContentModuleConsoleExports(ContentModuleGenerations);

	Progress.EnterProgressFrame(static_cast<float>(TornDownContentModules.Num()), LOCTEXT("PythonContentModuleUnloading_Types", "Removing generated types..."));
	TArray<FString> PackageRoots;
	PackageRoots.Reserve(TornDownContentModules.Num());
	for (const FPythonContentModuleInfo& ContentModule : TornDownContentModules)
	{
		PackageRoots.Add(ContentModule.PackageRoot / TEXT(""));
	}

	// Imports between failed attempts can generate new types, so every retry must scan the roots again.
	const FPyPendingTypePurge PendingTypePurge = FPyReferenceCollector::Get().FlagUnrealGeneratedTypesForPurge(PackageRoots);

	Progress.EnterProgressFrame(static_cast<float>(TornDownContentModules.Num()), LOCTEXT("PythonContentModuleUnloading_Modules", "Unloading modules..."));
	const auto LogPurgeResults = [&TornDownContentModules](TConstArrayView<PyUtil::FPurgedModulesUnderPath> PurgeResults)
	{
		for (int32 ContentModuleIndex = 0; ContentModuleIndex < TornDownContentModules.Num(); ++ContentModuleIndex)
		{
			const FString& ContentModuleName = TornDownContentModules[ContentModuleIndex].Name;
			for (const FString& PurgedModule : PurgeResults[ContentModuleIndex].PurgedModules)
			{
				UE_LOGF(LogPython, Verbose, "Python Content Module '%ls' unloaded module '%ls'", *ContentModuleName, *PurgedModule);
			}
			for (const PyUtil::FLeakedPythonModule& LeakedModule : PurgeResults[ContentModuleIndex].LeakedModules)
			{
				UE_LOGF(LogPython, Error,
					"Python Content Module '%ls' unloaded, but module '%ls' %ls.\n"
					"Purge diagnostics:\n    %ls\n"
					"Fix your script's teardown to release these references before unloading.\n"
					"Native C++ references may not be visible.",
					*ContentModuleName, *LeakedModule.Name,
					LeakedModule.bStillReferenced
						? TEXT("is still referenced after Python garbage collection and purge cleanup")
						: TEXT("was released by automatic cleanup during module purge"),
					*LeakedModule.ReferrerSummary);
			}
		}
	};
	TArray<PyUtil::FPurgedModulesUnderPath> PurgeResults;
	{
		FPyScopedGIL GIL;
		PyObject* ConsoleNamespaces[] = { PyConsoleGlobalDict.Get(), PyDefaultGlobalDict.Get() };
		Result.bSucceeded = PyUtil::PurgeImportedModulesUnderPaths(PythonPaths, ConsoleNamespaces, PurgeResults);
		if (Result.bSucceeded)
		{
			LogPurgeResults(PurgeResults);
		}
	}

	Progress.EnterProgressFrame(1.0f, LOCTEXT("PythonContentModuleUnloading_Memory", "Cleaning up memory..."));

	// Finish collecting flagged types while imports are blocked, even if module cleanup needs another attempt.
	FPyReferenceCollector::Get().CollectPurgedUnrealGeneratedTypes(PendingTypePurge);
	if (Result.bSucceeded && PendingTypePurge.bHasObjectsToPurge)
	{
		// Native object destruction can release Python finalizers after the first module scan.
		{
			FPyScopedGIL GIL;
			PyObject* ConsoleNamespaces[] = { PyConsoleGlobalDict.Get(), PyDefaultGlobalDict.Get() };
			TArray<PyUtil::FPurgedModulesUnderPath> FinalPurgeResults;
			Result.bSucceeded = PyUtil::PurgeImportedModulesUnderPaths(PythonPaths, ConsoleNamespaces, FinalPurgeResults, PurgeResults);
			if (Result.bSucceeded)
			{
				LogPurgeResults(FinalPurgeResults);
			}
		}
	}
	if (!Result.bSucceeded)
	{
		UE_LOGF(LogPython, Error, "Cannot finish purging Python content modules. Cleanup remains pending.");
		TornDownContentModules.Reset();
		return Result;
	}

	{
		FPyScopedGIL GIL;
		// Finalizers may change additional-path ownership, so snapshot after purge, once for the batch.
		TArray<FString> AdditionalPaths;
		FPythonAdditionalPaths::Get().GetAdditionalPaths(AdditionalPaths);
		const TSet<FString> RetainedPaths(MoveTemp(AdditionalPaths));
		for (const FString& PythonPath : PythonPaths)
		{
			UnregisterModulePaths(PythonPath, RetainedPaths);
		}
	}
	for (const FPythonContentModuleInfo& ContentModule : TornDownContentModules)
	{
		UE_LOGF(LogPython, Log, "Python Content Module '%ls' unloaded", *ContentModule.Name);
	}
	return Result;
}

bool FPythonScriptPlugin::IsDeveloperModeEnabled()
{
	return GetDefault<UPythonScriptPluginSettings>()->bDeveloperMode || GetDefault<UPythonScriptPluginUserSettings>()->bDeveloperMode;
}

ETypeHintingMode FPythonScriptPlugin::GetTypeHintingMode()
{
	return GetDefault<UPythonScriptPluginUserSettings>()->TypeHintingMode;
}

void FPythonScriptPlugin::OnAssetRenamed(const FAssetData& Data, const FString& OldName)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::OnAssetRenamed)

	FPyWrapperTypeRegistry& PyWrapperTypeRegistry = FPyWrapperTypeRegistry::Get();
	
	// A Blueprint's type is keyed by its generated class, so the old asset path alone never finds it
	const FSoftObjectPath OldAssetPath(OldName);
	FSoftObjectPath OldTypeRegistryName = OldAssetPath;
	if (!PyWrapperTypeRegistry.HasWrappedTypeForObjectName(OldTypeRegistryName) 
		&& Data.FindTag(FBlueprintTags::GeneratedClassPath))
	{
		OldTypeRegistryName = FSoftObjectPath(FTopLevelAssetPath(OldAssetPath.GetLongPackageFName(), FName(*(OldAssetPath.GetAssetName() + TEXT("_C")))));
	}

	// If this asset has an associated Python type, then we need to rename it
	if (PyWrapperTypeRegistry.HasWrappedTypeForObjectName(OldTypeRegistryName))
	{
		if (const UObject* AssetPtr = PyGenUtil::GetAssetTypeRegistryType(Data.GetAsset()))
		{
			PyWrapperTypeRegistry.UpdateGenerateWrappedTypeForRename(OldTypeRegistryName, AssetPtr);
			OnAssetUpdated(AssetPtr);
		}
		else
		{
			PyWrapperTypeRegistry.RemoveGenerateWrappedTypeForDelete(OldTypeRegistryName);
		}
	}
}

void FPythonScriptPlugin::OnAssetRemoved(const FAssetData& Data)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::OnAssetRemoved)

	FPyWrapperTypeRegistry& PyWrapperTypeRegistry = FPyWrapperTypeRegistry::Get();
	
	// If this asset has an associated Python type, then we need to remove it
	const FSoftObjectPath AssetPath = Data.GetSoftObjectPath();
	if (PyWrapperTypeRegistry.HasWrappedTypeForObjectName(AssetPath))
	{
		PyWrapperTypeRegistry.RemoveGenerateWrappedTypeForDelete(AssetPath);
	}

	// A Blueprint's type is keyed by its generated class, so the asset path alone never finds it
	if (Data.FindTag(FBlueprintTags::GeneratedClassPath))
	{
		const FSoftObjectPath GeneratedClassPath(FTopLevelAssetPath(AssetPath.GetLongPackageFName(), FName(*(AssetPath.GetAssetName() + TEXT("_C")))));
		if (PyWrapperTypeRegistry.HasWrappedTypeForObjectName(GeneratedClassPath))
		{
			PyWrapperTypeRegistry.RemoveGenerateWrappedTypeForDelete(GeneratedClassPath);
		}
	}
}

void FPythonScriptPlugin::OnAssetReload(const EPackageReloadPhase InPackageReloadPhase, FPackageReloadedEvent* InPackageReloadedEvent)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::OnAssetReload)

	if (InPackageReloadPhase == EPackageReloadPhase::PostPackageFixup)
	{
		// Get the primary asset in this package
		// Use the new package as it has the correct name
		const UPackage* NewPackage = InPackageReloadedEvent->GetNewPackage();
		const UObject* NewAsset = StaticFindObject(UObject::StaticClass(), (UPackage*)NewPackage, *FPackageName::GetLongPackageAssetName(NewPackage->GetName()));
		OnAssetUpdated(NewAsset);
	}
}

void FPythonScriptPlugin::OnAssetUpdated(const UObject* InObj)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::OnAssetUpdated)

	if (const UObject* AssetPtr = PyGenUtil::GetAssetTypeRegistryType(InObj))
	{
		// If this asset has an associated Python type, then we need to re-generate it
		FPyWrapperTypeRegistry& PyWrapperTypeRegistry = FPyWrapperTypeRegistry::Get();
		if (PyWrapperTypeRegistry.HasWrappedTypeForObject(AssetPtr))
		{
			FPyWrapperTypeRegistry::FGeneratedWrappedTypeReferences GeneratedWrappedTypeReferences;
			TSet<FName> DirtyModules;

			PyWrapperTypeRegistry.GenerateWrappedTypeForObject(AssetPtr, GeneratedWrappedTypeReferences, DirtyModules, EPyTypeGenerationFlags::IncludeBlueprintGeneratedTypes | EPyTypeGenerationFlags::OverwriteExisting);

			PyWrapperTypeRegistry.GenerateWrappedTypesForReferences(GeneratedWrappedTypeReferences, DirtyModules);
			PyWrapperTypeRegistry.NotifyModulesDirtied(DirtyModules);
		}
	}
}

#if WITH_EDITOR

void FPythonScriptPlugin::OnBlueprintPreCompile(UBlueprint* InBlueprint)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::OnBlueprintPreCompile)

	// Note the wrapped ones now; the completion delegate carries no arguments to identify them by
	if (InBlueprint && FPyWrapperTypeRegistry::Get().HasWrappedTypeForObject(PyGenUtil::GetAssetTypeRegistryType(InBlueprint)))
	{
		BlueprintsPendingWrapperRefresh.AddUnique(InBlueprint);
	}
}

void FPythonScriptPlugin::OnBlueprintReinstanced()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::OnBlueprintReinstanced)

	// A batch compile suppresses the compiled broadcast, so this stays bound even though nothing requests one today
	RefreshPendingBlueprintWrappers();
}

void FPythonScriptPlugin::OnBlueprintCompiled()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPythonScriptPlugin::OnBlueprintCompiled)

	RefreshPendingBlueprintWrappers();
}

void FPythonScriptPlugin::RefreshPendingBlueprintWrappers()
{
	if (BlueprintsPendingWrapperRefresh.IsEmpty())
	{
		return;
	}

	// Compilation broadcasts root types first and every path that records also drains, so parents are already ahead of their children
	for (const TObjectKey<UBlueprint>& PendingBlueprint : BlueprintsPendingWrapperRefresh)
	{
		if (const UBlueprint* Blueprint = PendingBlueprint.ResolveObjectPtr())
		{
			OnAssetUpdated(Blueprint);
		}
	}

	BlueprintsPendingWrapperRefresh.Reset();
}

#endif	// WITH_EDITOR

void FPythonScriptPlugin::OnPreGarbageCollect()
{
	FPyScopedGIL GIL;
	PyUtil::CollectGarbage();
	PyGenUtil::FreeUnreferencedRetiredMembers();
	FreeUnreferencedRetiredPythonGeneratedClassDefs();
	FPyWrapperTypeRegistry::Get().FreeUnusedRetiredDelegateMetaData();
}

#if WITH_EDITOR

void FPythonScriptPlugin::OnPrepareToCleanseEditorObject(UObject* InObject)
{
	TArray<const UObject*, TInlineAllocator<2>> ObjectsToPurge;
	ObjectsToPurge.Add(InObject);

	// A world's package is its outer, not one of its inner objects, so a Python reference to the package would otherwise keep it
	// alive and fail the editor's world leak check. That includes the argument of the script call replacing the level
	// (eg, unload_packages or reload_packages on the open level), which the script can't release before the call.
	// The editor cleanses a world or level right before unloading it, so when that world is its package's main asset,
	// the package is about to be unloaded too.
	const UWorld* World = Cast<UWorld>(InObject);
	if (const ULevel* Level = Cast<ULevel>(InObject))
	{
		World = Level->GetTypedOuter<UWorld>();
	}
	if (World)
	{
		UPackage* WorldPackage = World->GetPackage();
		if (WorldPackage && UWorld::FindWorldInPackage(WorldPackage) == World)
		{
			ObjectsToPurge.Add(WorldPackage);
		}
	}

	FPyReferenceCollector::Get().PurgeUnrealObjectReferences(ObjectsToPurge, /*bIncludeInnerObjects*/true);
}

void FPythonScriptPlugin::OnPIEEnd(const bool bIsSimulating)
{
	if (!GEditor)
	{
		return;
	}

	// Purge Python references to actors/levels in the dying PIE world(s) before EndPlayMap tears them
	// down, otherwise FPyReferenceCollector keeps the whole PIE World alive and GC leak-checks ensure.
	// PlayWorld->GetLevels() already includes World Partition cells and Level Instance sub-levels, so
	// there's no need to separately resolve their (different) outer UWorld to reach their actors.
	// We iterate all UWorld objects (rather than use GEditor->GetWorldContexts()), as there can be
	// extra PIE worlds in memory while seamless travel is active.
	TArray<const UObject*, TInlineAllocator<16>> ObjectsToPurge;
	for (TObjectIterator<UWorld> WorldIt; WorldIt; ++WorldIt)
	{
		UWorld* PlayWorld = *WorldIt;
		if (!PlayWorld->IsPlayInEditor())
		{
			continue;
		}
		
		ObjectsToPurge.Add(PlayWorld);
		for (ULevel* Level : PlayWorld->GetLevels())
		{
			if (Level)
			{
				ObjectsToPurge.Add(Level);
			}
		}
	}
	if (ObjectsToPurge.Num() > 0)
	{
		FPyReferenceCollector::Get().PurgeUnrealObjectReferences(ObjectsToPurge, /*bIncludeInnerObjects*/true);
	}
}

void FPythonScriptPlugin::OnUnloadPackages(const TSet<UPackage*> PackagesToUnload)
{
	// Purge Python references to the packages and their objects before UnloadPackages runs GC, otherwise FPyReferenceCollector keeps these instances alive.
	// This covers direct usage of UnloadPackages (including from Python, where it would always fail due to the Python reference to the package),
	// as well as worlds that PrepareToCleanseEditorObject never sees (eg, a world asset created or loaded by a script that isn't the editor world).
	TArray<const UObject*> PackagesToPurge;
	PackagesToPurge.Reserve(PackagesToUnload.Num());
	for (const UPackage* Package : PackagesToUnload)
	{
		PackagesToPurge.Add(Package);
	}
	if (PackagesToPurge.Num() > 0)
	{
		FPyReferenceCollector::Get().PurgeUnrealObjectReferences(PackagesToPurge, /*bIncludeInnerObjects*/true);
	}

	// The type registry also references the types (eg, Blueprint classes, User Defined Structs and Enums) that Python wrapped, which would keep them alive through
	// UnloadPackages GC (eg, leaking them when unmounting a game feature plugin, as OnAssetRemoved only runs after the plugin unmounts). An unloaded type must behave
	// as a deleted one, so retire them the same way. Collect them first, as retiring a type must not happen while iterating the objects in its package.
	FPyWrapperTypeRegistry& PyWrapperTypeRegistry = FPyWrapperTypeRegistry::Get();
	TArray<FSoftObjectPath> TypesToRetire;
	for (const UPackage* Package : PackagesToUnload)
	{
		ForEachObjectWithPackage(Package, [&PyWrapperTypeRegistry, &TypesToRetire](UObject* InObject)
		{
			if (InObject->IsA<UField>())
			{
				FSoftObjectPath TypeRegistryName(InObject);
				if (PyWrapperTypeRegistry.HasWrappedTypeForObjectName(TypeRegistryName))
				{
					TypesToRetire.Add(MoveTemp(TypeRegistryName));
				}
			}
			return true;
		}, EGetObjectsFlags::IncludeNestedObjects);
	}
	if (TypesToRetire.Num() > 0)
	{
		for (const FSoftObjectPath& TypeRegistryName : TypesToRetire)
		{
			PyWrapperTypeRegistry.RemoveGenerateWrappedTypeForDelete(TypeRegistryName);
		}
		UE_LOGF(LogPython, Verbose, "Retired %d Python wrapped types in %d unloading packages", TypesToRetire.Num(), PackagesToUnload.Num());
	}
}

void FPythonScriptPlugin::SyncPythonFileMount(FStringView InRootPath)
{
	if (!PythonFileDataSource)
	{
		return;
	}

	const FString MountPath = FString(InRootPath) / TEXT("Python");
	const FName MountPathName(MountPath);

	FString MountDiskPath;
	const bool bPythonFolderExists = FPackageName::TryConvertLongPackageNameToFilename(MountPath, MountDiskPath)
		&& IFileManager::Get().DirectoryExists(*MountDiskPath);

	if (bPythonFolderExists == PythonFileDataSource->HasFileMount(MountPathName))
	{
		return;
	}

	if (bPythonFolderExists)
	{
		MountDiskPath.RemoveFromEnd(TEXT("/"));
		PythonFileDataSource->AddFileMount(MountPathName, MountDiskPath);
	}
	else
	{
		PythonFileDataSource->RemoveFileMount(MountPathName);
	}
}

void FPythonScriptPlugin::OnAssetRegistryPathsChanged(TConstArrayView<FStringView> InPaths)
{
	for (const FStringView Path : InPaths)
	{
		// Only a content root's top-level Python folder matters, eg "/MyPlugin/Python"; the root may span several path components
		const FName MountPoint = FPackageName::GetPackageMountPoint(Path, /*InWithoutSlashes*/false);
		if (MountPoint.IsNone() || !Path.RightChop(MountPoint.GetStringLength()).Equals(TEXTVIEW("Python"), ESearchCase::IgnoreCase))
		{
			continue;
		}

		FString RootPath = MountPoint.ToString();
		RootPath.RemoveFromEnd(TEXT("/"));
		SyncPythonFileMount(RootPath);

		// Mounting the content root only registered a content module if its Python folder already existed at the time
		const FString ContentModuleName = RootPath.RightChop(1);
		FString RootDiskPath;
		const bool bPythonFolderExists = FPackageName::TryConvertLongPackageNameToFilename(RootPath / TEXT(""), RootDiskPath)
			&& IFileManager::Get().DirectoryExists(*(RootDiskPath / TEXT("Python")));
		const bool bIsContentModuleRegistered = FindPythonContentModuleIndex(ContentModuleName) != INDEX_NONE;
		if (bPythonFolderExists && !bIsContentModuleRegistered)
		{
			RegisterPythonContentModuleFromMountPoint(RootPath, RootDiskPath);
		}
		else if (!bPythonFolderExists && bIsContentModuleRegistered)
		{
			// Unregister it so that recreating the folder registers it afresh and runs its start-up script again
			TArray<FString> PreviouslyRegisteredContentModuleNames;
			for (const FPythonContentModule& ContentModule : PythonContentModules)
			{
				PreviouslyRegisteredContentModuleNames.Add(ContentModule.Info.Name);
			}

			UnloadPythonContentModules(MakeArrayView(&ContentModuleName, 1));

			// Unloading also takes down the content modules whose generated classes depend on this one, so bring back those whose Python folders remain
			for (const FString& PreviouslyRegisteredContentModuleName : PreviouslyRegisteredContentModuleNames)
			{
				FString DependentDiskPath;
				if (PreviouslyRegisteredContentModuleName != ContentModuleName
					&& FindPythonContentModuleIndex(PreviouslyRegisteredContentModuleName) == INDEX_NONE
					&& FPackageName::TryConvertLongPackageNameToFilename(TEXT("/") + PreviouslyRegisteredContentModuleName / TEXT(""), DependentDiskPath)
					&& IFileManager::Get().DirectoryExists(*(DependentDiskPath / TEXT("Python"))))
				{
					LoadPythonContentModule(PreviouslyRegisteredContentModuleName);
				}
			}
		}
	}
}

void FPythonScriptPlugin::RunContentBrowserPythonFile(const FName InFilePath, const FString& InFilename)
{
	// Listeners may grant permission in response (eg, by asking the user), so check only once they have run
	PythonScriptContentBrowserHooks::OnPythonFileRun().Broadcast(InFilePath, InFilename);

	// RunFile enforces this too; checking here as well lets the Content Browser tell the user why nothing ran
	if (!IsPythonFileRunPermitted(InFilename))
	{
		const FText Message = FText::Format(LOCTEXT("ContentBrowserPythonFileNotPermitted", "'{0}' was not run because Python scripts in '{1}' are not allowed to run."),
			FText::FromString(FPaths::GetCleanFilename(InFilename)), FText::FromName(InFilePath));
		UE_LOGF(LogPython, Warning, "%ls", *Message.ToString());

		FMessageLog MessageLog("EditorErrors");
		MessageLog.SetCurrentPage(LOCTEXT("MessageLogPage", "Python"));
		MessageLog.Warning(Message);
		MessageLog.Notify(Message, EMessageSeverity::Warning, /*bForce*/true);
		return;
	}

	ExecPythonCommand(*InFilename);
}

void FPythonScriptPlugin::PopulatePythonFileContextMenu(UToolMenu* InMenu)
{
	const UContentBrowserDataMenuContext_FileMenu* ContextObject = InMenu->FindContext<UContentBrowserDataMenuContext_FileMenu>();
	checkf(ContextObject, TEXT("Required context UContentBrowserDataMenuContext_FileMenu was missing!"));

	if (!PythonFileDataSource)
	{
		return;
	}

	// Extract the internal file paths that belong to this data source from the full list of selected paths given in the context
	TArray<TSharedRef<const FContentBrowserFileItemDataPayload>> SelectedPythonFiles;
	for (const FContentBrowserItem& SelectedItem : ContextObject->SelectedItems)
	{
		if (const FContentBrowserItemData* ItemDataPtr = SelectedItem.GetPrimaryInternalItem())
		{
			if (TSharedPtr<const FContentBrowserFileItemDataPayload> FilePayload = ContentBrowserFileData::GetFileItemPayload(PythonFileDataSource.Get(), *ItemDataPtr))
			{
				SelectedPythonFiles.Add(FilePayload.ToSharedRef());
			}
		}
	}

	// Only add the file items if we have a file path selected
	if (SelectedPythonFiles.Num() > 0)
	{
		// Run
		{
			FToolMenuSection& Section = InMenu->AddSection("PythonScript", LOCTEXT("PythonScriptMenuHeading", "Python Script"));
			Section.InsertPosition.Position = EToolMenuInsertType::First;

			const FExecuteAction ExecuteRunAction = FExecuteAction::CreateLambda([this, SelectedPythonFiles]()
			{
				for (const TSharedRef<const FContentBrowserFileItemDataPayload>& SelectedPythonFile : SelectedPythonFiles)
				{
					RunContentBrowserPythonFile(SelectedPythonFile->GetInternalPath(), SelectedPythonFile->GetFilename());
				}
			});

			Section.AddMenuEntry(
				"RunPythonScript",
				LOCTEXT("RunPythonScript", "Run..."),
				LOCTEXT("RunPythonScriptToolTip", "Run this script."),
				FSlateIcon(),
				FUIAction(ExecuteRunAction)
			);
		}
	}
}

#endif	// WITH_EDITOR

#endif	// WITH_PYTHON

IMPLEMENT_MODULE(FPythonScriptPlugin, PythonScriptPlugin)

#undef LOCTEXT_NAMESPACE
