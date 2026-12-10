// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
/**
* Hold the View for the Snapper Widget
*/
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Tools/ControlRigSnapper.h"
#include "Misc/FrameNumber.h"
#include "IDetailsView.h"
#include "MovieSceneSequenceID.h"


class UControlRig;

/**
* Sequencer binding of an actor picked in the Snapper, cached so that the actor can be re-acquired if it gets
* destroyed and re-created.
*/
struct FControlRigSnapperActorBinding
{
	/** Binding that the actor was resolved from, invalid if the actor isn't bound in Sequencer. */
	FGuid ObjectBindingID;

	/** Sequence the binding lives in. */
	FMovieSceneSequenceID SequenceID = MovieSceneSequenceID::Root;

	/** Name of the picked component on the actor, so it can be found again on the re-created actor. */
	FName ComponentName = NAME_None;
};

class SControlRigSnapper : public SCompoundWidget
{
	SLATE_BEGIN_ARGS(SControlRigSnapper) {}

	SLATE_END_ARGS()
	~SControlRigSnapper();

	void Construct(const FArguments& InArgs);


private:

	void GetControlRigs(TArray<UControlRig*>& OutControlRigs) const;

	/*
	* Delegates and Helpers
	*/
	void ActorParentPicked(FActorForWorldTransforms Selection);
	void ActorParentSocketPicked(const FName SocketName, FActorForWorldTransforms Selection);
	void ActorParentComponentPicked(FName ComponentName, FActorForWorldTransforms Selection);
	void OnActivateSequenceChanged(FMovieSceneSequenceIDRef ID);

	FReply OnActorToSnapClicked();
	FReply OnParentToSnapToClicked();
	FText GetActorToSnapText();
	FText GetParentToSnapText();

	bool CanSwapChildrenAndParent() const;
	FReply OnSwapChildrenAndParentClicked();

	FReply OnStartFrameClicked();
	FReply OnEndFrameClicked();
	FText GetStartFrameToSnapText();
	FText GetEndFrameToSnapText();

	void ClearActors();
	void SetStartEndFrames();
	FReply OnSnapAnimationClicked();

	FControlRigSnapperSelection GetSelection(bool bGetAll);

	void RefreshActorBindings();

	//FControlRigSnapper  ControlRigSnapper;
	TSharedPtr<IDetailsView> SnapperDetailsView;

	FControlRigSnapperSelection ActorToSnap;
	FControlRigSnapperSelection ParentToSnap;

	TArray<FControlRigSnapperActorBinding> ActorToSnapBindings;
	TArray<FControlRigSnapperActorBinding> ParentToSnapBindings;

	FFrameNumber StartFrame;
	FFrameNumber EndFrame;

	FControlRigSnapper Snapper;

};

