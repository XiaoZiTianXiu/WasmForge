// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFPluginMount.h"

#include "Algo/TopologicalSort.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "IModularTestContentPreparer.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "ModularTestLog.h"
#include "ModuleDescriptor.h"
#include "Modules/ModuleManager.h"
#include "MTFPluginMountGameFeatureObserver.h"
#include "MTFProgressNotification.h"
#include "MTFResolutionPreference.h"
#include "MTFResolverWaterfall.h"

const FName IModularTestContentPreparer::FeatureName(TEXT("ModularTestContentPreparer"));

namespace UE::MTF
{
	bool IsTestCompanionPlugin(const IPlugin& Plugin)
	{
		if (!Plugin.GetDescriptor().bExplicitlyLoaded)
		{
			return false;
		}

		for (const FPluginReferenceDescriptor& DepRef : Plugin.GetDescriptor().Plugins)
		{
			if (DepRef.bEnabled && DepRef.Name == TEXT("ModularTestFramework"))
			{
				return true;
			}
		}

		return false;
	}

	bool PrepareTestCompanionContent(const IPlugin& Plugin, FString& OutError)
	{
		check(IsInGameThread());
		OutError.Reset();

		const TArray<IModularTestContentPreparer*> Preparers = IModularFeatures::Get()
			.GetModularFeatureImplementations<IModularTestContentPreparer>(IModularTestContentPreparer::FeatureName);

		for (int32 Index = 0; Index < Preparers.Num(); ++Index)
		{
			if (!Preparers[Index]->PrepareTestCompanion(Plugin, OutError))
			{
				if (OutError.IsEmpty())
				{
					OutError = FString::Printf(TEXT("content preparation failed for '%s'"), *Plugin.GetName());
				}

				// Undo whatever earlier preparers already did - the caller never learns which ones ran, so nothing else can.
				for (int32 UndoIndex = 0; UndoIndex < Index; ++UndoIndex)
				{
					Preparers[UndoIndex]->ReleaseTestCompanion(Plugin);
				}

				return false;
			}
		}

		return true;
	}

	void ReleaseTestCompanionContent(const IPlugin& Plugin)
	{
		check(IsInGameThread());

		const TArray<IModularTestContentPreparer*> Preparers = IModularFeatures::Get()
			.GetModularFeatureImplementations<IModularTestContentPreparer>(IModularTestContentPreparer::FeatureName);

		for (IModularTestContentPreparer* Preparer : Preparers)
		{
			Preparer->ReleaseTestCompanion(Plugin);
		}
	}

	void ResolvePlugins(const TArray<FModularTestUnresolvedPluginRef>& PluginNames, TFunction<void(TArray<FModularTestResolvedPluginResult>)> OnComplete, TFunction<bool()> IsCancelled)
	{
		const TFunction<bool()> IsCancelledForWait = IsCancelled;

		// Gated here, not just at the controller's RegisterWithAutomation: worker processes call this same
		// function (via MountTestCompanions) with no controller-side gate in scope, and IModularFeatures is
		// process-local, so a controller-only wait never runs there.
		Private::WaitForResolversReady(
			[PluginNames, OnComplete = MoveTemp(OnComplete), IsCancelled = MoveTemp(IsCancelled)]() mutable
			{
				Private::RunResolvePluginsWaterfall(PluginNames, MoveTemp(OnComplete), MoveTemp(IsCancelled), GetRequestedResolutionPreference());
			},
			IsCancelledForWait);
	}

	void TopoSortPlugins(TArray<FString>& InOutNames, const TSet<FString>& AllowedSet, TMap<FString, TSet<FString>>* OutFullDeps)
	{
		IPluginManager& PluginManager = IPluginManager::Get();
		TMap<FString, TArray<FString>> DepGraph;

		for (const FString& Name : InOutNames)
		{
			TArray<FString>& Deps = DepGraph.FindOrAdd(Name);
			TSharedPtr<IPlugin> Plugin = PluginManager.FindPlugin(Name);
			if (!Plugin.IsValid())
			{
				continue;
			}

			TSet<FString>* FullDeps = OutFullDeps ? &OutFullDeps->FindOrAdd(Name) : nullptr;

			for (const FPluginReferenceDescriptor& DepRef : Plugin->GetDescriptor().Plugins)
			{
				if (!DepRef.bEnabled)
				{
					continue;
				}

				if (FullDeps)
				{
					FullDeps->Add(DepRef.Name);
				}

				if (AllowedSet.Contains(DepRef.Name))
				{
					Deps.Add(DepRef.Name);
				}
			}
		}

		TArray<FString> OriginalOrder = InOutNames;
		const bool bSorted = Algo::TopologicalSort(InOutNames,
			[&DepGraph](const FString& Name)
			{
				const TArray<FString>* Deps = DepGraph.Find(Name);
				return Deps ? *Deps : TArray<FString>{};
			});

		if (!bSorted)
		{
			UE_LOGF(LogModularTest, Error, "[MTFPluginMount] Circular dependency detected in plugin graph - using discovery order, names=%ls", *FString::Join(OriginalOrder, TEXT(",")));
			InOutNames = MoveTemp(OriginalOrder);
		}
	}

