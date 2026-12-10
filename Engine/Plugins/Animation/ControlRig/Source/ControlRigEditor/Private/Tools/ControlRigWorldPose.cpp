// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Tools/ControlRigWorldPose.h"

#include "ControlRig.h"
#include "IControlRigObjectBinding.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyElements.h"
#include "Tools/EvaluateSequencerTools.h"
#include "Sequencer/ControlRigSelectedKeys.h"
#include "Sequencer/ControlRigParameterTrackEditor.h"
#include "EditMode/ControlRigEditMode.h"
#include "ActorForWorldTransforms.h"
#include "MovieSceneToolHelpers.h"
#include "SequencerBakingSetupRestore.h"
#include "ISequencer.h"
#include "GameFramework/Actor.h"
#include "Components/SceneComponent.h"

namespace UE::ControlRigEditor::WorldPose
{
	//control globals are in the space of the component the rig is bound to (the skeletal mesh component), so true
	//world space is ControlGlobal * ComponentToWorld - which includes the component's offset under the actor root and
	//every attach parent above it. Using the actor transform instead drops that offset.
	static USceneComponent* GetBoundComponent(UControlRig* InControlRig)
	{
		if (InControlRig)
		{
			if (const TSharedPtr<IControlRigObjectBinding> Binding = InControlRig->GetObjectBinding())
			{
				return Cast<USceneComponent>(Binding->GetBoundObject());
			}
		}
		return nullptr;
	}

	//only spatial controls have a meaningful world transform; float/bool/integer/vector2D controls are skipped
	static bool IsSpatialControl(ERigControlType InControlType)
	{
		switch (InControlType)
		{
		case ERigControlType::Transform:
		case ERigControlType::TransformNoScale:
		case ERigControlType::EulerTransform:
		case ERigControlType::Position:
		case ERigControlType::Rotator:
		case ERigControlType::Scale:
			return true;
		default:
			return false;
		}
	}

	// True for animatable spatial controls whose shape is currently visible in the viewport (excludes channels, bools,
	// and controls the rig hides, e.g. FK controls while in IK).
	static bool IsViewportControl(URigHierarchy* InHierarchy, FRigControlElement* InControlElement)
	{
		if (!InHierarchy->IsAnimatable(InControlElement) || !IsSpatialControl(InHierarchy->GetControlType(InControlElement)))
		{
			return false;
		}
		return InHierarchy->GetControlSettingsShapeData(InControlElement).IsVisible(InHierarchy->GetControlSettingsTopology(InControlElement));
	}

	// Walks the active parent chain past nulls/bones and returns the first control found, or NAME_None.
	static FName FindNearestControlAncestor(URigHierarchy* InHierarchy, const FRigControlElement* InControlElement)
	{
		const FRigBaseElement* Parent = InHierarchy->GetActiveParent(InControlElement);
		while (Parent)
		{
			if (Parent->GetKey().Type == ERigElementType::Control)
			{
				return Parent->GetFName();
			}
			Parent = InHierarchy->GetActiveParent(Parent);
		}
		return NAME_None;
	}

	// Orders the controls to paste: the rig's hierarchy order (InControls comes from GetControlsInOrder), which places
	// bones and module spaces before the controls under them.
	static TArray<FName> GetPasteOrder(URigHierarchy* InHierarchy, const TArray<FRigControlElement*>& InControls)
	{
		TArray<FName> PasteOrder;
		PasteOrder.Reserve(InControls.Num());
		for (const FRigControlElement* ControlElement : InControls)
		{
			PasteOrder.Add(ControlElement->GetFName());
		}
		return PasteOrder;
	}

	// Controls driven by a proxy control (listed in another control's DrivenControls).
	static TSet<FRigElementKey> GetDrivenControls(URigHierarchy* InHierarchy)
	{
		TSet<FRigElementKey> DrivenControls;
		for (FRigControlElement* ControlElement : InHierarchy->GetElementsOfType<FRigControlElement>())
		{
			DrivenControls.Append(InHierarchy->GetControlSettingsData(ControlElement).DrivenControls);
		}
		return DrivenControls;
	}

	// True when the control should restore its saved local transform instead of its saved world transform.
	static bool ShouldPasteLocal(URigHierarchy* InHierarchy, const FRigControlElement* InControlElement, const FControlRigWorldPoseControl& InSaved, const TSet<FName>& InPastedControls)
	{
		if (InHierarchy->GetActiveParent(InControlElement->GetKey()) != InSaved.ActiveParent)
		{
			return false;
		}
		const FName Ancestor = FindNearestControlAncestor(InHierarchy, InControlElement);
		return Ancestor != NAME_None && InPastedControls.Contains(Ancestor);
	}

	// The relative-paste anchor's world transform in the saved pose and at the frame being pasted.
	struct FAnchorWorlds
	{
		FTransform Saved;
		FTransform Current;
	};

