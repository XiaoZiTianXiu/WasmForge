// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineControlRigPoseImport.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineTargetPoseSampling.h"
#include "Curves/KeyHandle.h"
#include "Misc/FrameNumber.h"
#include "Misc/Guid.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/StrongObjectPtr.h"
#include "EditMode/ControlRigEditMode.h"
#include "AnimGenOfflineControlRigListener.generated.h"

class FAnimGenOfflineCancellationReentrancyTest;
class FAnimGenOfflineControlRigShutdownTest;
class FAnimGenOfflineManualCharacterLookupPerformanceTest;
class IKeyArea;
class ISequencer;
class UControlRig;
class UTransBuffer;
struct FTransactionContext;
enum class ETransactionStateEventType : uint8;
class UMovieSceneControlRigParameterSection;
class UMovieSceneControlRigParameterTrack;
struct FRigControlElement;
struct FRigControlModifiedContext;

class FScopedTransaction;

namespace UE::AnimGenOffline
{
	class FAnimGenOfflineControlRigPoseListener;
}

// Forwards the Control Rig edit mode's gizmo interaction delegates to the pose listener, which those
// delegates cannot bind to directly because they are dynamic and require a UObject.
UCLASS()
class UAnimGenOfflineControlRigInteraction : public UObject
{
	GENERATED_BODY()

public:
	// Owned by the listener, which clears this and unbinds the delegates in its destructor. Every callback
	// below must therefore treat a null listener as a dead interaction and do nothing.
	UE::AnimGenOffline::FAnimGenOfflineControlRigPoseListener* Listener = nullptr;

	UFUNCTION()
	void OnPreUpdated(FMultiControlRigElementSelection Selection, FControlRigInteractionTransformContext Context);

	UFUNCTION()
	void OnPostUpdated(FMultiControlRigElementSelection Selection, FControlRigInteractionTransformContext Context);

	UFUNCTION()
	void OnEnded(FMultiControlRigElementSelection Selection);
};

namespace UE::AnimGenOffline
{
	class FAnimGenOfflineGeneratorEdMode;

	// Listens to control edits on authoring Control Rigs that drive characters with target-pose generator
	// sections. A control edit keys the rig and selected target or effector channels at the playhead.
	class FAnimGenOfflineControlRigPoseListener final
	{
	public:
		explicit FAnimGenOfflineControlRigPoseListener(FAnimGenOfflineGeneratorEdMode& InOwnerMode);
		~FAnimGenOfflineControlRigPoseListener();

		// Rescan the sequencer and diff the subscriptions: subscribe authoring rigs that drive a character
		// with a target-pose generator section, drop rigs that no longer qualify. Safe to call often, and
		// covers rig re-instancing and recompiles because stale rigs fall out of the subscribed set.
		void RefreshSubscriptions(TWeakPtr<ISequencer> InSequencer);

		// Drop every subscription bound for the given sequencer, or all of them when it is null.
		void RemoveSubscriptions(const ISequencer* InSequencer);

		// Diffs the subscribed rigs' track sections against their last observed keys. Rig keys created outside the
		// control-modified path author a paired target-pose key, frames whose rig keys all moved relocate theirs.
		void AuthorTargetPoseKeysForNewControlRigKeys(TWeakPtr<ISequencer> InSequencer);

		// Captures the rig channel values at every target-pose frame, so the next neighbor stamp keys the poses those
		// frames showed before the edit. Call per tick while no transaction is open, it only reruns on changes.
		void RefreshPreEditChannelValues();

		// Applies the rig key moves onto target keyed frames that were held back while their drag was in flight: the
		// target keys following the rig keys overwrite the ones on the destination frame. No-op while a transaction is
		// open. Runs from the edit mode tick and from the first diff pass after the drag ends.
		void ResolvePendingKeyMoveOverwrites();

		void UpdateGeneratedPoses();
		void OnGeneratedPosePreUpdated(const FMultiControlRigElementSelection& Selection);
		void OnGeneratedPosePostUpdated(const FMultiControlRigElementSelection& Selection);
		void OnGeneratedPoseInteractionEnded();

	private:
		friend class ::FAnimGenOfflineCancellationReentrancyTest;
		friend class ::FAnimGenOfflineControlRigShutdownTest;
		friend class ::FAnimGenOfflineManualCharacterLookupPerformanceTest;