	bool RequiresBootTimeLoad(const FString& PluginName, FString* OutEarlyModule)
	{
		if (OutEarlyModule)
		{
			OutEarlyModule->Reset();
		}

		TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(PluginName);
		if (!Plugin.IsValid())
		{
			return false;
		}

		for (const FModuleDescriptor& Module : Plugin->GetDescriptor().Modules)
		{
			if (Module.LoadingPhase == ELoadingPhase::None || !Module.IsLoadedInCurrentConfiguration())
			{
				continue;
			}

			if (Module.LoadingPhase < ELoadingPhase::Default)
			{
				if (OutEarlyModule)
				{
					*OutEarlyModule = Module.Name.ToString();
				}

				return true;
			}
		}

		return false;
	}

	FString GetHostRefusalReason(const FString& PluginName)
	{
		TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(PluginName);
		if (!Plugin.IsValid())
		{
			return TEXT("was not discovered in this process");
		}

		if (FPlatformMisc::ShouldDisablePluginAtRuntime(PluginName))
		{
			return TEXT("is disabled at runtime by this platform");
		}

		const FPluginDescriptor& Descriptor = Plugin->GetDescriptor();
		const FString Platform = FPlatformMisc::GetUBTPlatform();
		const EBuildTargetType TargetType = FApp::GetBuildTargetType();

		// Mirrors the engine's own descriptor gating, including its editor exemption from the platform check.
		const bool bLoadPluginsForTargetPlatforms = (TargetType == EBuildTargetType::Editor);
		if (!bLoadPluginsForTargetPlatforms && !Descriptor.SupportsTargetPlatform(Platform))
		{
			return FString::Printf(TEXT("does not support platform '%s'"), *Platform);
		}

		if (TargetType == EBuildTargetType::Program)
		{
			// UE_APP_NAME bakes the shared build environment's app name into this DLL; the running program's name comes from the executable.
			const FString TargetName = FApp::GetName();
			if (!Descriptor.SupportedPrograms.Contains(TargetName))
			{
				return FString::Printf(TEXT("is absent from its own SupportedPrograms list, so program host '%s' can never load it"), *TargetName);
			}
		}

		FString MissingModule;
		if (!AreRequiredModulesAvailable(PluginName, &MissingModule))
		{
			return FString::Printf(TEXT("needs module '%s', which is not built into this binary"), *MissingModule);
		}

		return {};
	}

	static FMTFPluginMountFacts GatherPluginMountFacts(const FString& PluginName)
	{
		FMTFPluginMountFacts Facts;

		TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(PluginName);
		if (!Plugin.IsValid())
		{
			return Facts;
		}

		const FPluginDescriptor& Descriptor = Plugin->GetDescriptor();
		Facts.bDiscovered = true;
		Facts.bEnabled = Plugin->IsEnabled();
		Facts.bMounted = Plugin->IsMounted();
		Facts.bExplicitlyLoaded = Descriptor.bExplicitlyLoaded;

		const FString Platform = FPlatformMisc::GetUBTPlatform();
		const EBuildConfiguration Configuration = FApp::GetBuildConfiguration();
		const EBuildTargetType TargetType = FApp::GetBuildTargetType();

		for (const FPluginReferenceDescriptor& Dep : Descriptor.Plugins)
		{
			if (!Dep.bEnabled || Dep.bOptional)
			{
				continue;
			}

			// A dep not referenced for this platform/config/target is not required here.
			if (!Dep.IsEnabledForPlatform(Platform) || !Dep.IsEnabledForTargetConfiguration(Configuration) || !Dep.IsEnabledForTarget(TargetType))
			{
				continue;
			}

			Facts.RequiredDependencies.Add(Dep.Name);
		}

		// Deriving the reason probes the module manager, so skip it for plugins that are already up.
		if (!Facts.bEnabled || (Facts.bExplicitlyLoaded && !Facts.bMounted))
		{
			Facts.HostRefusalReason = GetHostRefusalReason(PluginName);
		}

		return Facts;
	}