	// Applies one saved control: its local transform when its control ancestor is also pasted, otherwise its world transform
	// (moved by the anchor's saved-to-current change when InAnchorWorlds is set) converted to a local value. A world-path
	// conversion first evaluates the rig if anything was set since the last evaluate, so rig-graph-driven parents reflect the
	// controls already pasted. Constrained controls go through the constraint-aware setter.
	static void ApplySavedControl(UControlRig* InControlRig, FRigControlElement* InControlElement, const FControlRigWorldPoseControl& InSaved,
		const FTransform& InParentWorld, const FAnchorWorlds* InAnchorWorlds, const TSet<FName>& InPastedControls, const FRigControlModifiedContext& InContext, bool& bInOutRigDirty)
	{
		URigHierarchy* Hierarchy = InControlRig->GetHierarchy();
		const FName ControlName = InControlElement->GetFName();

		FTransform LocalTransform = InSaved.Local;
		if (!ShouldPasteLocal(Hierarchy, InControlElement, InSaved, InPastedControls))
		{
			if (bInOutRigDirty)
			{
				InControlRig->Evaluate_AnyThread();
				bInOutRigDirty = false;
			}
			const FTransform TargetWorld = InAnchorWorlds
				? InSaved.World.GetRelativeTransform(InAnchorWorlds->Saved) * InAnchorWorlds->Current
				: InSaved.World;
			const FTransform RigGlobal = TargetWorld.GetRelativeTransform(InParentWorld);
			const FRigControlValue Value = InControlRig->GetControlValueFromGlobalTransform(ControlName, RigGlobal, ERigTransformType::CurrentGlobal);
			const FControlSettingsTopology& Settings = Hierarchy->GetControlSettingsTopology(InControlElement);
			LocalTransform = Value.GetAsTransform(Settings.ControlType, Settings.PrimaryAxis);
		}
		else if (InControlRig->IsAdditive())
		{
			//additive rigs store the value as a delta on top of the backwards-solve pose
			const FRigPose& AnimPose = InControlRig->GetControlsAfterBackwardsSolve();
			const int32 AnimPoseIndex = AnimPose.GetIndex(InControlElement->GetKey());
			if (AnimPoseIndex != INDEX_NONE)
			{
				LocalTransform = InSaved.Local.GetRelativeTransform(AnimPose[AnimPoseIndex].LocalTransform);
			}
		}

		// Sets the transform with undo through the active constraint when there is one, otherwise directly.
		if (!UE::AIE::FSetTransformHelpers::SetConstrainedTransform(LocalTransform, InControlRig, InControlElement, InContext))
		{
			InControlRig->SetControlLocalTransform(ControlName, LocalTransform, /*bNotify*/true, InContext, /*bSetupUndo*/true, /*bFixEulerFlips*/true);
		}
		bInOutRigDirty = true;
	}

	// Keys the given controls in one batched pass per channel mask (AutoKey keys only when auto-key is on); returns false when
	// no Control Rig track editor is active.
	static bool KeyControlsBatched(UControlRig* InControlRig, const TMap<FName, EControlRigContextChannelToKey>& InControlMasks, float InLocalTime, ESequencerKeyMode InKeyMode)
	{
		FControlRigParameterTrackEditor* TrackEditor = FControlRigParameterTrackEditor::CurrentEditor;
		const TSharedPtr<IControlRigObjectBinding> Binding = InControlRig->GetObjectBinding();
		UObject* BoundObject = Binding.IsValid() ? Binding->GetBoundObject() : nullptr;
		if (!TrackEditor || !BoundObject)
		{
			return false;
		}

		TMap<uint32, TArray<FControlRigKeyAddParams>> ParamsByMask;
		for (const TPair<FName, EControlRigContextChannelToKey>& ControlMask : InControlMasks)
		{
			if (FRigControlElement* ControlElement = InControlRig->FindControl(ControlMask.Key))
			{
				FControlRigKeyAddParams Param;
				Param.RigControlName = ControlMask.Key;
				Param.ControlElement = ControlElement;
				ParamsByMask.FindOrAdd((uint32)ControlMask.Value).Add(Param);
			}
		}

		const FName RigName(*InControlRig->GetName());
		for (TPair<uint32, TArray<FControlRigKeyAddParams>>& MaskGroup : ParamsByMask)
		{
			TrackEditor->AddControlKeys(BoundObject, InControlRig, RigName, MaskGroup.Value, (EControlRigContextChannelToKey)MaskGroup.Key,
				InKeyMode, InLocalTime);
		}
		return true;
	}

	// Returns the rig's own saved poses, else those of a saved rig of the same class (pasted by control name), else null.
	static const TArray<FControlRigControlsWorldPose>* FindPosesForRig(const TMap<TWeakObjectPtr<UControlRig>, TArray<FControlRigControlsWorldPose>>& InStoredPoses, UControlRig* InControlRig)
	{
		if (!InControlRig)
		{
			return nullptr;
		}
		if (const TArray<FControlRigControlsWorldPose>* OwnPoses = InStoredPoses.Find(InControlRig))
		{
			return OwnPoses;
		}
		for (const TPair<TWeakObjectPtr<UControlRig>, TArray<FControlRigControlsWorldPose>>& RigPoses : InStoredPoses)
		{
			const UControlRig* SavedRig = RigPoses.Key.Get();
			if (SavedRig && !RigPoses.Value.IsEmpty() && SavedRig->GetClass() == InControlRig->GetClass())
			{
				return &RigPoses.Value;
			}
		}
		return nullptr;
	}

