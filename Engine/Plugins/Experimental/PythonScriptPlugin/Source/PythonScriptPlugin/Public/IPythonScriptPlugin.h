// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "PythonScriptTypes.h"
#include "Misc/SourceLocation.h"
#include "Modules/ModuleManager.h"
#include "Modules/ModuleInterface.h"

class IPythonAdditionalPaths;

class IPythonScriptPlugin : public IModuleInterface
{
public:
	/** Get this module */
	static IPythonScriptPlugin* Get()
	{
		static const FName ModuleName = "PythonScriptPlugin";
		return FModuleManager::GetModulePtr<IPythonScriptPlugin>(ModuleName);
	}

	/**
	 * Check to see whether the plugin has Python support enabled.
	 * @note This may return false until IsPythonConfigured is true.
	 */
	virtual bool IsPythonAvailable() const = 0;

	/**
	 * Check to see whether Python has been configured.
	 * @note Python may be configured but not yet be initialized (@see IsPythonInitialized).
	 */
	virtual bool IsPythonConfigured() const = 0;

	/**
	 * Check to see whether Python has been initialized and is ready to use.
	 */
	virtual bool IsPythonInitialized() const = 0;

	/**
	 * Force Python to be enabled and initialized, regardless of the settings that control its default enabled state.
	 * @return False if Python can't be enabled ever. Use IsPythonInitialized to verify that it actually initialized.
	 */
	virtual bool ForceEnablePythonAtRuntime(UE::FSourceLocation Location = UE::FSourceLocation::Current()) = 0;

	/**
	 * Force Python to shutdown.
	 */
	virtual void ForceDisablePythonAtRuntime(UE::FSourceLocation Location = UE::FSourceLocation::Current()) = 0;

	/**
	 * Execute the given Python command.
	 * This may be literal Python code, or a file (with optional arguments) that you want to run.
	 * @return true if the command ran successfully, false if there were errors (the output log will show the errors).
	 */
	virtual bool ExecPythonCommand(const TCHAR* InPythonCommand) = 0;

	/**
	 * Execute the given Python command.
	 * @return true if the command ran successfully, false if there were errors.
	 */
	virtual bool ExecPythonCommandEx(FPythonCommandEx& InOutPythonCommand) = 0;
	
	/**
	 * Get the path to the Python interpreter executable of the Python SDK this plugin was compiled against.
	 */
	virtual FString GetInterpreterExecutablePath() const = 0;

	/**
	 * Delegate called after Python has been configured.
	 */
	virtual FSimpleMulticastDelegate& OnPythonConfigured() = 0;

	/**
	 * Delegate called after Python has been initialized.
	 */
	virtual FSimpleMulticastDelegate& OnPythonInitialized() = 0;

	/**
	 * Delegate called before Python is shutdown.
	 */
	virtual FSimpleMulticastDelegate& OnPythonShutdown() = 0;

	/**
	 * Delegate asked when Python looks up a name the unreal module doesn't have (unreal.<Name>), for the native
	 * class, struct, enum or delegate signature Python would expose under that name. Python can't map the name
	 * itself, since the type may be in a module that hasn't started, may be renamed by ScriptName, or may be a
	 * deprecated name. Return the type, starting the module that defines it first, or null if there is none.
	 * Python then wraps it, even if it isn't script exposed, and retries the lookup; that still raises
	 * AttributeError if the type isn't exposed under that name. Called on the game thread with the GIL released, with the exact,
	 * case-sensitive name Python asked for (any length - it comes from script). Not called again for misses
	 * that happen while it is running, nor during UObject or Python garbage collection (finalizers), PostLoad,
	 * Python shutdown or engine exit. Existence checks (hasattr, getattr with a default) are misses too, so a
	 * resolver that starts modules starts them for probes as well. Unbound by default, which leaves the miss
	 * an AttributeError; it has a single owner, the host process, which should check IsBound before binding it.
	 */
	virtual FOnPythonResolveMissingUnrealName& OnResolveMissingUnrealName() = 0;

	/**
	 * Log an error for each native function that a struct names as its make/break ('HasNativeMake'/'HasNativeBreak'
	 * meta-data) and that still hasn't been found, typically because its module isn't loaded; once per function. Python
	 * does this once the PostEngineInit loading phase completes; a host that starts modules later can call it once they
	 * are up. Game thread only.
	 */
	virtual void ReportUnresolvedMakeBreakFunctions() = 0;

	/**
	 * Wrapper around OnPythonConfigured that will either register the callback, or call it immediately if IsPythonConfigured is already true.
	 */
	void RegisterOnPythonConfigured(FSimpleDelegate&& Callback)
	{
		if (IsPythonConfigured())
		{
			Callback.ExecuteIfBound();
		}
		else
		{
			OnPythonConfigured().Add(MoveTemp(Callback));
		}
	}