	FMTFDependencyMountPlan PlanDependencyMounts(const FString& RootPluginName, TFunctionRef<FMTFPluginMountFacts(const FString&)> GetFacts)
	{
		FMTFDependencyMountPlan Plan;

		TSet<FString> Planned;
		TSet<FString> OnStack;

		TFunction<bool(const FString&, bool)> Visit = [&Plan, &Planned, &OnStack, &GetFacts, &Visit](const FString& PluginName, bool bIsRoot) -> bool
		{
			// A back edge is owned by the frame that opened it, so a cycle resolves instead of recursing forever.
			if (Planned.Contains(PluginName) || OnStack.Contains(PluginName))
			{
				return true;
			}

			const FMTFPluginMountFacts Facts = GetFacts(PluginName);

			if (!bIsRoot)
			{
				if (!Facts.bDiscovered)
				{
					Plan.BlockingReason = FString::Printf(TEXT("required plugin '%s' was not discovered in this process"), *PluginName);
					Plan.BlockingPluginName = PluginName;
					return false;
				}

				if (!Facts.bExplicitlyLoaded)
				{
					if (Facts.bEnabled)
					{
						Planned.Add(PluginName);
						return true;
					}

					const FString Reason = Facts.HostRefusalReason.IsEmpty()
						? FString(TEXT("is not enabled in this process, and only ExplicitlyLoaded plugins can be mounted on demand"))
						: Facts.HostRefusalReason;

					Plan.BlockingReason = FString::Printf(TEXT("required plugin '%s' %s"), *PluginName, *Reason);
					Plan.BlockingPluginName = PluginName;
					return false;
				}

				// ExplicitlyLoaded deps are gated on their own mount, so an unloadable one is skipped, not fatal.
				if (!Facts.HostRefusalReason.IsEmpty())
				{
					Planned.Add(PluginName);
					Plan.Steps.Add({ PluginName, Facts.HostRefusalReason });
					return true;
				}
			}

			OnStack.Add(PluginName);

			for (const FString& Dependency : Facts.RequiredDependencies)
			{
				if (!Visit(Dependency, false))
				{
					OnStack.Remove(PluginName);
					return false;
				}
			}

			OnStack.Remove(PluginName);
			Planned.Add(PluginName);

			// The caller mounts the root itself; anything already up needs no step.
			if (!bIsRoot && !(Facts.bEnabled && Facts.bMounted))
			{
				Plan.Steps.Add({ PluginName, FString() });
			}

			return true;
		};

		Visit(RootPluginName, /*bIsRoot=*/true);

		return Plan;
	}

	FMTFLoadabilityInfo ComputeLoadabilityTier(const FString& RootPluginName)
	{
		check(IsInGameThread());

		FMTFLoadabilityInfo Info;
		Info.RootPluginName = RootPluginName;

		TSharedPtr<IPlugin> RootPlugin = IPluginManager::Get().FindPlugin(RootPluginName);
		if (!RootPlugin.IsValid())
		{
			Info.Tier = EMTFLoadabilityTier::Unavailable;
			Info.ReasonText = TEXT("was not discovered in this process");
			return Info;
		}

		Info.bProjectTreeRoot = RootPlugin->GetLoadedFrom() == EPluginLoadedFrom::Project;
		Info.RootPluginBaseDir = FPaths::ConvertRelativePathToFull(RootPlugin->GetBaseDir());

		const FString RootRefusal = GetHostRefusalReason(RootPluginName);
		if (!RootRefusal.IsEmpty())
		{
			Info.Tier = EMTFLoadabilityTier::Unavailable;
			Info.ReasonText = RootRefusal;
			return Info;
		}

		const FMTFDependencyMountPlan Plan = PlanDependencyMounts(RootPluginName, [](const FString& PluginName) { return GatherPluginMountFacts(PluginName); });

		if (!Plan.BlockingReason.IsEmpty())
		{
			// A blocked non-explicit dep that exists in the project tree enables under a project boot; anything else is a wall.
			const TSharedPtr<IPlugin> BlockedDep = IPluginManager::Get().FindPlugin(Plan.BlockingPluginName);

			if (BlockedDep.IsValid() && BlockedDep->GetLoadedFrom() == EPluginLoadedFrom::Project)
			{
				Info.Tier = EMTFLoadabilityTier::NeedsProjectBoot;
			}
			else
			{
				Info.Tier = EMTFLoadabilityTier::Unavailable;
			}

			Info.ReasonText = Plan.BlockingReason;
			return Info;
		}

		FString EarlyModule;
		if (RequiresBootTimeLoad(RootPluginName, &EarlyModule))
		{
			Info.Tier = EMTFLoadabilityTier::RelaunchWithChunk;
			Info.ReasonText = FString::Printf(TEXT("module '%s' declares a pre-Default loading phase"), *EarlyModule);
			return Info;
		}

		for (const FMTFDependencyMountStep& Step : Plan.Steps)
		{
			if (!Step.SkipReason.IsEmpty())
			{
				continue;
			}

			if (RequiresBootTimeLoad(Step.PluginName, &EarlyModule))
			{
				Info.Tier = EMTFLoadabilityTier::RelaunchWithChunk;
				Info.ReasonText = FString::Printf(TEXT("dependency '%s' module '%s' declares a pre-Default loading phase"), *Step.PluginName, *EarlyModule);
				return Info;
			}
		}

		return Info;
	}