	// Captures every viewport control's world transform (rig global * InParentWorld), local transform and active parent;
	// controls in InKeyedMasks record their selected channels.
	static FControlRigControlsWorldPose CaptureWorldPose(UControlRig* InControlRig, const FTransform& InParentWorld, const TMap<FName, EControlRigContextChannelToKey>* InKeyedMasks)
	{
		URigHierarchy* Hierarchy = InControlRig->GetHierarchy();
		FControlRigControlsWorldPose Pose;
		const TSet<FRigElementKey> DrivenControls = GetDrivenControls(Hierarchy);
		TArray<FRigControlElement*> SortedControls;
		InControlRig->GetControlsInOrder(SortedControls);
		for (FRigControlElement* ControlElement : SortedControls)
		{
			if (DrivenControls.Contains(ControlElement->GetKey()) || !IsViewportControl(Hierarchy, ControlElement))
			{
				continue;
			}
			const FName ControlName = ControlElement->GetFName();
			FControlRigWorldPoseControl& Saved = Pose.Controls.Add(ControlName);
			Saved.World = InControlRig->GetControlGlobalTransform(ControlName) * InParentWorld;
			Saved.Local = Hierarchy->GetTransform(ControlElement, ERigTransformType::CurrentLocal);
			Saved.ActiveParent = Hierarchy->GetActiveParent(ControlElement->GetKey());
			if (const EControlRigContextChannelToKey* KeyedMask = InKeyedMasks ? InKeyedMasks->Find(ControlName) : nullptr)
			{
				Saved.ChannelMask = *KeyedMask;
			}
		}
		return Pose;
	}

	// Returns the bound component's world transform at each frame: the actor's world at that frame times the component's
	// current offset within the actor (or the component's current world when it has no owner).
	static TMap<FFrameNumber, FTransform> GetComponentWorldByFrame(ISequencer* InSequencer, const USceneComponent* InComponent, const TArray<FFrameNumber>& InFrames)
	{
		const FTransform CurrentComponentWorld = InComponent->GetComponentTransform();
		FTransform ComponentInActor = CurrentComponentWorld;
		TArray<FTransform> ActorWorldTransforms;
		if (AActor* Actor = InComponent->GetOwner())
		{
			//GetActorWorldTransforms can't be asked for the component directly: with Actor set it returns the actor root,
			//and a component-only selection returns identity when there is no transform track
			ComponentInActor = CurrentComponentWorld.GetRelativeTransform(Actor->GetActorTransform());
			FActorForWorldTransforms ActorSelection;
			ActorSelection.Actor = Actor;
			MovieSceneToolHelpers::GetActorWorldTransforms(InSequencer, ActorSelection, InFrames, ActorWorldTransforms);
		}

		TMap<FFrameNumber, FTransform> ComponentWorldByFrame;
		for (int32 FrameIndex = 0; FrameIndex < InFrames.Num(); ++FrameIndex)
		{
			ComponentWorldByFrame.Add(InFrames[FrameIndex], ActorWorldTransforms.IsValidIndex(FrameIndex)
				? ComponentInActor * ActorWorldTransforms[FrameIndex]
				: CurrentComponentWorld);
		}
		return ComponentWorldByFrame;
	}

	// True when the control is the relative-paste anchor (which is never pasted).
	static bool IsAnchorControl(const FControlRigWorldPoseAnchor* InAnchor, const UControlRig* InControlRig, const FName& InControlName)
	{
		return InAnchor && InAnchor->ControlRig.Get() == InControlRig && InAnchor->ControlName == InControlName;
	}

	// The anchor's current world transform (rig global * bound component world); unset when the anchor's rig or component is gone.
	static TOptional<FTransform> GetAnchorCurrentWorld(const FControlRigWorldPoseAnchor& InAnchor)
	{
		UControlRig* AnchorRig = InAnchor.ControlRig.Get();
		const USceneComponent* AnchorComponent = GetBoundComponent(AnchorRig);
		if (!AnchorComponent || !AnchorRig->FindControl(InAnchor.ControlName))
		{
			return TOptional<FTransform>();
		}
		return AnchorRig->GetControlGlobalTransform(InAnchor.ControlName) * AnchorComponent->GetComponentTransform();
	}

	// The anchor's world transform at each frame, evaluating the anchor's rig there; empty when the anchor's rig or component is gone.
	static TMap<FFrameNumber, FTransform> GetAnchorWorldByFrame(ISequencer* InSequencer, const FControlRigWorldPoseAnchor& InAnchor, const TArray<FFrameNumber>& InFrames)
	{
		TMap<FFrameNumber, FTransform> AnchorWorldByFrame;
		UControlRig* AnchorRig = InAnchor.ControlRig.Get();
		const USceneComponent* AnchorComponent = GetBoundComponent(AnchorRig);
		if (!AnchorComponent || !AnchorRig->FindControl(InAnchor.ControlName))
		{
			return AnchorWorldByFrame;
		}

		const TMap<FFrameNumber, FTransform> ComponentWorldByFrame = GetComponentWorldByFrame(InSequencer, AnchorComponent, InFrames);
		bool bFirstFrame = true;
		for (const FFrameNumber& Frame : InFrames)
		{
			UE::AIE::FEvalHelpers::EvaluateControlRigAtFrame(InSequencer, AnchorRig, Frame, /*bDoubleEvaluate*/bFirstFrame);
			bFirstFrame = false;
			AnchorWorldByFrame.Add(Frame, AnchorRig->GetControlGlobalTransform(InAnchor.ControlName) * ComponentWorldByFrame.FindRef(Frame));
		}
		return AnchorWorldByFrame;
	}

