// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimPoseSearchProvider.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "Chooser.h"
#include "CoreGlobals.h"
#include "Delegates/IDelegateInstance.h"
#include "Features/IModularFeatures.h"
#include "Modules/ModuleManager.h"
#include "PoseSearch/Chooser/PoseSearchChooserColumnMapping.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchLibrary.h"
#include "PoseSearch/PoseSearchSchema.h"
#include "PoseSearch/PoseSearchFeatureChannel_PermutationTime.h"
#include "RewindDebuggerRuntimeInterface/IRewindDebuggerRuntimeExtension.h"
#include "Animation/AttributeTypes.h"
#include "PoseSearch/PoseSearchHistoryAttribute.h"
#include "UObject/UObjectGlobals.h"

#if WITH_EDITOR
namespace UE::PoseSearch::Private
{
	PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
	// a force delete of the root asset (ObjectTools::ForceReplaceReferences) nulls the RootChooser of every table nested in it before destroying
	// them with it, notifying each of the redirect: the databases are still outered to the old root, and nothing of the tree is left to map
	static bool HasLostRootChooser(const UChooserTable* Chooser, const FPropertyChangedEvent& PropertyChangedEvent)
	{
		return PropertyChangedEvent.ChangeType == EPropertyChangeType::Redirected && !Chooser->RootChooser && Chooser->GetOuter()->IsA<UChooserTable>();
	}

	// every FPoseSearchColumn of a chooser tree holds a copy of the whole tree FMapping, that must be regenerated whenever any UChooserTable
	// of the tree changes. Subscribing once here, rather than once per column, keeps the column constructors and destructor (which can run on
	// loading worker threads) away from this non thread safe delegate, and covers undo / redo as well, since UObject::PostEditUndo calls PostEditChange
	static void OnObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& PropertyChangedEvent)
	{
		if (UChooserTable* Chooser = Cast<UChooserTable>(Object))
		{
			if (HasLostRootChooser(Chooser, PropertyChangedEvent))
			{
				return;
			}

			ensure(CheckConsistency(Chooser));
			FMapping::ApplyMappingToAllColumns(Chooser);
		}
	}

	// cook saves strip disabled rows and columns out of the live table in place, shifting the row indices the mapping is keyed on and
	// destroying any disabled FPoseSearchColumn the mapping points to, with no PostEditChange following
	static void OnDisabledDataRemoved(UChooserTable* Chooser)
	{
		// database index builds read the mapping on workers: the strip, and so this rewrite, must stay on the game thread, where the cooker has
		// already waited for the nested databases to finish indexing (UPoseSearchDatabase::IsCachedCookedPlatformDataLoaded) before PreSave
		ensure(IsInGameThread());
		ensure(CheckConsistency(Chooser));
		FMapping::ApplyMappingToAllColumns(Chooser);
	}
	PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS
} // namespace UE::PoseSearch::Private
#endif // WITH_EDITOR

class FRewindDebuggerPoseSearchRuntime : public IRewindDebuggerRuntimeExtension 
{
public:
	virtual void RecordingStarted() override
	{
		UE::Trace::ToggleChannel(TEXT("PoseSearch"), true);
	}
	
	virtual void RecordingStopped() override
	{
		UE::Trace::ToggleChannel(TEXT("PoseSearch"), false);
	}
};

class FPoseSearchModule final : public IModuleInterface, public UE::Anim::IPoseSearchProvider
{
public:
	
	// IModuleInterface
	virtual void StartupModule() override
	{
		IModularFeatures::Get().RegisterModularFeature(UE::Anim::IPoseSearchProvider::GetModularFeatureName(), this);
		IModularFeatures::Get().RegisterModularFeature(IRewindDebuggerRuntimeExtension::ModularFeatureName, &RewindDebuggerPoseSearchRuntime);

		UE::Anim::AttributeTypes::RegisterType<FPoseHistoryAnimationAttribute>();

#if WITH_EDITOR
		OnObjectPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddStatic(&UE::PoseSearch::Private::OnObjectPropertyChanged);
		OnDisabledDataRemovedHandle = UChooserTable::OnDisabledDataRemoved.AddStatic(&UE::PoseSearch::Private::OnDisabledDataRemoved);
#endif // WITH_EDITOR
	}

	virtual void ShutdownModule() override
	{
#if WITH_EDITOR
		UChooserTable::OnDisabledDataRemoved.Remove(OnDisabledDataRemovedHandle);
		OnDisabledDataRemovedHandle.Reset();
		FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(OnObjectPropertyChangedHandle);
		OnObjectPropertyChangedHandle.Reset();
#endif // WITH_EDITOR

		IModularFeatures::Get().UnregisterModularFeature(UE::Anim::IPoseSearchProvider::GetModularFeatureName(), this);
		IModularFeatures::Get().UnregisterModularFeature(IRewindDebuggerRuntimeExtension::ModularFeatureName, &RewindDebuggerPoseSearchRuntime);

		UE::Anim::AttributeTypes::UnregisterType<FPoseHistoryAnimationAttribute>();
	}