	bool MountRequiredPlugins(const FString& RootPluginName, FString* OutBlockingReason, const TCHAR* InLogContextPrefix)
	{
		check(IsInGameThread());

		const FMTFDependencyMountPlan Plan = PlanDependencyMounts(RootPluginName, [](const FString& PluginName) { return GatherPluginMountFacts(PluginName); });

		if (!Plan.BlockingReason.IsEmpty())
		{
			if (OutBlockingReason)
			{
				*OutBlockingReason = Plan.BlockingReason;
			}

			return false;
		}

		IPluginManager& PluginManager = IPluginManager::Get();

		for (const FMTFDependencyMountStep& Step : Plan.Steps)
		{
			if (!Step.SkipReason.IsEmpty())
			{
				UE_LOGF(LogModularTest, Display, "%ls Skipping dependency '%ls' of '%ls': it %ls.", InLogContextPrefix, *Step.PluginName, *RootPluginName, *Step.SkipReason);
				continue;
			}

			UE_LOGF(LogModularTest, Display, "%ls Mounting dependency '%ls' of '%ls'.", InLogContextPrefix, *Step.PluginName, *RootPluginName);
			if (!PluginManager.MountExplicitlyLoadedPlugin(Step.PluginName))
			{
				if (OutBlockingReason)
				{
					*OutBlockingReason = FString::Printf(TEXT("dependency '%s' failed to mount"), *Step.PluginName);
				}

				return false;
			}

			// The mount reports success even when a module fails to load; only the module manager knows the truth.
			FString UnloadedModule;
			if (!AreMountedModulesLoaded(Step.PluginName, &UnloadedModule))
			{
				if (OutBlockingReason)
				{
					*OutBlockingReason = UnloadedModule.IsEmpty()
						? FString::Printf(TEXT("dependency '%s' vanished after mounting"), *Step.PluginName)
						: FString::Printf(TEXT("dependency '%s' mounted but module '%s' never loaded"), *Step.PluginName, *UnloadedModule);
				}

				return false;
			}
		}

		return true;
	}

	bool AreMountedModulesLoaded(const FString& PluginName, FString* OutUnloadedModule)
	{
		check(IsInGameThread());

		if (OutUnloadedModule)
		{
			OutUnloadedModule->Reset();
		}

		TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(PluginName);
		if (!Plugin.IsValid())
		{
			return false;
		}

		FModuleManager& ModuleManager = FModuleManager::Get();

		for (const FModuleDescriptor& Module : Plugin->GetDescriptor().Modules)
		{
			if (Module.LoadingPhase == ELoadingPhase::None || !Module.IsLoadedInCurrentConfiguration())
			{
				continue;
			}

			if (!ModuleManager.IsModuleLoaded(Module.Name))
			{
				if (OutUnloadedModule)
				{
					*OutUnloadedModule = Module.Name.ToString();
				}

				return false;
			}
		}

		return true;
	}

	bool AreRequiredModulesAvailable(const FString& PluginName, FString* OutMissingModule)
	{
		check(IsInGameThread());

		if (OutMissingModule)
		{
			OutMissingModule->Reset();
		}

		TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(PluginName);
		if (!Plugin.IsValid())
		{
			return false;
		}

		FModuleManager& ModuleManager = FModuleManager::Get();

		static TSet<FString> RegisteredBinariesDirs;
		FString PluginBinariesPath;

		// Modular builds locate plugin modules through the manifest in the plugin's Binaries dir, which is only
		// registered during mount. Register it up front so ModuleExists answers for not-yet-mounted plugins too.
		if (Plugin->GetDescriptor().Modules.Num() > 0)
		{
			PluginBinariesPath = FPaths::Combine(*FPaths::GetPath(Plugin->GetDescriptorFileName()), TEXT("Binaries"), FPlatformProcess::GetBinariesSubdirectory());

			bool bAlreadyRegistered = false;
			RegisteredBinariesDirs.Add(PluginBinariesPath, &bAlreadyRegistered);

			if (!bAlreadyRegistered)
			{
				ModuleManager.AddBinariesDirectory(*PluginBinariesPath, Plugin->GetLoadedFrom() == EPluginLoadedFrom::Project);
			}
		}

		for (const FModuleDescriptor& Module : Plugin->GetDescriptor().Modules)
		{
			if (Module.LoadingPhase == ELoadingPhase::None || !Module.IsLoadedInCurrentConfiguration() || ModuleManager.IsModuleLoaded(Module.Name))
			{
				continue;
			}

			if (!ModuleManager.ModuleExists(*Module.Name.ToString()))
			{
				if (OutMissingModule)
				{
					*OutMissingModule = Module.Name.ToString();
				}

				// Forget the registration so a rebuild of the plugin in this session is rescanned on the next call.
				RegisteredBinariesDirs.Remove(PluginBinariesPath);

				return false;
			}
		}

		return true;
	}