	/**
	 * Wrapper around OnPythonInitialized that will either register the callback, or call it immediately if IsPythonInitialized is already true.
	 */
	void RegisterOnPythonInitialized(FSimpleDelegate&& Callback)
	{
		if (IsPythonInitialized())
		{
			Callback.ExecuteIfBound();
		}
		else
		{
			OnPythonInitialized().Add(MoveTemp(Callback));
		}
	}

	/**
	 * Called on the game thread for future Python Content Module loads after startup is attempted, even if scripts report errors.
	 * Modules awaiting startup permission are not reported. Use RegisterOnPythonContentModuleLoaded to include already loaded modules.
	 */
	virtual FOnPythonContentModuleEvent& OnPythonContentModuleLoaded() = 0;

	/**
	 * Subscribe to future Python Content Module loads and immediately call Callback for already loaded modules.
	 * Use this when registering after modules may have loaded.
	 * @return Handle for removing the subscription from OnPythonContentModuleLoaded.
	 */
	virtual FDelegateHandle RegisterOnPythonContentModuleLoaded(FOnPythonContentModuleEvent::FDelegate&& Callback) = 0;

	/**
	 * Delegate called before a Python Content Module is unloaded, while its modules are still importable and the Unreal types
	 * it generated are still registered, so listeners can undo anything they registered on the content module's behalf.
	 * Also broadcast for every loaded content module (in reverse load order) immediately before OnPythonShutdown.
	 */
	virtual FOnPythonContentModuleEvent& OnPythonContentModuleUnloading() = 0;

	/**
	 * Called on the game thread after a content module's entire unload batch has successfully finished cleanup.
	 * Includes registrations removed before startup. Failed/deferred cleanup and interpreter shutdown do not broadcast.
	 * Listeners may request loads immediately; permission reconciliation or remounting may already have restored content.
	 * Subscribe before requesting an unload, which may complete synchronously. This event does not replay past unloads.
	 */
	virtual FOnPythonContentModuleEvent& OnPythonContentModuleUnloaded() = 0;

	/**
	 * Append the currently loaded Python Content Modules to OutContentModules in load order; existing entries are retained.
	 * Call on the game thread. Content modules awaiting startup/permission are omitted.
	 */
	virtual void GetPythonContentModules(TArray<FPythonContentModuleInfo>& OutContentModules) const = 0;

	/**
	 * Load the Python Content Module by name (eg, "MyPlugin") for an already mounted content root, or re-evaluate its start-up script
	 * permission if it is already loaded. Python Content Modules are loaded automatically when content is mounted, so this is only
	 * needed to bring back a content module that was explicitly unloaded via UnloadPythonContentModule.
	 * 
	 * @return True if registration was accepted or an existing registration was re-evaluated, not a guarantee that startup
	 * ran successfully or OnPythonContentModuleLoaded fired. Startup may still be pending initialization or permission;
	 */
	virtual bool LoadPythonContentModule(const FString& InContentModuleName) = 0;

	/**
	 * Unload the named Python Content Module, notifying listeners and running teardown before removing its types, imports, and paths.
	 * Also unloads modules whose generated classes depend directly or indirectly on it, warning for each implicitly added module.
	 * If any affected module is executing Python, requests script interruption and defers the entire unload until execution finishes.
	 * Unloading also waits for active content module teardown and loaded-event listeners to finish.
	 *
	 * @return True if unloaded immediately; false if absent or deferred.
	 */
	virtual bool UnloadPythonContentModule(const FString& InContentModuleName) = 0;

	/**
	 * Unload the named Python Content Modules together, running all unload listeners and teardown callbacks before shared cleanup.
	 * Prefer this over repeated UnloadPythonContentModule calls to avoid repeated cleanup. Names that are not tracked are ignored.
	 * Tracked modules awaiting startup or permission are also removed and counted. Call LoadPythonContentModule to register them again.
	 * Also unloads modules whose generated classes depend directly or indirectly on them, warning for each implicitly added module.
	 * If any affected module is executing Python, requests script interruption and defers the entire batch until execution finishes.
	 * Unloading also waits for active content module teardown and loaded-event listeners to finish.
	 *
	 * @return The number of content modules unloaded immediately, including implicit dependencies; deferred batches return zero.
	 */
	virtual int32 UnloadPythonContentModules(TConstArrayView<FString> InContentModuleNames) = 0;

	/**
	 * Get the interface for managing additional paths added to the Python sys.path.
	 */
	virtual IPythonAdditionalPaths& GetAdditionalPathsInterface() = 0;

