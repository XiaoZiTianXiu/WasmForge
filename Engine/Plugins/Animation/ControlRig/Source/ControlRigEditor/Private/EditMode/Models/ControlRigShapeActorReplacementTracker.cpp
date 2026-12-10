// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigShapeActorReplacementTracker.h"

#include "ControlRigGizmoActor.h"
#include "EditMode/ControlRigEditMode.h"
#include "EditorModeManager.h"

namespace UE::ControlRigEditor
{
namespace ReplacementTrackerDetail
{
static FControlRigEditMode* GetControlRigEditMode()
{
	return static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
}
}

FControlRigShapeActorReplacementTracker::FControlRigShapeActorReplacementTracker()
{
	GLevelEditorModeTools().OnEditorModeIDChanged().AddRaw(this, &FControlRigShapeActorReplacementTracker::HandleEditorModeChanged);
	SubscribeToShapeActorRecreation();
}

FControlRigShapeActorReplacementTracker::~FControlRigShapeActorReplacementTracker()
{
	GLevelEditorModeTools().OnEditorModeIDChanged().RemoveAll(this);
	UnsubscribeFromShapeActorRecreation();
}

void FControlRigShapeActorReplacementTracker::HandleEditorModeChanged(const FName& ModeID, bool bIsEnteringMode)
{
	if (ModeID != FControlRigEditMode::ModeName)
	{
		return;
	}

	if (bIsEnteringMode)
	{
		SubscribeToShapeActorRecreation();
	}
	else
	{
		UnsubscribeFromShapeActorRecreation();
	}
}

void FControlRigShapeActorReplacementTracker::SubscribeToShapeActorRecreation()
{
	FControlRigEditMode* EditMode = ReplacementTrackerDetail::GetControlRigEditMode();
	if (!EditMode || SubscribedEditMode == EditMode)
	{
		return;
	}

	SubscribedEditMode = EditMode;
	EditMode->OnControlRigShapeActorsRecreated().AddRaw(this, &FControlRigShapeActorReplacementTracker::HandleShapeActorsRecreated);
}

void FControlRigShapeActorReplacementTracker::UnsubscribeFromShapeActorRecreation()
{
	if (!SubscribedEditMode)
	{
		return;
	}

	SubscribedEditMode->OnControlRigShapeActorsRecreated().RemoveAll(this);
	SubscribedEditMode = nullptr;
}

void FControlRigShapeActorReplacementTracker::AppendTrackedActors(TConstArrayView<AControlRigShapeActor*> InShapeActors)
{
	TrackedActors.Reserve(TrackedActors.Num() + InShapeActors.Num());
	for (AControlRigShapeActor* ShapeActor : InShapeActors)
	{
		if (!ShapeActor)
		{
			continue;
		}

		FTrackedActor& Tracked = TrackedActors.AddDefaulted_GetRef();
		Tracked.ShapeActorPath = FSoftObjectPath(ShapeActor);
		Tracked.ControlRig = ShapeActor->ControlRig;
		Tracked.ControlName = ShapeActor->ControlName;
	}
}

void FControlRigShapeActorReplacementTracker::ClearTrackedActors()
{
	TrackedActors.Reset();
}

void FControlRigShapeActorReplacementTracker::HandleShapeActorsRecreated()
{
	FControlRigEditMode* EditMode = ReplacementTrackerDetail::GetControlRigEditMode();
	if (!EditMode)
	{
		return;
	}

	TArray<FControlRigShapeActorReplaceData> ReplaceData;
	ReplaceData.Reserve(TrackedActors.Num());
	for (FTrackedActor& Tracked : TrackedActors)
	{
		UControlRig* ControlRig = Tracked.ControlRig.Get();
		AControlRigShapeActor* NewShapeActor = ControlRig ? EditMode->GetControlShapeFromControlName(ControlRig, Tracked.ControlName) : nullptr;
		ReplaceData.Add({ Tracked.ShapeActorPath, NewShapeActor });

		// Re-key so a subsequent recreation resolves from the new actor's path; a null path drops the entry below.
		Tracked.ShapeActorPath = NewShapeActor ? FSoftObjectPath(NewShapeActor) : FSoftObjectPath();
	}

	OnShapeActorsReplacedDelegate.Broadcast(ReplaceData);

	TrackedActors.RemoveAll([](const FTrackedActor& Tracked){ return Tracked.ShapeActorPath.IsNull(); });
}
}