	static TMap<FString, FString> GCompanionSkipReasons;

	void ResetCompanionSkipReasons()
	{
		check(IsInGameThread());
		GCompanionSkipReasons.Reset();
	}

	void RecordCompanionSkipReason(const FString& UnresolvedRef, const FString& Reason)
	{
		check(IsInGameThread());
		GCompanionSkipReasons.Add(UnresolvedRef, Reason);
	}

	bool FindCompanionSkipReason(const FString& UnresolvedRef, FString& OutReason)
	{
		check(IsInGameThread());

		if (const FString* Reason = GCompanionSkipReasons.Find(UnresolvedRef))
		{
			OutReason = *Reason;
			return true;
		}

		return false;
	}

	TMap<FString, FString> GetCompanionSkipReasons()
	{
		check(IsInGameThread());
		return GCompanionSkipReasons;
	}

	void RemoveCompanionSkipReason(const FString& UnresolvedRef)
	{
		check(IsInGameThread());
		GCompanionSkipReasons.Remove(UnresolvedRef);
	}

	static TMap<FString, FString> GCompanionFailureReasons;

	// Callers key this map on the requested plugin, on the companion, or on a discovery-failed entry, so several key
	// spaces share it. Only the refs recorded here were written by a mount and are refuted by a later successful one.
	static TSet<FString> GMountRecordedFailureRefs;

	void ResetCompanionFailureReasons()
	{
		check(IsInGameThread());
		GCompanionFailureReasons.Reset();
		GMountRecordedFailureRefs.Reset();
	}

	void RecordCompanionFailureReason(const FString& UnresolvedRef, const FString& Reason)
	{
		check(IsInGameThread());

		GCompanionFailureReasons.Add(UnresolvedRef, Reason);

		// This overwrote whatever was there, so the mount phase no longer owns the stored reason.
		GMountRecordedFailureRefs.Remove(UnresolvedRef);
	}

	static void RecordMountPhaseFailureReason(const FString& UnresolvedRef, const FString& Reason)
	{
		check(IsInGameThread());

		RecordCompanionFailureReason(UnresolvedRef, Reason);
		GMountRecordedFailureRefs.Add(UnresolvedRef);
	}

	bool FindCompanionFailureReason(const FString& UnresolvedRef, FString& OutReason)
	{
		check(IsInGameThread());

		if (const FString* Reason = GCompanionFailureReasons.Find(UnresolvedRef))
		{
			OutReason = *Reason;
			return true;
		}

		return false;
	}

	TMap<FString, FString> GetCompanionFailureReasons()
	{
		check(IsInGameThread());
		return GCompanionFailureReasons;
	}

	void RemoveCompanionFailureReason(const FString& UnresolvedRef)
	{
		check(IsInGameThread());

		GCompanionFailureReasons.Remove(UnresolvedRef);
		GMountRecordedFailureRefs.Remove(UnresolvedRef);
	}

