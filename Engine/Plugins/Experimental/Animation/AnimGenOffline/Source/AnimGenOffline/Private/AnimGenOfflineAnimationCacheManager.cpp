// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineAnimationCacheManager.h"

#include "AnimGenOfflineEdMode.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineGenerationTiming.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "Animation/AnimSequence.h"
#include "CoreGlobals.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Editor/Transactor.h"
#include "EditorModeManager.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "ISequencer.h"
#include "Misc/ITransaction.h"
#include "Misc/ScopeExit.h"
#include "Misc/StringBuilder.h"
#include "Misc/TransactionObjectEvent.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "MovieSceneTrack.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/GarbageCollection.h"
#include "UObject/UObjectGlobals.h"

namespace UE::AnimGenOffline
{
	static TAutoConsoleVariable<bool> CVarAnimationGCEnabled(TEXT("AnimGenOffline.RetiredAnimationGC.Enabled"), true,
		TEXT("Collect retired generated animations at safe editor idle points."));
	static TAutoConsoleVariable<int32> CVarAnimationGCMaxCount(TEXT("AnimGenOffline.RetiredAnimationGC.MaxCount"), 8,
		TEXT("Retired animation count that requests idle GC. Zero disables this threshold."));
	static TAutoConsoleVariable<int32> CVarAnimationGCMaxMiB(TEXT("AnimGenOffline.RetiredAnimationGC.MaxMiB"), 64,
		TEXT("Estimated retired raw and compressed animation MiB that requests idle GC. Zero disables this threshold."));
	static TAutoConsoleVariable<float> CVarAnimationGCMaxAge(TEXT("AnimGenOffline.RetiredAnimationGC.MaxAgeSeconds"), 30.0f,
		TEXT("Age of the oldest retired animation that requests idle GC. Zero disables this threshold."));
	static TAutoConsoleVariable<float> CVarAnimationGCInterval(TEXT("AnimGenOffline.RetiredAnimationGC.MinIntervalSeconds"), 30.0f,
		TEXT("Minimum interval between plugin GC attempts, including attempts that cannot collect referenced animations."));
	static TAutoConsoleVariable<float> CVarAnimationGCIdle(TEXT("AnimGenOffline.RetiredAnimationGC.IdleSeconds"), 2.0f,
		TEXT("Minimum idle time since user input and animation retirement before plugin GC."));

	bool FAnimGenOfflineAnimationGCPolicy::ShouldCollect(int32 NumRetired, int64 RetiredBytes, double OldestAgeSeconds,
		double SinceCollectionSeconds, double IdleSeconds, bool bSafeToCollect) const
	{
		if (!bEnabled || !bSafeToCollect || NumRetired == 0 ||
			SinceCollectionSeconds < MinIntervalSeconds || IdleSeconds < MinIdleSeconds)
		{
			return false;
		}
		return (MaxRetiredCount > 0 && NumRetired >= MaxRetiredCount) ||
			(MaxRetiredBytes > 0 && RetiredBytes >= MaxRetiredBytes) ||
			(MaxAgeSeconds > 0.0 && OldestAgeSeconds >= MaxAgeSeconds);
	}

	FAnimGenOfflineAnimationCacheManager::FAnimGenOfflineAnimationCacheManager()
	{
		ObjectTransactedHandle = FCoreUObjectDelegates::OnObjectTransacted.AddRaw(
			this, &FAnimGenOfflineAnimationCacheManager::OnObjectTransacted);
		AnimationRetiredHandle = UAnimGenOfflineGeneratorSection::OnAnimationRetired().AddRaw(
			this, &FAnimGenOfflineAnimationCacheManager::OnAnimationRetired);
	}

	FAnimGenOfflineAnimationCacheManager::~FAnimGenOfflineAnimationCacheManager()
	{
		FCoreUObjectDelegates::OnObjectTransacted.Remove(ObjectTransactedHandle);
		UAnimGenOfflineGeneratorSection::OnAnimationRetired().Remove(AnimationRetiredHandle);
	}

