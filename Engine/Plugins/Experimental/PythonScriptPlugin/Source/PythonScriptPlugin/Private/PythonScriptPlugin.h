// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IncludePython.h"
#include "IPythonScriptPlugin.h"
#include "PyUtil.h"
#include "PyPtr.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/StringView.h"
#include "Containers/Ticker.h"
#include "Hash/Fnv.h"
#include "Misc/CoreMisc.h"
#include "Misc/MountPoint.h"
#include "ModuleDescriptor.h"
#include "Templates/RefCounting.h"
#include "HAL/IConsoleManager.h"
#include "Framework/Commands/InputChord.h"
#include <atomic>
#if WITH_EDITOR
#include "Kismet2/EnumEditorUtils.h"
#include "Kismet2/StructureEditorUtils.h"
#endif	// WITH_EDITOR
#include "Misc/NamePermissionList.h"
#include "UObject/ObjectKey.h"
#include "UObject/StrongObjectPtr.h"
#include "PythonScriptPluginSettings.h"

class FPythonScriptPlugin;
class FPythonScriptRemoteExecution;
class FPackageReloadedEvent;
class IPlugin;
class UBlueprint;
class UContentBrowserFileDataSource;
class UPackage;
class UToolMenu;

struct FAssetData;

enum class EPackageReloadPhase : uint8;

#if WITH_DEV_AUTOMATION_TESTS
namespace PythonContentModuleLifecycleTests
{
	class FScopedContentModulePermissions;
}
#endif

#if WITH_PYTHON

/**
 * Executor for "Python" commands
 */
class FPythonCommandExecutor : public IConsoleCommandExecutor
{
public:
	FPythonCommandExecutor(IPythonScriptPlugin* InPythonScriptPlugin);

	static FName StaticName();
	virtual FName GetName() const override;
	virtual FText GetDisplayName() const override;
	virtual FText GetDescription() const override;
	virtual FText GetHintText() const override;
	virtual void GetSuggestedCompletions(const TCHAR* Input, TArray<FConsoleSuggestion>& Out) override;
	virtual void GetExecHistory(TArray<FString>& Out) override;
	virtual bool Exec(const TCHAR* Input) override;
	virtual bool AllowHotKeyClose() const override;
	virtual bool AllowMultiLine() const override;
	virtual FInputChord GetHotKey() const override;
	virtual FInputChord GetIterateExecutorHotKey() const override;

private:
	IPythonScriptPlugin* PythonScriptPlugin;
};

/**
 * Executor for "Python (REPL)" commands
 */
class FPythonREPLCommandExecutor : public IConsoleCommandExecutor
{
public:
	FPythonREPLCommandExecutor(IPythonScriptPlugin* InPythonScriptPlugin);

	static FName StaticName();
	virtual FName GetName() const override;
	virtual FText GetDisplayName() const override;
	virtual FText GetDescription() const override;
	virtual FText GetHintText() const override;
	virtual void GetSuggestedCompletions(const TCHAR* Input, TArray<FConsoleSuggestion>& Out) override;
	virtual void GetExecHistory(TArray<FString>& Out) override;
	virtual bool Exec(const TCHAR* Input) override;
	virtual bool AllowHotKeyClose() const override;
	virtual bool AllowMultiLine() const override;
	virtual FInputChord GetHotKey() const override;
	virtual FInputChord GetIterateExecutorHotKey() const override;

private:
	IPythonScriptPlugin* PythonScriptPlugin;
};

/**
 *
 */
struct IPythonCommandMenu
{
	virtual ~IPythonCommandMenu() = default;

	virtual void OnStartupMenu() = 0;
	virtual void OnShutdownMenu() = 0;

	virtual void OnRunFile(const FString& InFile, bool bAdd) = 0;
};
#endif	// WITH_PYTHON

class FPythonScriptPlugin final
	: public IPythonScriptPlugin
	, public FSelfRegisteringExec
#if WITH_EDITOR
	, public FEnumEditorUtils::INotifyOnEnumChanged
	, public FStructureEditorUtils::INotifyOnStructChanged