	void MountTestCompanions(
		const TArray<FModularTestUnresolvedPluginRef>& CompanionNames,
		TFunction<void(TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>)> OnComplete,
		TFunction<bool()> IsCancelled,
		const TCHAR* InLogContextPrefix)
	{
		check(IsInGameThread());

		if (CompanionNames.IsEmpty())
		{
			OnComplete({});
			return;
		}

		// Registers the GFP mount observer on first use, not at boot - a process that never touches MTF never pays for it at all.
		UMTFPluginMountGameFeatureObserver::EnsureRegistered();

		// Run all companions through the resolver waterfall in one batch.
		// Resolvers own the root's load mechanism; validate its dependencies before discovery.
		// Lower-priority resolvers handle inputs not claimed by higher-priority ones.
		const FString LogPrefix(InLogContextPrefix);
		const TFunction<bool()> IsCancelledForCompletion = IsCancelled;
		ResolvePlugins(
			CompanionNames,
			[RequestedNames = CompanionNames, LogPrefix, OnComplete = MoveTemp(OnComplete), IsCancelledForCompletion](TArray<FModularTestResolvedPluginResult> PluginResults) mutable
			{
				// A superseded run's own deferred resolver completion must not record into the run that replaced it.
				const bool bStaleRun = IsCancelledForCompletion && IsCancelledForCompletion();

				IPluginManager& PM = IPluginManager::Get();
				TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>> LoadedTestCompanions;

				for (FModularTestResolvedPluginResult& Result : PluginResults)
				{
					if (!Result.HandleOrError.HasValue())
					{
						const FString Reason = Result.HandleOrError.GetError().ToString();
						UE_LOGF(LogModularTest, Error, "%ls Resolver returned an error for '%ls': %ls", *LogPrefix, *Result.UnresolvedName.ToString(), *Reason);
						if (!bStaleRun)
						{
							RecordMountPhaseFailureReason(Result.UnresolvedName.ToString(), Reason);
						}

						continue;
					}

					TSharedRef<IModularTestResolvedPluginHandle> Handle = Result.HandleOrError.GetValue();
					const FString& ResolvedName = Handle->GetResolvedName();

					TSharedPtr<IPlugin> Plugin = PM.FindPlugin(ResolvedName);
					if (!Plugin.IsValid() || !Plugin->IsEnabled() || !Plugin->IsMounted())
					{
						UE_LOGF(LogModularTest, Error, "%ls Resolver claimed success for '%ls' (as '%ls') but plugin is not mounted.", *LogPrefix, *Result.UnresolvedName.ToString(), *ResolvedName);
						if (!bStaleRun)
						{
							RecordMountPhaseFailureReason(Result.UnresolvedName.ToString(), FString::Printf(TEXT("resolver claimed success (as '%s') but the plugin is not mounted"), *ResolvedName));
						}

						continue;
					}

					// Always validated, even for a stale run: skipping this check let an earlier run report a
					// companion as loaded without its dependencies ever being mounted. Only the bookkeeping below is stale-gated.
					FString BlockingReason;
					if (!MountRequiredPlugins(ResolvedName, &BlockingReason, *LogPrefix))
					{
						UE_LOGF(LogModularTest, Error, "%ls TestCompanion '%ls' dependencies are not ready: %ls", *LogPrefix, *Result.UnresolvedName.ToString(), *BlockingReason);
						if (!bStaleRun)
						{
							RecordMountPhaseFailureReason(Result.UnresolvedName.ToString(), BlockingReason);
						}

						continue;
					}

					FString UnloadedModule;
					if (!AreMountedModulesLoaded(ResolvedName, &UnloadedModule))
					{
						const FString Reason = FString::Printf(TEXT("resolved plugin '%s' has an unloaded module '%s'"), *ResolvedName, *UnloadedModule);
						UE_LOGF(LogModularTest, Error, "%ls %ls", *LogPrefix, *Reason);
						if (!bStaleRun)
						{
							RecordMountPhaseFailureReason(Result.UnresolvedName.ToString(), Reason);
						}

						continue;
					}

					// Always validated, even for a stale run: skipping this would let a stale run mark a companion ready before its content was ever prepared.
					if (!PrepareTestCompanionContent(*Plugin, BlockingReason))
					{
						UE_LOGF(LogModularTest, Error, "%ls TestCompanion '%ls' content is not ready: %ls", *LogPrefix, *Result.UnresolvedName.ToString(), *BlockingReason);
						if (!bStaleRun)
						{
							RecordMountPhaseFailureReason(Result.UnresolvedName.ToString(), BlockingReason);
						}

						continue;
					}

					UE_LOGF(LogModularTest, Display, "%ls Successfully loaded TestCompanion '%ls' (as '%ls').", *LogPrefix, *Result.UnresolvedName.ToString(), *ResolvedName);

					if (!bStaleRun)
					{
						// A companion re-mounted in a later dependency batch this run must not stay classified by an earlier
						// batch's failure. Only this phase's own records though: a config-phase failure is about the
						// request's scope, which mounting does not refute.
						if (GMountRecordedFailureRefs.Contains(Result.UnresolvedName.ToString()))
						{
							RemoveCompanionFailureReason(Result.UnresolvedName.ToString());
						}

						// The config waterfall runs separately and a resolver need not answer both phases, so a companion
						// mounted here may carry a skip recorded when it was still undownloaded. It did run; drop it.
						RemoveCompanionSkipReason(Result.UnresolvedName.ToString());
					}

					LoadedTestCompanions.Add(Result.UnresolvedName, Handle);
				}

				// Log companions that no resolver could handle.
				for (const FModularTestUnresolvedPluginRef& Unresolved : RequestedNames)
				{
					const bool bWasResolved = PluginResults.ContainsByPredicate([&Unresolved](const FModularTestResolvedPluginResult& R) { return R.UnresolvedName == Unresolved; });
					if (bWasResolved)
					{
						continue;
					}

					// A companion a resolver intentionally skipped is expected, not an error; anything unrecorded is a real failure.
					FString SkipReason;
					if (FindCompanionSkipReason(Unresolved.ToString(), SkipReason))
					{
						UE_LOGF(LogModularTest, Display, "%ls Skipping TestCompanion '%ls': %ls.", *LogPrefix, *Unresolved.ToString(), *SkipReason);
						continue;
					}

					const FString Reason = TEXT("no resolver could resolve it - ensure the .uplugin exists and ExplicitlyLoaded is true");
					UE_LOGF(LogModularTest, Error, "%ls Failed to resolve TestCompanion '%ls': %ls.", *LogPrefix, *Unresolved.ToString(), *Reason);

					// This is a generic catch-all, not resolver-authored text - never let it clobber an earlier, more specific reason for the same ref.
					FString ExistingReason;
					if (!bStaleRun && !FindCompanionFailureReason(Unresolved.ToString(), ExistingReason))
					{
						RecordMountPhaseFailureReason(Unresolved.ToString(), Reason);
					}
				}

				if (LoadedTestCompanions.IsEmpty())
				{
					UE_LOGF(LogModularTest, Warning, "%ls No test companion plugins could be loaded.", *LogPrefix);
				}

				OnComplete(MoveTemp(LoadedTestCompanions));
			},
			MoveTemp(IsCancelled));
	}