	// The anchor's pasted world per saved frame for a selected-keys save: its actual world at the earliest saved frame's
	// destination (saved frame + InFrameOffset), then each saved frame-to-frame change applied on top of the previous result.
	// OutFirstFrame is that earliest saved frame (where the anchor keeps its actual world and is not pasted).
	static TMap<FFrameNumber, FTransform> GetAnchorWorldBySavedFrame(ISequencer* InSequencer, const FControlRigWorldPoseAnchor& InAnchor,
		const TArray<FControlRigControlsWorldPose>& InAnchorPoses, const FFrameNumber& InFrameOffset, TOptional<FFrameNumber>& OutFirstFrame)
	{
		TMap<FFrameNumber, FTransform> AnchorWorldBySavedFrame;
		OutFirstFrame.Reset();

		// The anchor's saved world at each saved frame, earliest first.
		TArray<TPair<FFrameNumber, FTransform>> SavedAnchorWorlds;
		for (const FControlRigControlsWorldPose& Pose : InAnchorPoses)
		{
			const FControlRigWorldPoseControl* SavedAnchor = Pose.Controls.Find(InAnchor.ControlName);
			if (Pose.Frame.IsSet() && SavedAnchor)
			{
				SavedAnchorWorlds.Emplace(Pose.Frame.GetValue(), SavedAnchor->World);
			}
		}
		if (SavedAnchorWorlds.IsEmpty())
		{
			return AnchorWorldBySavedFrame;
		}
		SavedAnchorWorlds.Sort([](const TPair<FFrameNumber, FTransform>& A, const TPair<FFrameNumber, FTransform>& B) { return A.Key < B.Key; });

		const FFrameNumber FirstDestFrame = SavedAnchorWorlds[0].Key + InFrameOffset;
		const TMap<FFrameNumber, FTransform> FirstAnchorWorld = GetAnchorWorldByFrame(InSequencer, InAnchor, TArray<FFrameNumber>({ FirstDestFrame }));
		const FTransform* FirstWorld = FirstAnchorWorld.Find(FirstDestFrame);
		if (!FirstWorld)
		{
			return AnchorWorldBySavedFrame;
		}

		OutFirstFrame = SavedAnchorWorlds[0].Key;
		FTransform PastedWorld = *FirstWorld;
		AnchorWorldBySavedFrame.Add(SavedAnchorWorlds[0].Key, PastedWorld);
		for (int32 Index = 1; Index < SavedAnchorWorlds.Num(); ++Index)
		{
			PastedWorld = SavedAnchorWorlds[Index].Value.GetRelativeTransform(SavedAnchorWorlds[Index - 1].Value) * PastedWorld;
			AnchorWorldBySavedFrame.Add(SavedAnchorWorlds[Index].Key, PastedWorld);
		}
		return AnchorWorldBySavedFrame;
	}

	// Applies the saved pose to the masked controls in parent-first order, unkeyed twice with an evaluate after each pass
	// (Evaluate_AnyThread re-solves from the values just set), then keys each control's channels at InLocalTime with InKeyMode.
	// InAnchorWorlds, when set, keeps each world-pasted control's saved offset from the anchor.
	static void ApplyPoseAndKey(UControlRig* InControlRig, const FControlRigControlsWorldPose& InPose, const TMap<FName, EControlRigContextChannelToKey>& InControlMasks,
		const FTransform& InParentWorld, const FAnchorWorlds* InAnchorWorlds, float InLocalTime, ESequencerKeyMode InKeyMode)
	{
		URigHierarchy* Hierarchy = InControlRig->GetHierarchy();

		// Collects the masked viewport-visible controls that are in the saved pose, in paste order.
		TArray<FRigControlElement*> ControlsToPaste;
		TMap<FName, EControlRigContextChannelToKey> PastedMasks;
		TArray<FRigControlElement*> SortedControls;
		InControlRig->GetControlsInOrder(SortedControls);
		for (FRigControlElement* ControlElement : SortedControls)
		{
			const FName ControlName = ControlElement->GetFName();
			const EControlRigContextChannelToKey* ControlMask = InControlMasks.Find(ControlName);
			if (ControlMask && InPose.Controls.Contains(ControlName) && IsViewportControl(Hierarchy, ControlElement))
			{
				ControlsToPaste.Add(ControlElement);
				PastedMasks.Add(ControlName, *ControlMask);
			}
		}
		if (ControlsToPaste.IsEmpty())
		{
			return;
		}
		const TArray<FName> PasteOrder = GetPasteOrder(Hierarchy, ControlsToPaste);
		TSet<FName> PastedControls;
		PastedControls.Append(PasteOrder);

		auto ApplyPose = [InControlRig, &InPose, &InParentWorld, InAnchorWorlds, &PasteOrder, &PastedControls, &PastedMasks, InLocalTime](EControlRigSetKey InSetKey)
		{
			FRigControlModifiedContext Context(InSetKey);
			Context.LocalTime = InLocalTime;
			bool bRigDirty = false;
			for (const FName& ControlName : PasteOrder)
			{
				if (FRigControlElement* ControlElement = InControlRig->FindControl(ControlName))
				{
					Context.KeyMask = (uint32)PastedMasks.FindChecked(ControlName);
					ApplySavedControl(InControlRig, ControlElement, InPose.Controls[ControlName], InParentWorld, InAnchorWorlds, PastedControls, Context, bRigDirty);
				}
			}
		};

		ApplyPose(EControlRigSetKey::Never);
		InControlRig->Evaluate_AnyThread();
		ApplyPose(EControlRigSetKey::Never);
		InControlRig->Evaluate_AnyThread();

		if (!KeyControlsBatched(InControlRig, PastedMasks, InLocalTime, InKeyMode))
		{
			ApplyPose(InKeyMode == ESequencerKeyMode::ManualKeyForced ? EControlRigSetKey::Always : EControlRigSetKey::DoNotCare);
		}
	}

