// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BakeConstraintsViewModel.h"

#include "ConstraintsManager.h"
#include "EditMode/ControlRigEditModeSettings.h"
#include "Editor/Constraints/ConstraintsUtils.h"
#include "ISequencer.h"
#include "List/ConstraintListItem.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "ScopedTransaction.h"
#include "Sequencer/EditModeAnimationUtil.h"
#include "Tools/ConstraintBaker.h"
#include "Transform/TransformConstraint.h"

#define LOCTEXT_NAMESPACE "BakeConstraintsViewModel"

namespace UE::ControlRigEditor::BakeDetail
{
static TOptional<TRange<FFrameNumber>> GetSequencePlaybackRange(const TSharedPtr<ISequencer>& InSequencer)
{
	const UMovieSceneSequence* Sequence = InSequencer ? InSequencer->GetFocusedMovieSceneSequence() : nullptr;
	const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
	if (!MovieScene)
	{
		return {};
	}
	return MovieScene->GetPlaybackRange();
}

/** @return The key settings to hand the baker: the edited ones, with the range resolved when it isn't user-authored. */
static FBakingAnimationKeySettings MakeEffectiveKeySettings(const FControlRig_ConstraintBakeSettings& InSettings, const TSharedPtr<ISequencer>& InSequencer)
{
	FBakingAnimationKeySettings KeySettings = InSettings;
	if (InSettings.bCustomRange)
	{
		return KeySettings;
	}

	// Without a custom range the bake spans the whole sequence, so the (hidden) start / end frame fields don't apply.
	if (const TOptional<TRange<FFrameNumber>> Range = GetSequencePlaybackRange(InSequencer))
	{
		KeySettings.StartFrame = Range->GetLowerBoundValue();
		KeySettings.EndFrame = Range->GetUpperBoundValue();
	}
	return KeySettings;
}

static TArray<UTickableTransformConstraint*> GetTransformConstraints(const TArray<TSharedPtr<FConstraintListItem>>& InItems)
{
	TArray<UTickableTransformConstraint*> Constraints;
	Constraints.Reserve(InItems.Num());
	for (const TSharedPtr<FConstraintListItem>& Item : InItems)
	{
		if (UTickableTransformConstraint* TransformConstraint = Item.IsValid() ? Cast<UTickableTransformConstraint>(Item->Constraint.Get()) : nullptr)
		{
			Constraints.Add(TransformConstraint);
		}
	}
	return Constraints;
}

/** @return Whether InSettings' custom range spans at least the focused sequence's playback range. */
static bool CoversSequencePlaybackRange(const FControlRig_ConstraintBakeSettings& InSettings, const TSharedPtr<ISequencer>& InSequencer)
{
	const TOptional<TRange<FFrameNumber>> Range = GetSequencePlaybackRange(InSequencer);
	if (!Range)
	{
		return false;
	}

	return InSettings.StartFrame <= Range->GetLowerBoundValue() && InSettings.EndFrame >= Range->GetUpperBoundValue();
}

static void RemoveConstraints(UWorld& InWorld, const TArray<UTickableTransformConstraint*>& InConstraints)
{
	FConstraintsManagerController& Controller = FConstraintsManagerController::Get(&InWorld);
	for (UTickableTransformConstraint* Constraint : InConstraints)
	{
		Controller.RemoveConstraint(Constraint);
	}
}
}

namespace UE::ControlRigEditor
{
FBakeConstraintsViewModel::FBakeConstraintsViewModel()
{
	// Restore the bake settings the user last used (persisted across sessions via the edit mode settings).
	const FControlRig_ConstraintsEditionRestoreState& RestoreState = UControlRigEditModeSettings::Get()->LastUIStates.ConstraintsEditionState;

	Settings = MakeShared<TStructOnScope<FControlRig_ConstraintBakeSettings>>();
	Settings->InitializeAs<FControlRig_ConstraintBakeSettings>(RestoreState.BakeSettings);
}

FBakeConstraintsViewModel::~FBakeConstraintsViewModel() = default;

void FBakeConstraintsViewModel::SetItemsToBake(TArray<TSharedPtr<FConstraintListItem>> InItemsToBake)
{
	ListItems = MoveTemp(InItemsToBake);
}

TWeakPtr<ISequencer> FBakeConstraintsViewModel::GetSequencer() const
{
	return AnimationEditMode::GetSequencer();
}

bool FBakeConstraintsViewModel::CanBake() const
{
	return !ListItems.IsEmpty() && Settings.IsValid() && GetSequencer().IsValid();
}

void FBakeConstraintsViewModel::Bake()
{
	if (!CanBake())
	{
		return;
	}

	UWorld* World = ConstraintsUtils::GetCurrentWorld();
	if (!World)
	{
		return;
	}

	TArray<UTickableTransformConstraint*> Constraints = BakeDetail::GetTransformConstraints(ListItems);
	if (Constraints.IsEmpty())
	{
		return;
	}

	const FControlRig_ConstraintBakeSettings& BakeSettings = *Settings->Get();
	const TSharedPtr<ISequencer> Sequencer = GetSequencer().Pin();
	const FBakingAnimationKeySettings KeySettings = BakeDetail::MakeEffectiveKeySettings(BakeSettings, Sequencer);

	// A custom range short of the sequence leaves frames unbaked, where deleting the constraint would lose its animation.
	const bool bDeleteConstraints = BakeSettings.bDeleteConstraintOnBake
		&& (!BakeSettings.bCustomRange || BakeDetail::CoversSequencePlaybackRange(BakeSettings, Sequencer));

	const FText TransactionText = bDeleteConstraints
		? LOCTEXT("BakeAndDeleteConstraints", "Bake And Delete Constraints")
		: LOCTEXT("BakeConstraints", "Bake Constraints");
	const FScopedTransaction Transaction(TransactionText);

	FConstraintBaker::BakeMultiple(World, Constraints, Sequencer, KeySettings);

	if (bDeleteConstraints)
	{
		BakeDetail::RemoveConstraints(*World, Constraints);
	}
}

void FBakeConstraintsViewModel::SaveSettingsToConfig() const
{
	if (!Settings.IsValid())
	{
		return;
	}

	UControlRigEditModeSettings* EditModeSettings = UControlRigEditModeSettings::Get();
	EditModeSettings->LastUIStates.ConstraintsEditionState.BakeSettings = *Settings->Get();
	EditModeSettings->SaveConfig();
}

void FBakeConstraintsViewModel::ResetRangeToSequencePlaybackRange()
{
	const TOptional<TRange<FFrameNumber>> Range = BakeDetail::GetSequencePlaybackRange(GetSequencer().Pin());
	if (!Settings.IsValid() || !Range)
	{
		return;
	}

	FControlRig_ConstraintBakeSettings& BakeSettings = *Settings->Get();
	BakeSettings.StartFrame = Range->GetLowerBoundValue();
	BakeSettings.EndFrame = Range->GetUpperBoundValue();
}
}

#undef LOCTEXT_NAMESPACE