	namespace Private
	{
		struct FUnmountTestCompanionsState
		{
			TArray<TTuple<TSharedRef<IModularTestResolver>, TArray<TSharedRef<IModularTestResolvedPluginHandle>>>> PluginsToUnloadPerResolver;
			TArray<FModularTestUnloadPluginResult> AllResults;
			TFunction<void(TArray<FModularTestUnloadPluginResult>)> OnComplete;
			TFunction<bool()> IsCancelled;
			FMTFProgressScope ProgressScope;
			int32 CurrentIndex = 0;
			int32 NumPending = 0;
		};

		void AdvanceUnmountTestCompanions(TSharedRef<FUnmountTestCompanionsState> State)
		{
			if (State->IsCancelled && State->IsCancelled())
			{
				State->ProgressScope.Complete(NSLOCTEXT("ModularTestFramework", "UnmountTestCompanions.Canceled", "Unloading Test Plugins: Canceled"), /*bSuccess*/ false);
				State->OnComplete(MoveTemp(State->AllResults));
				return;
			}

			if (State->CurrentIndex >= State->PluginsToUnloadPerResolver.Num())
			{
				State->ProgressScope.Complete(FText::Format(NSLOCTEXT("ModularTestFramework", "UnmountTestCompanions.Complete", "Unloading Test Plugins: {0} {0}|plural(one=module,other=modules) unloaded"), State->AllResults.Num()), /*bSuccess*/ true);
				State->OnComplete(MoveTemp(State->AllResults));
				return;
			}

			State->ProgressScope.SetProgressText(FText::Format(NSLOCTEXT("ModularTestFramework", "UnmountTestCompanions.PendingModules", "Unloading Test Plugins: {0} {0}|plural(one=module,other=modules) unloaded, {1} pending..."), State->AllResults.Num(), State->NumPending));

			const TTuple<TSharedRef<IModularTestResolver>, TArray<TSharedRef<IModularTestResolvedPluginHandle>>>& PluginsToUnloadForResolver = State->PluginsToUnloadPerResolver[State->CurrentIndex];

			PluginsToUnloadForResolver.Key->UnloadPlugins(PluginsToUnloadForResolver.Value,
				[State](TArray<FModularTestUnloadPluginResult> Results) mutable
				{
					// A resolver's claimed success is not yet trustworthy here - UnmountTestCompanions's own OnComplete
					// re-verifies IsMounted() before treating it as real; releasing content is deferred there too.
					State->AllResults.Append(MoveTemp(Results));
					State->NumPending -= State->PluginsToUnloadPerResolver[State->CurrentIndex].Value.Num();
					State->CurrentIndex++;
					AdvanceUnmountTestCompanions(State);
				});
		}
	} // namespace Private