	void FAnimGenOfflineAnimationCacheManager::RegisterSequencer(TWeakPtr<ISequencer> Sequencer)
	{
		Sequencers.AddUnique(Sequencer);
		if (const TSharedPtr<ISequencer> OpenSequencer = Sequencer.Pin())
		{
			TArray<UAnimGenOfflineGeneratorSection*> Sections;
			FAnimGenOfflineEditorHelpers::CollectAllGeneratorSections(*OpenSequencer, Sections);
			for (UAnimGenOfflineGeneratorSection* Section : Sections)
			{
				if (Section->GetFrameData().IsValid()
					? Section->GetAnimSequence() == nullptr || Section->GetBakedVariationIndex() != Section->GetActiveVariationIndex()
					: Section->GetAnimSequence() != nullptr)
				{
					PendingRestores.AddUnique(Section);
				}
			}
		}
	}

	void FAnimGenOfflineAnimationCacheManager::UnregisterSequencer(TWeakPtr<ISequencer> Sequencer)
	{
		Sequencers.Remove(Sequencer);
	}

	bool FAnimGenOfflineAnimationCacheManager::IsRestorePending(const UAnimGenOfflineGeneratorSection* Section) const
	{
		return PendingRestores.ContainsByPredicate([Section](const TWeakObjectPtr<UAnimGenOfflineGeneratorSection>& Pending)
			{
				return Pending.Get() == Section;
			});
	}

	int32 FAnimGenOfflineAnimationCacheManager::GetNumRetiredAnimations() const
	{
		return RetiredAnimations.Num();
	}

	// Whether a transaction that changed these section properties replaces the generated animation.
	static bool ChangesGeneratedAnimation(const TArray<FName>& Properties)
	{
		static const FName FrameDataName(TEXT("FrameData"));
		static const FName VariationsName(TEXT("Variations"));
		static const FName ActiveVariationIndexName(TEXT("ActiveVariationIndex"));
		return Properties.IsEmpty() || Properties.Contains(FrameDataName) ||
			Properties.Contains(VariationsName) || Properties.Contains(ActiveVariationIndexName);
	}

	void FAnimGenOfflineAnimationCacheManager::OnBeforeRedoUndo(const UTransBuffer& TransactionBuffer, const FTransactionContext& TransactionContext)
	{
		// Without an open Sequencer nothing arms a section or rebuilds its animation.
		if (Sequencers.IsEmpty())
		{
			return;
		}
		const FTransaction* Transaction = TransactionBuffer.GetTransaction(TransactionBuffer.FindTransactionIndex(TransactionContext.TransactionId));
		if (Transaction == nullptr)
		{
			return;
		}
		TArray<UAnimGenOfflineGeneratorSection*> SequencerSections;
		TArray<UAnimGenOfflineGeneratorSection*> TransactedSections;
		TransactedSections.Reserve(8);
		for (const TWeakPtr<ISequencer>& WeakSequencer : Sequencers)
		{
			const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
			if (!Sequencer.IsValid())
			{
				continue;
			}
			FAnimGenOfflineEditorHelpers::CollectAllGeneratorSections(*Sequencer, SequencerSections);
			for (UAnimGenOfflineGeneratorSection* Section : SequencerSections)
			{
				if (Section != nullptr && Transaction->ContainsObject(Section))
				{
					TransactedSections.AddUnique(Section);
				}
			}
		}
		if (TransactedSections.IsEmpty())
		{
			return;
		}
		const FTransactionDiff TransactionDiff = Transaction->GenerateDiff();
		TStringBuilder<256> SectionPath;
		for (UAnimGenOfflineGeneratorSection* Section : TransactedSections)
		{
			if (Section == nullptr)
			{
				continue;
			}
			SectionPath.Reset();
			Section->GetPathName(nullptr, SectionPath);
			const TSharedPtr<FTransactionObjectEvent>* SectionEvent = TransactionDiff.DiffMap.Find(FName(SectionPath.ToView()));
			if (SectionEvent != nullptr && SectionEvent->IsValid() && ChangesGeneratedAnimation((*SectionEvent)->GetChangedProperties()))
			{
				PendingRestores.AddUnique(Section);
			}
		}
	}

	void FAnimGenOfflineAnimationCacheManager::OnObjectTransacted(UObject* Object, const FTransactionObjectEvent& Event)
	{
		UAnimGenOfflineGeneratorSection* Section = Cast<UAnimGenOfflineGeneratorSection>(Object);
		if (Section == nullptr || Event.GetEventType() != ETransactionObjectEventType::UndoRedo)
		{
			return;
		}
		if (ChangesGeneratedAnimation(Event.GetChangedProperties()))
		{
			Section->SetBakedVariationIndex(INDEX_NONE);
			PendingRestores.AddUnique(Section);
		}
	}

