// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "Delegates/IDelegateInstance.h"
#include "Misc/Paths.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Templates/Function.h"
#include "SwitchboardListenerAutolaunch.h"
#include "SwitchboardShortcuts.h"
#include "SwitchboardScriptInterop.h"
#include "SwitchboardTypes.h"



DECLARE_LOG_CATEGORY_EXTERN(LogSwitchboardPlugin, Log, All);


namespace UE::Switchboard::Private
{
	template <typename... TPaths>
	FString ConcatPaths(FString BaseDir, TPaths... InPaths)
	{
		return (FPaths::ConvertRelativePathToFull(BaseDir) / ... / InPaths);
	}
} // namespace UE::Switchboard::Private


class FSwitchboardEditorModule : public IModuleInterface
{
public:
	static const FString& GetSbScriptsPath();
	static const FString& GetSbThirdPartyPath();
	static const FString& GetSbExePath();

	/**
	 * Singleton-like access to this module's interface.  This is just for convenience!
	 * Beware of calling this during the shutdown phase, though.  Your module might have been unloaded already.
	 *
	 * @return Returns singleton instance, loading the module on demand if needed
	 */
	static FSwitchboardEditorModule& Get()
	{
		static const FName ModuleName = "SwitchboardEditor";
		return FModuleManager::LoadModuleChecked<FSwitchboardEditorModule>(ModuleName);
	};

	//~ Begin IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface

	bool LaunchSwitchboard(const FString& Arguments = FString());
	bool LaunchListener();

	/** A process started by LaunchSwitchboard or LaunchListener, as recorded at launch. No handle is kept. */
	struct FLaunchedProcess
	{
		/**
		 * For Switchboard, the switchboard.bat / switchboard.sh process. It starts Switchboard's Python process and may exit
		 * right away, so Switchboard is its child (or the process itself if the script replaced its process with Python).
		 * For the listener, the listener process.
		 */
		uint32 ProcessId = 0;

		/** The executable the process must run: the Python interpreter of the virtual environment set at launch, or the listener. */
		FString ExecutablePath;
	};

	/** Switchboard launches of this editor session that haven't been stopped. */
	const TArray<FLaunchedProcess>& GetLaunchedSwitchboards() const
	{
		return LaunchedSwitchboards;
	}

	/** Listener launches of this editor session that haven't been stopped. */
	const TArray<FLaunchedProcess>& GetLaunchedListeners() const
	{
		return LaunchedListeners;
	}

	/** Forgets the Switchboard launches for which Predicate returns true. */
	void ForgetLaunchedSwitchboards(TFunctionRef<bool(const FLaunchedProcess&)> Predicate)
	{
		LaunchedSwitchboards.RemoveAll(Predicate);
	}

	void ForgetLaunchedListeners()
	{
		LaunchedListeners.Empty();
	}

	/** Path of the Python interpreter Switchboard runs in for a virtual environment, as switchboard.bat / switchboard.sh start it. */
	static FString GetSbInterpreterPath(const FString& VirtualEnvironmentPath);

	/**
	 * Launches Switchboard with a new config that matches the current scene
	 *
	 * @param NewConfigUserOptions User options for New Config creation
	 * 
	 * @return Returns true if successful
	 */
	bool CreateNewConfig(const FSwitchboardNewConfigUserOptions& NewConfigUserOptions);

	/**
	 * Compiles SwitchboardListener (Development configuration)
	 *
	 * @return Returns true if successful
	 */
	bool CompileSwitchboardListener() const;

	enum class ESwitchboardInstallState
	{
		VerifyInProgress,

		NeedInstallOrRepair,
		ShortcutsMissing,
		Nominal,
	};

	ESwitchboardInstallState GetSwitchboardInstallState();

	TSharedFuture<FSwitchboardVerifyResult> GetVerifyResult(bool bForceRefresh = false);

#if SWITCHBOARD_LISTENER_AUTOLAUNCH
	/**
	 * Returns whether (this engine's) SwitchboardListener is configured to run automatically.
	 * Defaults to returning a cached value to avoid hitting the registry.
	 */
	bool IsListenerAutolaunchEnabled(bool bForceRefreshCache = false);

	/** Enables or disables auto-run of SwitchboardListener. */
	bool SetListenerAutolaunchEnabled(bool bEnabled);
#endif

#if SWITCHBOARD_SHORTCUTS
	using EShortcutApp = UE::Switchboard::Private::Shorcuts::EShortcutApp;
	using EShortcutLocation = UE::Switchboard::Private::Shorcuts::EShortcutLocation;
	using EShortcutCompare = UE::Switchboard::Private::Shorcuts::EShortcutCompare;

	/**
	 * Returns whether shortcuts exist for (this engine's) Switchboard / Listener.
	 * Defaults to returning a cached value to avoid hitting the filesystem.
	 */
	EShortcutCompare DoesShortcutExist(EShortcutApp App, EShortcutLocation Location, bool bForceRefreshCache = false);

	/** Creates (or replaces) shortcuts for Switchboard / Listener. */
	bool CreateOrUpdateShortcut(EShortcutApp App, EShortcutLocation Location);
#endif

	/** Returns the DCRA class, nullptr if it doesn't exist (i.e. nDisplay plugin is not enabled) */
	static UClass* GetDisplayClusterRootActorClass();

private:
	void OnEngineInitComplete();
	bool OnEditorSettingsModified();

	void RunDefaultOSCListener();

	/** Starts InExe with InArgs; OutProcessId, if set, receives its id. */
	bool RunProcess(const FString& InExe, const FString& InArgs, uint32* OutProcessId = nullptr);

private:

	FDelegateHandle DeferredStartDelegateHandle;

	FString VerifyPath;
	TSharedFuture<FSwitchboardVerifyResult> VerifyResult;

	TArray<FLaunchedProcess> LaunchedSwitchboards;
	TArray<FLaunchedProcess> LaunchedListeners;

#if SWITCHBOARD_LISTENER_AUTOLAUNCH
	bool GetListenerAutolaunchEnabled_Internal() const;

	bool bCachedAutolaunchEnabled;
#endif

#if SWITCHBOARD_SHORTCUTS
	TMap< TPair<EShortcutApp, EShortcutLocation>, EShortcutCompare > CachedShortcutCompares;
#endif

	/** Cached DCRA Class */
	static TSoftObjectPtr<UClass> DisplayClusterRootActorClass;
};