	// Suppresses per-frame broadcasts, gizmo/pose refresh ("flashing") and spawnable churn while sampling many frames, as
	// MirrorControlsOnKeys does.
	struct FFrameSamplingScope
	{
		explicit FFrameSamplingScope(const TSharedPtr<ISequencer>& InSequencer)
			: Sequencer(InSequencer)
			, SpawnableRestoreState(InSequencer->GetSharedPlaybackState())
			, BakingSetupRestore(Sequencer)
		{
			Sequencer->EnterSilentMode();
		}

		~FFrameSamplingScope()
		{
			Sequencer->ExitSilentMode();
		}

		TSharedPtr<ISequencer> Sequencer;
		FControlRigEditMode::FTurnOffPosePoseUpdate TurnOffPoseUpdate;
		FAllSpawnableRestoreState SpawnableRestoreState;
		UE::Sequencer::FSequencerBakingSetupRestore BakingSetupRestore;
	};
}

void FControlRigWorldPoseController::SaveWholeWorldPose(const TArray<UControlRig*>& InControlRigs, const TArray<UControlRig*>& InSelectedControlRigs, const TSharedPtr<ISequencer>& InSequencer)
{
	//selected keys win (Curve Editor first, then Sequencer); with nothing keyed we save InSelectedControlRigs now
	FControlRigSelectedKeysResult Keys;
	if (InSequencer.IsValid() && InControlRigs.Num() > 0)
	{
		Keys = FControlRigSelectedKeys::Gather(InSequencer, InControlRigs);
	}
	if (!Keys.HasAnyKeys() && InSelectedControlRigs.IsEmpty())
	{
		return;
	}

	StoredPoses.Reset();
	bSavedOnKeys = false;
	if (Keys.HasAnyKeys())
	{
		SaveOnKeys(InControlRigs, InSequencer, Keys);
	}
	else
	{
		SaveAtCurrentTime(InSelectedControlRigs);
	}
}

void FControlRigWorldPoseController::SaveAtCurrentTime(const TArray<UControlRig*>& InControlRigs)
{
	using namespace UE::ControlRigEditor::WorldPose;

	for (UControlRig* ControlRig : InControlRigs)
	{
		const USceneComponent* Component = GetBoundComponent(ControlRig);
		if (!ControlRig || !ControlRig->GetHierarchy() || !Component)
		{
			continue;
		}
		FControlRigControlsWorldPose RigPose = CaptureWorldPose(ControlRig, Component->GetComponentTransform(), nullptr);
		if (RigPose.HasPose())
		{
			StoredPoses.FindOrAdd(ControlRig).Add(MoveTemp(RigPose));
		}
	}
}

void FControlRigWorldPoseController::SaveOnKeys(const TArray<UControlRig*>& InControlRigs, const TSharedPtr<ISequencer>& InSequencer, const FControlRigSelectedKeysResult& InKeys)
{
	using namespace UE::ControlRigEditor::WorldPose;

	if (!InSequencer.IsValid() || !InKeys.HasAnyKeys())
	{
		return;
	}
	bSavedOnKeys = true;

	{
		const FFrameSamplingScope SamplingScope(InSequencer);
		for (UControlRig* ControlRig : InControlRigs)
		{
			const TMap<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>* Frames = InKeys.RigToFrameToControlMask.Find(ControlRig);
			const USceneComponent* Component = GetBoundComponent(ControlRig);
			if (!ControlRig || !ControlRig->GetHierarchy() || !Frames || Frames->Num() == 0 || !Component)
			{
				continue;
			}

			TArray<FFrameNumber> SortedFrames;
			Frames->GenerateKeyArray(SortedFrames);
			SortedFrames.Sort();
			const TMap<FFrameNumber, FTransform> ParentWorldByFrame = GetComponentWorldByFrame(InSequencer.Get(), Component, SortedFrames);

			bool bFirstFrame = true;
			for (const FFrameNumber& Frame : SortedFrames)
			{
				//evaluate the rig at this key frame, then capture its pose there
				UE::AIE::FEvalHelpers::EvaluateControlRigAtFrame(InSequencer.Get(), ControlRig, Frame, /*bDoubleEvaluate*/bFirstFrame);
				bFirstFrame = false;

				FControlRigControlsWorldPose RigPose = CaptureWorldPose(ControlRig, ParentWorldByFrame.FindRef(Frame), &Frames->FindChecked(Frame));
				if (RigPose.HasPose())
				{
					RigPose.Frame = Frame;
					StoredPoses.FindOrAdd(ControlRig).Add(MoveTemp(RigPose));
				}
			}
		}
	}

	//sampling never moved the playhead; refresh the rig at the current time
	InSequencer->ForceEvaluate();
}

bool FControlRigWorldPoseController::HasPose() const
{
	for (const TPair<TWeakObjectPtr<UControlRig>, TArray<FControlRigControlsWorldPose>>& RigPoses : StoredPoses)
	{
		if (RigPoses.Key.IsValid() && !RigPoses.Value.IsEmpty())
		{
			return true;
		}
	}
	return false;
}

void FControlRigWorldPoseController::PasteSelectedWorldPose(const TArray<UControlRig*>& InControlRigs, const TSharedPtr<ISequencer>& InSequencer, bool bPasteEntirePose)
{
	Paste(InControlRigs, InSequencer, nullptr, bPasteEntirePose);
}

