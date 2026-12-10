// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstraintCreationViewModel.h"

#include "ConstraintChannel.h"
#include "ConstraintsManager.h"
#include "ControlRig.h"
#include "ControlRigGizmoActor.h"
#include "ISequencer.h"
#include "LevelEditorViewport.h"
#include "MovieScene.h"
#include "ScopedTransaction.h"
#include "Channels/MovieSceneChannelData.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Constraints/MovieSceneConstraintChannelHelper.inl"
#include "Editor/Constraints/ConstraintCreationOptions.h"
#include "Editor/Constraints/ConstraintsUtils.h"
#include "Editor/Constraints/Data/Constrainable.h"
#include "Editor/Constraints/Data/ConstraintInfo.h"
#include "Sequencer/ControlRigParameterTrackEditor.h"
#include "Sequencer/EditModeAnimationUtil.h"
#include "Transform/TransformConstraint.h"
#include "Transform/TransformConstraintUtil.h"
#include "Transform/TransformableHandle.h"
#include "SControlRigDismissDependencyDialog.h"

#define LOCTEXT_NAMESPACE "ConstraintCreationViewModel"

namespace UE::ControlRigEditor
{
namespace CreationPrivate
{
// Returns the display label for InConstrainable (actor name, optionally suffixed with the socket), or empty text when unset.
static FText GetConstrainableLabel(const FControlRig_Constrainable& InConstrainable)
{
	const AActor* Actor = InConstrainable.GetActor();
	if (!Actor)
	{
		return FText::GetEmpty();
	}

	FString Label = Actor->GetActorLabel();
	if (InConstrainable.Socket != NAME_None)
	{
		Label = Label + TEXT(":") + InConstrainable.Socket.ToString();
	}
	return FText::FromString(Label);
}

// Gathers every existing transform constraint of InConstraintType that InChild is the child of (regardless of parent).
static void FindConstraintsOfType(
	const AActor* InChild,
	ETransformConstraintType InConstraintType,
	TArray<TWeakObjectPtr<UTickableTransformConstraint>>& OutConstraints)
{
	UWorld* World = ConstraintsUtils::GetCurrentWorld();
	if (!World)
	{
		return;
	}

	TArray<TWeakObjectPtr<UTickableConstraint>> Constraints;
	UE::TransformConstraintUtil::GetParentConstraints(World, InChild, Constraints);
	for (const TWeakObjectPtr<UTickableConstraint>& Constraint : Constraints)
	{
		UTickableTransformConstraint* TransformConstraint = Cast<UTickableTransformConstraint>(Constraint.Get());
		if (TransformConstraint && TransformConstraint->GetType() == static_cast<int64>(InConstraintType))
		{
			OutConstraints.Emplace(TransformConstraint);
		}
	}
}

// Returns InConstraint's earliest active-key frame, or its earliest active-key frame after InStrictlyAfter when that is set.
static TOptional<FFrameNumber> FindActiveFrame(
	const UTickableTransformConstraint* InConstraint,
	const TSharedPtr<ISequencer>& InSequencer,
	const TOptional<FFrameNumber>& InStrictlyAfter)
{
	const FConstraintSections Sections = FMovieSceneConstraintChannelHelper::GetConstraintSectionAndChannel(InConstraint, InSequencer);
	if (!Sections.ActiveChannel)
	{
		return TOptional<FFrameNumber>();
	}

	const TMovieSceneChannelData<const bool> ChannelData = Sections.ActiveChannel->ActiveChannel.GetData();
	const TArrayView<const FFrameNumber> Times = ChannelData.GetTimes();
	const TArrayView<const bool> Values = ChannelData.GetValues();
	for (int32 Index = 0; Index < Times.Num(); ++Index)
	{
		if (Values[Index] && (!InStrictlyAfter.IsSet() || Times[Index] > InStrictlyAfter.GetValue()))
		{
			return Times[Index];
		}
	}
	return TOptional<FFrameNumber>();
}

// Returns whether InConstraint's active channel keys it active at InFrame.
static bool IsActiveAtFrame(
	const UTickableTransformConstraint* InConstraint,
	const TSharedPtr<ISequencer>& InSequencer,
	const FFrameNumber InFrame)
{
	const FConstraintSections Sections = FMovieSceneConstraintChannelHelper::GetConstraintSectionAndChannel(InConstraint, InSequencer);
	if (!Sections.ActiveChannel)
	{
		return false;
	}

	bool bActive = false;
	Sections.ActiveChannel->ActiveChannel.Evaluate(InFrame, bActive);
	return bActive;
}

// Keys InConstraint inactive at InFrame and preserves its dynamic-offset flag.
static void DeactivateConstraint(
	const TSharedPtr<ISequencer>& InSequencer,
	UTickableTransformConstraint* InConstraint,
	const FFrameNumber InFrame)
{
	const bool bDynamicOffset = InConstraint->bDynamicOffset;
	FMovieSceneConstraintChannelHelper::SmartConstraintKey(InSequencer, InConstraint, TOptional<bool>(false), TOptional<FFrameNumber>(InFrame));
	InConstraint->bDynamicOffset = bDynamicOffset;
}

// Creates a constraint of InConstraintType between InChild and InParent, returning it (or nullptr on failure).
static UTickableTransformConstraint* CreateConstraint(
	AActor& InChild,
	const FControlRig_Constrainable& InParent,
	const ETransformConstraintType InConstraintType,
	const FSequencerCreationOptions& InOptions
	)
{
	UObject* Parent = InParent.GetObject();
	UWorld* World = ConstraintsUtils::GetCurrentWorld();
	if (!Parent || !(World))
	{
		return nullptr;
	}
	
	const AControlRigShapeActor* ChildActor = Cast<AControlRigShapeActor>(&InChild);
	const UControlRig* ControlRig = ChildActor ? ChildActor->ControlRig.Get() : nullptr;
	// Enable the dependency dialog when creating a constraint for children that are control rig controls
	TOptional<FControlRigDismissDependencyDialogGuard> DependencyDialogGuard = ControlRig 
		? FControlRigDismissDependencyDialogGuard(ControlRig->GetHierarchy()) : TOptional<FControlRigDismissDependencyDialogGuard>();
	const auto ValidDependency = [&DependencyDialogGuard](){ DependencyDialogGuard.Reset(); };
	
	const FScopedTransaction Transaction(LOCTEXT("CreateConstraintKey", "Create Constraint Key"));
	constexpr bool bMaintainOffset = true, bUseDefault = true;
	UTickableTransformConstraint* Constraint = TransformConstraintUtil::CreateAndAddFromObjects(
		World, Parent, InParent.Socket, &InChild, NAME_None, InConstraintType, bMaintainOffset, bUseDefault, ValidDependency
		);
	if (!Constraint)
	{
		return nullptr;
	}

	if (const TSharedPtr<ISequencer> Sequencer = ConstraintsUtils::GetSequencerChecked().Pin())
	{
		// AddConstraintToSequencer force-enables bDynamicOffset before baking compensation keys: the keys are written in
		// constraint-parent space, and only a dynamic-offset constraint feeds those keyed locals back in as its offset.
		const bool bDynamicOffsetBeforeKeying = Constraint->bDynamicOffset;
		FControlRigParameterTrackEditor::AddConstraintToSequencer(Sequencer, Constraint, InOptions);
		// Honor the creation-time choice: the keys stay, but a non-dynamic constraint holds its static offset instead of
		// consuming them. Only covers creation - keying the constraint again re-enables the flag with nothing restoring it.
		Constraint->bDynamicOffset = bDynamicOffsetBeforeKeying;
	}
	else
	{
		FConstraintsManagerController& Controller = FConstraintsManagerController::Get(World);
		Controller.StaticConstraintCreated(Constraint);
	}

	return Constraint;
}

// Deletes the child transform key one tick before each of InBoundaryFrames and resets each boundary key's interpolation.
static void CleanBoundaryCompensationKeys(
	const TSharedPtr<ISequencer>& InSequencer,
	const UTickableTransformConstraint* InConstraint,
	const TArray<FFrameNumber>& InBoundaryFrames)
{
	const UTransformableHandle* Handle = InConstraint->ChildTRSHandle;
	const FConstraintSections Sections = FMovieSceneConstraintChannelHelper::GetConstraintSectionAndChannel(InConstraint, InSequencer);
	if (InBoundaryFrames.IsEmpty() || !Handle || !Sections.ChildTransformSection)
	{
		return;
	}

	const TArrayView<FMovieSceneFloatChannel*> FloatChannels = Handle->GetFloatChannels(Sections.ChildTransformSection);
	const TArrayView<FMovieSceneDoubleChannel*> DoubleChannels = Handle->GetDoubleChannels(Sections.ChildTransformSection);
	const EMovieSceneKeyInterpolation KeyInterpolation = InSequencer->GetKeyInterpolation();
	for (const FFrameNumber& BoundaryFrame : InBoundaryFrames)
	{
		const FFrameNumber TimeMinusOne(BoundaryFrame - 1);
		if (FloatChannels.Num() > 0)
		{
			FMovieSceneConstraintChannelHelper::DeleteTransformKeys(FloatChannels, TimeMinusOne);
			FMovieSceneConstraintChannelHelper::ChangeKeyInterpolation(FloatChannels, BoundaryFrame, KeyInterpolation);
		}
		else if (DoubleChannels.Num() > 0)
		{
			FMovieSceneConstraintChannelHelper::DeleteTransformKeys(DoubleChannels, TimeMinusOne);
			FMovieSceneConstraintChannelHelper::ChangeKeyInterpolation(DoubleChannels, BoundaryFrame, KeyInterpolation);
		}
	}
}

// Removes the existing same-type constraints (baking their influence into the child keys) and creates InType as an
// infinite constraint that re-expresses those keys into its own space.
static UTickableTransformConstraint* CreateInfiniteConstraintOverExisting(
	const TSharedPtr<ISequencer>& InSequencer,
	AActor& InChild,
	const FControlRig_Constrainable& InParent,
	const ETransformConstraintType InConstraintType,
	const FSequencerCreationOptions& InOptions,
	const TArray<TWeakObjectPtr<UTickableTransformConstraint>>& InExisting)
{
	UWorld* World = ConstraintsUtils::GetCurrentWorld();
	if (!World)
	{
		return nullptr;
	}

	// Record the existing constraints' boundary frames for the sub-tick cleanup below.
	TArray<FFrameNumber> BoundaryFrames;
	for (const TWeakObjectPtr<UTickableTransformConstraint>& WeakExisting : InExisting)
	{
		const UTickableTransformConstraint* Existing = WeakExisting.Get();
		if (!Existing)
		{
			continue;
		}
		const FConstraintSections Sections = FMovieSceneConstraintChannelHelper::GetConstraintSectionAndChannel(Existing, InSequencer);
		if (Sections.ActiveChannel)
		{
			BoundaryFrames.Append(Sections.ActiveChannel->ActiveChannel.GetData().GetTimes());
		}
	}

	// Remove the existing constraints, baking their influence into the child's transform keys.
	FConstraintsManagerController& Controller = FConstraintsManagerController::Get(World);
	for (const TWeakObjectPtr<UTickableTransformConstraint>& WeakExisting : InExisting)
	{
		if (UTickableTransformConstraint* Existing = WeakExisting.Get())
		{
			constexpr bool bDoNotCompensate = false;
			Controller.RemoveConstraint(Existing, bDoNotCompensate);
		}
	}

	// Create the new infinite constraint, re-expressing the child's transform keys into its space.
	UTickableTransformConstraint* NewConstraint = CreateConstraint(InChild, InParent, InConstraintType, InOptions);
	if (!NewConstraint)
	{
		return nullptr;
	}

	// Remove the sub-tick keys left at the old constraint boundaries.
	CleanBoundaryCompensationKeys(InSequencer, NewConstraint, BoundaryFrames);
	return NewConstraint;
}
}

FConstraintCreationViewModel::FConstraintCreationViewModel(UControlRig_ConstraintCreationMainOptionsObject* InOptionsObject)
	: OptionsObject(InOptionsObject)
{
	GetConstraintCreationOptions()->OnConstraintTypeEdited().AddRaw(this, &FConstraintCreationViewModel::BroadcastRefreshConstraintOptions);
	
	// In our UX, the dynamic offset property should be enabled by default.
	for (UTickableTransformConstraint* Constraint : FConstraintInfo::GetConfigurableConstraints())
	{
		Constraint->bDynamicOffset = true;
	}
}

FConstraintCreationViewModel::~FConstraintCreationViewModel()
{
	if (UControlRig_ConstraintCreationMainOptionsObject* Options = GetConstraintCreationOptions())
	{
		Options->OnConstraintTypeEdited().RemoveAll(this);
	}
}

UTickableTransformConstraint* FConstraintCreationViewModel::GetConstraintOptionsObject()
{
	const ETransformConstraintType ConstraintType = GetConstraintCreationOptions()->GetOptions().Type;
	return FConstraintInfo::GetConfigurable(ConstraintType);
}

bool FConstraintCreationViewModel::AreChildrenSet() const
{
	const UControlRig_ConstraintCreationMainOptionsObject* Options = GetConstraintCreationOptions();
	if (!Options)
	{
		return false;
	}

	return Options->GetOptions().Child.Constrainables.ContainsByPredicate([](const FControlRig_Constrainable& InChild)
	{
		return InChild.GetActor() != nullptr;
	});
}

bool FConstraintCreationViewModel::IsParentSet() const
{
	const UControlRig_ConstraintCreationMainOptionsObject* Options = GetConstraintCreationOptions();
	return Options && Options->GetOptions().Parent.GetActor() != nullptr;
}

FText FConstraintCreationViewModel::GetChildLabel() const
{
	const UControlRig_ConstraintCreationMainOptionsObject* Options = GetConstraintCreationOptions();
	if (!Options)
	{
		return FText::GetEmpty();
	}

	TArray<FString> Labels;
	for (const FControlRig_Constrainable& Child : Options->GetOptions().Child.Constrainables)
	{
		const FText Label = CreationPrivate::GetConstrainableLabel(Child);
		if (!Label.IsEmpty())
		{
			Labels.Add(Label.ToString());
		}
	}
	return FText::FromString(FString::Join(Labels, TEXT(", ")));
}

FText FConstraintCreationViewModel::GetParentLabel() const
{
	const UControlRig_ConstraintCreationMainOptionsObject* Options = GetConstraintCreationOptions();
	return Options ? CreationPrivate::GetConstrainableLabel(Options->GetOptions().Parent) : FText::GetEmpty();
}

bool FConstraintCreationViewModel::CanConstraint(const FConstrainable& InChild) const
{
	// A constraint needs a valid child actor and a parent to constrain it to.
	return InChild.Actor.IsValid() && IsParentSet();
}

bool FConstraintCreationViewModel::CanSwapChildrenAndParent() const
{
	// A swap needs both operands: a parent and at least one child to trade it with.
	const UControlRig_ConstraintCreationMainOptionsObject* Options = GetConstraintCreationOptions();
	return Options && Options->GetOptions().Parent.GetActor() != nullptr && Options->GetOptions().Child.Num() > 0;
}

void FConstraintCreationViewModel::SwapChildrenAndParent()
{
	UControlRig_ConstraintCreationMainOptionsObject* Options = GetConstraintCreationOptions();
	if (!Options || !CanSwapChildrenAndParent())
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("SwapChildAndParent", "Swap constraint child and parent"));
	Options->Modify();

