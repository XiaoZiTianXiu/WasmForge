// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Features/IModularFeatures.h"
#include "IModularTestResolver.h"
#include "Internationalization/Internationalization.h"
#include "MTFProgressNotification.h"
#include "Templates/Invoke.h"
#include "Templates/SharedPointer.h"

namespace UE::MTF::Private
{

// Matches the signature shared by IModularTestResolver::ResolvePluginTestConfigs and ResolvePlugins,
// letting callers pass e.g. &IModularTestResolver::ResolvePlugins directly instead of a hand-wrapped lambda.
template <typename HandleType>
using FModularTestResolverMethod = void (IModularTestResolver::*)(
	TConstArrayView<FModularTestUnresolvedPluginRef>,
	TFunction<void(TArray<TModularTestResolutionResult<HandleType>>)>,
	TFunction<bool()>,
	const TOptional<EModularTestResolutionPreference>&);

template <typename HandleType>
struct TResolverWaterfallState
{
	TArray<IModularTestResolver*> Resolvers;
	int32 CurrentIndex = 0;
	TArray<FModularTestUnresolvedPluginRef> PendingInputs;
	TArray<TModularTestResolutionResult<HandleType>> AllResults;
	TMap<FModularTestUnresolvedPluginRef, FText> DeferredErrors;
	FModularTestResolverMethod<HandleType> InvokeResolver = nullptr;
	TFunction<void(TArray<TModularTestResolutionResult<HandleType>>)> OnComplete;
	TFunction<bool()> IsCancelled;
	TOptional<EModularTestResolutionPreference> ResolutionPreference;
	FText StageText;
	FMTFProgressScope ProgressScope;
};

// Surfaces an input's deferred error as its terminal result once no resolver will get another chance to claim it.
template <typename HandleType>
void FlushDeferredErrors(TResolverWaterfallState<HandleType>& State)
{
	for (const FModularTestUnresolvedPluginRef& Input : State.PendingInputs)
	{
		if (const FText* Error = State.DeferredErrors.Find(Input))
		{
			State.AllResults.Add({ Input, MakeError(*Error) });
		}
	}
}

template <typename HandleType>
void AdvanceResolverWaterfall(TSharedRef<TResolverWaterfallState<HandleType>> State)
{
	if (State->IsCancelled && State->IsCancelled())
	{
		FlushDeferredErrors<HandleType>(*State);

		State->ProgressScope.Complete(FText::Format(NSLOCTEXT("ModularTestFramework", "ResolverWaterfall.Canceled", "{0}: Canceled"), State->StageText), /*bSuccess*/false);
		State->OnComplete(MoveTemp(State->AllResults));
		return;
	}

	if (State->CurrentIndex >= State->Resolvers.Num() || State->PendingInputs.IsEmpty())
	{
		FlushDeferredErrors<HandleType>(*State);

		State->ProgressScope.Complete(FText::Format(NSLOCTEXT("ModularTestFramework", "ResolverWaterfall.Complete", "{0}: {1} {1}|plural(one=module,other=modules) resolved"), State->StageText, State->AllResults.Num()), /*bSuccess*/true);
		State->OnComplete(MoveTemp(State->AllResults));
		return;
	}

	State->ProgressScope.SetProgressText(FText::Format(NSLOCTEXT("ModularTestFramework", "ResolverWaterfall.PendingModules", "{0}: {1} {1}|plural(one=module,other=modules) resolved, {2} pending..."), State->StageText, State->AllResults.Num(), State->PendingInputs.Num()));

	IModularTestResolver* Resolver = State->Resolvers[State->CurrentIndex];
	Invoke(State->InvokeResolver, Resolver, State->PendingInputs,
		[State](TArray<TModularTestResolutionResult<HandleType>> Results) mutable
		{
			for (TModularTestResolutionResult<HandleType>& Result : Results)
			{
				if (Result.bAllowFallback && Result.HandleOrError.HasError())
				{
					if (!State->DeferredErrors.Contains(Result.UnresolvedName))
					{
						State->DeferredErrors.Add(Result.UnresolvedName, Result.HandleOrError.GetError());
					}

					continue;
				}

				State->PendingInputs.RemoveSwap(Result.UnresolvedName);
				State->DeferredErrors.Remove(Result.UnresolvedName);
				State->AllResults.Add(MoveTemp(Result));
			}

			State->CurrentIndex++;
			AdvanceResolverWaterfall<HandleType>(State);
		},
		State->IsCancelled,
		State->ResolutionPreference);
}

// Call once at startup, before the first RunResolverWaterfall - RunResolverWaterfall itself does not wait.
MODULARTESTFRAMEWORK_API void WaitForResolversReady(TFunction<void()> OnReady, TFunction<bool()> IsCancelled = {});

template <typename HandleType>
void RunResolverWaterfall(
	const FText& WaterfallTitle,
	TArray<FModularTestUnresolvedPluginRef> PendingInputs,
	FModularTestResolverMethod<HandleType> InvokeResolver,
	TFunction<void(TArray<TModularTestResolutionResult<HandleType>>)> OnComplete,
	TFunction<bool()> IsCancelled = {},
	const TOptional<EModularTestResolutionPreference>& ResolutionPreference = {})
{
	TArray<IModularTestResolver*> Resolvers = IModularFeatures::Get().GetModularFeatureImplementations<IModularTestResolver>(IModularTestResolver::FeatureName);
	Resolvers.RemoveAll([](const IModularTestResolver* Resolver) { return !Resolver->IsEnabled(); });
	Resolvers.Sort([](const IModularTestResolver& A, const IModularTestResolver& B) { return A.GetPriority() > B.GetPriority(); });

	TSharedRef<TResolverWaterfallState<HandleType>> State = MakeShared<TResolverWaterfallState<HandleType>>();
	State->Resolvers = MoveTemp(Resolvers);
	State->PendingInputs = MoveTemp(PendingInputs);
	State->InvokeResolver = MoveTemp(InvokeResolver);
	State->OnComplete = MoveTemp(OnComplete);
	State->IsCancelled = MoveTemp(IsCancelled);
	State->ResolutionPreference = ResolutionPreference;

	// A stage started after its operation was canceled would otherwise open a fresh toast only to close it as a failure.
	if (!WaterfallTitle.IsEmpty() && !(State->IsCancelled && State->IsCancelled()))
	{
		State->StageText = WaterfallTitle;
		State->ProgressScope = FMTFProgressScope::Acquire(WaterfallTitle);
	}

	AdvanceResolverWaterfall<HandleType>(State);
}

inline void RunResolvePluginTestConfigsWaterfall(
	TArray<FModularTestUnresolvedPluginRef> PendingInputs,
	TFunction<void(TArray<TModularTestResolutionResult<IModularTestResolvedConfigHandle>>)> OnComplete,
	TFunction<bool()> IsCancelled = {},
	const TOptional<EModularTestResolutionPreference>& ResolutionPreference = {})
{
	RunResolverWaterfall<IModularTestResolvedConfigHandle>(
		NSLOCTEXT("ModularTestFramework", "DiscoverTestConfigs.Title", "Resolving Test Configs"),
		MoveTemp(PendingInputs),
		&IModularTestResolver::ResolvePluginTestConfigs,
		MoveTemp(OnComplete),
		MoveTemp(IsCancelled),
		ResolutionPreference);
}

inline void RunResolvePluginsWaterfall(
	TArray<FModularTestUnresolvedPluginRef> PendingInputs,
	TFunction<void(TArray<TModularTestResolutionResult<IModularTestResolvedPluginHandle>>)> OnComplete,
	TFunction<bool()> IsCancelled = {},
	const TOptional<EModularTestResolutionPreference>& ResolutionPreference = {})
{
	RunResolverWaterfall<IModularTestResolvedPluginHandle>(
		NSLOCTEXT("ModularTestFramework", "ResolvePlugins.Title", "Resolving Plugins"),
		MoveTemp(PendingInputs),
		&IModularTestResolver::ResolvePlugins,
		MoveTemp(OnComplete),
		MoveTemp(IsCancelled),
		ResolutionPreference);
}

} // namespace UE::MTF::Private