	void FAnimGenOfflineAnimationCacheManager::OnAnimationRetired(UAnimSequence* Animation)
	{
		if (Animation == nullptr || RetiredAnimations.ContainsByPredicate([Animation](const FRetiredAnimation& Entry)
			{
				return Entry.Animation.Get() == Animation;
			}))
		{
			return;
		}
		LastRetiredSeconds = FPlatformTime::Seconds();
		RetiredAnimations.Add({Animation, FMath::Max<int64>(0, Animation->GetApproxRawSize()) +
			FMath::Max<int64>(0, Animation->GetApproxCompressedSize()), LastRetiredSeconds});
	}

	bool FAnimGenOfflineAnimationCacheManager::CanModifyCaches() const
	{
		return GEditor != nullptr && GEditor->PlayWorld == nullptr && !IsRunningCommandlet() &&
			!IsEngineExitRequested() && !GIsTransacting && GUndo == nullptr && !IsSavingPackage() &&
			!GEditor->IsTransactionActive() && !IsGarbageCollecting() && !IsAsyncLoading() &&
			(!FSlateApplication::IsInitialized() || (!FSlateApplication::Get().GetActiveModalWindow().IsValid() &&
				!FSlateApplication::Get().IsDragDropping()));
	}

	bool FAnimGenOfflineAnimationCacheManager::AreSequencersStopped() const
	{
		for (const TWeakPtr<ISequencer>& WeakSequencer : Sequencers)
		{
			if (const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin())
			{
				if (Sequencer->GetPlaybackStatus() != EMovieScenePlayerStatus::Stopped)
				{
					return false;
				}
			}
		}
		return true;
	}

	void FAnimGenOfflineAnimationCacheManager::Tick()
	{
		if (bTicking || !CanModifyCaches())
		{
			return;
		}
		TGuardValue<bool> TickGuard(bTicking, true);
		Sequencers.RemoveAll([](const TWeakPtr<ISequencer>& Sequencer)
			{
				return !Sequencer.IsValid();
			});
		PendingRestores.RemoveAll([](const TWeakObjectPtr<UAnimGenOfflineGeneratorSection>& Section)
			{
				return !Section.IsValid();
			});
		RestoreOneAnimation();
		CollectRetiredAnimations();
	}