	// Children may hold several entries; only the last one trades places with the (single) parent.
	TArray<FControlRig_Constrainable> NewChildren = Options->GetOptions().Child.Constrainables;
	FControlRig_Constrainable NewParent = NewChildren.Last();
	NewChildren.Last() = Options->GetOptions().Parent;
	Options->SetChildrenAndParent(MoveTemp(NewChildren), MoveTemp(NewParent));
}

bool FConstraintCreationViewModel::CanCreateConstraintFromChildren() const
{
	return IsParentSet() && AreChildrenSet();
}

void FConstraintCreationViewModel::CreateConstraintFromChildren()
{
	const UControlRig_ConstraintCreationMainOptionsObject* Options = GetConstraintCreationOptions();
	if (!Options)
	{
		return;
	}
	
	const FScopedTransaction Transaction(LOCTEXT("CreateConstraintsKey", "Create Constraints"));
	for (const FControlRig_Constrainable& Child : Options->GetOptions().Child.Constrainables)
	{
		CreateConstraintFromChildActor(Child.GetActor());
	}

	OnConstraintCreatedDelegate.Broadcast();
}

void FConstraintCreationViewModel::CreateConstraint(const FConstrainable& InChild)
{
	CreateConstraintFromChildActor(InChild.Actor.Get());

	OnConstraintCreatedDelegate.Broadcast();
}