		void RefreshTransactionBuffer();

		void OnTransactionStateChanged(const FTransactionContext& TransactionContext, ETransactionStateEventType TransactionState);

		void OnControlModified(UControlRig* ControlRig, FRigControlElement* ControlElement, const FRigControlModifiedContext& Context);

		// Keys of one rig-track section, tick by stable key handle across its animatable control channels,
		// plus the section signature they were read at so unchanged sections skip the enumeration.
		struct FSectionKeySnapshot
		{
			FGuid Signature;

			// Keys of every channel of the section when the snapshot was read, so a later edit can prove no key appeared since.
			int32 NumSectionKeys = 0;
			TMap<FKeyHandle, int32> KeysByHandle;
			TSet<FKeyHandle> DeferredKeyHandles;
		};

		struct FSubscribedRig
		{
			TWeakObjectPtr<UControlRig> ControlRig;
			TWeakObjectPtr<UMovieSceneControlRigParameterTrack> AvailableTrack;
			TWeakObjectPtr<UMovieSceneControlRigParameterTrack> SubscribedTrack;
			TWeakPtr<ISequencer> Sequencer;

			// Binding of the character the rig drives, used to find its generator sections on a control edit.
			FGuid CharacterBinding;

			FDelegateHandle ControlModifiedHandle;
			FDelegateHandle TimeChangedHandle;
			FDelegateHandle PreSaveHandle;
			TOptional<FFrameTime> PreviewTime;
			FGuid PreviewSignature;
			uint64 PreviewModeSerial = 0;
			bool bGeneratedPoseEditFailed = false;
			bool bPendingCancellation = false;
			TArray<FTransform> PreviewPose;
			FControlRigPoseImportState PreviewImportState;

			// Rig key moves onto a frame with target keys, reported while a transaction was open. The target keys follow
			// once it closes, so a drag passing over an occupied frame never overwrites anything there.
			TArray<FAnimGenOfflineKeyMove> PendingOverwriteMoves;

			// Last observed keys of the rig track's sections. Sections existing at subscription time are
			// primed record-only, so opening a sequence never authors late; later sections author all keys.
			TMap<FObjectKey, FSectionKeySnapshot> SectionKeySnapshots;

			// Channel values at the target-pose frames from before the edit in progress (RefreshPreEditChannelValues).
			// The signatures of the generator sections the frames were read from gate the frame rescan.
			FControlRigChannelValues PreEditChannelValues;
			TArray<FGuid> PreEditTickSourceSignatures;
			TArray<FFrameNumber> PreEditTicks;

			// Neighbor stamps keyed during the transaction StampedTransactionId. A drag keeps one transaction open, so its
			// later mouse moves skip a stamp whose section, grid frame and neighbor frames are all unchanged.
			struct FNeighborStamp
			{
				TWeakObjectPtr<const UAnimGenOfflineGeneratorSection> Section;
				FFrameNumber PlayheadGridTick;
				TArray<FFrameNumber> NeighborTicks;
			};
			FGuid StampedTransactionId;
			TArray<FNeighborStamp> NeighborStamps;
		};

		// Key count, range and signature of one rig section before a control edit keys it. When the keying only rewrote
		// existing keys, the section's key snapshot is still exact and only takes the new signature.
		struct FRigSectionKeyState
		{
			TWeakObjectPtr<UMovieSceneControlRigParameterSection> Section;
			int32 NumKeys = 0;
			TRange<FFrameNumber> Range;
			FGuid Signature;
		};

		// Records FRigSectionKeyState for every section on the entry rig's tracks.
		void CaptureRigSectionKeyStates(ISequencer& Sequencer, const FSubscribedRig& Entry, TArray<FRigSectionKeyState>& OutStates);

		// Brings the entry's key snapshots up to date after a control edit keyed its rig. Sections whose key count and range
		// match PreEditStates and whose snapshot was current take the new signature, the rest are read again record only.
		void RefreshSnapshotsAfterControlEdit(ISequencer& Sequencer, FSubscribedRig& Entry, TConstArrayView<FRigSectionKeyState> PreEditStates);

