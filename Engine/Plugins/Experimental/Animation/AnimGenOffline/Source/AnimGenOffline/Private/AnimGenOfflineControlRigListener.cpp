// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineControlRigListener.h"
#include "AnimGenOfflineEdMode.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "AnimGenOfflineTargetPoseSampling.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "ControlRig.h"
#include "CoreGlobals.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "EditorModes.h"
#include "Editor/TransBuffer.h"
#include "Editor/Transactor.h"
#include "Misc/ScopeExit.h"
#include "IKeyArea.h"
#include "ISequencer.h"
#include "IControlRigObjectBinding.h"
#include "MovieSceneSection.h"
#include "Rigs/RigHierarchy.h"
#include "ScopedTransaction.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Templates/UnrealTemplate.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineControlRigListener"

void UAnimGenOfflineControlRigInteraction::OnPreUpdated(FMultiControlRigElementSelection Selection,
	FControlRigInteractionTransformContext Context)
{
	if (Listener && Context.CanTransform())
	{
		Listener->OnGeneratedPosePreUpdated(Selection);
	}
}

void UAnimGenOfflineControlRigInteraction::OnPostUpdated(FMultiControlRigElementSelection Selection,
	FControlRigInteractionTransformContext Context)
{
	if (Listener && Context.CanTransform())
	{
		Listener->OnGeneratedPosePostUpdated(Selection);
	}
}

void UAnimGenOfflineControlRigInteraction::OnEnded(FMultiControlRigElementSelection Selection)
{
	if (Listener)
	{
		Listener->OnGeneratedPoseInteractionEnded();
	}
}

namespace UE::AnimGenOffline
{
	FAnimGenOfflineControlRigPoseListener::FAnimGenOfflineControlRigPoseListener(FAnimGenOfflineGeneratorEdMode& InOwnerMode)
		: OwnerMode(InOwnerMode)
		, Interaction(NewObject<UAnimGenOfflineControlRigInteraction>())
	{
		Interaction->Listener = this;
		RefreshTransactionBuffer();
	}

	FAnimGenOfflineControlRigPoseListener::~FAnimGenOfflineControlRigPoseListener()
	{
		if (UTransBuffer* TransBuffer = TransactionBuffer.Get())
		{
			TransBuffer->OnTransactionStateChanged().Remove(TransactionStateChangedHandle);
		}
		if (FControlRigEditMode* EditMode = GetControlRigEditMode())
		{
			EditMode->OnGizmoInteractionPreUpdated().RemoveDynamic(Interaction.Get(), &UAnimGenOfflineControlRigInteraction::OnPreUpdated);
			EditMode->OnGizmoInteractionPostUpdated().RemoveDynamic(Interaction.Get(), &UAnimGenOfflineControlRigInteraction::OnPostUpdated);
			EditMode->OnGizmoInteractionEnded().RemoveDynamic(Interaction.Get(), &UAnimGenOfflineControlRigInteraction::OnEnded);
		}
		Interaction->Listener = nullptr;
		bUpdatingGeneratedPoses = true;
		GeneratedPoseTransaction.Reset();
		RemoveSubscriptions(nullptr);
	}

	void FAnimGenOfflineControlRigPoseListener::RefreshTransactionBuffer()
	{
		UTransBuffer* CurrentBuffer = GEditor ? Cast<UTransBuffer>(GEditor->Trans) : nullptr;
		if (TransactionBuffer.Get() == CurrentBuffer)
		{
			return;
		}
		if (UTransBuffer* PreviousBuffer = TransactionBuffer.Get())
		{
			PreviousBuffer->OnTransactionStateChanged().Remove(TransactionStateChangedHandle);
		}
		TransactionBuffer = CurrentBuffer;
		TransactionStateChangedHandle.Reset();
		if (CurrentBuffer)
		{
			TransactionStateChangedHandle = CurrentBuffer->OnTransactionStateChanged().AddRaw(
				this, &FAnimGenOfflineControlRigPoseListener::OnTransactionStateChanged);
		}
	}

	void FAnimGenOfflineControlRigPoseListener::OnTransactionStateChanged(
		const FTransactionContext& TransactionContext, ETransactionStateEventType TransactionState)
	{
		if (!GEditor || TransactionBuffer.Get() != GEditor->Trans)
		{
			return;
		}
		if (TransactionState == ETransactionStateEventType::TransactionCanceled)
		{
			if (GUndo == nullptr || GUndo->GetContext().TransactionId != TransactionContext.TransactionId)
			{
				return;
			}
			for (FSubscribedRig& Entry : SubscribedRigs)
			{
				const UControlRig* Rig = Entry.ControlRig.Get();
				const UMovieSceneControlRigParameterTrack* Track = Entry.SubscribedTrack.Get();
				bool bAffected = (Rig && GUndo->ContainsObject(Rig)) || (Track && GUndo->ContainsObject(Track));
				for (const TPair<FObjectKey, FSectionKeySnapshot>& Snapshot : Entry.SectionKeySnapshots)
				{
					const UObject* Section = Snapshot.Key.ResolveObjectPtr();
					if (Section && GUndo->ContainsObject(Section))
					{
						bAffected = true;
						break;
					}
				}
				Entry.bPendingCancellation |= bAffected;
			}
			if (!bAuthoringTargetPoseKeys)
			{
				RefreshCanceledSnapshots();
			}
			return;
		}
		if (bAuthoringTargetPoseKeys)
		{
			return;
		}
		if (TransactionState != ETransactionStateEventType::PreTransactionFinalized)
		{
			return;
		}

		// A drag holds its target pose captures back while its transaction is open. Capture the final pose now, so it
		// lands in the same transaction as the rig keys it was taken from.
		OwnerMode.FlushDeferredTargetPoses();

		TArray<TWeakPtr<ISequencer>, TInlineAllocator<4>> Sequencers;
		for (const FSubscribedRig& Entry : SubscribedRigs)
		{
			Sequencers.AddUnique(Entry.Sequencer);
		}
		TGuardValue<bool> FinalizingGuard(bFinalizingTransaction, true);
		for (const TWeakPtr<ISequencer>& Sequencer : Sequencers)
		{
			AuthorTargetPoseKeysForNewControlRigKeys(Sequencer);
		}
	}

	void FAnimGenOfflineControlRigPoseListener::RefreshCanceledSnapshots()
	{
		if (bAuthoringTargetPoseKeys)
		{
			return;
		}
		for (FSubscribedRig& Entry : SubscribedRigs)
		{
			if (!Entry.bPendingCancellation)
			{
				continue;
			}
			const TSharedPtr<ISequencer> Sequencer = Entry.Sequencer.Pin();
			if (!Sequencer || !Sequencer->IsAllowedToChange())
			{
				continue;
			}
			SnapshotRigSections(*Sequencer, Entry);
			Entry.PendingOverwriteMoves.Reset();
			Entry.bPendingCancellation = false;
		}
	}

	FControlRigEditMode* FAnimGenOfflineControlRigPoseListener::GetControlRigEditMode()
	{
		if (IsEngineExitRequested() || GExitPurge)
		{
			return nullptr;
		}
		return static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
	}

	void FAnimGenOfflineControlRigPoseListener::UnsubscribeRig(const FSubscribedRig& Entry) const
	{
		if (const TSharedPtr<ISequencer> Sequencer = Entry.Sequencer.Pin())
		{
			Sequencer->OnGlobalTimeChanged().Remove(Entry.TimeChangedHandle);
			Sequencer->OnPreSave().Remove(Entry.PreSaveHandle);
			FAnimGenOfflineControlRigAuthoring::FinishGeneratedPoseEdit(*Sequencer, Entry.CharacterBinding);
		}
		if (UControlRig* ControlRig = Entry.ControlRig.Get())
		{
			ControlRig->ControlModified().Remove(Entry.ControlModifiedHandle);

			// The rig no longer qualifies, so drop the edit mode registration UpdateGeneratedPoses added
			// or its control shapes keep drawing for a rig nothing previews anymore.
			if (FControlRigEditMode* EditMode = GetControlRigEditMode())
			{
				EditMode->RemoveControlRig(ControlRig);
			}
		}
	}