	/**
	 * Allow mounted Python content and startup scripts under a package path prefix in restrictive mode.
	 *
	 * Call on the game thread. May synchronously run pending startup scripts and loaded callbacks.
	 * Existing grants are retained. Prefer AddStartupScriptAllowPaths when granting multiple paths.
	 *
	 * @param Owner Explicit grant owner, not inferred from the calling file. Use the same value when removing grants.
	 * @param Path Package path prefix, such as "/Game/Python/"; not a filesystem path.
	 * @see SetStartupScriptAllowPaths, RemoveStartupScriptAllowPath
	 */
	virtual void AddStartupScriptAllowPath(FName Owner, const FString& Path) = 0;

	/**
	 * Allow mounted Python content and startup scripts under multiple package path prefixes in restrictive mode.
	 *
	 * Adds the whole batch before re-evaluating pending content. Existing grants are retained; an empty batch is a no-op.
	 * Exposes all permitted mounted paths before startup code runs, allowing imports between permitted content modules.
	 * Call on the game thread. May synchronously run startup scripts and loaded callbacks.
	 *
	 * @param Owner Explicit grant owner, not inferred from the calling file. Use the same value when removing grants.
	 * @param Paths Package path prefixes to add, such as "/Game/Python/"; not filesystem paths.
	 * @see SetStartupScriptAllowPaths, RemoveStartupScriptAllowPath
	 */
	virtual void AddStartupScriptAllowPaths(FName Owner, TConstArrayView<FString> Paths) = 0;

	/**
	 * Replace this owner's path grants and reconcile mounted Python content against the combined permissions.
	 *
	 * Installs the complete replacement before reconciliation. Other owners and the allow-all override still apply.
	 * Permitted paths become importable before pending startup scripts run.
	 * Content losing permission unloads with its direct and indirect generated-class dependents, even if they remain permitted.
	 * Permitted content outside that dependency set is not restarted.
	 * Affected content is restored only if its original mount still owns the directory after teardown.
	 * Restored permitted content runs startup again; denied content remains pending until a later grant or override.
	 *
	 * Call on the game thread. May synchronously run startup scripts and lifecycle callbacks.
	 * Reconciliation and cleanup may be deferred until active initialization, affected Python execution, and lifecycle callbacks finish.
	 * Controls engine-managed path exposure, not arbitrary file access or explicitly registered additional Python paths.
	 * PythonScriptPlugin's interpreter support directory remains permitted independently of these grants.
	 *
	 * @param Owner Explicit grant owner, not inferred from the calling file. Use the same value to update or remove grants.
	 * @param Paths Complete replacement set of package path prefixes, such as "/Game/Python/"; not filesystem paths.
	 *              An empty array withdraws this owner's grants and reconciles content permissions.
	 */
	virtual void SetStartupScriptAllowPaths(FName Owner, TConstArrayView<FString> Paths) = 0;

	/**
	 * Remove this owner's path grants without reconciling mounted Python content.
	 *
	 * Call on the game thread. Does not unload content modules or remove already-exposed Python paths.
	 * Use SetStartupScriptAllowPaths(Owner, {}) to withdraw grants and reconcile content permissions.
	 *
	 * @param Owner Identifier used when adding or replacing the grants.
	 */
	virtual void RemoveStartupScriptAllowPath(FName Owner) = 0;

	/**
	 * Hold a developer override that permits all mounted Python content and startup scripts in restrictive mode.
	 *
	 * The override remains active while any owner is registered. Repeated registration of one owner is not reference-counted.
	 * Call on the game thread. May synchronously run pending startup scripts and loaded callbacks after Python initializes.
	 * Before initialization completes, pending scripts run in the normal startup pass.
	 * The caller must explicitly release its override with UnregisterPythonContentAllowAllOverride.
	 *
	 * @param Owner Explicit override owner, not inferred from the calling file. Unregister with the same value.
	 */
	virtual void RegisterPythonContentAllowAllOverride(FName Owner) = 0;

	/**
	 * Release this owner's developer override and reconcile content when the last owner unregisters.
	 *
	 * Content no longer permitted by the remaining grants unloads with its direct and indirect generated-class dependents.
	 * Those dependents are also torn down, even when permitted. Permitted content outside the affected set remains loaded.
	 * Content is restored only if its original mount still owns the directory after teardown.
	 * Restored permitted content runs startup again; denied content remains pending until a later grant or override.
	 *
	 * Call on the game thread. May synchronously run startup scripts and lifecycle callbacks.
	 * Cleanup may be deferred until active initialization, affected Python execution, and lifecycle callbacks finish.
	 * Other registered owners keep the override active. Unregistering an unknown owner has no effect.
	 *
	 * @param Owner Identifier passed to RegisterPythonContentAllowAllOverride; one call releases that owner's registration.
	 */
	virtual void UnregisterPythonContentAllowAllOverride(FName Owner) = 0;
};