void FControlRigWorldPoseController::PasteSelectedWorldPoseRelative(const TArray<UControlRig*>& InControlRigs, const TSharedPtr<ISequencer>& InSequencer)
{
	const FControlRigWorldPoseAnchor Anchor = FindRelativeAnchor(InControlRigs);
	if (Anchor.IsValid())
	{
		Paste(InControlRigs, InSequencer, &Anchor, /*bPasteEntirePose*/false);
	}
}

FControlRigWorldPoseAnchor FControlRigWorldPoseController::FindRelativeAnchor(const TArray<UControlRig*>& InControlRigs)
{
	using namespace UE::ControlRigEditor::WorldPose;

	for (int32 RigIndex = InControlRigs.Num() - 1; RigIndex >= 0; --RigIndex)
	{
		UControlRig* ControlRig = InControlRigs[RigIndex];
		URigHierarchy* Hierarchy = ControlRig ? ControlRig->GetHierarchy() : nullptr;
		if (!Hierarchy)
		{
			continue;
		}
		//selected keys come back in the order they were selected; the anchor is the last one a world pose saves
		const TArray<FRigElementKey> SelectedControls = Hierarchy->GetSelectedKeys(ERigElementType::Control);
		const TSet<FRigElementKey> DrivenControls = GetDrivenControls(Hierarchy);
		for (int32 SelectedIndex = SelectedControls.Num() - 1; SelectedIndex >= 0; --SelectedIndex)
		{
			FRigControlElement* ControlElement = Hierarchy->Find<FRigControlElement>(SelectedControls[SelectedIndex]);
			if (ControlElement && !DrivenControls.Contains(ControlElement->GetKey()) && IsViewportControl(Hierarchy, ControlElement))
			{
				FControlRigWorldPoseAnchor Anchor;
				Anchor.ControlRig = ControlRig;
				Anchor.ControlName = ControlElement->GetFName();
				return Anchor;
			}
		}
	}
	return FControlRigWorldPoseAnchor();
}

TOptional<FTransform> FControlRigWorldPoseController::FindAnchorSavedWorld(const FControlRigWorldPoseAnchor& InAnchor, const TOptional<FFrameNumber>& InFrame) const
{
	using namespace UE::ControlRigEditor::WorldPose;

	if (const TArray<FControlRigControlsWorldPose>* AnchorPoses = FindPosesForRig(StoredPoses, InAnchor.ControlRig.Get()))
	{
		for (const FControlRigControlsWorldPose& Pose : *AnchorPoses)
		{
			if (Pose.Frame == InFrame)
			{
				if (const FControlRigWorldPoseControl* SavedAnchor = Pose.Controls.Find(InAnchor.ControlName))
				{
					return SavedAnchor->World;
				}
			}
		}
	}
	return TOptional<FTransform>();
}

void FControlRigWorldPoseController::Paste(const TArray<UControlRig*>& InControlRigs, const TSharedPtr<ISequencer>& InSequencer, const FControlRigWorldPoseAnchor* InAnchor,
	bool bPasteEntirePose)
{
	if (!HasPose())
	{
		return;
	}

	if (bSavedOnKeys)
	{
		PasteFramesFromCurrentTime(InControlRigs, InSequencer, InAnchor, bPasteEntirePose);
		return;
	}

	//selected keys win (Curve Editor first, then Sequencer); with nothing keyed we paste the selected controls now
	FControlRigSelectedKeysResult Keys;
	if (InSequencer.IsValid() && InControlRigs.Num() > 0)
	{
		Keys = FControlRigSelectedKeys::Gather(InSequencer, InControlRigs);
	}
	if (Keys.HasAnyKeys())
	{
		PasteOnKeys(InControlRigs, InSequencer, Keys, InAnchor);
	}
	else
	{
		PasteAtCurrentTime(InControlRigs, InAnchor, bPasteEntirePose);
	}
}

void FControlRigWorldPoseController::PasteAtCurrentTime(const TArray<UControlRig*>& InControlRigs, const FControlRigWorldPoseAnchor* InAnchor, bool bPasteEntirePose)
{
	using namespace UE::ControlRigEditor::WorldPose;

	//the anchor's saved and current world, read before anything is pasted
	FAnchorWorlds AnchorWorlds;
	if (InAnchor)
	{
		const TOptional<FTransform> AnchorSaved = FindAnchorSavedWorld(*InAnchor, TOptional<FFrameNumber>());
		const TOptional<FTransform> AnchorCurrent = GetAnchorCurrentWorld(*InAnchor);
		if (!AnchorSaved.IsSet() || !AnchorCurrent.IsSet())
		{
			return;
		}
		AnchorWorlds.Saved = AnchorSaved.GetValue();
		AnchorWorlds.Current = AnchorCurrent.GetValue();
	}

	for (UControlRig* ControlRig : InControlRigs)
	{
		const USceneComponent* Component = GetBoundComponent(ControlRig);
		const TArray<FControlRigControlsWorldPose>* RigPoses = FindPosesForRig(StoredPoses, ControlRig);
		if (!ControlRig || !ControlRig->GetHierarchy() || !Component || !RigPoses || RigPoses->IsEmpty())
		{
			continue;
		}

		const FControlRigControlsWorldPose& RigPose = (*RigPoses)[0];
		TMap<FName, EControlRigContextChannelToKey> ControlMasks;
		for (const TPair<FName, FControlRigWorldPoseControl>& SavedControl : RigPose.Controls)
		{
			if ((bPasteEntirePose || ControlRig->IsControlSelected(SavedControl.Key)) && !IsAnchorControl(InAnchor, ControlRig, SavedControl.Key))
			{
				ControlMasks.Add(SavedControl.Key, EControlRigContextChannelToKey::AllTransform);
			}
		}
		if (ControlMasks.IsEmpty())
		{
			continue;
		}

		ApplyPoseAndKey(ControlRig, RigPose, ControlMasks, Component->GetComponentTransform(), InAnchor ? &AnchorWorlds : nullptr, FLT_MAX, ESequencerKeyMode::AutoKey);
	}
}