void FConstraintCreationViewModel::CreateConstraintFromChildActor(AActor* InChildActor)
{
	const UControlRig_ConstraintCreationMainOptionsObject* OptionsObj = GetConstraintCreationOptions();
	if (!InChildActor || !OptionsObj)
	{
		return;
	}

	const FControlRig_ConstraintCreationMainOptions& Options = OptionsObj->GetOptions();

	// Wrap the creation and the handoff keys in one transaction.
	const FScopedTransaction Transaction(LOCTEXT("CreateConstraintWithHandoff", "Create Constraint"));

	// Collect the child's existing same-type constraints before creating the new one.
	TArray<TWeakObjectPtr<UTickableTransformConstraint>> ExistingConstraints;
	CreationPrivate::FindConstraintsOfType(InChildActor, Options.Type, ExistingConstraints);

	const TSharedPtr<ISequencer> Sequencer = ConstraintsUtils::GetSequencerChecked().Pin();

	// For infinite creation, bake the existing same-type constraints out into the new constraint's space.
	if (Sequencer && !ExistingConstraints.IsEmpty() && Options.SequencerOptions.CreationTime == ECreationTime::Infinite)
	{
		CreationPrivate::CreateInfiniteConstraintOverExisting(Sequencer, *InChildActor, Options.Parent, Options.Type, Options.SequencerOptions, ExistingConstraints);
		return;
	}

	UTickableTransformConstraint* NewConstraint =
		CreationPrivate::CreateConstraint(*InChildActor, Options.Parent, Options.Type, Options.SequencerOptions);
	if (!NewConstraint)
	{
		return;
	}

	// Skip the handoff when there is no sequencer or no other same-type constraint.
	if (!Sequencer || ExistingConstraints.IsEmpty())
	{
		return;
	}

	// Take the handoff frame from the new constraint's first active key, falling back to the current frame.
	const FFrameRate TickResolution = Sequencer->GetFocusedTickResolution();
	const FFrameNumber CurrentFrame = Sequencer->GetLocalTime().ConvertTo(TickResolution).GetFrame();
	const FFrameNumber HandoffFrame = CreationPrivate::FindActiveFrame(NewConstraint, Sequencer, TOptional<FFrameNumber>()).Get(CurrentFrame);

	// Deactivate each existing constraint active at the handoff frame and record the earliest activation after it.
	TOptional<FFrameNumber> NextActiveFrame;
	for (const TWeakObjectPtr<UTickableTransformConstraint>& WeakExisting : ExistingConstraints)
	{
		UTickableTransformConstraint* Existing = WeakExisting.Get();
		if (!Existing)
		{
			continue;
		}

		if (CreationPrivate::IsActiveAtFrame(Existing, Sequencer, HandoffFrame))
		{
			CreationPrivate::DeactivateConstraint(Sequencer, Existing, HandoffFrame);
		}

		const TOptional<FFrameNumber> ExistingNextActive = CreationPrivate::FindActiveFrame(Existing, Sequencer, TOptional<FFrameNumber>(HandoffFrame));
		if (ExistingNextActive.IsSet() && (!NextActiveFrame.IsSet() || ExistingNextActive.GetValue() < NextActiveFrame.GetValue()))
		{
			NextActiveFrame = ExistingNextActive;
		}
	}

	// Turn the new constraint off at the earliest activation of another same-type constraint.
	if (NextActiveFrame.IsSet())
	{
		CreationPrivate::DeactivateConstraint(Sequencer, NewConstraint, NextActiveFrame.GetValue());
	}
}

UControlRig_ConstraintCreationMainOptionsObject* FConstraintCreationViewModel::GetConstraintCreationOptions()
{
	return OptionsObject.Get();
}

const UControlRig_ConstraintCreationMainOptionsObject* FConstraintCreationViewModel::GetConstraintCreationOptions() const
{
	return OptionsObject.Get();
}
}

#undef LOCTEXT_NAMESPACE