	void UnmountTestCompanions(
		const TArray<TSharedRef<IModularTestResolvedPluginHandle>>& PluginsToUnload,
		TFunction<void(TArray<FString>, TArray<FModularTestUnloadPluginResult>)> OnComplete,
		TFunction<bool()> IsCancelled,
		const TCHAR* InLogContextPrefix)
	{
		if (PluginsToUnload.IsEmpty())
		{
			OnComplete({}, {});
			return;
		}

		// Batch the plugins to unload by their resolvers
		// Note: This isn't strictly needed as they'd ignore unsolicited inputs, but it saves passing data to a resolver that we know it cannot handle
		TMap<TSharedRef<IModularTestResolver>, TArray<TSharedRef<IModularTestResolvedPluginHandle>>> PluginsToUnloadPerResolver;
		TArray<FModularTestUnloadPluginResult> LocalResults;
		for (const TSharedRef<IModularTestResolvedPluginHandle>& PluginToUnload : PluginsToUnload)
		{
			if (TSharedPtr<IModularTestResolver> Resolver = PluginToUnload->GetResolver())
			{
				PluginsToUnloadPerResolver.FindOrAdd(Resolver.ToSharedRef()).Add(PluginToUnload);
			}
			else
			{
				UE_LOGF(LogModularTest, Error, "%ls Failed to unload TestCompanion '%ls' as its resolver has become invalid.", InLogContextPrefix, *PluginToUnload->GetResolvedName());
				LocalResults.Add({ PluginToUnload, MakeError(NSLOCTEXT("ModularTestFramework", "UnmountTestCompanions.Error.NullResolver", "The resolver has become invalid.")) });
			}
		}

		// Sort the resolvers by priority, so that we query the highest-priority resolvers first
		PluginsToUnloadPerResolver.KeySort([](const TSharedRef<IModularTestResolver>& One, const TSharedRef<IModularTestResolver>& Two) { return One->GetPriority() > Two->GetPriority(); });

		// Build the async processing state and start the process
		TSharedRef<Private::FUnmountTestCompanionsState> State = MakeShared<Private::FUnmountTestCompanionsState>();
		State->IsCancelled = MoveTemp(IsCancelled);

		State->PluginsToUnloadPerResolver.Reserve(PluginsToUnloadPerResolver.Num());
		for (TTuple<TSharedRef<IModularTestResolver>, TArray<TSharedRef<IModularTestResolvedPluginHandle>>> PluginsToUnloadPerResolverPair : PluginsToUnloadPerResolver)
		{
			State->NumPending += PluginsToUnloadPerResolverPair.Value.Num();
			State->PluginsToUnloadPerResolver.Emplace(MoveTemp(PluginsToUnloadPerResolverPair.Key), MoveTemp(PluginsToUnloadPerResolverPair.Value));
		}

		State->OnComplete =
			[RequestedPlugins = PluginsToUnload, LogPrefix = FString(InLogContextPrefix), LocalResults = MoveTemp(LocalResults), OnComplete = MoveTemp(OnComplete)](TArray<FModularTestUnloadPluginResult> UnloadResults) mutable
			{
				IPluginManager& PM = IPluginManager::Get();
				TArray<FString> UnloadedPluginNames;

				for (FModularTestUnloadPluginResult& Result : UnloadResults)
				{
					if (!Result.UnloadedNameOrError.HasValue())
					{
						UE_LOGF(LogModularTest, Error, "%ls Resolver returned an error while unloading plugin '%ls': %ls", *LogPrefix, *Result.Handle->GetResolvedName(), *Result.UnloadedNameOrError.GetError().ToString());
						continue;
					}

					const FString& UnloadedPluginName = Result.UnloadedNameOrError.GetValue();
					TSharedPtr<IPlugin> Plugin = PM.FindPlugin(UnloadedPluginName);

					if (Plugin && Plugin->IsMounted())
					{
						UE_LOGF(LogModularTest, Error, "%ls Resolver claimed unload success for '%ls' but plugin is still mounted.", *LogPrefix, *UnloadedPluginName);
						Result.UnloadedNameOrError = MakeError(NSLOCTEXT("ModularTestFramework", "UnmountTestCompanions.Error.StillMounted", "A resolver claimed it had unloaded this plugin, but it is still mounted."));
						continue;
					}

					// Verified above, not just claimed by the resolver, so its content is safe to unroot now.
					if (Plugin)
					{
						ReleaseTestCompanionContent(*Plugin);
					}

					UE_LOGF(LogModularTest, Display, "%ls Successfully unloaded TestCompanion '%ls'.", *LogPrefix, *UnloadedPluginName);
					UnloadedPluginNames.Add(UnloadedPluginName);
				}

				// Append any results from null resolvers
				UnloadResults.Append(MoveTemp(LocalResults));

				// Log companions that no resolver could handle
				for (const TSharedRef<IModularTestResolvedPluginHandle>& PluginHandle : RequestedPlugins)
				{
					const bool bWasResolved = UnloadResults.ContainsByPredicate([&PluginHandle](const FModularTestUnloadPluginResult& R) { return R.Handle == PluginHandle; });
					if (bWasResolved)
					{
						continue;
					}

					UE_LOGF(LogModularTest, Error, "%ls Failed to unload TestCompanion '%ls' as no resolver accepted it. A resolver is likely missing its UnloadPlugins override.", *LogPrefix, *PluginHandle->GetResolvedName());
					UnloadResults.Add({ PluginHandle, MakeError(NSLOCTEXT("ModularTestFramework", "UnmountTestCompanions.Error.NoResolverAccepted", "No resolver accepted this plugin. A resolver is likely missing its UnloadPlugins override.")) });
				}

				OnComplete(MoveTemp(UnloadedPluginNames), MoveTemp(UnloadResults));
			};

		// A stage started after its operation was canceled would otherwise open a fresh toast only to close it as a failure.
		if (!(State->IsCancelled && State->IsCancelled()))
		{
			State->ProgressScope = FMTFProgressScope::Acquire(NSLOCTEXT("ModularTestFramework", "UnmountTestCompanions.Title", "Unloading Test Plugins"));
		}

		Private::AdvanceUnmountTestCompanions(State);
	}
} // namespace UE::MTF