void FControlRigWorldPoseController::PasteOnKeys(const TArray<UControlRig*>& InControlRigs, const TSharedPtr<ISequencer>& InSequencer, const FControlRigSelectedKeysResult& InKeys,
	const FControlRigWorldPoseAnchor* InAnchor)
{
	using namespace UE::ControlRigEditor::WorldPose;

	if (!InSequencer.IsValid() || !InKeys.HasAnyKeys())
	{
		return;
	}

	TOptional<FTransform> AnchorSaved;
	if (InAnchor)
	{
		AnchorSaved = FindAnchorSavedWorld(*InAnchor, TOptional<FFrameNumber>());
		if (!AnchorSaved.IsSet())
		{
			return;
		}
	}

	const FFrameRate TickResolution = InSequencer->GetFocusedTickResolution();
	{
		const FFrameSamplingScope SamplingScope(InSequencer);

		//the anchor's world at every keyed frame, read before anything is pasted
		TMap<FFrameNumber, FTransform> AnchorWorldByFrame;
		if (InAnchor)
		{
			TSet<FFrameNumber> KeyedFrames;
			for (const TPair<UControlRig*, TMap<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>>& RigPair : InKeys.RigToFrameToControlMask)
			{
				for (const TPair<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>& FramePair : RigPair.Value)
				{
					KeyedFrames.Add(FramePair.Key);
				}
			}
			AnchorWorldByFrame = GetAnchorWorldByFrame(InSequencer.Get(), *InAnchor, KeyedFrames.Array());
		}

		for (UControlRig* ControlRig : InControlRigs)
		{
			const TMap<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>* Frames = InKeys.RigToFrameToControlMask.Find(ControlRig);
			const USceneComponent* Component = GetBoundComponent(ControlRig);
			const TArray<FControlRigControlsWorldPose>* RigPoses = FindPosesForRig(StoredPoses, ControlRig);
			if (!ControlRig || !ControlRig->GetHierarchy() || !Frames || Frames->Num() == 0 || !Component || !RigPoses || RigPoses->IsEmpty())
			{
				continue;
			}

			//the actor (and anything it is attached to) may be animated, so resolve the component's world at each keyed frame
			TArray<FFrameNumber> FrameNumbers;
			Frames->GenerateKeyArray(FrameNumbers);
			const TMap<FFrameNumber, FTransform> ParentWorldByFrame = GetComponentWorldByFrame(InSequencer.Get(), Component, FrameNumbers);

			bool bFirstFrame = true;
			for (const TPair<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>& FramePair : *Frames)
			{
				FAnchorWorlds FrameAnchorWorlds;
				TMap<FName, EControlRigContextChannelToKey> ControlMasks = FramePair.Value;
				if (InAnchor)
				{
					const FTransform* AnchorCurrent = AnchorWorldByFrame.Find(FramePair.Key);
					if (!AnchorCurrent)
					{
						continue;
					}
					FrameAnchorWorlds.Saved = AnchorSaved.GetValue();
					FrameAnchorWorlds.Current = *AnchorCurrent;
					if (InAnchor->ControlRig.Get() == ControlRig)
					{
						ControlMasks.Remove(InAnchor->ControlName);
					}
				}

				//evaluate the rig at this frame so the keys are written against the correct additive/space/constraint state
				UE::AIE::FEvalHelpers::EvaluateControlRigAtFrame(InSequencer.Get(), ControlRig, FramePair.Key, /*bDoubleEvaluate*/bFirstFrame);
				bFirstFrame = false;

				const float LocalTimeSeconds = (float)TickResolution.AsSeconds(FFrameTime(FramePair.Key));
				ApplyPoseAndKey(ControlRig, (*RigPoses)[0], ControlMasks, ParentWorldByFrame.FindRef(FramePair.Key), InAnchor ? &FrameAnchorWorlds : nullptr, LocalTimeSeconds,
					ESequencerKeyMode::ManualKeyForced);
			}
		}
	}

	//the playhead never moved (we sampled via EvaluateControlRigAtFrame); refresh the rig at the user's current time
	InSequencer->ForceEvaluate();
}