		// Diff one rig section's animatable control keys against the entry's snapshot and refresh it. Null outputs only
		// refresh. Deferred handles retain their current ticks until finalization, while known handles still report moves.
		static void DiffControlRigSectionKeys(UMovieSceneControlRigParameterSection& RigSection,
		                                      TMap<FObjectKey, FSectionKeySnapshot>& SectionKeySnapshots,
		                                      TArray<FRigControlElement*>& RigControlsScratch,
		                                      TArray<FFrameNumber>& KeyTimesScratch,
		                                      TArray<FKeyHandle>& KeyHandlesScratch,
		                                      TArray<FFrameNumber>* OutNewKeyTicks,
		                                      TArray<FAnimGenOfflineKeyMove>* OutMovedKeys,
		                                      bool bDeferNewKeys = false,
		                                      bool bPreserveDeferredKeys = false);

		// Number of keys across every channel of the section.
		static int32 CountSectionKeys(UMovieSceneControlRigParameterSection& RigSection);

		bool IsEditing(const FSubscribedRig& Entry, ISequencer& Sequencer) const;
		void RefreshCanceledSnapshots();

		// Record-only snapshots of every section on the entry rig's tracks, taken when the rig is subscribed.
		void SnapshotRigSections(ISequencer& Sequencer, FSubscribedRig& Entry, bool bPreserveDeferredKeys = false);

		// Removes rig and Sequencer delegates, drops the edit mode registration, and finishes any
		// generated-pose edit, refreshing evaluation.
		void UnsubscribeRig(const FSubscribedRig& Entry) const;

		// The active Control Rig edit mode, or null during shutdown or when it is not the active level editor mode.
		static FControlRigEditMode* GetControlRigEditMode();

		// The EdMode that owns this listener. Supplies the sampling re-entrancy guard and receives the
		// dirty notification that refreshes the target-pose preview after a key is added or flagged.
		FAnimGenOfflineGeneratorEdMode& OwnerMode;

		TArray<FSubscribedRig> SubscribedRigs;
		TStrongObjectPtr<UAnimGenOfflineControlRigInteraction> Interaction;
		TUniquePtr<FScopedTransaction> GeneratedPoseTransaction;
		bool bUpdatingGeneratedPoses = false;
		TWeakObjectPtr<UTransBuffer> TransactionBuffer;
		FDelegateHandle TransactionStateChangedHandle;
		bool bFinalizingTransaction = false;

		// Scratch owned by the per-tick RefreshPreEditChannelValues alone, kept so it never reallocates.
		TArray<UAnimGenOfflineGeneratorSection*> PreEditGeneratorSectionsScratch;
		TArray<UMovieSceneControlRigParameterTrack*> ControlRigTracksScratch;
		TArray<FGuid> TickSourceSignaturesScratch;
		TArray<FFrameNumber> SectionTicksScratch;

		// Scratch owned by UpdateGeneratedPoses, which holds its iteration across a rig and mesh evaluation
		// and so must never share a buffer with another pass.
		TArray<UAnimGenOfflineGeneratorSection*> PreviewGeneratorSectionsScratch;

		// Scratch owned by OnControlModified, which layered rigs broadcast once per mouse move during a drag.
		TArray<const IKeyArea*> SelectedKeyAreasScratch;
		TArray<UAnimGenOfflineGeneratorSection*> ControlEditGeneratorSectionsScratch;
		TArray<FAnimGenOfflinePoseTargetChannel> ControlEditTargetChannelsScratch;
		TArray<FFrameNumber> NeighborStampTicksScratch;
		TArray<FRigSectionKeyState> ControlEditSectionStatesScratch;

		// Scratch owned by SnapshotRigSections, which every key authoring pass calls to absorb its own keys.
		TArray<UMovieSceneControlRigParameterTrack*> SnapshotControlRigTracksScratch;
		TArray<FRigControlElement*> SnapshotRigControlsScratch;
		TArray<FFrameNumber> SnapshotKeyTimesScratch;
		TArray<FKeyHandle> SnapshotKeyHandlesScratch;

		// Guards the rig-key diff against the sequencer notifications its own key authoring fires back
		// synchronously, so one pass cannot re-enter itself or have its subscriptions rebuilt underneath it.
		bool bAuthoringTargetPoseKeys = false;
	};
} // namespace UE::AnimGenOffline