	void FAnimGenOfflineAnimationCacheManager::RestoreOneAnimation()
	{
		for (int32 RestoreIndex = 0; RestoreIndex < PendingRestores.Num(); ++RestoreIndex)
		{
			UAnimGenOfflineGeneratorSection* Section = PendingRestores[RestoreIndex].Get();
			if (Section == nullptr)
			{
				continue;
			}
			UMovieSceneTrack* Track = Section->GetTypedOuter<UMovieSceneTrack>();
			if (Track == nullptr || !Track->HasSection(*Section))
			{
				PendingRestores.RemoveAtSwap(RestoreIndex);
				return;
			}
			for (const TWeakPtr<ISequencer>& WeakSequencer : Sequencers)
			{
				const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
				const UMovieSceneSequence* Sequence = Sequencer.IsValid() ? Sequencer->GetFocusedMovieSceneSequence() : nullptr;
				if (Sequence == nullptr || Sequence->GetMovieScene() != Section->GetTypedOuter<UMovieScene>() ||
					Sequencer->GetPlaybackStatus() != EMovieScenePlayerStatus::Stopped)
				{
					continue;
				}

				FAnimGenOfflineGenerationTiming Timing(TEXT("AnimGenOffline_RestoreAnimationCache"));
				FAnimGenOfflineGenerationManager* GenerationManager = FAnimGenOfflineModule::GetGenerationManager();
				if (GenerationManager != nullptr)
				{
					GenerationManager->CancelRequestsFor(Section);
					GenerationManager->PushAutoGenerateSuppression();
				}
				ON_SCOPE_EXIT
				{
					if (GenerationManager != nullptr)
					{
						GenerationManager->PopAutoGenerateSuppression();
					}
				};
				TGuardValue<ITransaction*> TransactionGuard(GUndo, nullptr);
				FAnimGenOfflineGeneratorEdMode* EdMode = static_cast<FAnimGenOfflineGeneratorEdMode*>(
					GLevelEditorModeTools().GetActiveMode(FAnimGenOfflineGeneratorEdMode::EM_AnimGenOfflineGenerator));
				if (EdMode != nullptr)
				{
					EdMode->DiscardAutoGenerateForSection(Section);
				}
				bool bSucceeded = true;
				if (!Section->GetFrameData().IsValid())
				{
					Section->ClearAnimSequence();
					Section->SetBakedVariationIndex(INDEX_NONE);
				}
				else
				{
					UAnimGenOfflinePoseGeneratorEditor* Editor =
						FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Section->GetPoseGenerator());
					USkeletalMesh* Mesh = Editor != nullptr ? Editor->ResolveGenerationMesh(*Sequencer) : nullptr;
					bSucceeded = Mesh != nullptr && Editor->ApplyFrameDataToAnimSequence(*Section, Mesh, *Sequencer, false);
				}
				if (!bSucceeded)
				{
					Section->SetBakedVariationIndex(INDEX_NONE);
					UE_LOGF(LogAnimGenOffline, Error, "Could not rebuild the animation cache after undo or redo for %ls.", *Section->GetPathName());
				}
				Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
				Sequencer->ForceEvaluate();
				PendingRestores.RemoveAtSwap(RestoreIndex);
				return;
			}
		}
	}

	void FAnimGenOfflineAnimationCacheManager::CollectRetiredAnimations()
	{
		RetiredAnimations.RemoveAll([](const FRetiredAnimation& Entry)
			{
				return Entry.Animation.GetEvenIfUnreachable() == nullptr;
			});
		if (RetiredAnimations.IsEmpty())
		{
			return;
		}
		FAnimGenOfflineAnimationGCPolicy Policy;
		Policy.bEnabled = CVarAnimationGCEnabled.GetValueOnGameThread();
		Policy.MaxRetiredCount = CVarAnimationGCMaxCount.GetValueOnGameThread();
		Policy.MaxRetiredBytes = static_cast<int64>(CVarAnimationGCMaxMiB.GetValueOnGameThread()) * 1024 * 1024;
		Policy.MaxAgeSeconds = CVarAnimationGCMaxAge.GetValueOnGameThread();
		Policy.MinIntervalSeconds = FMath::Max(0.0f, CVarAnimationGCInterval.GetValueOnGameThread());
		Policy.MinIdleSeconds = FMath::Max(0.0f, CVarAnimationGCIdle.GetValueOnGameThread());
		const double NowSeconds = FPlatformTime::Seconds();
		double OldestSeconds = NowSeconds;
		int64 EstimatedBytes = 0;
		for (const FRetiredAnimation& Entry : RetiredAnimations)
		{
			OldestSeconds = FMath::Min(OldestSeconds, Entry.RetiredSeconds);
			EstimatedBytes += Entry.EstimatedBytes;
		}
		double IdleSeconds = NowSeconds - LastRetiredSeconds;
		if (FSlateApplication::IsInitialized())
		{
			IdleSeconds = FMath::Min(IdleSeconds,
				FSlateApplication::Get().GetCurrentTime() - FSlateApplication::Get().GetLastUserInteractionTime());
		}
		// Without a manager nothing can be generating, so only the sequencers gate collection.
		const FAnimGenOfflineGenerationManager* GenerationManager = FAnimGenOfflineModule::GetGenerationManager();
		const bool bSafe = (GenerationManager == nullptr || !GenerationManager->IsBusy()) && AreSequencersStopped();
		if (!Policy.ShouldCollect(RetiredAnimations.Num(), EstimatedBytes, NowSeconds - OldestSeconds,
			NowSeconds - LastCollectionSeconds, IdleSeconds, bSafe))
		{
			return;
		}

		const int32 NumRetiredBefore = RetiredAnimations.Num();
		LastCollectionSeconds = NowSeconds;
		if (TryCollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, true))
		{
			RetiredAnimations.RemoveAll([](const FRetiredAnimation& Entry)
				{
					return Entry.Animation.GetEvenIfUnreachable() == nullptr;
				});
			UE_LOGF(LogAnimGenOffline, Log,
				"Retired animation idle GC: %d candidates, %d still referenced, %.2f MiB estimated animation data, %.1f ms.",
				NumRetiredBefore, RetiredAnimations.Num(), static_cast<double>(EstimatedBytes) / (1024.0 * 1024.0),
				(FPlatformTime::Seconds() - NowSeconds) * 1000.0);
		}
	}
}