void FControlRigWorldPoseController::PasteFramesFromCurrentTime(const TArray<UControlRig*>& InControlRigs, const TSharedPtr<ISequencer>& InSequencer, const FControlRigWorldPoseAnchor* InAnchor,
	bool bPasteEntirePose)
{
	using namespace UE::ControlRigEditor::WorldPose;

	if (!InSequencer.IsValid())
	{
		return;
	}

	//the earliest saved frame across all rigs lands on the current frame; every other frame keeps its offset from it
	TOptional<FFrameNumber> EarliestFrame;
	for (const TPair<TWeakObjectPtr<UControlRig>, TArray<FControlRigControlsWorldPose>>& RigPoses : StoredPoses)
	{
		if (!RigPoses.Key.IsValid())
		{
			continue;
		}
		for (const FControlRigControlsWorldPose& Pose : RigPoses.Value)
		{
			if (Pose.Frame.IsSet() && (!EarliestFrame.IsSet() || Pose.Frame.GetValue() < EarliestFrame.GetValue()))
			{
				EarliestFrame = Pose.Frame;
			}
		}
	}
	if (!EarliestFrame.IsSet())
	{
		return;
	}

	const FFrameRate TickResolution = InSequencer->GetFocusedTickResolution();
	const FFrameNumber FrameOffset = InSequencer->GetLocalTime().Time.FrameNumber - EarliestFrame.GetValue();

	{
		const FFrameSamplingScope SamplingScope(InSequencer);

		//the anchor's pasted world per saved frame, built before anything is pasted
		TMap<FFrameNumber, FTransform> AnchorWorldBySavedFrame;
		TOptional<FFrameNumber> AnchorFirstFrame;
		if (InAnchor)
		{
			if (const TArray<FControlRigControlsWorldPose>* AnchorPoses = FindPosesForRig(StoredPoses, InAnchor->ControlRig.Get()))
			{
				AnchorWorldBySavedFrame = GetAnchorWorldBySavedFrame(InSequencer.Get(), *InAnchor, *AnchorPoses, FrameOffset, AnchorFirstFrame);
			}
		}

		for (UControlRig* ControlRig : InControlRigs)
		{
			const USceneComponent* Component = GetBoundComponent(ControlRig);
			const TArray<FControlRigControlsWorldPose>* RigPoses = FindPosesForRig(StoredPoses, ControlRig);
			if (!ControlRig || !ControlRig->GetHierarchy() || !Component || !RigPoses)
			{
				continue;
			}

			// Per saved pose: the frame it lands on, its selected controls with their recorded channels, and the anchor's worlds.
			TArray<FFrameNumber> DestFrames;
			TArray<TMap<FName, EControlRigContextChannelToKey>> ControlMasksPerPose;
			TArray<FAnchorWorlds> AnchorWorldsPerPose;
			bool bHasControlsToPaste = false;
			for (const FControlRigControlsWorldPose& Pose : *RigPoses)
			{
				const FFrameNumber DestFrame = Pose.Frame.Get(EarliestFrame.GetValue()) + FrameOffset;
				DestFrames.Add(DestFrame);
				TMap<FName, EControlRigContextChannelToKey>& ControlMasks = ControlMasksPerPose.AddDefaulted_GetRef();
				FAnchorWorlds& PoseAnchorWorlds = AnchorWorldsPerPose.AddDefaulted_GetRef();
				if (InAnchor)
				{
					//skips a pose without a saved or pasted anchor world at its frame
					const TOptional<FTransform> AnchorSaved = FindAnchorSavedWorld(*InAnchor, Pose.Frame);
					const FTransform* AnchorCurrent = Pose.Frame.IsSet() ? AnchorWorldBySavedFrame.Find(Pose.Frame.GetValue()) : nullptr;
					if (!AnchorSaved.IsSet() || !AnchorCurrent)
					{
						continue;
					}
					PoseAnchorWorlds.Saved = AnchorSaved.GetValue();
					PoseAnchorWorlds.Current = *AnchorCurrent;
				}
				//the anchor keeps its actual world at its first frame and is pasted (onto its path) at every later frame
				const bool bPasteAnchor = InAnchor && Pose.Frame != AnchorFirstFrame;
				for (const TPair<FName, FControlRigWorldPoseControl>& SavedControl : Pose.Controls)
				{
					if ((bPasteEntirePose || ControlRig->IsControlSelected(SavedControl.Key)) && (bPasteAnchor || !IsAnchorControl(InAnchor, ControlRig, SavedControl.Key)))
					{
						ControlMasks.Add(SavedControl.Key, SavedControl.Value.ChannelMask);
					}
				}
				bHasControlsToPaste |= !ControlMasks.IsEmpty();
			}
			if (!bHasControlsToPaste)
			{
				continue;
			}

			const TMap<FFrameNumber, FTransform> ParentWorldByFrame = GetComponentWorldByFrame(InSequencer.Get(), Component, DestFrames);

			bool bFirstFrame = true;
			for (int32 PoseIndex = 0; PoseIndex < RigPoses->Num(); ++PoseIndex)
			{
				if (ControlMasksPerPose[PoseIndex].IsEmpty())
				{
					continue;
				}
				const FFrameNumber DestFrame = DestFrames[PoseIndex];

				//evaluate the rig at the destination frame, then apply and key the saved pose there
				UE::AIE::FEvalHelpers::EvaluateControlRigAtFrame(InSequencer.Get(), ControlRig, DestFrame, /*bDoubleEvaluate*/bFirstFrame);
				bFirstFrame = false;

				const float LocalTimeSeconds = (float)TickResolution.AsSeconds(FFrameTime(DestFrame));
				ApplyPoseAndKey(ControlRig, (*RigPoses)[PoseIndex], ControlMasksPerPose[PoseIndex], ParentWorldByFrame.FindRef(DestFrame),
					InAnchor ? &AnchorWorldsPerPose[PoseIndex] : nullptr, LocalTimeSeconds, ESequencerKeyMode::ManualKeyForced);
			}
		}
	}

	//the playhead never moved (we sampled via EvaluateControlRigAtFrame); refresh the rig at the user's current time
	InSequencer->ForceEvaluate();
}