#endif	// WITH_EDITOR
{
public:
	FPythonScriptPlugin();

	/** Get this module */
	static FPythonScriptPlugin* Get()
	{
		return static_cast<FPythonScriptPlugin*>(IPythonScriptPlugin::Get());
	}

	//~ IPythonScriptPlugin interface
	virtual bool IsPythonAvailable() const override;
	virtual bool IsPythonConfigured() const override;
	virtual bool IsPythonInitialized() const override;
	virtual bool ForceEnablePythonAtRuntime(UE::FSourceLocation Location = UE::FSourceLocation::Current()) override;
	virtual void ForceDisablePythonAtRuntime(UE::FSourceLocation Location = UE::FSourceLocation::Current()) override;
	virtual bool ExecPythonCommand(const TCHAR* InPythonCommand) override;
	virtual bool ExecPythonCommandEx(FPythonCommandEx& InOutPythonCommand) override;
	virtual FString GetInterpreterExecutablePath() const override;
	virtual FSimpleMulticastDelegate& OnPythonConfigured() override;
	virtual FSimpleMulticastDelegate& OnPythonInitialized() override;
	virtual FSimpleMulticastDelegate& OnPythonShutdown() override;
	virtual FOnPythonResolveMissingUnrealName& OnResolveMissingUnrealName() override;
	virtual void ReportUnresolvedMakeBreakFunctions() override;
	virtual FOnPythonContentModuleEvent& OnPythonContentModuleLoaded() override;
	virtual FDelegateHandle RegisterOnPythonContentModuleLoaded(FOnPythonContentModuleEvent::FDelegate&& Callback) override;
	virtual FOnPythonContentModuleEvent& OnPythonContentModuleUnloading() override;
	virtual FOnPythonContentModuleEvent& OnPythonContentModuleUnloaded() override;
	virtual void GetPythonContentModules(TArray<FPythonContentModuleInfo>& OutContentModules) const override;
	virtual bool LoadPythonContentModule(const FString& InContentModuleName) override;
	virtual bool UnloadPythonContentModule(const FString& InContentModuleName) override;
	virtual int32 UnloadPythonContentModules(TConstArrayView<FString> InContentModuleNames) override;

	bool ForceEnablePythonAtRuntime(const FString& Location);

	//~ IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

#if WITH_EDITOR
	//~ FEnumEditorUtils::INotifyOnEnumChanged interface
	virtual void PreChange(const UUserDefinedEnum* Enum, FEnumEditorUtils::EEnumEditorChangeInfo Info) override;
	virtual void PostChange(const UUserDefinedEnum* Enum, FEnumEditorUtils::EEnumEditorChangeInfo Info) override;

	//~ FStructureEditorUtils::INotifyOnStructChanged interface
	virtual void PreChange(const UUserDefinedStruct* Struct, FStructureEditorUtils::EStructureEditorChangeInfo Info) override;
	virtual void PostChange(const UUserDefinedStruct* Struct, FStructureEditorUtils::EStructureEditorChangeInfo Info) override;
#endif	// WITH_EDITOR

	virtual IPythonAdditionalPaths& GetAdditionalPathsInterface() override;

	virtual void AddStartupScriptAllowPath(FName Owner, const FString& Path) override;
	virtual void AddStartupScriptAllowPaths(FName Owner, TConstArrayView<FString> Paths) override;
	virtual void SetStartupScriptAllowPaths(FName Owner, TConstArrayView<FString> Paths) override;
	virtual void RemoveStartupScriptAllowPath(FName Owner) override;
	virtual void RegisterPythonContentAllowAllOverride(FName Owner) override;
	virtual void UnregisterPythonContentAllowAllOverride(FName Owner) override;

#if WITH_PYTHON
	void RunStartupScripts();

	/** Check before adding paths: independent content modules cannot share a name or overlapping directory/package roots. */
	bool CanRegisterPythonContentModule(const FPythonContentModuleInfo& InContentModule) const;

	/** The content module is kept alive until its executing Python frames unwind. */
	bool IsPythonContentModuleUnloadPending(const FString& InContentModuleName) const;

	/** Includes deferred unloads and content modules whose callbacks or resource cleanup are in progress. */
	bool IsPythonContentModuleUnloading(const FString& InContentModuleName) const;

	/** New shutdown callbacks cannot be accepted once interpreter shutdown begins. */
	bool IsPythonShuttingDown() const
	{
		return bIsShuttingDown;
	}

	/**
	 * The content module whose search paths or init_unreal.py are currently initializing, or null. Used to attribute registrations and generated
	 * types whose declaring file cannot be resolved to a content module on its own. Returns null on worker threads;
	 * they do not inherit the game thread's initialization context.
	 * Call on the game thread or with the GIL held. Worker callers must keep the GIL until they finish using the result.
	 */
	const FPythonContentModuleInfo* GetActiveContentModule() const;

	/** Find the content module reserving this exact sys.path entry, including site-packages and deferred teardown. Same threading/lifetime contract as GetActiveContentModule. */
	const FPythonContentModuleInfo* FindContentModuleForPythonPath(FStringView InPath) const;

	/** Find the tracked content module whose Python directory contains the given absolute filename, or null. Same threading/lifetime contract as GetActiveContentModule. */
	const FPythonContentModuleInfo* FindContentModuleForFilename(FStringView InFilename) const;

	/** Sync the remote execution environment to the current settings, starting or stopping it as required */
	void SyncRemoteExecutionToSettings();

	/** 
	 * Import the given module into the "unreal" package.
	 * This function will take the given name and attempt to import either "unreal_{name}" or "_unreal_{name}" into the "unreal" package as "unreal.{name}".
	 */
	void ImportUnrealModule(const TCHAR* InModuleName);

	/** Evaluate/Execute a Python string, and return the result */
	PyObject* EvalString(const TCHAR* InStr, const TCHAR* InContext, const int InMode);
	PyObject* EvalString(const TCHAR* InStr, const TCHAR* InContext, const int InMode, PyObject* InGlobalDict, PyObject* InLocalDict);

	/** Run literal Python script */
	bool RunString(FPythonCommandEx& InOutPythonCommand);

	/** Run a Python file, optionally in a persistent module namespace instead of the command's execution scope. */
	bool RunFile(
		const TCHAR* InFile,
		const TCHAR* InArgs,
		FPythonCommandEx& InOutPythonCommand,
		PyObject* InModuleGlobals = nullptr);

	PyObject* GetDefaultGlobalDict() { return PyDefaultGlobalDict.Get(); }
	PyObject* GetDefaultLocalDict()  { return PyDefaultLocalDict.Get();  }
	PyObject* GetConsoleGlobalDict() { return PyConsoleGlobalDict.Get(); }
	PyObject* GetConsoleLocalDict()  { return PyConsoleLocalDict.Get();  }

	/**
	 * Request a (re)write of the unreal.py API stub after a short debounce. Without bForce the
	 * request only writes the stub while developer mode is enabled.
	 */
	void RequestStubCodeGeneration(bool bForce = false);

	/**
	 * True if the stub was written this session and no module has loaded or unloaded since. Blueprint
	 * types in the stub are a snapshot from that write, as they are with developer mode enabled.
	 */
	bool IsStubFileCurrent() const
	{
		return bIsStubFileCurrent;
	}
#endif	// WITH_PYTHON

protected:
	//~ FSelfRegisteringExec interface
	virtual bool Exec_Runtime(UWorld* InWorld, const TCHAR* Cmd, FOutputDevice& Ar) override;

private:
#if WITH_PYTHON
	void OnPostEngineInit();

	/** Excludes script-owned additional paths unless a content mount manages the same entry. */
	void GetStartupScriptPaths(TArray<FString>& OutPaths) const;

	void ConfigureAndInitializePython();

	bool InitializePython();

	void ShutdownPython();

	void GenerateStubCode();

	/** unreal.__getattr__ (PEP 562): only reached for names the module doesn't have */
	static PyObject* UnrealModuleGetAttr(PyObject* InSelf, PyObject* InName);

	/** gc.callbacks entry: tracks Python collections in progress */
	static PyObject* OnPythonGarbageCollection(PyObject* InSelf, PyObject* InArgs);

	void Tick(const float InDeltaTime);

	void OnModuleDirtied(FName InModuleName);

	void OnModulesChanged(FName InModuleName, EModuleChangeReason InModuleChangeReason);

	void OnLoadingPhaseComplete(ELoadingPhase::Type InLoadingPhase, bool bInPhaseSuccessful);

	void OnPluginUnmounted(IPlugin& Plugin);

	void OnMountPointDismounted(const TRefCountPtr<UE::PackageName::IMountPoint>& MountPoint);

	/** A root-wide purge is safe only after every other producer has released that root. */
	bool HasPythonPackageRootProducer(FStringView PackageRoot) const;

	void OnContentPathMounted(const FString& InAssetPath, const FString& InFilesystemPath);

	/** Retry mount notifications blocked by teardown, but only while their producers still own the mount roots. */
	void ProcessDeferredPythonContentMounts();

	/** Whether a pending or active teardown must release conflicting names and roots before registration can proceed. */
	bool IsPythonContentModuleRegistrationDeferred(const FPythonContentModuleInfo& InContentModule) const;

	/** Hash-indexed roots and counts of roots below each ancestor. Keys follow FPathViews comparison rules. */
	struct FContentModulePathIndex
	{
		TMap<FString, FString> RootOwners;
		TMap<FString, int32> AncestorCounts;

		void Add(FStringView InPath, const FString& InOwner);
		void Remove(FStringView InPath);
		bool Overlaps(FStringView InPath) const;
	};

	static FString MakeContentModulePathKey(FStringView InPath);
	static TArray<FString> GetContentModulePathPrefixes(FStringView InPath);

	/** A tracked module and each active startup scope independently hold its name and roots. Requires the GIL. */
	void ReservePythonContentModule(const FPythonContentModuleInfo& InContentModule);
	void ReleasePythonContentModule(const FPythonContentModuleInfo& InContentModule);

	/**
	 * Track a validated Python Content Module without executing its initialization code.
	 * Callers must validate CanRegisterPythonContentModule before adding paths.
	 * Ignored if a content module with that name is already tracked.
	 * @param InContentModuleName	Module name, eg "MyPlugin" for the "/MyPlugin" content mount.
	 * @param InPackageRoot	Package path under which types generated by this content module live, eg "/MyPlugin/Python".
	 * @param InPythonPath	Absolute filesystem path of the content module's Python directory.
	 */
	void TrackPythonContentModule(const FString& InContentModuleName, const FString& InPackageRoot, const FString& InPythonPath);

	/** Register a content module and its search paths. Missing directories and overlapping content modules are rejected before changing Python state. */
	bool RegisterPythonContentModuleFromMountPoint(const FString& InMountPoint, const FString& InFilesystemPath);

	/** Track mounted roots, exposing paths and initializing content only when permission allows it. */
	bool RegisterPythonContentModule(const FPythonContentModuleInfo& InContentModule, bool bRunStartupScripts = true);
	void AdmitPermittedPythonContentModules();

	/** Add the given Python directory (and its site-packages subdirs) to sys.path without processing .pth files. */
	static void RegisterPythonPath(const FString& InPythonPath);

	/** Remove the given Python directory and its site-packages subdirs unless an additional-path registration still owns them. */
	static void UnregisterModulePaths(const FString& InPythonPath, const TSet<FString>& InAdditionalPaths);

	struct FPythonContentModule
	{
		FPythonContentModuleInfo Info;
		uint64 Generation = 0;
		uint64 LoadOrder = 0;
		bool bPendingUnload = false;
		bool bPythonPathRegistered = false;

		/** Failed cleanup resumes without notifying listeners or invoking script teardown again. */
		bool bTeardownCallbacksRun = false;

		/** Site-package initialization has been attempted. Stays false while restrictive mode denies the content module. */
		bool bSitePackagesInitialized = false;

		/** init_unreal.py has been attempted (including script errors), or there is none. Stays false while restrictive mode denies it. */
		bool bStartupScriptRun = false;

		/** OnPythonContentModuleLoaded has been broadcast for this content module. */
		bool bLoaded = false;
	};

	/** Snapshot indices ordered by successful load, with never-loaded entries first in registration order. */
	TArray<int32> GetPythonContentModuleIndicesInLoadOrder() const;

	/**
	 * Snapshot the explicit Python startup allow paths. AssetTools folder permissions are not included here;
	 * IsStartupScriptPermitted applies them separately for dynamic-lifecycle compatibility.
	 */
	FPathPermissionList BuildStartupScriptPermissionList() const;

	/**
	 * Test startup permission using the supplied Python allow paths. Always true outside restrictive editor mode.
	 * PythonScriptPlugin's interpreter support directory is trusted independently of project grants.
	 * With Engine.Python.IsPythonLifeCycleDynamic enabled, also consult the current global AssetTools folder
	 * permissions and preserve the legacy empty-list behavior for filenames convertible to package paths.
	 * Otherwise, an empty Python allow list denies content startup. Does not consider the RegisterPythonContentAllowAllOverride override.
	 */
	static bool IsStartupScriptPermitted(const FString& InFilenamePath, const FPathPermissionList& InPermissionList);

	/** Test a package path that a Python file has already been attributed to (eg, "/MyPlugin/Python/my_script") against the supplied Python allow paths. */
	static bool IsStartupScriptPackagePathPermitted(const FString& InPackagePath, const FPathPermissionList& InPermissionList);

	/**
	 * Test whether a Python file may be run explicitly (eg, "py <file>"). A file under a content root's Python folder, or under an
	 * additional path registered with a mount point root, is Python content and needs the same permission as its start-up scripts,
	 * including the RegisterPythonContentAllowAllOverride override; any other file is unrestricted. Additional paths can only be
	 * consulted on the game thread, so elsewhere a file is attributed by its mount alone. Always true outside restrictive editor mode.
	 */
	bool IsPythonFileRunPermitted(const FString& InFilenamePath) const;

	/**
	 * Reconcile path admission and loaded content against the current effective permission set.
	 * Uses UnloadPythonContentModulesToPending to include dependents and restore only surviving original producers.
	 */
	void ReconcilePythonContentModulePermissions();

	/** Unload selected content modules, restoring pending state only for original producers that still own their directories. */
	void UnloadPythonContentModulesToPending(TConstArrayView<FString> InContentModuleNames);

#if WITH_DEV_AUTOMATION_TESTS
	friend class PythonContentModuleLifecycleTests::FScopedContentModulePermissions;

	/** Restricts permission-test lifecycle operations to fixture content without unloading live editor content. */
	const TSet<FString>* PermissionTestContentModules = nullptr;

	friend class FPythonContentModuleLifecycleTestBase;
#endif

	/** Run init_unreal.py, attributed to the given content module (if any). Returns false if its module could not be prepared. */
	bool RunStartupScript(const FString& InPythonPath, const FPythonContentModuleInfo* InContentModule);

	/** Snapshot wildcard-import exports. Requires the GIL; returns null with a Python error if the selection fails. */
	static FPyObjectPtr SelectContentModuleStartupExports(PyObject* InModule);

	/** Execute startup in an importable module and export its selected bindings. Returns false on setup failure; script errors count as attempted startup. */
	bool RunContentModuleStartupScript(const FString& InFilename, const FString& InContentModuleName, uint64 InContentModuleGeneration);

	/** Remove only this batch's still-owned console bindings. Must run after callbacks and before module purge. */
	void RemoveContentModuleConsoleExports(TConstArrayView<uint64> InContentModuleGenerations);

	/** Process site-package .pth files once permission allows the content module. Returns false if denied, busy, or unloading. */
	bool InitializePythonContentModuleSitePackages(const FString& InContentModuleName, const FPathPermissionList& InPermissionList);

	/** Initialize permitted site packages and the start-up script, then broadcast OnPythonContentModuleLoaded once interpreter startup is complete. */
	void CompletePythonContentModuleLoad(const FString& InContentModuleName, const FPathPermissionList& InPermissionList);

	/** Re-evaluate every tracked content module whose start-up script is still pending; called when the permission list changes. */
	void RunPendingContentModuleStartupScripts();

	/**
	 * Detach the batch before invoking callbacks, then purge its types and modules with shared cleanup.
	 * Callbacks run while every content module in the batch still has its modules and types. Recursive unloads of these
	 * content modules are no-ops; other nested unloads are deferred so pending callbacks retain their dependencies.
	 * Failed cleanup stays tracked for retry without repeating callbacks. Reloads are rejected until purge completes.
	 * Shutdown only runs the callbacks.
	 * @return The content modules torn down, in request order followed by dependent content modules.
	 */
	TArray<FPythonContentModuleInfo> TeardownPythonContentModules(TConstArrayView<FString> InContentModuleNames, bool bInterpreterShuttingDown);

	struct FContentModuleTeardownResult
	{
		TArray<FPythonContentModuleInfo> TornDownContentModules;
		bool bSucceeded = true;
	};

	FContentModuleTeardownResult ExecutePythonContentModuleTeardown(TConstArrayView<FString> InContentModuleNames, bool bInterpreterShuttingDown);

	struct FDeferredContentModuleUnload
	{
		TArray<TPair<FString, uint64>> ContentModules;
		bool bRestoreToPending = false;
		TMap<FString, TRefCountPtr<UE::PackageName::IMountPoint>> ContentModuleProducers;
	};

	/** GIL must be held for this query and while using the returned thread states. */
	TArray<PyThreadState*> FindThreadsExecutingContentModules(TConstArrayView<FString> InContentModuleNames) const;
	bool AreContentModulesInitializing(TConstArrayView<FString> InContentModuleNames) const;
	/** Expand to dependent generated-class owners before checking execution safety; warn only for implicitly added modules. */
	TArray<FString> FindPythonContentModulesAffectedByUnload(TConstArrayView<FString> InContentModuleNames) const;
	FContentModuleTeardownResult ExecuteContentModuleUnloadRequest(TConstArrayView<FString> InContentModuleNames, FDeferredContentModuleUnload& Request);
	void QueueContentModuleUnload(TConstArrayView<FString> InContentModuleNames, FDeferredContentModuleUnload& Request);
	bool QueueContentModuleUnloadIfBusy(TConstArrayView<FString> InContentModuleNames, FDeferredContentModuleUnload& Request);
	void ProcessDeferredContentModuleUnloads();

	int32 FindPythonContentModuleIndex(FStringView InContentModuleName) const;

	/** Match only tracked content roots using IsSamePath rules, excluding site-package subdirectories. */
	int32 FindPythonContentModuleIndexForStartupPath(const FString& InPath) const;

	static bool IsDeveloperModeEnabled();

	static ETypeHintingMode GetTypeHintingMode();

	void OnAssetRenamed(const FAssetData& Data, const FString& OldName);

	void OnAssetRemoved(const FAssetData& Data);

	void OnAssetReload(const EPackageReloadPhase InPackageReloadPhase, FPackageReloadedEvent* InPackageReloadedEvent);

	void OnAssetUpdated(const UObject* InObj);

	void OnPreGarbageCollect();

#if WITH_EDITOR
	/** Note a Blueprint whose Python wrapper will need regenerating once compilation has rebuilt its class. */
	void OnBlueprintPreCompile(UBlueprint* InBlueprint);

	/** Regenerate the wrappers noted by OnBlueprintPreCompile, now that compilation is complete. */
	void OnBlueprintReinstanced();

	/** Regenerate the wrappers noted by OnBlueprintPreCompile, for the compile paths that never broadcast reinstancing. */
	void OnBlueprintCompiled();

	/** Regenerate every wrapper noted by OnBlueprintPreCompile, parents ahead of their children. */
	void RefreshPendingBlueprintWrappers();

	void OnPrepareToCleanseEditorObject(UObject* InObject);

	void OnPIEEnd(const bool bIsSimulating);

	void OnUnloadPackages(const TSet<UPackage*> PackagesToUnload);

	void PopulatePythonFileContextMenu(UToolMenu* InMenu);

	/**
	 * Run a Python file on behalf of the Content Browser, applying the same restrictive mode permissions as the start-up scripts of
	 * Python content, since the file is run by absolute path and would otherwise bypass them.
	 */
	void RunContentBrowserPythonFile(const FName InFilePath, const FString& InFilename);

	/** Add or remove the Python file mount of a content root (eg, "/MyPlugin"), so that it only exists while its Python folder exists on disk. */
	void SyncPythonFileMount(FStringView InRootPath);

	/** Register or unregister the content modules (and sync any Content Browser file mounts) of content roots whose top-level Python folder was just added or removed. */
	void OnAssetRegistryPathsChanged(TConstArrayView<FStringView> InPaths);

	TStrongObjectPtr<UContentBrowserFileDataSource> PythonFileDataSource;
#endif	// WITH_EDITOR

	TUniquePtr<FPythonScriptRemoteExecution> RemoteExecution;
	FPythonCommandExecutor CmdExec;
	FPythonREPLCommandExecutor CmdREPLExec;
	TUniquePtr<IPythonCommandMenu> CmdMenu = nullptr;
	FTSTicker::FDelegateHandle TickHandle;
	FTSTicker::FDelegateHandle TickOnceHandle;
	FTSTicker::FDelegateHandle ModuleDelayedHandle;
	bool bForceNextStubCodeGeneration = false;
	/** A stub left on disk by a previous session (possibly a different build) never counts as current. Atomic since Python may query it off the game thread. */
	std::atomic<bool> bIsStubFileCurrent = false;
	TArray<FString> DeferredCommands;

#if WITH_EDITOR
	/** Blueprints noted by OnBlueprintPreCompile, drained by OnBlueprintReinstanced, in the order they were compiled. */
	TArray<TObjectKey<UBlueprint>> BlueprintsPendingWrapperRefresh;
#endif	// WITH_EDITOR

	PyUtil::FPyApiBuffer PyProgramName;
	PyUtil::FPyApiBuffer PyExecutablePath;
	PyUtil::FPyApiBuffer PyHomePath;
	FPyObjectPtr PyDefaultGlobalDict;
	FPyObjectPtr PyDefaultLocalDict;
	FPyObjectPtr PyConsoleGlobalDict;
	FPyObjectPtr PyConsoleLocalDict;
	FPyObjectPtr PyUnrealModule;
	PyThreadState* PyMainThreadState = nullptr;
	bool bIsShuttingDown = false;
	bool bIsConfigured = false;
	bool bIsInterpreterInitialized = false; // Python interpreter is available; may not yet have run startup scripts
	bool bIsFullyInitialized = false; // Python interpreter is available, and start-up scripts have run
	bool bIsEnabled = false;
	bool bIsForceEnabledAtRuntime = false;
	bool bHasTicked = false;

#if PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 11
	PyConfig ModulePyConfig;
	static PyUtil::FPyApiBuffer Utf8String;
#endif // 3.11 upgrade

	FPathPermissionList StartupScriptAllowedPaths;

	/** Owners currently holding the allow-all override for Python content. */
	TSet<FName> StartupScriptAllowAllOwners;
	bool bPendingContentModulePermissionReconciliation = false;
	bool bReconcilingContentModulePermissions = false;
	bool bRunningStartupScripts = false;

	/** Tracked content modules. Registry mutations take the GIL so Python workers can safely query ownership. */
	TArray<FPythonContentModule> PythonContentModules;
	TMap<FString, int32> PythonContentModuleIndices;

	struct FContentModuleReservation
	{
		FPythonContentModuleInfo Info;
		int32 References = 0;
	};

	/** Reservations survive moving tracked modules into teardown and remain held on failed cleanup. */
	TMap<FString, FContentModuleReservation> PythonContentModuleReservations;
	FContentModulePathIndex PythonContentModulePackageIndex;
	FContentModulePathIndex PythonContentModulePathIndex;
	uint64 NextContentModuleGeneration = 1;
	uint64 NextContentModuleLoadOrder = 1;

	struct FPythonConsoleExport
	{
		TSet<uint64> ContentModuleGenerations;
		bool bHasExternalOwner = false;
		FPyObjectPtr Name;
		FPyObjectPtr Value;
		FPyObjectPtr WeakValue;

		PyObject* GetValue() const
		{
#if PY_VERSION_HEX >= 0x030D0000
			// PyWeakref_GetObject is deprecated in 3.13. PyWeakref_GetRef returns a strong reference; release it to
			// keep returning a borrowed one as before (the object stays alive while something else references it).
			if (!WeakValue)
			{
				return Value.GetPtr();
			}
			PyObject* Object = nullptr;
			const int Result = PyWeakref_GetRef(WeakValue, &Object);
			if (Result < 0)
			{
				PyErr_Clear();
				return nullptr;
			}
			Py_XDECREF(Object);
			return Object;
#else
			PyObject* Object = WeakValue ? PyWeakref_GetObject(WeakValue) : Value.GetPtr();
			return WeakValue && Object == Py_None ? nullptr : Object;
#endif
		}
	};

	/** Python bindings with different capitalization must retain independent ownership. */
	struct FPythonConsoleExportKeyFuncs : TDefaultMapHashableKeyFuncs<FString, FPythonConsoleExport, false>
	{
		static bool Matches(const FString& A, const FString& B)
		{
			return A.Equals(B, ESearchCase::CaseSensitive);
		}

		static uint32 GetKeyHash(const FString& Key)
		{
			return UE::HashStringFNV1a32(FStringView(Key));
		}
	};

	/** Identical bindings share generation ownership. Pre-existing external bindings survive; shadowed values are not restored. */
	TMap<FString, FPythonConsoleExport, FDefaultSetAllocator, FPythonConsoleExportKeyFuncs> ContentModuleConsoleExports;

	TArray<FDeferredContentModuleUnload> DeferredContentModuleUnloads;
	double NextDeferredContentModuleCheckTime = 0.0;
	bool bProcessingDeferredContentModuleUnloads = false;

	/** Lifecycle listeners may register resources that teardown must not remove until dispatch finishes. */
	int32 ContentModuleEventDispatchDepth = 0;

	/** Retained through purge so callbacks cannot reload a content module whose resources are still being removed. */
	TMap<FString, FPythonContentModuleInfo> UnloadingPythonContentModules;

	/** Mount events are not replayed when teardown releases their names and roots. */
	TArray<TRefCountPtr<UE::PackageName::IMountPoint>> DeferredPythonContentMounts;
	bool bProcessingDeferredPythonContentMounts = false;

	/** Plugin unmount precedes mount removal; retain the exact producer until its dismount notification. */
	TMap<TRefCountPtr<UE::PackageName::IMountPoint>, TArray<FString>> PendingAdditionalPathPackagePurges;

	/** Initializing content modules, innermost last. Copies survive reentrant mounts that grow PythonContentModules. */
	TArray<FPythonContentModuleInfo> ActiveContentModuleStack;
#endif	// WITH_PYTHON

	FSimpleMulticastDelegate OnPythonConfiguredDelegate;
	FSimpleMulticastDelegate OnPythonInitializedDelegate;
	FSimpleMulticastDelegate OnPythonShutdownDelegate;
	FOnPythonResolveMissingUnrealName OnResolveMissingUnrealNameDelegate;

	/** Nesting depth of Python garbage collections in progress on the game thread (gc.callbacks), whose finalizers may miss unreal.<Name> lookups */
	int32 PythonGarbageCollectionDepth = 0;
	FOnPythonContentModuleEvent OnPythonContentModuleLoadedDelegate;
	FOnPythonContentModuleEvent OnPythonContentModuleUnloadingDelegate;
	FOnPythonContentModuleEvent OnPythonContentModuleUnloadedDelegate;
};
