// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OnDemandModules.h"
#include "UnrealConsoleCompat.h"

#include "Algo/StableSort.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Containers/Set.h"
#include "Engine/AssetManager.h"
#include "HAL/PlatformTime.h"
#include "Interfaces/IPluginManager.h"
#include "IPythonScriptPlugin.h"
#include "Misc/CoreDelegates.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "ModuleDescriptor.h"
#include "Modules/ModuleManager.h"
#include "PluginDescriptor.h"
#include "PluginReferenceDescriptor.h"
#include "UnrealConsole.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace UE::UnrealConsole::OnDemandModules
{
	// Modules that failed to load. Never asked for again: a failed load frees the module's DLL, and loading it a second
	// time re-registers its classes, which is fatal.
	static TSet<FName> GFailedModules;

	// Set by the boot's OnPostEngineInit broadcast; a module started after it has missed its handlers.
	static bool GBootPostEngineInitDone = false;

	// OnPostEngineInit handlers added by modules started after boot. Like boot's broadcast, they run once the outermost
	// StartModule has started everything it is going to.
	static TArray<TPair<FName, FSimpleMulticastDelegate>> GPendingPostEngineInit;
	static int32 GStartModuleDepth = 0;

	struct FModuleStarting
	{
		FName Module;
		// Its library is loading and its objects aren't processed yet: it isn't loaded, but hasn't failed either
		bool bLibraryLoading = false;
	};

	// Modules being loaded, innermost last, from the module manager's notifications either side of it.
	static TArray<FModuleStarting> GModulesStarting;

	// Handlers waiting for the engine's object references, by the module they were queued for.
	static TArray<TPair<FName, FSimpleMulticastDelegate>> GDeferredPostEngineInit;

	// Console creates the engine's object references at rendering bring-up, and handlers such as MetaSound's check for
	// the asset manager, so until then they wait.
	static void RunPendingPostEngineInit()
	{
		// A handler can start a module, which would add to the array
		TArray<TPair<FName, FSimpleMulticastDelegate>> Pending = MoveTemp(GPendingPostEngineInit);
		for (TPair<FName, FSimpleMulticastDelegate>& Entry : Pending)
		{
			if (UAssetManager::IsInitialized())
			{
				Entry.Value.Broadcast();
			}
			else
			{
				UE_LOGF(LogUnrealConsole, Log, "OnPostEngineInit for module '%ls' deferred to rendering bring-up", *Entry.Key.ToString());
				GDeferredPostEngineInit.Add(MoveTemp(Entry));
			}
		}
	}

	// Bindings of a module whose DLL is gone: never called, and never destroyed either, since their destructors are that
	// module's code. Moving a delegate only moves its invocation list, which runs none of it.
	static void AbandonPostEngineInitBindings(FSimpleMulticastDelegate&& Bindings)
	{
		static TArray<FSimpleMulticastDelegate>* Abandoned = new TArray<FSimpleMulticastDelegate>();
		Abandoned->Add(MoveTemp(Bindings));
	}

	// The queues hold bindings moved off the delegate, where an unloading module's ShutdownModule can no longer remove them.
	// The module manager reports the unload after freeing the DLL.
	static void DropQueuedPostEngineInitBindings(FName UnloadedModule)
	{
		int32 NumDropped = 0;
		auto Drop = [UnloadedModule, &NumDropped](TPair<FName, FSimpleMulticastDelegate>& Entry)
		{
			if (Entry.Key != UnloadedModule)
			{
				return false;
			}
			AbandonPostEngineInitBindings(MoveTemp(Entry.Value));
			++NumDropped;
			return true;
		};
		GPendingPostEngineInit.RemoveAll(Drop);
		GDeferredPostEngineInit.RemoveAll(Drop);
		if (NumDropped > 0)
		{
			UE_LOGF(LogUnrealConsole, Log, "Dropped %d queued OnPostEngineInit batches as module '%ls' unloaded", NumDropped, *UnloadedModule.ToString());
		}
	}

	static void QueuePostEngineInitBindings(FName Owner)
	{
		FSimpleMulticastDelegate Bindings = MoveTemp(FCoreDelegates::GetOnPostEngineInit());
		if (Bindings.IsBound())
		{
			GPendingPostEngineInit.Emplace(Owner, MoveTemp(Bindings));
		}
	}

	// A load that fails after the first notification never sends the second, and leaves its module unloaded with its
	// library freed, so what was queued for it is that library's code.
	static void ForgetFailedModuleStarts()
	{
		while (!GModulesStarting.IsEmpty() && !GModulesStarting.Last().bLibraryLoading && !FModuleManager::Get().IsModuleLoaded(GModulesStarting.Last().Module))
		{
			DropQueuedPostEngineInitBindings(GModulesStarting.Pop().Module);
		}
	}

	// What is bound when a module's load starts belongs to the module whose startup is loading it
	static void BeginModuleStart(FName Module, bool bLibraryLoading)
	{
		ForgetFailedModuleStarts();
		QueuePostEngineInitBindings(GModulesStarting.IsEmpty() ? NAME_None : GModulesStarting.Last().Module);
		GModulesStarting.Push({ Module, bLibraryLoading });
	}

	// Python reports the native make/break functions it hasn't found once boot's last loading phase completes, which this
	// host doesn't run, and a module started later can bring structs that name more
	static void ReportUnresolvedMakeBreakFunctions()
	{
#if UC_WITH_PY_MAKEBREAK_REPORT // UE59_COMPAT: not every PythonScriptPlugin has IPythonScriptPlugin::ReportUnresolvedMakeBreakFunctions
		IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
		if (Python && Python->IsPythonInitialized())
		{
			Python->ReportUnresolvedMakeBreakFunctions();
		}
#endif
	}

	static bool LoadModuleOnce(FName Module)
	{
		if (FModuleManager::Get().IsModuleLoaded(Module))
		{
			return true;
		}
		if (GFailedModules.Contains(Module))
		{
			return false;
		}

		// The bindings its startup adds are queued for it by the module manager notifications (StartModulesForPackageLoads)
		const bool bLoaded = FModuleManager::Get().LoadModule(Module) != nullptr;
		if (!bLoaded && GBootPostEngineInitDone)
		{
			// If it got as far as starting, what is bound since was bound by its code, whose library is now freed
			if (!GModulesStarting.IsEmpty() && GModulesStarting.Last().Module == Module)
			{
				AbandonPostEngineInitBindings(MoveTemp(FCoreDelegates::GetOnPostEngineInit()));
			}
			ForgetFailedModuleStarts();
		}

		if (!bLoaded)
		{
			GFailedModules.Add(Module);
		}
		return bLoaded;
	}

	// Start the runtime modules of the plugins Plugin depends on, recursively, as boot would have before Plugin's own
	// modules: code commonly assumes them up (UGameFeaturesSubsystem::Get() dereferences an engine subsystem that only
	// exists once the GameFeatures module has started). Editor-type modules are left alone: they tend to assume a full
	// editor (RewindDebugger's startup requires LevelEditor already loaded).
	static void LoadPluginDependencyModules(const IPlugin& Plugin, TSet<FString>& Visited)
	{
		for (const FPluginReferenceDescriptor& Dependency : Plugin.GetDescriptor().Plugins)
		{
			// A disabled reference mustn't mark the plugin visited: another plugin may depend on it enabled
			if (!Dependency.bEnabled)
			{
				continue;
			}
			bool bAlreadyVisited = false;
			Visited.Add(Dependency.Name, &bAlreadyVisited);
			if (bAlreadyVisited)
			{
				continue;
			}
			if (TSharedPtr<IPlugin> DependencyPlugin = IPluginManager::Get().FindPlugin(Dependency.Name))
			{
				LoadPluginDependencyModules(*DependencyPlugin, Visited);
				for (const FModuleDescriptor& Module : DependencyPlugin->GetDescriptor().Modules)
				{
					const bool bRuntimeModule = Module.Type == EHostType::Runtime || Module.Type == EHostType::RuntimeNoCommandlet || Module.Type == EHostType::RuntimeAndProgram;
					if (bRuntimeModule && Module.LoadingPhase != ELoadingPhase::None && Module.IsLoadedInCurrentConfiguration())
					{
						LoadModuleOnce(Module.Name);
					}
				}
			}
		}
	}

	// Start the runtime and uncooked-only modules of a plugin, in loading phase order, as boot would have: an uncooked-only
	// module's classes come with its runtime module's (UAFUncookedOnly started alone crashed at shutdown), and a runtime
	// module's subsystems expect its startup to have run.
	static void LoadPluginModules(const IPlugin& Plugin)
	{
		TArray<const FModuleDescriptor*> Modules;
		for (const FModuleDescriptor& Candidate : Plugin.GetDescriptor().Modules)
		{
			const bool bStartedWithPlugin = Candidate.Type == EHostType::Runtime || Candidate.Type == EHostType::RuntimeNoCommandlet
				|| Candidate.Type == EHostType::RuntimeAndProgram || Candidate.Type == EHostType::UncookedOnly;
			// A None loading phase opts out of automatic loading; StartModule still loads such a module when it is the one asked for
			if (bStartedWithPlugin && Candidate.LoadingPhase != ELoadingPhase::None && Candidate.IsLoadedInCurrentConfiguration())
			{
				Modules.Add(&Candidate);
			}
		}
		Algo::StableSortBy(Modules, [](const FModuleDescriptor* Descriptor) { return Descriptor->LoadingPhase; });
		for (const FModuleDescriptor* Module : Modules)
		{
			LoadModuleOnce(Module->Name);
		}
	}

	// Editor modules are fair game here, unlike in LoadPluginDependencyModules: this is the module something asked for,
	// and modules that assume a full editor get fixed as they turn up.
	bool StartModule(FName Module, FStringView Reason)
	{
		check(IsInGameThread());

		if (FModuleManager::Get().IsModuleLoaded(Module))
		{
			return true;
		}
		if (GFailedModules.Contains(Module))
		{
			return false;
		}

		++GStartModuleDepth;
		ON_SCOPE_EXIT
		{
			if (--GStartModuleDepth == 0)
			{
				RunPendingPostEngineInit();
				ReportUnresolvedMakeBreakFunctions();
			}
		};

		if (TSharedPtr<IPlugin> OwnerPlugin = IPluginManager::Get().GetModuleOwnerPlugin(Module))
		{
			const FModuleDescriptor* Descriptor = OwnerPlugin->GetDescriptor().Modules.FindByPredicate([Module](const FModuleDescriptor& Candidate) { return Candidate.Name == Module; });
			if (Descriptor && !Descriptor->IsLoadedInCurrentConfiguration())
			{
				return false;
			}
			TSet<FString> Visited = { OwnerPlugin->GetName() };
			LoadPluginDependencyModules(*OwnerPlugin, Visited);
			LoadPluginModules(*OwnerPlugin);
		}

		if (LoadModuleOnce(Module))
		{
			UE_LOGF(LogUnrealConsole, Display, "Loaded module '%ls' for %.*ls", *Module.ToString(), Reason.Len(), Reason.GetData());
			return true;
		}
		UE_LOGF(LogUnrealConsole, Warning, "Failed to load module '%ls' for %.*ls; not retrying it", *Module.ToString(), Reason.Len(), Reason.GetData());
		return false;
	}

	// Packages whose imports have been looked at. A package's imports only change when it is saved again, and saving
	// in this host only adds imports of modules that are already running.
	static TSet<FName> GCheckedPackages;

	static void StartModulesForPackage(FStringView PackageNameView)
	{
		// Async loads can be requested from any thread, and modules only start on the game thread
		if (!IsInGameThread())
		{
			return;
		}

		// Starting a module can load packages of its own. Their imports are that module's business: its build
		// dependencies are already loaded, and walking from here would start modules inside another module's startup.
		static bool bInWalk = false;
		if (bInWalk)
		{
			return;
		}
		TGuardValue<bool> WalkGuard(bInWalk, true);

		const FName RootPackage(PackageNameView);
		if (GCheckedPackages.Contains(RootPackage) || FPackageName::IsScriptPackage(PackageNameView) || FPackageName::IsMemoryPackage(PackageNameView))
		{
			return;
		}

		IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
		if (!AssetRegistry)
		{
			return;
		}

		const double StartTime = FPlatformTime::Seconds();
		int32 NumPackages = 0;
		int32 NumHeaderReads = 0;
		TArray<FName> Pending = { RootPackage };
		TArray<FName> ScriptPackages;
		TArray<FName> Dependencies;
		while (!Pending.IsEmpty())
		{
			const FName Package = Pending.Pop(EAllowShrinking::No);
			bool bAlreadyChecked = false;
			GCheckedPackages.Add(Package, &bAlreadyChecked);
			if (bAlreadyChecked)
			{
				continue;
			}

			++NumPackages;
			FNameBuilder PackageName(Package);
			if (FPackageName::IsScriptPackage(PackageName.ToView()))
			{
				ScriptPackages.Add(Package);
				continue;
			}

			// A package already in memory resolved its imports when it loaded
			if (FPackageName::IsMemoryPackage(PackageName.ToView()) || FindObjectFast<UPackage>(nullptr, Package))
			{
				continue;
			}

			// Only a gathered package has its imports recorded; one the registry has only seen as another package's
			// dependency, or not at all, has its header read now
			if (!AssetRegistry->GetAssetPackageDataCopy(Package).IsSet())
			{
				FString Filename;
				if (!FPackageName::DoesPackageExist(PackageName.ToString(), &Filename))
				{
					continue;
				}
				AssetRegistry->ScanFilesSynchronous({ Filename });
				++NumHeaderReads;
			}

			Dependencies.Reset();
			AssetRegistry->GetDependencies(Package, Dependencies, UE::AssetRegistry::EDependencyCategory::Package, UE::AssetRegistry::EDependencyQuery::Hard);
			Pending.Append(Dependencies);
		}

		UE_LOGF(LogUnrealConsole, Verbose, "Checked the imports of %d packages for %.*ls (%d headers read) in %.2fms",
			NumPackages, PackageNameView.Len(), PackageNameView.GetData(), NumHeaderReads, (FPlatformTime::Seconds() - StartTime) * 1000.0);

		// Monolithic builds register every linked module's classes and /Script package at startup, so a present
		// /Script package doesn't mean its module has started; the module's own state is what counts
		TStringBuilder<256> Reason;
		Reason << TEXT("asset ") << PackageNameView;
		for (const FName ScriptPackage : ScriptPackages)
		{
			const FName Module = FPackageName::GetShortFName(ScriptPackage);
			if (!FModuleManager::Get().IsModuleLoaded(Module) && FModuleManager::Get().ModuleExists(*Module.ToString()))
			{
				StartModule(Module, Reason.ToView());
			}
		}
	}

	void StartModulesForPackageLoads()
	{
		const FDelegateHandle SyncHandle = FCoreDelegates::OnSyncLoadPackage.AddLambda([](const FString& PackageName)
		{
			StartModulesForPackage(PackageName);
		});
		const FDelegateHandle AsyncHandle = FCoreDelegates::GetOnAsyncLoadPackage().AddLambda([](FStringView PackageName)
		{
			StartModulesForPackage(PackageName);
		});
		// The walk misses packages queued off the game thread or loaded by a module's startup. The loader still resolves
		// their imports on the game thread, and the import names the module.
		const FDelegateHandle ImportHandle = FCoreUObjectDelegates::OnImportScriptPackage.AddLambda([](FName ScriptPackage)
		{
			const FName Module = FPackageName::GetShortFName(ScriptPackage);
			if (!FModuleManager::Get().IsModuleLoaded(Module) && FModuleManager::Get().ModuleExists(*Module.ToString()))
			{
				TStringBuilder<256> Reason;
				Reason << TEXT("an import of ") << ScriptPackage;
				StartModule(Module, Reason.ToView());
			}
		});
		const FDelegateHandle PostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
		{
			GBootPostEngineInitDone = true;
		});
		if (IPythonScriptPlugin* Python = IPythonScriptPlugin::Get())
		{
			Python->RegisterOnPythonInitialized(FSimpleDelegate::CreateStatic(&ReportUnresolvedMakeBreakFunctions));
		}
		// The boot's broadcast left OnPostEngineInit empty, so what it holds after that was bound since. Each module's load
		// is bracketed by these notifications (any load, StartModule's or not, nested or not): what is bound when one starts
		// belongs to the module whose startup is loading it, and what is bound when it has started is its own. A module
		// library's load starts before its static initializers run; a statically linked module's, just before its startup.
		const FDelegateHandle LibraryLoadStartingHandle = FCoreDelegates::GetOnModuleLibraryLoadStarting().AddLambda([](FName Module)
		{
			if (GBootPostEngineInitDone)
			{
				BeginModuleStart(Module, true);
			}
		});
		// Sent after the library's static initializers, whether or not it loaded. Queuing what they bound now keeps it
		// apart from what the loading module binds after a failure.
		const FDelegateHandle LibraryObjectsProcessedHandle = FCoreDelegates::GetOnModuleLibraryObjectsProcessed().AddLambda([](FName Module)
		{
			ForgetFailedModuleStarts();
			if (!GModulesStarting.IsEmpty() && GModulesStarting.Last().bLibraryLoading && GModulesStarting.Last().Module == Module)
			{
				QueuePostEngineInitBindings(Module);
				GModulesStarting.Last().bLibraryLoading = false;
			}
		});
		const FDelegateHandle ModuleStartingHandle = FModuleManager::Get().OnProcessLoadedObjectsCallback().AddLambda([](FName Module, bool)
		{
			const bool bLibraryStarted = !GModulesStarting.IsEmpty() && GModulesStarting.Last().Module == Module;
			if (GBootPostEngineInitDone && !Module.IsNone() && !bLibraryStarted)
			{
				BeginModuleStart(Module, false);
			}
		});
		const FDelegateHandle ModulesChangedHandle = FModuleManager::Get().OnModulesChanged().AddLambda([](FName Module, EModuleChangeReason Reason)
		{
			if (Reason == EModuleChangeReason::ModuleUnloaded)
			{
				DropQueuedPostEngineInitBindings(Module);
			}
			else if (Reason == EModuleChangeReason::ModuleLoaded && !GModulesStarting.IsEmpty())
			{
				ForgetFailedModuleStarts();
				if (GModulesStarting.IsEmpty() || GModulesStarting.Last().Module != Module)
				{
					return;
				}
				QueuePostEngineInitBindings(Module);
				GModulesStarting.Pop();
				// A module loaded outside StartModule (Python's load_module, a direct LoadModule) has its handlers run now, as boot would
				if (GModulesStarting.IsEmpty() && GStartModuleDepth == 0)
				{
					RunPendingPostEngineInit();
				}
			}
		});
		AddShutdownCleanup(TEXT("package load module start"), [SyncHandle, AsyncHandle, ImportHandle, PostEngineInitHandle, LibraryLoadStartingHandle, LibraryObjectsProcessedHandle, ModuleStartingHandle, ModulesChangedHandle]()
		{
			FCoreDelegates::GetOnModuleLibraryLoadStarting().Remove(LibraryLoadStartingHandle);
			FCoreDelegates::GetOnModuleLibraryObjectsProcessed().Remove(LibraryObjectsProcessedHandle);
			FModuleManager::Get().OnProcessLoadedObjectsCallback().Remove(ModuleStartingHandle);
			FModuleManager::Get().OnModulesChanged().Remove(ModulesChangedHandle);
			FCoreDelegates::OnSyncLoadPackage.Remove(SyncHandle);
			FCoreDelegates::GetOnAsyncLoadPackage().Remove(AsyncHandle);
			FCoreUObjectDelegates::OnImportScriptPackage.Remove(ImportHandle);
			FCoreDelegates::GetOnPostEngineInit().Remove(PostEngineInitHandle);
			GCheckedPackages.Empty();
			// UE 5.9: abandoned, not destroyed: by now their modules' DLLs may be gone, and destroying a binding runs
			// its module's code
			for (TPair<FName, FSimpleMulticastDelegate>& Entry : GPendingPostEngineInit)
			{
				AbandonPostEngineInitBindings(MoveTemp(Entry.Value));
			}
			for (TPair<FName, FSimpleMulticastDelegate>& Entry : GDeferredPostEngineInit)
			{
				AbandonPostEngineInitBindings(MoveTemp(Entry.Value));
			}
			GPendingPostEngineInit.Empty();
			GDeferredPostEngineInit.Empty();
		});
	}

	void BroadcastDeferredPostEngineInit()
	{
		// A handler can start a module, which would add to the array
		TArray<TPair<FName, FSimpleMulticastDelegate>> Deferred = MoveTemp(GDeferredPostEngineInit);
		for (TPair<FName, FSimpleMulticastDelegate>& Entry : Deferred)
		{
			Entry.Value.Broadcast();
		}
	}
}