	// IPoseSearchProvider
	virtual UE::Anim::IPoseSearchProvider::FSearchResult Search(const FAnimationBaseContext& GraphContext, TArrayView<const UObject*> AssetsToSearch,
		const FSearchPlayingAsset& PlayingAsset, const FSearchFutureAsset& FutureAsset) const override
	{
		using namespace UE::PoseSearch;

		FPoseSearchContinuingProperties ContinuingProperties;
		ContinuingProperties.PlayingAsset = PlayingAsset.Asset;
		ContinuingProperties.PlayingAssetAccumulatedTime = PlayingAsset.AccumulatedTime;
		ContinuingProperties.bIsPlayingAssetMirrored = PlayingAsset.bMirrored;
		ContinuingProperties.PlayingAssetBlendParameters = PlayingAsset.BlendParameters;
		// @todo: ContinuingProperties.PlayingAssetDatabase = ???;

		FPoseSearchFutureProperties Future;
		Future.Animation = FutureAsset.Asset;
		Future.AnimationTime = FutureAsset.AccumulatedTime;
		Future.IntervalTime = FutureAsset.IntervalTime;

		const IPoseHistory* PoseHistory = nullptr;
		if (FPoseHistoryProvider* PoseHistoryProvider = GraphContext.GetMessage<FPoseHistoryProvider>())
		{
			PoseHistory = PoseHistoryProvider->GetPoseHistoryPtr();
		}

		UE::Anim::IPoseSearchProvider::FSearchResult ProviderResult;
		if (!PoseHistory)
		{
			UE_LOGF(LogPoseSearch, Error, "FPoseSearchModule::Search, missing IPoseHistory");
		}
		else
		{
			// @todo: Add event support
			const UObject* AnimContext = GraphContext.AnimInstanceProxy->GetAnimInstanceObject();
			const UE::PoseSearch::FSearchResult SearchResult = UPoseSearchLibrary::MotionMatch(MakeArrayView(&AnimContext, 1),
				MakeArrayView(&DefaultRole, 1), MakeArrayView(&PoseHistory, 1), AssetsToSearch, ContinuingProperties, Future, FPoseSearchEvent());

			if (const FSearchIndexAsset* SearchIndexAsset = SearchResult.GetSearchIndexAsset())
			{
				const UPoseSearchDatabase* Database = SearchResult.Database.Get();
				if (const FPoseSearchDatabaseAnimationAssetBase* DatabaseAnimationAssetBase = Database->GetDatabaseAnimationAsset(SearchIndexAsset->GetSourceAssetIdx()))
				{
					ProviderResult.SelectedAsset = DatabaseAnimationAssetBase->GetAnimationAsset();
					ProviderResult.Dissimilarity = SearchResult.PoseCost;
					ProviderResult.TimeOffsetSeconds = SearchResult.GetAssetTime();
					ProviderResult.bIsFromContinuingPlaying = SearchResult.bIsContinuingPoseSearch;
					ProviderResult.bMirrored = SearchIndexAsset->IsMirrored();
					ProviderResult.BlendParameters = SearchIndexAsset->GetBlendParameters();

					// figuring out the WantedPlayRate
					ProviderResult.WantedPlayRate = 1.f;
					if (Future.Animation && Future.IntervalTime > 0.f)
					{
						if (const UPoseSearchFeatureChannel_PermutationTime* PermutationTimeChannel = Database->Schema->FindFirstChannelOfType<UPoseSearchFeatureChannel_PermutationTime>())
						{
							const FSearchIndex& SearchIndex = Database->GetSearchIndex();
							if (!SearchIndex.IsValuesEmpty())
							{
								TConstArrayView<float> ResultData = Database->GetSearchIndex().GetPoseValues(SearchResult.PoseIdx);
								const float ActualIntervalTime = PermutationTimeChannel->GetPermutationTime(ResultData);
								ProviderResult.WantedPlayRate = ActualIntervalTime / Future.IntervalTime;
							}
						}
					}
				}
			}
		}
		return ProviderResult;
	}

private:
	FRewindDebuggerPoseSearchRuntime RewindDebuggerPoseSearchRuntime;

#if WITH_EDITOR
	FDelegateHandle OnObjectPropertyChangedHandle;
	FDelegateHandle OnDisabledDataRemovedHandle;
#endif // WITH_EDITOR
};

IMPLEMENT_MODULE(FPoseSearchModule, PoseSearch);