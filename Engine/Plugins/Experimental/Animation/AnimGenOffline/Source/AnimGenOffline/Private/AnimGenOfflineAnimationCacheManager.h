// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class ISequencer;
class UAnimSequence;
class UAnimGenOfflineGeneratorSection;
class FTransactionObjectEvent;
class UTransBuffer;
struct FTransactionContext;

namespace UE::AnimGenOffline
{
	struct FAnimGenOfflineAnimationGCPolicy
	{
		bool bEnabled = true;
		int32 MaxRetiredCount = 8;
		int64 MaxRetiredBytes = 64 * 1024 * 1024;
		double MaxAgeSeconds = 30.0;
		double MinIntervalSeconds = 30.0;
		double MinIdleSeconds = 2.0;

		bool ShouldCollect(int32 NumRetired, int64 RetiredBytes, double OldestAgeSeconds,
			double SinceCollectionSeconds, double IdleSeconds, bool bSafeToCollect) const;
	};

	// Rebuilds derived animation caches after undo and collects retired caches only at safe idle points.
	class FAnimGenOfflineAnimationCacheManager
	{
	public:
		FAnimGenOfflineAnimationCacheManager();
		~FAnimGenOfflineAnimationCacheManager();

		void RegisterSequencer(TWeakPtr<ISequencer> Sequencer);
		void UnregisterSequencer(TWeakPtr<ISequencer> Sequencer);
		void Tick();
		bool IsRestorePending(const UAnimGenOfflineGeneratorSection* Section) const;

		// Call before an undo or redo is applied. Marks the sections whose generated animation it replaces as pending restore,
		// so the edit tracking of the editor keeps the outdated state that the transaction restores along with that animation.
		void OnBeforeRedoUndo(const UTransBuffer& TransactionBuffer, const FTransactionContext& TransactionContext);
		int32 GetNumRetiredAnimations() const;

	private:
		struct FRetiredAnimation
		{
			TWeakObjectPtr<UAnimSequence> Animation;
			int64 EstimatedBytes = 0;
			double RetiredSeconds = 0.0;
		};

		void OnObjectTransacted(UObject* Object, const FTransactionObjectEvent& Event);
		void OnAnimationRetired(UAnimSequence* Animation);
		void RestoreOneAnimation();
		void CollectRetiredAnimations();
		bool CanModifyCaches() const;
		bool AreSequencersStopped() const;

		TArray<TWeakPtr<ISequencer>> Sequencers;
		TArray<TWeakObjectPtr<UAnimGenOfflineGeneratorSection>> PendingRestores;
		TArray<FRetiredAnimation> RetiredAnimations;
		FDelegateHandle ObjectTransactedHandle;
		FDelegateHandle AnimationRetiredHandle;
		double LastCollectionSeconds = -1.e30;
		double LastRetiredSeconds = 0.0;
		bool bTicking = false;
	};
}