	void FAnimGenOfflineControlRigPoseListener::RefreshSubscriptions(TWeakPtr<ISequencer> InSequencer)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_RefreshSubscriptions);
		const TSharedPtr<ISequencer> SequencerPtr = InSequencer.Pin();

		// Subscribing drops and adds entries, so it must never run while a key authoring pass holds a
		// pointer or an iterator into the subscription array.
		if (bUpdatingGeneratedPoses || bAuthoringTargetPoseKeys || !SequencerPtr)
		{
			return;
		}
		TGuardValue<bool> UpdatingGuard(bUpdatingGeneratedPoses, true);

		// Gather the pose authoring rigs that should be subscribed for this sequencer, one entry per rig with the
		// binding of the character it drives.
		struct FDesiredRig
		{
			UControlRig* ControlRig = nullptr;
			UMovieSceneControlRigParameterTrack* AvailableTrack = nullptr;
			UMovieSceneControlRigParameterTrack* SubscribedTrack = nullptr;
			FGuid CharacterBinding;
		};
		TArray<FDesiredRig> DesiredRigs;

		TArray<UAnimGenOfflineGeneratorSection*> GeneratorSections;
		FAnimGenOfflineEditorHelpers::CollectAllGeneratorSections(*SequencerPtr, GeneratorSections);

		TArray<UMovieSceneControlRigParameterTrack*> ControlRigTracks;
		for (const UAnimGenOfflineGeneratorSection* Section : GeneratorSections)
		{
			const UAnimGenOfflinePoseGenerator* PoseGenerator = Section ? Section->GetPoseGenerator() : nullptr;
			if (!PoseGenerator || !PoseGenerator->GetSupportsTargetPoses())
			{
				continue;
			}

			if (Section == nullptr)
			{
				continue;
			}
			const FGuid CharacterBinding = Section->GetBindingGuid();
			UMovieSceneControlRigParameterTrack* AvailableTrack = FAnimGenOfflineControlRigAuthoring::FindAvailableTrack(*SequencerPtr, CharacterBinding);
			FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(*SequencerPtr, CharacterBinding, ControlRigTracks);
			for (UMovieSceneControlRigParameterTrack* ControlRigTrack : ControlRigTracks)
			{
				if (ControlRigTrack == nullptr || !FAnimGenOfflineControlRigAuthoring::IsPoseTrack(ControlRigTrack))
				{
					continue;
				}

				UControlRig* ControlRig = ControlRigTrack->GetControlRig();
				if (ControlRig == nullptr)
				{
					continue;
				}

				if (FAnimGenOfflineControlRigAuthoring::IsManagedTrack(ControlRigTrack) &&
					!FAnimGenOfflineControlRigAuthoring::IsChangingEvaluation())
				{
					if (AvailableTrack && !AvailableTrack->IsEvalDisabled() &&
						!FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*SequencerPtr, CharacterBinding))
					{
						ControlRig->SetControlsVisible(!ControlRigTrack->IsLocalEvalDisabled());
					}
					else if (ControlRigTrack->IsLocalEvalDisabled() || !GetDefault<UAnimGenOfflineEditorSettings>()->IsPosingAllowedInViewMode())
					{
						ControlRig->SetControlsVisible(false);
					}
				}
				const bool bAlreadyDesired = DesiredRigs.ContainsByPredicate(
					[ControlRig](const FDesiredRig& Desired)
						{
							return Desired.ControlRig == ControlRig;
						});
				if (!bAlreadyDesired)
				{
					DesiredRigs.Add(FDesiredRig{ControlRig, AvailableTrack, ControlRigTrack, CharacterBinding});
				}
			}
		}

		TMap<TWeakObjectPtr<UMovieSceneControlRigParameterTrack>, FSubscribedRig> ReplacedRigs;
		// Drop subscriptions of this sequencer that are stale or no longer desired.
		const ISequencer* RawSequencer = SequencerPtr.Get();
		for (int32 EntryIndex = SubscribedRigs.Num() - 1; EntryIndex >= 0; --EntryIndex)
		{
			const FSubscribedRig& Entry = SubscribedRigs[EntryIndex];
			const TSharedPtr<ISequencer> EntrySequencer = Entry.Sequencer.Pin();
			if (EntrySequencer && EntrySequencer.Get() != RawSequencer)
			{
				continue;
			}

			UControlRig* EntryRig = Entry.ControlRig.Get();
			const bool bStillDesired = EntrySequencer && EntryRig && DesiredRigs.ContainsByPredicate(
				[EntryRig](const FDesiredRig& Desired)
					{
						return Desired.ControlRig == EntryRig;
					});
			if (!bStillDesired)
			{
				const bool bReplacingRig = EntrySequencer && Entry.SubscribedTrack.IsValid() && DesiredRigs.ContainsByPredicate(
					[&Entry](const FDesiredRig& Desired)
					{
						return Entry.SubscribedTrack == Desired.SubscribedTrack;
					});
				UnsubscribeRig(Entry);
				if (bReplacingRig)
				{
					ReplacedRigs.Add(Entry.SubscribedTrack, MoveTemp(SubscribedRigs[EntryIndex]));
				}
				SubscribedRigs.RemoveAt(EntryIndex);
			}
		}

		// Subscribe the new rigs.
		for (const FDesiredRig& Desired : DesiredRigs)
		{
			UControlRig* DesiredRig = Desired.ControlRig;
			if (DesiredRig == nullptr)
			{
				continue;
			}
			FSubscribedRig* ExistingEntry = SubscribedRigs.FindByPredicate(
				[DesiredRig](const FSubscribedRig& Entry)
					{
						return Entry.ControlRig.Get() == DesiredRig;
					});
			if (ExistingEntry)
			{
				ExistingEntry->AvailableTrack = Desired.AvailableTrack;
				continue;
			}

			FSubscribedRig NewEntry;
			const bool bRestoredSnapshots = ReplacedRigs.RemoveAndCopyValue(Desired.SubscribedTrack, NewEntry);
			NewEntry.ControlRig = DesiredRig;
			NewEntry.AvailableTrack = Desired.AvailableTrack;
			NewEntry.SubscribedTrack = Desired.SubscribedTrack;
			NewEntry.Sequencer = InSequencer;
			NewEntry.CharacterBinding = Desired.CharacterBinding;
			NewEntry.ControlModifiedHandle = DesiredRig->ControlModified().AddRaw(this,
				&FAnimGenOfflineControlRigPoseListener::OnControlModified);
			NewEntry.TimeChangedHandle = SequencerPtr->OnGlobalTimeChanged().AddLambda([this, InSequencer, Binding = Desired.CharacterBinding]()
			{
				if (const TSharedPtr<ISequencer> Sequencer = InSequencer.Pin())
				{
					if (!bUpdatingGeneratedPoses && !FAnimGenOfflineControlRigAuthoring::IsChangingEvaluation())
					{
						for (FSubscribedRig& Entry : SubscribedRigs)
						{
							if (Entry.CharacterBinding == Binding && Entry.Sequencer == InSequencer)
							{
								Entry.PreviewTime.Reset();
							}
						}
					}
					FAnimGenOfflineControlRigAuthoring::UpdateGeneratedPoseEdit(*Sequencer, Binding);
				}
			});
			NewEntry.PreSaveHandle = SequencerPtr->OnPreSave().AddLambda([Binding = Desired.CharacterBinding](ISequencer& Sequencer)
			{
				FAnimGenOfflineControlRigAuthoring::FinishGeneratedPoseEdit(Sequencer, Binding);
			});
			SubscribedRigs.Add(MoveTemp(NewEntry));

			// Prime newly subscribed tracks with current keys so opening a sequence never authors targets late.
			// A replacement rig retains snapshots and pending moves from the same track.
			if (!bRestoredSnapshots)
			{
				SnapshotRigSections(*SequencerPtr, SubscribedRigs.Last());
			}
		}
	}

	bool FAnimGenOfflineControlRigPoseListener::IsEditing(const FSubscribedRig& Entry, ISequencer& Sequencer) const
	{
		const UMovieSceneControlRigParameterTrack* Track = Entry.AvailableTrack.Get();
		return Track && !Track->IsEvalDisabled() && !FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(Sequencer, Entry.CharacterBinding);
	}

	void FAnimGenOfflineControlRigPoseListener::UpdateGeneratedPoses()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_UpdateGeneratedPoses);
		if (IsEngineExitRequested() || GExitPurge)
		{
			return;
		}
		if (bUpdatingGeneratedPoses || GIsTransacting || FAnimGenOfflineControlRigAuthoring::IsChangingEvaluation() ||
			OwnerMode.IsSamplingTargetPose() || OwnerMode.IsApplyingPoseSnap())
		{
			return;
		}
		TGuardValue<bool> UpdatingGuard(bUpdatingGeneratedPoses, true);
		FControlRigEditMode* EditMode = GetControlRigEditMode();
		for (FSubscribedRig& Entry : SubscribedRigs)
		{
			const TSharedPtr<ISequencer> Sequencer = Entry.Sequencer.Pin();
			UControlRig* Rig = Entry.ControlRig.Get();
			if (!Sequencer || !Rig)
			{
				continue;
			}
			FAnimGenOfflineControlRigAuthoring::UpdateGeneratedPoseEdit(*Sequencer, Entry.CharacterBinding);
			if (IsEditing(Entry, *Sequencer) ||
				FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*Sequencer, Entry.CharacterBinding))
			{
				// Sequencer can initialize the rig again without this plugin asking, such as when the character respawns. An open
				// transaction, such as a control drag, waits for its end.
				if (!(GEditor && GEditor->IsTransactionActive()) && FAnimGenOfflineControlRigAuthoring::UseBoundMeshRestPose(*Rig))
				{
					Sequencer->ForceEvaluate();
				}
				Entry.PreviewTime.Reset();
				Entry.PreviewImportState = {};
				if (!EditMode && GLevelEditorModeTools().IsOnlyVisibleActiveMode(FBuiltinEditorModes::EM_Default))
				{
					GLevelEditorModeTools().ActivateMode(FControlRigEditMode::ModeName);
					EditMode = GetControlRigEditMode();
				}
				if (EditMode && EditMode->AddControlRigObject(Rig, Sequencer))
				{
					EditMode->RequestToRecreateControlShapeActors(Rig);
				}
				continue;
			}
			UMovieSceneControlRigParameterTrack* ManagedTrack = FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, Entry.CharacterBinding);
			if (ManagedTrack && !GetDefault<UAnimGenOfflineEditorSettings>()->IsPosingAllowedInViewMode())
			{
				Entry.PreviewTime.Reset();
				Entry.PreviewImportState = {};
				Rig->SetControlsVisible(false);
				if (EditMode && EditMode->GetControlRigs().Contains(Rig))
				{
					EditMode->RemoveControlRig(Rig);
				}
				continue;
			}
			if (ManagedTrack && (ManagedTrack->IsLocalEvalDisabled() || !Sequencer->IsAllowedToChange()))
			{
				Entry.PreviewTime.Reset();
				if (UControlRig* ManagedRig = ManagedTrack->GetControlRig())
				{
					ManagedRig->SetControlsVisible(false);
				}
				Entry.PreviewImportState = {};
				continue;
			}
			if (ManagedTrack && EditMode && !EditMode->IsDisplayControlsEnabled())
			{
				Entry.PreviewTime.Reset();
				Rig->SetControlsVisible(false);
				continue;
			}
			if (GEditor && GEditor->IsTransactionActive())
			{
				continue;
			}
			FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(*Sequencer, Entry.CharacterBinding, PreviewGeneratorSectionsScratch);
			bool bHasGeneratedPose = false;
			for (UAnimGenOfflineGeneratorSection* Section : PreviewGeneratorSectionsScratch)
			{
				if (Section == nullptr)
				{
					continue;
				}
				const FFrameTime Time = Sequencer->GetLocalTime().Time;
				if (!Section->IsActive() || !Section->GetAnimSequence() || !Section->GetRange().Contains(Time.FloorToFrame()))
				{
					continue;
				}
				const uint64 ModeSerial = FAnimGenOfflineControlRigAuthoring::GetModeSerial(*Sequencer, Entry.CharacterBinding);
				if (Entry.PreviewModeSerial != ModeSerial)
				{
					Entry.PreviewImportState = {};
				}
				USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(Section, *Sequencer);
				const TSharedPtr<IControlRigObjectBinding> RigObjectBinding = Rig->GetObjectBinding();
				if (Entry.PreviewTime == Time && Entry.PreviewSignature == Section->GetSignature() && MeshComponent &&
					MeshComponent->GetSkeletalMeshAsset() && RigObjectBinding.IsValid() && RigObjectBinding->GetBoundObject() == MeshComponent &&
					Entry.PreviewImportState.IsValid(*Rig, *MeshComponent->GetSkeletalMeshAsset()))
				{
					bHasGeneratedPose = true;
					break;
				}
				FText Error;
				bHasGeneratedPose = FAnimGenOfflineControlRigAuthoring::UpdateGeneratedPoseControls(*Sequencer, *Section, Entry.PreviewPose, Error, Entry.PreviewImportState);
				if (bHasGeneratedPose)
				{
					Entry.PreviewTime = Time;
					Entry.PreviewSignature = Section->GetSignature();
					Entry.PreviewModeSerial = ModeSerial;
				}
				break;
			}
			if (ManagedTrack)
			{
				Rig->SetControlsVisible(bHasGeneratedPose);
				if (bHasGeneratedPose)
				{
					if (!EditMode && GLevelEditorModeTools().IsOnlyVisibleActiveMode(FBuiltinEditorModes::EM_Default))
					{
						GLevelEditorModeTools().ActivateMode(FControlRigEditMode::ModeName);
						EditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
					}
					if (EditMode && EditMode->AddControlRigObject(Rig, Sequencer))
					{
						EditMode->RequestToRecreateControlShapeActors(Rig);
					}
				}
			}
		}
		if (EditMode)
		{
			EditMode->OnGizmoInteractionPreUpdated().AddUniqueDynamic(Interaction.Get(), &UAnimGenOfflineControlRigInteraction::OnPreUpdated);
			EditMode->OnGizmoInteractionPostUpdated().AddUniqueDynamic(Interaction.Get(), &UAnimGenOfflineControlRigInteraction::OnPostUpdated);
			EditMode->OnGizmoInteractionEnded().AddUniqueDynamic(Interaction.Get(), &UAnimGenOfflineControlRigInteraction::OnEnded);
		}
	}

	void FAnimGenOfflineControlRigPoseListener::OnGeneratedPosePreUpdated(const FMultiControlRigElementSelection& Selection)
	{
		if (bUpdatingGeneratedPoses || GIsTransacting || FAnimGenOfflineControlRigAuthoring::IsChangingEvaluation() ||
			!GetDefault<UAnimGenOfflineEditorSettings>()->IsPosingAllowedInViewMode())
		{
			return;
		}
		TGuardValue<bool> UpdatingGuard(bUpdatingGeneratedPoses, true);
		TArray<UAnimGenOfflineGeneratorSection*> Sections;
		for (int32 RigIndex = 0; RigIndex < Selection.Rigs.Num(); ++RigIndex)
		{
			if (!Selection.KeysPerRig.IsValidIndex(RigIndex) || Selection.KeysPerRig[RigIndex].IsEmpty())
			{
				continue;
			}
			const TWeakObjectPtr<UControlRig> SelectedRig = Selection.Rigs[RigIndex];
			const UControlRig* Rig = SelectedRig.Get();
			if (!Rig || !Rig->GetControlsVisible())
			{
				continue;
			}
			FSubscribedRig* Entry = SubscribedRigs.FindByPredicate([SelectedRig](const FSubscribedRig& Candidate)
			{
				return Candidate.ControlRig == SelectedRig;
			});
			if (Entry == nullptr)
			{
				continue;
			}
			const TSharedPtr<ISequencer> Sequencer = Entry->Sequencer.Pin();
			const UMovieSceneControlRigParameterTrack* ManagedTrack = Sequencer
				? FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, Entry->CharacterBinding) : nullptr;
			if (!ManagedTrack || ManagedTrack->GetControlRig() != Rig || !Sequencer ||
				!Sequencer->IsAllowedToChange() || Entry->bGeneratedPoseEditFailed ||
				IsEditing(*Entry, *Sequencer) ||
				FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*Sequencer, Entry->CharacterBinding))
			{
				continue;
			}
			FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(*Sequencer, Entry->CharacterBinding, Sections);
			for (UAnimGenOfflineGeneratorSection* Section : Sections)
			{
				if (!Section || !Section->IsActive() || !Section->GetAnimSequence() || !Section->GetRange().Contains(Sequencer->GetLocalTime().Time.FloorToFrame()))
				{
					continue;
				}
				const bool bStartedTransaction = !GeneratedPoseTransaction;
				if (bStartedTransaction)
				{
					GeneratedPoseTransaction = MakeUnique<FScopedTransaction>(LOCTEXT("AdjustGeneratedPose", "Adjust Generated Pose"), GUndo == nullptr);
				}
				FText Error;
				if (!FAnimGenOfflineControlRigAuthoring::BeginGeneratedPoseEdit(*Sequencer, *Section, Error))
				{
					Entry->bGeneratedPoseEditFailed = true;
					if (bStartedTransaction)
					{
						GeneratedPoseTransaction->Cancel();
						GeneratedPoseTransaction.Reset();
					}
					FAnimGenOfflineEditorHelpers::ShowNotification(LOCTEXT("CannotAdjustGeneratedPose", "Could not adjust generated pose"), Error, SNotificationItem::CS_Fail);
				}
				break;
			}
		}
	}

	void FAnimGenOfflineControlRigPoseListener::OnGeneratedPosePostUpdated(const FMultiControlRigElementSelection& Selection)
	{
		for (const TWeakObjectPtr<UControlRig>& SelectedRig : Selection.Rigs)
		{
			FSubscribedRig* Entry = SubscribedRigs.FindByPredicate([SelectedRig](const FSubscribedRig& Candidate)
			{
				return Candidate.ControlRig == SelectedRig;
			});
			if (Entry == nullptr)
			{
				continue;
			}
			const TSharedPtr<ISequencer> Sequencer = Entry->Sequencer.Pin();
			UControlRig* Rig = SelectedRig.Get();
			if (!Sequencer || !Rig || !FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*Sequencer, Entry->CharacterBinding))
			{
				continue;
			}
			URigHierarchy* Hierarchy = Rig->GetHierarchy();
			if (Hierarchy == nullptr)
			{
				continue;
			}
			for (FRigControlElement* Control : Hierarchy->GetControlElements())
			{
				if (Control && Hierarchy->GetControlSettingsTopology(Control).AnimationType == ERigControlAnimationType::AnimationControl)
				{
					OnControlModified(Rig, Control, FRigControlModifiedContext(EControlRigSetKey::DoNotCare));
					break;
				}
			}
		}
	}

	void FAnimGenOfflineControlRigPoseListener::OnGeneratedPoseInteractionEnded()
	{
		GeneratedPoseTransaction.Reset();
		for (FSubscribedRig& Entry : SubscribedRigs)
		{
			Entry.bGeneratedPoseEditFailed = false;
		}
	}

	void FAnimGenOfflineControlRigPoseListener::SnapshotRigSections(ISequencer& Sequencer, FSubscribedRig& Entry, bool bPreserveDeferredKeys)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_SnapshotRigSections);
		const UControlRig* ControlRig = Entry.ControlRig.Get();
		if (ControlRig == nullptr)
		{
			return;
		}

		FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(Sequencer, Entry.CharacterBinding, SnapshotControlRigTracksScratch);
		for (const UMovieSceneControlRigParameterTrack* ControlRigTrack : SnapshotControlRigTracksScratch)
		{
			if (ControlRigTrack == nullptr || ControlRigTrack->GetControlRig() != ControlRig)
			{
				continue;
			}
			for (UMovieSceneSection* TrackSection : ControlRigTrack->GetAllSections())
			{
				if (UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(TrackSection))
				{
					DiffControlRigSectionKeys(*RigSection, Entry.SectionKeySnapshots, SnapshotRigControlsScratch,
						SnapshotKeyTimesScratch, SnapshotKeyHandlesScratch, /*OutNewKeyTicks*/ nullptr,
						/*OutMovedKeys*/ nullptr, false, bPreserveDeferredKeys);
				}
			}
		}
	}

	void FAnimGenOfflineControlRigPoseListener::CaptureRigSectionKeyStates(ISequencer& Sequencer, const FSubscribedRig& Entry,
	                                                                       TArray<FRigSectionKeyState>& OutStates)
	{
		OutStates.Reset();
		const UControlRig* ControlRig = Entry.ControlRig.Get();
		if (ControlRig == nullptr)
		{
			return;
		}

		FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(Sequencer, Entry.CharacterBinding, SnapshotControlRigTracksScratch);
		for (const UMovieSceneControlRigParameterTrack* ControlRigTrack : SnapshotControlRigTracksScratch)
		{
			if (ControlRigTrack == nullptr || ControlRigTrack->GetControlRig() != ControlRig)
			{
				continue;
			}
			for (UMovieSceneSection* TrackSection : ControlRigTrack->GetAllSections())
			{
				UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(TrackSection);
				if (RigSection == nullptr)
				{
					continue;
				}
				FRigSectionKeyState& State = OutStates.AddDefaulted_GetRef();
				State.Section = RigSection;
				State.Range = RigSection->GetRange();
				State.Signature = RigSection->GetSignature();
				State.NumKeys = CountSectionKeys(*RigSection);
			}
		}
	}

	int32 FAnimGenOfflineControlRigPoseListener::CountSectionKeys(UMovieSceneControlRigParameterSection& RigSection)
	{
		int32 NumKeys = 0;
		for (const FMovieSceneChannelEntry& ChannelEntry : RigSection.GetChannelProxy().GetAllEntries())
		{
			for (const FMovieSceneChannel* Channel : ChannelEntry.GetChannels())
			{
				if (Channel != nullptr)
				{
					NumKeys += Channel->GetNumKeys();
				}
			}
		}
		return NumKeys;
	}

	void FAnimGenOfflineControlRigPoseListener::RefreshSnapshotsAfterControlEdit(ISequencer& Sequencer, FSubscribedRig& Entry,
	                                                                             TConstArrayView<FRigSectionKeyState> PreEditStates)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_RefreshSnapshotsAfterControlEdit);
		const UControlRig* ControlRig = Entry.ControlRig.Get();
		if (ControlRig == nullptr)
		{
			return;
		}

		FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(Sequencer, Entry.CharacterBinding, SnapshotControlRigTracksScratch);
		for (const UMovieSceneControlRigParameterTrack* ControlRigTrack : SnapshotControlRigTracksScratch)
		{
			if (ControlRigTrack == nullptr || ControlRigTrack->GetControlRig() != ControlRig)
			{
				continue;
			}
			for (UMovieSceneSection* TrackSection : ControlRigTrack->GetAllSections())
			{
				UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(TrackSection);
				if (RigSection == nullptr)
				{
					continue;
				}

				// Keying never removes or moves keys, so an unchanged key count in an unchanged range means the same key
				// handles at the same ticks. The snapshot must also hold the pre edit signature and key count to be current.
				const FRigSectionKeyState* PreEditState = PreEditStates.FindByPredicate([RigSection](const FRigSectionKeyState& State)
					{
						return State.Section.Get() == RigSection;
					});
				FSectionKeySnapshot* Snapshot = Entry.SectionKeySnapshots.Find(FObjectKey(RigSection));
				if (PreEditState != nullptr && Snapshot != nullptr && Snapshot->Signature == PreEditState->Signature &&
					Snapshot->NumSectionKeys == PreEditState->NumKeys && PreEditState->Range == RigSection->GetRange() &&
					CountSectionKeys(*RigSection) == PreEditState->NumKeys)
				{
					Snapshot->Signature = RigSection->GetSignature();
					continue;
				}

				DiffControlRigSectionKeys(*RigSection, Entry.SectionKeySnapshots, SnapshotRigControlsScratch,
					SnapshotKeyTimesScratch, SnapshotKeyHandlesScratch, /*OutNewKeyTicks*/ nullptr,
					/*OutMovedKeys*/ nullptr, false, /*bPreserveDeferredKeys*/ true);
			}
		}
	}

	void FAnimGenOfflineControlRigPoseListener::RemoveSubscriptions(const ISequencer* InSequencer)
	{
		TGuardValue<bool> UpdatingGuard(bUpdatingGeneratedPoses, true);
		for (int32 EntryIndex = SubscribedRigs.Num() - 1; EntryIndex >= 0; --EntryIndex)
		{
			const FSubscribedRig& Entry = SubscribedRigs[EntryIndex];
			const TSharedPtr<ISequencer> EntrySequencer = Entry.Sequencer.Pin();
			if (InSequencer == nullptr || !EntrySequencer || EntrySequencer.Get() == InSequencer)
			{
				UnsubscribeRig(Entry);
				SubscribedRigs.RemoveAt(EntryIndex);
			}
		}
	}

	void FAnimGenOfflineControlRigPoseListener::DiffControlRigSectionKeys(UMovieSceneControlRigParameterSection& RigSection,
	                                                                      TMap<FObjectKey, FSectionKeySnapshot>& SectionKeySnapshots,
	                                                                      TArray<FRigControlElement*>& RigControlsScratch,
	                                                                      TArray<FFrameNumber>& KeyTimesScratch,
	                                                                      TArray<FKeyHandle>& KeyHandlesScratch,
	                                                                      TArray<FFrameNumber>* OutNewKeyTicks,
	                                                                      TArray<FAnimGenOfflineKeyMove>* OutMovedKeys,
	                                                                      bool bDeferNewKeys,
	                                                                      bool bPreserveDeferredKeys)
	{
		const FObjectKey SectionKey(&RigSection);
		const FSectionKeySnapshot* PreviousSnapshot = SectionKeySnapshots.Find(SectionKey);

		// Diff passes skip unchanged signatures. Record-only snapshots always read channel keys because
		// direct key writes can follow the section signature change within the same control edit.
		if ((OutNewKeyTicks != nullptr || OutMovedKeys != nullptr) && PreviousSnapshot != nullptr &&
			PreviousSnapshot->Signature == RigSection.GetSignature() &&
			(bDeferNewKeys || PreviousSnapshot->DeferredKeyHandles.IsEmpty()))
		{
			return;
		}

		FSectionKeySnapshot NextSnapshot;
		NextSnapshot.Signature = RigSection.GetSignature();
		NextSnapshot.NumSectionKeys = CountSectionKeys(RigSection);
		NextSnapshot.KeysByHandle.Reserve(PreviousSnapshot != nullptr ? PreviousSnapshot->KeysByHandle.Num() : 0);

		// Only the control channel ranges are diffed, so the section weight, space, and constraint
		// channels never author target-pose keys, while a control actually named "Weight" still does.
		const TMap<FKeyHandle, int32>* PreviousKeys = PreviousSnapshot != nullptr ? &PreviousSnapshot->KeysByHandle : nullptr;
		TArray<FAnimGenOfflineKeyMove, TInlineAllocator<8>> MoveCandidates;
		FAnimGenOfflineEditorHelpers::VisitAnimatableControlChannels(RigSection, RigControlsScratch,
			[&NextSnapshot, &KeyTimesScratch, &KeyHandlesScratch, &MoveCandidates, PreviousKeys, OutNewKeyTicks, OutMovedKeys, PreviousSnapshot, bDeferNewKeys, bPreserveDeferredKeys, SectionRange = RigSection.GetRange()](FMovieSceneChannel& Channel)
			{
				KeyTimesScratch.Reset();
				KeyHandlesScratch.Reset();
				Channel.GetKeys(SectionRange, &KeyTimesScratch, &KeyHandlesScratch);
				for (int32 KeyIndex = 0; KeyIndex < KeyTimesScratch.Num(); ++KeyIndex)
				{
					const FFrameNumber KeyTick = KeyTimesScratch[KeyIndex];
					NextSnapshot.KeysByHandle.Add(KeyHandlesScratch[KeyIndex], KeyTick.Value);

					// A never recorded handle is a created key. A known handle at another tick is a moved key, which
					// drags report per mouse move, so moves only relocate target keys and never create any.
					const int32* PreviousTick = PreviousKeys != nullptr ? PreviousKeys->Find(KeyHandlesScratch[KeyIndex]) : nullptr;
					const bool bPendingKey = PreviousSnapshot && PreviousSnapshot->DeferredKeyHandles.Contains(KeyHandlesScratch[KeyIndex]);
					if (PreviousTick == nullptr || bPendingKey)
					{
						if (bPreserveDeferredKeys && bPendingKey)
						{
							NextSnapshot.DeferredKeyHandles.Add(KeyHandlesScratch[KeyIndex]);
						}
						else if (bDeferNewKeys)
						{
							NextSnapshot.DeferredKeyHandles.Add(KeyHandlesScratch[KeyIndex]);
						}
						else if (OutNewKeyTicks != nullptr)
						{
							OutNewKeyTicks->AddUnique(KeyTick);
						}
					}
					else if (OutMovedKeys != nullptr && *PreviousTick != KeyTick.Value)
					{
						MoveCandidates.AddUnique(FAnimGenOfflineKeyMove{FFrameNumber(*PreviousTick), KeyTick});
					}
				}
			});

		// A frame some rig channel still keys keeps its target key, so only frames every rig key left report a move.
		if (OutMovedKeys != nullptr)
		{
			for (const FAnimGenOfflineKeyMove& Candidate : MoveCandidates)
			{
				bool bSourceStillKeyed = false;
				for (const TPair<FKeyHandle, int32>& Key : NextSnapshot.KeysByHandle)
				{
					if (Key.Value == Candidate.FromTick.Value)
					{
						bSourceStillKeyed = true;
						break;
					}
				}
				if (!bSourceStillKeyed)
				{
					OutMovedKeys->AddUnique(Candidate);
				}
			}
		}

		SectionKeySnapshots.FindOrAdd(SectionKey) = MoveTemp(NextSnapshot);
	}

	void FAnimGenOfflineControlRigPoseListener::AuthorTargetPoseKeysForNewControlRigKeys(TWeakPtr<ISequencer> InSequencer)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_AuthorTargetPoseKeysForNewControlRigKeys);
		// Control edits can notify before our control callback. Pair new keys when the transaction finalizes
		// so the callback consumes them first and explicit timeline keys still share the user's undo operation.
		if (bAuthoringTargetPoseKeys)
		{
			return;
		}

		const TSharedPtr<ISequencer> SequencerPtr = InSequencer.Pin();
		if (!SequencerPtr)
		{
			return;
		}

		// A read-only sequencer cannot author the paired key, so leave the snapshots untouched too. The
		// first diff after the sequence unlocks then still sees those rig keys as new and pairs them late.
		if (!SequencerPtr->IsAllowedToChange())
		{
			return;
		}

		RefreshCanceledSnapshots();

		// Undo, pose sampling, and generation manage their own target keys. Their rig changes refresh
		// snapshots without authoring new targets from the diff.
		const FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		const bool bRefreshSnapshotsOnly = FAnimGenOfflineControlRigAuthoring::IsChangingEvaluation() || GIsTransacting || OwnerMode.IsSamplingTargetPose() || OwnerMode.IsApplyingPoseSnap()
			|| (Manager && Manager->IsChangingGeneratedData());

		RefreshTransactionBuffer();
		UTransBuffer* CurrentBuffer = TransactionBuffer.Get();
		const bool bDeferNewKeys = !bRefreshSnapshotsOnly && GUndo != nullptr &&
			CurrentBuffer && CurrentBuffer->IsActive() && !bFinalizingTransaction;

		// A drag that ended on an occupied frame closes its transaction before it notifies, so this is the pass where
		// the moves held back during the drag land. It runs before the diff so the diff never re-reports them.
		const bool bTransactionActive = GEditor != nullptr && GEditor->IsTransactionActive();
		if (!bRefreshSnapshotsOnly && !bTransactionActive)
		{
			ResolvePendingKeyMoveOverwrites();
		}

		ON_SCOPE_EXIT
		{
			RefreshCanceledSnapshots();
		};
		TGuardValue<bool> AuthoringGuard(bAuthoringTargetPoseKeys, true);

		const ISequencer* RawSequencer = SequencerPtr.Get();
		bool bChangedAnyKey = false;
		TArray<UMovieSceneControlRigParameterTrack*> ControlRigTracks;
		TArray<UAnimGenOfflineGeneratorSection*> GeneratorSections;
		TArray<FFrameNumber> NewKeyTicks;
		TArray<FAnimGenOfflineKeyMove> MovedKeys;
		TArray<FAnimGenOfflineKeyMove> BlockedMoves;
		TArray<FRigControlElement*> RigControlsScratch;
		TArray<FFrameNumber> KeyTimesScratch;
		TArray<FKeyHandle> KeyHandlesScratch;
		TSet<FObjectKey> LiveSectionKeys;
		for (FSubscribedRig& Entry : SubscribedRigs)
		{
			if (Entry.Sequencer.Pin().Get() != RawSequencer)
			{
				continue;
			}
			const UControlRig* ControlRig = Entry.ControlRig.Get();
			if (ControlRig == nullptr)
			{
				continue;
			}

			// Undo and redo put the keys back themselves, so moves held back from before must not land afterwards.
			if (GIsTransacting)
			{
				Entry.PendingOverwriteMoves.Reset();
			}

			NewKeyTicks.Reset();
			MovedKeys.Reset();
			BlockedMoves.Reset();
			LiveSectionKeys.Reset();
			FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(*SequencerPtr, Entry.CharacterBinding, ControlRigTracks);
			for (UMovieSceneControlRigParameterTrack* ControlRigTrack : ControlRigTracks)
			{
				if (ControlRigTrack == nullptr || ControlRigTrack->GetControlRig() != ControlRig)
				{
					continue;
				}
				for (UMovieSceneSection* TrackSection : ControlRigTrack->GetAllSections())
				{
					if (UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(TrackSection))
					{
						LiveSectionKeys.Add(FObjectKey(RigSection));
						DiffControlRigSectionKeys(*RigSection, Entry.SectionKeySnapshots, RigControlsScratch,
							KeyTimesScratch, KeyHandlesScratch,
							bRefreshSnapshotsOnly || bDeferNewKeys ? nullptr : &NewKeyTicks,
							bRefreshSnapshotsOnly ? nullptr : &MovedKeys, bDeferNewKeys, bRefreshSnapshotsOnly && !GIsTransacting);
					}
				}
			}

			// Drop snapshots of sections no longer on any of the rig's tracks, so section churn (deletes,
			// undo, re-created tracks) cannot grow the map for the life of the subscription.
			for (auto SnapshotIt = Entry.SectionKeySnapshots.CreateIterator(); SnapshotIt; ++SnapshotIt)
			{
				if (!LiveSectionKeys.Contains(SnapshotIt.Key()))
				{
					SnapshotIt.RemoveCurrent();
				}
			}

			if (NewKeyTicks.IsEmpty() && MovedKeys.IsEmpty())
			{
				continue;
			}

			// Rig keys held over an occupied frame and dragged on report from that frame, while their target keys
			// still sit where the keys originally left, so the held move continues from there.
			for (FAnimGenOfflineKeyMove& MovedKey : MovedKeys)
			{
				const int32 PendingIndex = Entry.PendingOverwriteMoves.IndexOfByPredicate(
					[&MovedKey](const FAnimGenOfflineKeyMove& PendingMove)
					{
						return PendingMove.ToTick == MovedKey.FromTick;
					});
				if (PendingIndex != INDEX_NONE)
				{
					MovedKey.FromTick = Entry.PendingOverwriteMoves[PendingIndex].FromTick;
					Entry.PendingOverwriteMoves.RemoveAt(PendingIndex);
				}
			}

			FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(*SequencerPtr, Entry.CharacterBinding, GeneratorSections);
			for (UAnimGenOfflineGeneratorSection* Section : GeneratorSections)
			{
				if (Section == nullptr)
				{
					continue;
				}
				// Moves first, so a target key leaving a frame does not block a new rig key arriving there. A move onto a
				// target keyed frame overwrites the target keys there, except while a drag is still in flight, since it
				// may only be passing over that frame: those moves wait for the drop.
				if (!MovedKeys.IsEmpty())
				{
					bChangedAnyKey |= MoveTargetPoseKeysForTicks(*SequencerPtr, *Section, MovedKeys,
						/*bOverwriteDestinationKeys*/ !bTransactionActive, bTransactionActive ? &BlockedMoves : nullptr);
				}
				if (!NewKeyTicks.IsEmpty())
				{
					bChangedAnyKey |= AddTargetPoseKeysForTicks(*SequencerPtr, *Section, NewKeyTicks);
				}
			}

			for (const FAnimGenOfflineKeyMove& BlockedMove : BlockedMoves)
			{
				Entry.PendingOverwriteMoves.AddUnique(BlockedMove);
			}
		}

		if (bChangedAnyKey)
		{
			// Refresh the key rows so the new and moved target keys show up. TrackValueChanged is deliberate, a
			// structure change would rebuild the sidebar details mid-edit.
			SequencerPtr->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
			OwnerMode.MarkTargetPosePreviewDirty();

			// The notify above keyed rig pins for the new target keys while the guard muted the diff, so
			// absorb them into the snapshots now or a later delete would re-author from their handles.
			for (FSubscribedRig& Entry : SubscribedRigs)
			{
				if (Entry.Sequencer.Pin().Get() == RawSequencer)
				{
					SnapshotRigSections(*SequencerPtr, Entry, bDeferNewKeys);
				}
			}
		}
	}

	namespace
	{
		// Whether any animatable control channel of the rig's sections on the binding still keys Tick.
		// The caller owns the track list so a run of ticks never rebuilds it.
		bool HasControlRigKeysAtTick(TConstArrayView<UMovieSceneControlRigParameterTrack*> ControlRigTracks,
		                                    const UControlRig& ControlRig, FFrameNumber Tick,
		                                    TArray<FRigControlElement*>& RigControlsScratch,
		                                    TArray<FKeyHandle>& KeyHandlesScratch)
		{
			bool bFoundKey = false;
			for (UMovieSceneControlRigParameterTrack* ControlRigTrack : ControlRigTracks)
			{
				if (ControlRigTrack == nullptr || ControlRigTrack->GetControlRig() != &ControlRig)
				{
					continue;
				}
				for (UMovieSceneSection* TrackSection : ControlRigTrack->GetAllSections())
				{
					UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(TrackSection);
					if (RigSection == nullptr || bFoundKey || !RigSection->GetRange().Contains(Tick))
					{
						continue;
					}
					FAnimGenOfflineEditorHelpers::VisitAnimatableControlChannels(*RigSection, RigControlsScratch,
						[Tick, &KeyHandlesScratch, &bFoundKey](FMovieSceneChannel& Channel)
						{
							if (!bFoundKey)
							{
								KeyHandlesScratch.Reset();
								Channel.GetKeys(TRange<FFrameNumber>(Tick, Tick + 1), nullptr, &KeyHandlesScratch);
								bFoundKey = !KeyHandlesScratch.IsEmpty();
							}
						});
				}
			}
			return bFoundKey;
		}
	}

	void FAnimGenOfflineControlRigPoseListener::ResolvePendingKeyMoveOverwrites()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_ResolvePendingKeyMoveOverwrites);
		if (bAuthoringTargetPoseKeys || GIsTransacting || (GEditor != nullptr && GEditor->IsTransactionActive()))
		{
			return;
		}

		RefreshCanceledSnapshots();

		ON_SCOPE_EXIT
		{
			RefreshCanceledSnapshots();
		};
		TGuardValue<bool> AuthoringGuard(bAuthoringTargetPoseKeys, true);

		TArray<UAnimGenOfflineGeneratorSection*> GeneratorSections;
		TArray<UMovieSceneControlRigParameterTrack*> ControlRigTracks;
		TArray<FAnimGenOfflineKeyMove> Moves;
		TArray<FRigControlElement*> RigControlsScratch;
		TArray<FKeyHandle> KeyHandlesScratch;
		for (FSubscribedRig& Entry : SubscribedRigs)
		{
			if (Entry.PendingOverwriteMoves.IsEmpty())
			{
				continue;
			}

			const TSharedPtr<ISequencer> SequencerPtr = Entry.Sequencer.Pin();
			const UControlRig* ControlRig = Entry.ControlRig.Get();
			if (!SequencerPtr || ControlRig == nullptr || !SequencerPtr->IsAllowedToChange())
			{
				continue;
			}

			// Consumed only once this pass can actually act, a read-only pass leaves the moves pending so
			// the first pass after the sequence unlocks still lands them.
			Moves = MoveTemp(Entry.PendingOverwriteMoves);

			FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(*SequencerPtr, Entry.CharacterBinding, ControlRigTracks);

			// Only moves whose rig keys still sit on the destination land, the drag may have ended elsewhere.
			for (int32 MoveIndex = Moves.Num() - 1; MoveIndex >= 0; --MoveIndex)
			{
				if (!HasControlRigKeysAtTick(ControlRigTracks, *ControlRig, Moves[MoveIndex].ToTick,
					RigControlsScratch, KeyHandlesScratch))
				{
					Moves.RemoveAt(MoveIndex);
				}
			}
			if (Moves.IsEmpty())
			{
				continue;
			}

			bool bChangedAnyKey = false;
			FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(*SequencerPtr, Entry.CharacterBinding, GeneratorSections);
			for (UAnimGenOfflineGeneratorSection* Section : GeneratorSections)
			{
				if (Section == nullptr)
				{
					continue;
				}
				bChangedAnyKey |= MoveTargetPoseKeysForTicks(*SequencerPtr, *Section, Moves, /*bOverwriteDestinationKeys*/ true);
			}
			if (bChangedAnyKey)
			{
				SequencerPtr->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
				OwnerMode.MarkTargetPosePreviewDirty();
				SnapshotRigSections(*SequencerPtr, Entry, /*bPreserveDeferredKeys*/ true);
			}
		}
	}

	void FAnimGenOfflineControlRigPoseListener::RefreshPreEditChannelValues()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_RefreshPreEditChannelValues);
		const bool bStampingEnabled = GetDefault<UAnimGenOfflineEditorSettings>()->GetEnableTargetPoseStamping();
		for (FSubscribedRig& Entry : SubscribedRigs)
		{
			if (!bStampingEnabled)
			{
				Entry.PreEditChannelValues.Reset();
				Entry.PreEditTickSourceSignatures.Reset();
				Entry.PreEditTicks.Reset();
				continue;
			}

			const TSharedPtr<ISequencer> SequencerPtr = Entry.Sequencer.Pin();
			if (!SequencerPtr || !Entry.ControlRig.IsValid())
			{
				continue;
			}

			FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(*SequencerPtr, Entry.CharacterBinding, PreEditGeneratorSectionsScratch);
			TickSourceSignaturesScratch.Reset();
			for (const UAnimGenOfflineGeneratorSection* Section : PreEditGeneratorSectionsScratch)
			{
				TickSourceSignaturesScratch.Add(Section->GetSignature());
			}

			// Any target key change touches its generator section, so the frame rescan only runs then.
			const bool bTicksChanged = TickSourceSignaturesScratch != Entry.PreEditTickSourceSignatures;
			if (bTicksChanged)
			{
				Entry.PreEditTickSourceSignatures = TickSourceSignaturesScratch;
				Entry.PreEditTicks.Reset();
				for (UAnimGenOfflineGeneratorSection* Section : PreEditGeneratorSectionsScratch)
				{
					CollectTargetPoseStampTicks(*SequencerPtr, *Section, SectionTicksScratch);
					for (const FFrameNumber SectionTick : SectionTicksScratch)
					{
						Entry.PreEditTicks.AddUnique(SectionTick);
					}
				}
				Entry.PreEditTicks.Sort();
			}

			FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(*SequencerPtr, Entry.CharacterBinding, ControlRigTracksScratch);
			FAnimGenOfflineEditorHelpers::CaptureControlRigChannelValues(ControlRigTracksScratch, Entry.PreEditTicks,
				bTicksChanged, Entry.PreEditChannelValues, true);
		}
	}

	namespace
	{
		struct FSelectedTargetChannels
		{
			TArray<FName, TInlineAllocator<8>> ChannelIds;

			bool HasAny() const
			{
				return !ChannelIds.IsEmpty();
			}
		};

		void CollectSelectedTargetChannels(TConstArrayView<const IKeyArea*> SelectedKeyAreas, const FGuid& CharacterBinding,
			TArray<FAnimGenOfflinePoseTargetChannel>& TargetChannels, FSelectedTargetChannels& OutSelection)
		{
			OutSelection.ChannelIds.Reset();

			for (const IKeyArea* KeyArea : SelectedKeyAreas)
			{
				UAnimGenOfflineGeneratorSection* SelectedSection = KeyArea
					? Cast<UAnimGenOfflineGeneratorSection>(KeyArea->GetOwningSection())
					: nullptr;
				UAnimGenOfflinePoseGenerator* SelectedGenerator = SelectedSection ? SelectedSection->GetPoseGenerator() : nullptr;
				if (!SelectedGenerator || SelectedSection->GetBindingGuid() != CharacterBinding)
				{
					continue;
				}

				FMovieSceneChannel* SelectedChannel = KeyArea->ResolveChannel();
				if (!SelectedChannel)
				{
					continue;
				}

				SelectedGenerator->GetPoseTargetChannels(TargetChannels);
				const FAnimGenOfflinePoseTargetChannel* TargetChannel = TargetChannels.FindByPredicate(
					[SelectedChannel](const FAnimGenOfflinePoseTargetChannel& Candidate)
					{
						return Candidate.Channel == SelectedChannel;
					});
				if (TargetChannel && !TargetChannel->Id.IsNone())
				{
					OutSelection.ChannelIds.AddUnique(TargetChannel->Id);
				}
			}
		}

		bool MarkTargetChannelForControlEdit(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
		                                     UAnimGenOfflinePoseGenerator& Generator, FMovieSceneAudioTriggerChannel& Channel,
		                                     FFrameNumber PlayheadGridTick, bool& bOutAddedAnyKey)
		{
			FFrameNumber UnusedPlayheadGridTick;
			TOptional<FFrameNumber> ExistingChannelKeyTick;
			TOptional<FFrameNumber> MergedKeyTick;
			if (!FindTargetPoseKeyAtPlayhead(Sequencer, Section, Channel, UnusedPlayheadGridTick, ExistingChannelKeyTick, MergedKeyTick))
			{
				return false;
			}

			const FFrameNumber KeyTick = MergedKeyTick.Get(PlayheadGridTick);
			const bool bNeedsKey = !ExistingChannelKeyTick.IsSet();
			if (!bNeedsKey && Section.IsTargetPoseTickPendingRecapture(KeyTick))
			{
				return false;
			}

			if (bNeedsKey)
			{
				Generator.SetFlags(RF_Transactional);
				Generator.Modify();
				Channel.GetData().UpdateOrAddKey(PlayheadGridTick, true);
				bOutAddedAnyKey = true;
			}

			Section.Modify();
			Section.MarkTargetPoseTickForRecapture(KeyTick);
			return true;
		}
	}

	void FAnimGenOfflineControlRigPoseListener::OnControlModified(UControlRig* ControlRig, FRigControlElement* ControlElement,
	                                                              const FRigControlModifiedContext& Context)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_OnControlModified);
		// Mirror the guards of FControlRigParameterTrackEditor::HandleControlModified: no keying intent,
		// non-animation controls and off-thread notifications never author keys.
		if (Context.SetKey == EControlRigSetKey::Never || !ControlRig || !ControlElement || !IsInGameThread())
		{
			return;
		}

		// Skip while our own reconcile scrubs the timeline or the pose edit state snaps the rig onto a
		// stored target pose, the rig evaluations those trigger must not add keys or recapture flags.
		if (FAnimGenOfflineControlRigAuthoring::IsChangingEvaluation() ||
			OwnerMode.IsSamplingTargetPose() || OwnerMode.IsApplyingPoseSnap())
		{
			return;
		}

		URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
		if (Hierarchy == nullptr)
		{
			return;
		}
		const FControlSettingsTopology& ControlSettings = Hierarchy->GetControlSettingsTopology(ControlElement);
		if (ControlSettings.AnimationType == ERigControlAnimationType::ProxyControl ||
			ControlSettings.AnimationType == ERigControlAnimationType::VisualCue)
		{
			return;
		}

		FSubscribedRig* Entry = SubscribedRigs.FindByPredicate(
			[ControlRig](const FSubscribedRig& Subscribed)
				{
					return Subscribed.ControlRig.Get() == ControlRig;
				});
		if (!Entry)
		{
			return;
		}

		const TSharedPtr<ISequencer> SequencerPtr = Entry->Sequencer.Pin();
		if (!SequencerPtr || !SequencerPtr->IsAllowedToChange())
		{
			return;
		}

		if (FAnimGenOfflineControlRigAuthoring::FindTrack(*SequencerPtr, Entry->CharacterBinding) &&
			!IsEditing(*Entry, *SequencerPtr) &&
			!FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*SequencerPtr, Entry->CharacterBinding))
		{
			return;
		}

		ON_SCOPE_EXIT
		{
			RefreshCanceledSnapshots();
		};
		TGuardValue<bool> AuthoringGuard(bAuthoringTargetPoseKeys, true);

		SelectedKeyAreasScratch.Reset();
		SequencerPtr->GetSelectedKeyAreas(SelectedKeyAreasScratch);

		FSelectedTargetChannels TargetChannelSelection;
		CollectSelectedTargetChannels(SelectedKeyAreasScratch, Entry->CharacterBinding,
			ControlEditTargetChannelsScratch, TargetChannelSelection);
		const bool bUseAutoKeyChannels = FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(
			*SequencerPtr, Entry->CharacterBinding) || !TargetChannelSelection.HasAny();

		FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(*SequencerPtr, Entry->CharacterBinding,
			ControlEditGeneratorSectionsScratch);

		bool bChangedAnySection = false;
		bool bAddedAnyKey = false;
		bool bKeyedControlRig = false;
		TArray<FFrameNumber, TInlineAllocator<4>> KeyedControlRigTicks;
		bool bCapturedSectionKeyStates = false;

		// Neighbor stamping keys frames other than the playhead, which a drag cannot change while its transaction is
		// open. So within one transaction an unchanged stamp is keyed once, on the first mouse move.
		const FGuid TransactionId = GUndo != nullptr ? GUndo->GetContext().TransactionId : FGuid();
		if (!TransactionId.IsValid() || TransactionId != Entry->StampedTransactionId)
		{
			Entry->StampedTransactionId = TransactionId;
			Entry->NeighborStamps.Reset();
		}
		for (UAnimGenOfflineGeneratorSection* Section : ControlEditGeneratorSectionsScratch)
		{
			if (Section == nullptr)
			{
				continue;
			}
			UAnimGenOfflinePoseGenerator* PoseGenerator = Section->GetPoseGenerator();
			if (!PoseGenerator || !PoseGenerator->GetSupportsTargetPoses())
			{
				continue;
			}

			FMovieSceneAudioTriggerChannel* TargetPoseChannel = PoseGenerator->GetTargetPoseChannel();
			if (!TargetPoseChannel)
			{
				continue;
			}

			FFrameNumber PlayheadGridTick;
			TOptional<FFrameNumber> ExistingChannelKeyTick;
			TOptional<FFrameNumber> MergedKeyTick;
			if (!FindTargetPoseKeyAtPlayhead(*SequencerPtr, *Section, *TargetPoseChannel, PlayheadGridTick,
				ExistingChannelKeyTick, MergedKeyTick))
			{
				continue;
			}

			PoseGenerator->GetPoseTargetChannels(ControlEditTargetChannelsScratch);
			const UAnimGenOfflineGeneratorTrack* GeneratorTrack = bUseAutoKeyChannels
				? Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>()
				: nullptr;

			// During a drag the Control Rig track editor's undo bracket transaction is open and these
			// Modify calls join it, so one undo reverts the rig keys and the target keys together.
			const FScopedTransaction Transaction(LOCTEXT("AddTargetPoseKey", "Add Target Pose Key"), GUndo == nullptr);

			if (!bCapturedSectionKeyStates)
			{
				bCapturedSectionKeyStates = true;
				CaptureRigSectionKeyStates(*SequencerPtr, *Entry, ControlEditSectionStatesScratch);
			}

			CollectNeighborTargetPoseStampTicks(*SequencerPtr, *Section,
				MakeArrayView(&PlayheadGridTick, 1), NeighborStampTicksScratch);
			if (!NeighborStampTicksScratch.IsEmpty())
			{
				const bool bAlreadyStamped = TransactionId.IsValid() && Entry->NeighborStamps.ContainsByPredicate(
					[Section, PlayheadGridTick, this](const FSubscribedRig::FNeighborStamp& Stamp)
					{
						return Stamp.Section.Get() == Section && Stamp.PlayheadGridTick == PlayheadGridTick &&
							Stamp.NeighborTicks == NeighborStampTicksScratch;
					});
				if (!bAlreadyStamped)
				{
					if (TransactionId.IsValid())
					{
						Entry->NeighborStamps.Add({Section, PlayheadGridTick, NeighborStampTicksScratch});
					}
					bKeyedControlRig |= FAnimGenOfflineEditorHelpers::KeyAllControlRigControlsAtEvaluatedTimes(
						*SequencerPtr, Entry->CharacterBinding, NeighborStampTicksScratch, &Entry->PreEditChannelValues);
				}
			}

			// Key the whole rig at the grid frame on every modification, so the final drag pose
			// lands in the track even with Sequencer auto-key off.
			if (!KeyedControlRigTicks.Contains(PlayheadGridTick))
			{
				KeyedControlRigTicks.Add(PlayheadGridTick);
				bKeyedControlRig |= FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(
					*SequencerPtr, Entry->CharacterBinding, PlayheadGridTick, ControlRig);
			}

			bool bChangedSection = false;
			for (const FAnimGenOfflinePoseTargetChannel& TargetChannel : ControlEditTargetChannelsScratch)
			{
				if (!TargetChannel.Channel || TargetChannel.Id.IsNone())
				{
					continue;
				}
				const bool bKeyChannel = bUseAutoKeyChannels
					? GeneratorTrack && GeneratorTrack->ShouldAutoKeyChannel(TargetChannel.Id)
					: TargetChannelSelection.ChannelIds.Contains(TargetChannel.Id);
				if (!bKeyChannel)
				{
					continue;
				}
				bChangedSection |= MarkTargetChannelForControlEdit(
					*SequencerPtr, *Section, *PoseGenerator, *TargetChannel.Channel, PlayheadGridTick, bAddedAnyKey);
			}

			// Flagging a section for regeneration recomputes its generation warnings, so it happens once per section.
			if (bChangedSection)
			{
				Section->SetNeedsRegenerate(true);
				bChangedAnySection = true;
			}
		}

		if (bKeyedControlRig)
		{
			// Keying only happens after the section key states were captured, so they describe the rig before this edit.
			RefreshSnapshotsAfterControlEdit(*SequencerPtr, *Entry, ControlEditSectionStatesScratch);
			for (TPair<FObjectKey, FSectionKeySnapshot>& SectionSnapshot : Entry->SectionKeySnapshots)
			{
				FSectionKeySnapshot& Snapshot = SectionSnapshot.Value;
				for (auto DeferredKey = Snapshot.DeferredKeyHandles.CreateIterator(); DeferredKey; ++DeferredKey)
				{
					const int32* KeyTick = Snapshot.KeysByHandle.Find(*DeferredKey);
					if (KeyTick && KeyedControlRigTicks.Contains(FFrameNumber(*KeyTick)))
					{
						DeferredKey.RemoveCurrent();
					}
				}
			}
		}

		if (bAddedAnyKey || bKeyedControlRig)
		{
			// Refresh the key rows so the new trigger and rig keys show up. TrackValueChanged is
			// deliberate, a structure change would rebuild the sidebar details mid-drag.
			SequencerPtr->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		}
		if (bChangedAnySection)
		{
			OwnerMode.MarkTargetPosePreviewDirty();
		}
	}

} // namespace UE::AnimGenOffline

#undef LOCTEXT_NAMESPACE
