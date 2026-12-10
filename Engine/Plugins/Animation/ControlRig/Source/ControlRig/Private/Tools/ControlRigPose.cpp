// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Tools/ControlRigPose.h"
#include "Tools/ControlRigPoseProjectSettings.h"
#include "Tools/ControlRigPoseMirrorSettings.h"

#include "IControlRigObjectBinding.h"
#include "ControlRig.h"
#include "RigVMFunctions/Math/RigVMMathLibrary.h"
#include "Units/Execution/RigUnit_BeginExecution.h"
#include "Components/SceneComponent.h"
#include "ConstraintsManager.h"
#include "Constraints/ControlRigTransformableHandle.h"
#include "Transform/TransformConstraint.h"
#include "Transform/TransformConstraintUtil.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UObject/Stack.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ControlRigPose)

#if WITH_EDITOR
#include "ScopedTransaction.h"
#endif

#define LOCTEXT_NAMESPACE "ControlRigPose"

//Raises a script error, or logs it as an error when no script frame is active.
static void RaisePoseScriptError(const FString& Message)
{
#if !(UE_BUILD_TEST || UE_BUILD_SHIPPING) || WITH_EDITOR
	if (FFrame::GetThreadLocalTopStackFrame())
	{
		UKismetSystemLibrary::RaiseScriptError(Message);
		return;
	}
#endif
	FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Error);
}

//Raises a script error only while a script frame is active and returns whether it did; native and editor UI callers stay silent.
static bool RaisePoseScriptErrorIfScripted(const FString& Message)
{
#if !(UE_BUILD_TEST || UE_BUILD_SHIPPING) || WITH_EDITOR
	if (FFrame::GetThreadLocalTopStackFrame())
	{
		UKismetSystemLibrary::RaiseScriptError(Message);
		return true;
	}
#endif
	return false;
}

//Returns the world-space transform of the scene component the control rig is bound to (identity if unbound). Used to
//convert a control's rig-space global into world space when compensating for constraints.
static FTransform GetControlRigComponentTransform(UControlRig* ControlRig)
{
	if (const TSharedPtr<IControlRigObjectBinding> ObjectBinding = ControlRig->GetObjectBinding())
	{
		if (const USceneComponent* BoundSceneComponent = Cast<USceneComponent>(ObjectBinding->GetBoundObject()))
		{
			return BoundSceneComponent->GetComponentTransform();
		}
	}
	return FTransform::Identity;
}

//If the control is driven by an active transform constraint, applies the pose value in "constraint space"
static bool ApplyConstrainedControlTransform(UControlRig* ControlRig, FRigControlElement* ControlElement,
	const FTransform& DesiredLocal, const FTransform& DesiredGlobal, const FTransform* AdditiveBaseLocal,
	bool bNotify, const FRigControlModifiedContext& InContext, bool bSetupUndo)
{
	const FConstraintsManagerController& Controller = FConstraintsManagerController::Get(ControlRig->GetWorld());
	const uint32 ControlHash = UTransformableControlHandle::ComputeHash(ControlRig, ControlElement->GetFName());
	const TArray<TWeakObjectPtr<UTickableConstraint>> Constraints = Controller.GetParentConstraints(ControlHash, true);
	if (Constraints.IsEmpty())
	{
		return false;
	}
	//only compensate when an active constraint with a dynamic offset is actually driving the control
	const int32 LastActiveIndex = UE::TransformConstraintUtil::GetLastActiveConstraintIndex(Constraints);
	if (!Constraints.IsValidIndex(LastActiveIndex))
	{
		return false;
	}

	//express the desired resolved (rig-space) global in world space, then convert into the constraint's parent space so the
	//value survives the constraint re-solving; DesiredLocal supplies any channels the constraint does not drive
	const FTransform WorldTransform = DesiredGlobal * GetControlRigComponentTransform(ControlRig);
	FTransform LocalToSet = DesiredLocal;
	const TOptional<FTransform> RelativeTransform =
		UE::TransformConstraintUtil::GetConstraintsRelativeTransform(Constraints, DesiredLocal, WorldTransform);
	if (RelativeTransform)
	{
		LocalToSet = *RelativeTransform;
	}

	//additive rigs store the value as a delta on top of the backwards-solve pose
	if (AdditiveBaseLocal)
	{
		LocalToSet = LocalToSet.GetRelativeTransform(*AdditiveBaseLocal);
	}

	FRigControlModifiedContext Context = InContext;
	Context.EventName = FRigUnit_BeginExecution::EventName;
	ControlRig->SetControlLocalTransform(ControlElement->GetFName(), LocalToSet, bNotify, Context, bSetupUndo, true/* bFixEulerFlips*/);
	ControlRig->Evaluate_AnyThread();
	Controller.EvaluateAllConstraints();
	return true;
}

//Returns the keys of InControlElements in the same order. A rig evaluate can run the construction event, which
//replaces every element of the hierarchy, so a loop that evaluates holds keys and finds each element again after
//every evaluate.
static TArray<FRigElementKey> GetControlKeys(const TArray<FRigControlElement*>& InControlElements)
{
	TArray<FRigElementKey> ControlKeys;
	ControlKeys.Reserve(InControlElements.Num());
	for (const FRigControlElement* ControlElement : InControlElements)
	{
		ControlKeys.Add(ControlElement->GetKey());
	}
	return ControlKeys;
}

//Snapshots one control into OutControls. For controls in a non-default parent space this compensates by
//switching to default parent space (which requires a rig evaluate) and restoring afterwards - hence saving a
//large set of space-switched controls is expensive, and callers should save only the controls they need.
static void SaveControlToPose(TArray<FRigControlCopy>& OutControls, UControlRig* ControlRig, const FRigElementKey& ControlKey, bool bSaveValues)
{
	URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
	if (bSaveValues)
	{
		//we store poses in default parent space so if not in that space we need to compensate it
		bool bHasNonDefaultParent = false;
		FTransform GlobalTransform;
		FRigElementKey SpaceKey = Hierarchy->GetActiveParent(ControlKey);
		if (SpaceKey != Hierarchy->GetDefaultParentKey())
		{
			bHasNonDefaultParent = true;
			//to compensate we get the global, switch space, then reset global in that new space
			GlobalTransform = Hierarchy->GetGlobalTransform(ControlKey);
			Hierarchy->SwitchToDefaultParent(ControlKey);
			Hierarchy->SetGlobalTransform(ControlKey, GlobalTransform);

			ControlRig->Evaluate_AnyThread();
		}

		if (FRigControlElement* ControlElement = Hierarchy->Find<FRigControlElement>(ControlKey))
		{
			FRigControlCopy Copy(ControlElement, Hierarchy, bSaveValues);
			OutControls.Add(Copy);
		}

		if (bHasNonDefaultParent == true)
		{
			Hierarchy->SwitchToParent(ControlKey, SpaceKey);
			Hierarchy->SetGlobalTransform(ControlKey, GlobalTransform);
		}
	}
	else if (FRigControlElement* ControlElement = Hierarchy->Find<FRigControlElement>(ControlKey))
	{
		FRigControlCopy Copy(ControlElement, Hierarchy, bSaveValues);
		OutControls.Add(Copy);
	}
}

void FControlRigControlPose::SavePose(UControlRig* ControlRig, bool bUseAll, bool bSaveValues)
{
	if (!ControlRig)
	{
		return;
	}

	TArray<FRigControlElement*> CurrentControls;
	ControlRig->GetControlsInOrder(CurrentControls);
	const TArray<FRigElementKey> ControlKeys = GetControlKeys(CurrentControls);
	CopyOfControls.SetNum(0);

	for (const FRigElementKey& ControlKey : ControlKeys)
	{
		if (ControlRig->GetHierarchy()->IsAnimatable(ControlKey) && (bUseAll || ControlRig->IsControlSelected(ControlKey.Name)))
		{
			SaveControlToPose(CopyOfControls, ControlRig, ControlKey, bSaveValues);
		}
	}
	SetUpControlMap();
}

void FControlRigControlPose::SavePose(UControlRig* ControlRig, const TSet<FName>& InControlNames, bool bSaveValues)
{
	if (!ControlRig)
	{
		return;
	}

	TArray<FRigControlElement*> CurrentControls;
	ControlRig->GetControlsInOrder(CurrentControls);
	const TArray<FRigElementKey> ControlKeys = GetControlKeys(CurrentControls);
	CopyOfControls.SetNum(0);

	for (const FRigElementKey& ControlKey : ControlKeys)
	{
		if (ControlRig->GetHierarchy()->IsAnimatable(ControlKey) && InControlNames.Contains(ControlKey.Name))
		{
			SaveControlToPose(CopyOfControls, ControlRig, ControlKey, bSaveValues);
		}
	}
	SetUpControlMap();
}

void FControlRigControlPose::PastePose(UControlRig* ControlRig, bool bDoKey, bool bDoMirror, const TSet<FName>* InSelectedControls)
{
	if (!ControlRig)
	{
		return;
	}
	FControlRigPastePoseContext PasteContext;
	PasteContext.SelectedControls = InSelectedControls;
	PastePoseInternal(ControlRig, bDoKey, bDoMirror, CopyOfControls, PasteContext);
	ControlRig->Evaluate_AnyThread();
	PastePoseInternal(ControlRig, bDoKey, bDoMirror, CopyOfControls, PasteContext);
}

void FControlRigControlPose::SetControlMirrorTransform(bool bDoLocal, UControlRig* ControlRig, const FName& Name, bool bIsMatched,
	const FTransform& GlobalTransform, const FTransform& LocalTransform, bool bNotify, const  FRigControlModifiedContext& Context, bool bSetupUndo)
{
	if (!ControlRig || !ControlRig->GetHierarchy())
	{
		return;
	}
	FRigPose ControlsAfterBackwardsSolve;
	int32 AdditiveControlIndex = INDEX_NONE;
	if (ControlRig->IsAdditive())
	{
		if (FRigControlElement* ControlElement = ControlRig->GetHierarchy()->Find<FRigControlElement>((FRigElementKey(Name, ERigElementType::Control))))
		{
			ControlsAfterBackwardsSolve = ControlRig->GetControlsAfterBackwardsSolve();
			AdditiveControlIndex = ControlsAfterBackwardsSolve.GetIndex(ControlElement->GetKey());
		}
	}
	if (bDoLocal || bIsMatched)
	{
		FTransform Transform(LocalTransform);
		if (AdditiveControlIndex != INDEX_NONE)
		{
			const FRigPoseElement& AnimPose = ControlsAfterBackwardsSolve[AdditiveControlIndex];
			Transform = Transform.GetRelativeTransform(AnimPose.LocalTransform);
		}
		ControlRig->SetControlLocalTransform(Name, Transform, bNotify,Context,bSetupUndo, true/* bFixEulerFlips*/);

	}
	else
	{
		FTransform Transform(GlobalTransform);
		if (AdditiveControlIndex != INDEX_NONE)
		{
			const FRigPoseElement& AnimPose = ControlsAfterBackwardsSolve[AdditiveControlIndex];
			Transform = Transform.GetRelativeTransform(AnimPose.GlobalTransform);
		}
		ControlRig->SetControlGlobalTransform(Name, Transform, bNotify,Context,bSetupUndo, false /*bPrintPython*/, true/* bFixEulerFlips*/);
	}	
}

//Set of functions to figure how to possible invert translation or rotation values when doing mirrroring
namespace UE::AIE
{
	//Get Directions of a transforms vector by either grabbing them directly or getting them based on cross product of the other axis
	TTuple<FVector, FVector, FVector> GetDirections(const FTransform& Transform, bool bUseCrossProduct)
	{
		TTuple<FVector, FVector, FVector> Vectors;
		FTransform StrippedTransform(Transform.GetRotation().Rotator(), FVector(0, 0, 0), Transform.GetScale3D());
		FVector XTrans = StrippedTransform.TransformPosition(FVector(1, 0, 0));
		FVector YTrans = StrippedTransform.TransformPosition(FVector(0, 1, 0));
		FVector ZTrans = StrippedTransform.TransformPosition(FVector(0, 0, 1));
		if (bUseCrossProduct)
		{
			FVector XCross = YTrans.Cross(ZTrans);
			FVector YCross = ZTrans.Cross(XTrans);
			FVector ZCross = XTrans.Cross(YTrans);

			Vectors.Get<0>() = XCross;
			Vectors.Get<1>() = YCross;
			Vectors.Get<2>() = ZCross;
			return Vectors;
		}
		Vectors.Get<0>() = XTrans;
		Vectors.Get<1>() = YTrans;
		Vectors.Get<2>() = ZTrans;
		return Vectors;
	}
	//get optimal mirrored transform based upon mirror axis
	FTransform  GetMirroredTransform(const FTransform& InTransform, TEnumAsByte<EAxis::Type> MirrorAxis)
	{
		FMatrix Matrix = InTransform.ToMatrixWithScale();
		FVector X = Matrix.GetScaledAxis(EAxis::X);
		FVector Y = Matrix.GetScaledAxis(EAxis::Y);
		FVector Z = Matrix.GetScaledAxis(EAxis::Z);
		FVector Origin = Matrix.GetOrigin();
		FVector MultFactor{ -1.0,1.0,1.0 }; //EAxis::X is default
	    if (MirrorAxis == EAxis::Y)
		{
			MultFactor = FVector(1.0, -1.0, 1.0);
		}
		else if (MirrorAxis == EAxis::Z)
		{
			MultFactor = FVector(1.0, 1.0, -1.0);
		}
		X *= MultFactor;
		Y *= MultFactor;
		Z *= MultFactor;
		Origin *= MultFactor;
		Matrix = FMatrix(X, Y, Z, FVector::ZeroVector);
		Matrix.SetOrigin(Origin);
		FTransform Transform;
		Transform.SetFromMatrix(Matrix);
		return Transform;
	}

	//get the transalation or rotation factors to see which axis needs to get mirrored and how, if bUseCross is true we are getting the rotation factors
	FVector GetFactors(const FTransform& OrigTransform, const FTransform& MirredTransform, TEnumAsByte<EAxis::Type> MirrorAxis, bool bUseCross)
	{
		FTransform IdealMirrored = GetMirroredTransform(OrigTransform, MirrorAxis);
		TTuple<FVector, FVector, FVector> IdealDir = GetDirections(IdealMirrored, bUseCross);
		TTuple<FVector, FVector, FVector> MirroredDir = GetDirections(MirredTransform, bUseCross);
		FVector Factor;
		//dot products
		Factor.X = IdealDir.Get<0>() | MirroredDir.Get<0>();
		Factor.Y = IdealDir.Get<1>() | MirroredDir.Get<1>();
		Factor.Z = IdealDir.Get<2>() | MirroredDir.Get<2>();

		return Factor;
	}
}

FControlRigMirrorChannelSigns GetControlRigMirrorChannelSigns(UControlRig* ControlRig, const FName& ControlName)
{
	FControlRigMirrorChannelSigns Signs;
	if (!ControlRig || !ControlRig->GetHierarchy())
	{
		return Signs;
	}
	URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
	FRigControlElement* ControlElement = ControlRig->FindControl(ControlName);
	if (!ControlElement)
	{
		return Signs;
	}

	TEnumAsByte<EAxis::Type> MirrorAxis = EAxis::X;
	const UControlRigPoseMirrorSettings* MirrorSettingsCDO = GetDefault<UControlRigPoseMirrorSettings>();
	if (MirrorSettingsCDO)
	{
		MirrorAxis = MirrorSettingsCDO->MirrorAxis;
	}

	auto ToSign = [](double InValue) -> double { return InValue >= 0.0 ? 1.0 : -1.0; };

	FControlRigPoseMirrorTable MirrorTable;
	if (MirrorTable.IsMatched(ControlRig, ControlName))
	{
		//matched pair: reuse the same factor computation the paste uses (see PastePoseInternal)
		FControlRigControlPose TempPose;
		TempPose.SavePose(ControlRig, true, false /*bSaveValues*/);
		if (FRigControlCopy* Matched = MirrorTable.GetControl(ControlRig, TempPose, ControlName, true /*bDoMirror*/))
		{
			if (FRigControlElement* MatchedElement = ControlRig->FindControl(Matched->Name))
			{
				const FTransform OrigTransform = Hierarchy->GetTransform(ControlElement, ERigTransformType::InitialGlobal);
				const FTransform NewTransform = Hierarchy->GetTransform(MatchedElement, ERigTransformType::InitialGlobal);
				const FVector TranslationFactor = UE::AIE::GetFactors(OrigTransform, NewTransform, MirrorAxis, false /*bUseCross*/);
				const FVector RotationFactor = UE::AIE::GetFactors(OrigTransform, NewTransform, MirrorAxis, true /*bUseCross*/);
				Signs.Translation = FVector(ToSign(TranslationFactor.X), ToSign(TranslationFactor.Y), ToSign(TranslationFactor.Z));
				Signs.Rotation = FVector(ToSign(RotationFactor.X), ToSign(RotationFactor.Y), ToSign(RotationFactor.Z));
			}
		}
	}
	else if (MirrorSettingsCDO)
	{
		//unmatched: derive per-axis signs from the reflection applied to a unit translation and a small euler rotation
		FRigVMMirrorSettings MirrorSettings;
		MirrorSettings.MirrorAxis = MirrorSettingsCDO->MirrorAxis;
		MirrorSettings.AxisToFlip = MirrorSettingsCDO->AxisToFlip;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			FVector Translation(0.0, 0.0, 0.0);
			Translation[Axis] = 1.0;
			const FVector MirroredTranslation = MirrorSettings.MirrorTransform(FTransform(FQuat::Identity, Translation)).GetTranslation();
			Signs.Translation[Axis] = ToSign(MirroredTranslation[Axis]);

			FVector Euler(0.0, 0.0, 0.0);
			Euler[Axis] = 10.0; //small non-zero angle to read the sign of the mirrored component
			const FVector MirroredEuler = MirrorSettings.MirrorTransform(FTransform(FQuat::MakeFromEuler(Euler), FVector::ZeroVector)).GetRotation().Euler();
			Signs.Rotation[Axis] = ToSign(MirroredEuler[Axis]);
		}
	}
	return Signs;
}

void FControlRigControlPose::PastePoseInternal(UControlRig* ControlRig, bool bDoKey, bool bDoMirror, const TArray<FRigControlCopy>& ControlsToPaste)
{
	PastePoseInternal(ControlRig, bDoKey, bDoMirror, ControlsToPaste, FControlRigPastePoseContext());
}

void FControlRigControlPose::PastePoseInternal(UControlRig* ControlRig, bool bDoKey, bool bDoMirror, const TArray<FRigControlCopy>& ControlsToPaste, const FControlRigPastePoseContext& PasteContext)
{
	if (!ControlRig || !ControlRig->GetHierarchy())
	{
		return;
	}
	TEnumAsByte<EAxis::Type> MirrorAxis = EAxis::X;
	if (const UControlRigPoseMirrorSettings* Settings = GetDefault<UControlRigPoseMirrorSettings>())
	{
		MirrorAxis = Settings->MirrorAxis;
	}
	FRigControlModifiedContext Context;
	//bSuppressAutoKey applies values with no keying (and, on additive rigs, no forced per-control solve) so the
	//caller can key separately in one batched pass
	Context.SetKey = PasteContext.bSuppressAutoKey ? EControlRigSetKey::Never : (bDoKey ? EControlRigSetKey::Always : EControlRigSetKey::DoNotCare);
	//FLT_MAX (the default) writes keys at the current sequencer time; a real time keys at that time instead
	Context.LocalTime = PasteContext.LocalTimeSeconds;

	//share the mirror table across a multi-pose paste when one is supplied, otherwise use a per-call one
	FControlRigPoseMirrorTable LocalMirrorTable;
	FControlRigPoseMirrorTable& MirrorTable = PasteContext.SharedMirrorTable ? *PasteContext.SharedMirrorTable : LocalMirrorTable;

	//follow the currently active parents - a space-switched control is written relative to its current parent,
	//so that parent has to be pasted first or the control drifts when the parent moves afterwards
	const TArray<FRigElementKey> SortedControlKeys = GetControlKeys(ControlRig->GetHierarchy()->GetElementsOfType<FRigControlElement>(true, true));

	const bool bDoLocal = true;
	const bool bSetupUndo = PasteContext.bSetupUndo;
	URigHierarchy* Hierarchy = ControlRig->GetHierarchy();

	FRigPose ControlsAfterBackwardsSolve;
	if (ControlRig->IsAdditive())
	{
		ControlsAfterBackwardsSolve = ControlRig->GetControlsAfterBackwardsSolve();
	}

	for (const FRigElementKey& ControlKey : SortedControlKeys)
	{
		const FName ControlName = ControlKey.Name;

		//a channel mask drives which controls paste (and which channels they key); otherwise an explicit
		//SelectedControls override decides, and with neither we fall back to the rig's current control selection
		EControlRigContextChannelToKey ChannelsToKey = EControlRigContextChannelToKey::AllTransform;
		if (PasteContext.ChannelMask)
		{
			const EControlRigContextChannelToKey* FoundMask = PasteContext.ChannelMask->Find(ControlName);
			if (FoundMask == nullptr)
			{
				continue;
			}
			ChannelsToKey = *FoundMask;
		}
		else if (PasteContext.SelectedControls)
		{
			//an empty override pastes the whole pose; a non-empty one restricts the paste to its named controls
			if (PasteContext.SelectedControls->Num() > 0 && !PasteContext.SelectedControls->Contains(ControlName))
			{
				continue;
			}
		}
		else if (!ControlRig->IsControlSelected(ControlName))
		{
			continue;
		}
		Context.KeyMask = (uint32)ChannelsToKey;

		FRigControlCopy* CopyRigControl = MirrorTable.GetControl(ControlRig, *this, ControlName, bDoMirror);
		if (CopyRigControl)
		{
			//if not in default parent space we need to move it to default parent space first and then reset the global transforms
			bool bHasNonDefaultParent = false;
			FRigElementKey SpaceKey = Hierarchy->GetActiveParent(ControlKey);
			if (SpaceKey != Hierarchy->GetDefaultParentKey())
			{
				bHasNonDefaultParent = true;
				Hierarchy->SwitchToDefaultParent(ControlKey);
				ControlRig->Evaluate_AnyThread();
			}

			FRigControlElement* ControlElement = Hierarchy->Find<FRigControlElement>(ControlKey);
			if (!ControlElement)
			{
				continue;
			}

			const ERigControlType ControlType = ControlRig->GetHierarchy()->GetControlType(ControlElement);
			switch (ControlType)
			{
			case ERigControlType::Transform:
			case ERigControlType::TransformNoScale:
			case ERigControlType::EulerTransform:
			case ERigControlType::Position:
			case ERigControlType::Scale:
			case ERigControlType::Rotator:
			{
				int32 AdditiveControlIndex = INDEX_NONE;
				if (ControlRig->IsAdditive())
				{
					AdditiveControlIndex = ControlsAfterBackwardsSolve.GetIndex(ControlKey);
				}
				if (bDoMirror == false)
				{
					//constrained controls need their value converted into constraint space so it survives the constraint
					//re-solving; skip this for space-switched controls, which are handled by the default-parent bracket
					const FTransform* AdditiveBaseLocal = (AdditiveControlIndex != INDEX_NONE) ? &ControlsAfterBackwardsSolve[AdditiveControlIndex].LocalTransform : nullptr;
					if (!bHasNonDefaultParent && ApplyConstrainedControlTransform(ControlRig, ControlElement,
						CopyRigControl->LocalTransform, CopyRigControl->GlobalTransform, AdditiveBaseLocal, true, Context, bSetupUndo))
					{
						break;
					}
					if (bDoLocal) // -V547
					{
						FTransform Transform = CopyRigControl->LocalTransform;
						if (AdditiveControlIndex != INDEX_NONE)
						{
							const FRigPoseElement& AnimPose = ControlsAfterBackwardsSolve[AdditiveControlIndex];
							Transform = Transform.GetRelativeTransform(AnimPose.LocalTransform);
						}
						ControlRig->SetControlLocalTransform(ControlName, Transform, true, Context, bSetupUndo, true/* bFixEulerFlips*/);
					}
					else
					{
						FTransform Transform = CopyRigControl->GlobalTransform;
						if (AdditiveControlIndex != INDEX_NONE)
						{
							const FRigPoseElement& AnimPose = ControlsAfterBackwardsSolve[AdditiveControlIndex];
							Transform = Transform.GetRelativeTransform(AnimPose.GlobalTransform);
						}
						ControlRig->SetControlGlobalTransform(ControlName, Transform, true, Context, bSetupUndo, false /*bPrintPython*/, true/* bFixEulerFlips*/);
					}
				}
				else
				{
					FTransform GlobalTransform;
					FTransform LocalTransform;
					bool bIsMatched = MirrorTable.IsMatched(ControlRig, CopyRigControl->Name);
					const FName NewName = CopyRigControl->Name;
					FControlRigPoseMirrorContext MirrorContext;
					MirrorContext.bIsMatched = bIsMatched;
					MirrorContext.bDoLocal = bDoLocal;
					//if matched calculator translation/rotation factors to see if we need to flip any axis there.
					if (bIsMatched == true)
					{
						FTransform OrigTransform = Hierarchy->GetTransform(ControlElement, ERigTransformType::InitialGlobal);
						if (FRigControlElement* NewElement = ControlRig->FindControl(NewName))
						{
							FTransform NewTransform = Hierarchy->GetTransform(NewElement, ERigTransformType::InitialGlobal);
							MirrorContext.TranslationFactor = UE::AIE::GetFactors(OrigTransform, NewTransform, MirrorAxis, false /*bUseCross*/);
							MirrorContext.RotationFactor = UE::AIE::GetFactors(OrigTransform, NewTransform, MirrorAxis, true /*bUseCross*/);
						}
					}
					MirrorTable.GetMirrorTransform(*CopyRigControl, MirrorContext, GlobalTransform, LocalTransform);
					//route constrained controls through constraint-space compensation; space-switched or unconstrained
					//controls fall back to the normal mirror set
					const FTransform* AdditiveBaseLocal = (AdditiveControlIndex != INDEX_NONE) ? &ControlsAfterBackwardsSolve[AdditiveControlIndex].LocalTransform : nullptr;
					if (bHasNonDefaultParent || !ApplyConstrainedControlTransform(ControlRig, ControlElement,
						LocalTransform, GlobalTransform, AdditiveBaseLocal, true, Context, bSetupUndo))
					{
						SetControlMirrorTransform(bDoLocal,ControlRig, ControlName, bIsMatched, GlobalTransform,LocalTransform,true,Context,bSetupUndo);
					}
				}				
				break;
			}
			case ERigControlType::Float:
			case ERigControlType::ScaleFloat:
			{
				float Val = CopyRigControl->Value.Get<float>();
				ControlRig->SetControlValue<float>(ControlName, Val, true, Context,bSetupUndo);
				break;
			}
			case ERigControlType::Bool:
			{
				bool Val = CopyRigControl->Value.Get<bool>();
				ControlRig->SetControlValue<bool>(ControlName, Val, true, Context,bSetupUndo);
				break;
			}
			case ERigControlType::Integer:
			{
				int32 Val = CopyRigControl->Value.Get<int32>();
				ControlRig->SetControlValue<int32>(ControlName, Val, true, Context,bSetupUndo);
				break;
			}
			case ERigControlType::Vector2D:
			{
				FVector3f Val = CopyRigControl->Value.Get<FVector3f>();
				ControlRig->SetControlValue<FVector3f>(ControlName, Val, true, Context,bSetupUndo);
				break;
			}
			default:
				//TODO add log
				break;
			};

			if (bHasNonDefaultParent == true)
			{
				FTransform GlobalTransform = ControlRig->GetHierarchy()->GetGlobalTransform(ControlKey);
				ControlRig->GetHierarchy()->SwitchToParent(ControlKey, SpaceKey);
				ControlRig->SetControlGlobalTransform(ControlName, GlobalTransform, true, Context, bSetupUndo, false /*bPrintPython*/, true/* bFixEulerFlips*/);
			}
		}
	}
}

void FControlRigControlPose::BlendWithInitialPoses(FControlRigControlPose& InitialPose, UControlRig* ControlRig, bool bDoKey, bool bDoMirror, float BlendValue, bool bDoAdditive)
{
	if (!ControlRig || !ControlRig->GetHierarchy())
	{
		return;
	}

	auto BlendTransforms = [bDoAdditive, BlendValue](FTransform& InitialVal, FTransform& Val) 
	{ 
		FVector Translation, Scale;
		FQuat Rotation;
		if (bDoAdditive == false)
		{
			Translation = FMath::Lerp(InitialVal.GetTranslation(), Val.GetTranslation(), BlendValue);
			Rotation = FQuat::Slerp(InitialVal.GetRotation(), Val.GetRotation(), BlendValue); //doing slerp here not fast lerp, can be slow this is for content creation
			Scale = FMath::Lerp(InitialVal.GetScale3D(), Val.GetScale3D(), BlendValue);
		}
		else
		{
			Translation = InitialVal.GetTranslation() + (Val.GetTranslation() * BlendValue);
			//do additive as rotators
			FRotator RotatorVal = Val.GetRotation().Rotator();
			FRotator RotatorInitial = InitialVal.GetRotation().Rotator();
			RotatorVal = RotatorInitial + (RotatorVal * BlendValue);
			Rotation = FQuat(RotatorVal);
			Scale = FMath::Lerp(InitialVal.GetScale3D(), Val.GetScale3D(), BlendValue); //scale is just blended
		}
		Val = FTransform(Rotation, Translation, Scale);
	};

	if (InitialPose.CopyOfControls.Num() == 0)
	{
		return;
	}
	TEnumAsByte<EAxis::Type> MirrorAxis = EAxis::X;
	if (const UControlRigPoseMirrorSettings* Settings = GetDefault<UControlRigPoseMirrorSettings>())
	{
		MirrorAxis = Settings->MirrorAxis;
	}
	URigHierarchy* Hierarchy = ControlRig->GetHierarchy();

	//though can be n^2 should be okay, we search from current Index which in most cases will be the same
	//not run often anyway
	FRigControlModifiedContext Context;
	Context.SetKey = bDoKey ? EControlRigSetKey::Always : EControlRigSetKey::DoNotCare;
	FControlRigPoseMirrorTable MirrorTable;

	//follow the currently active parents, see PastePoseInternal
	const TArray<FRigElementKey> SortedControlKeys = GetControlKeys(Hierarchy->GetElementsOfType<FRigControlElement>(true, true));

	FRigPose ControlsAfterBackwardsSolve;
	if (ControlRig->IsAdditive())
	{
		ControlsAfterBackwardsSolve = ControlRig->GetControlsAfterBackwardsSolve();
	}

	const bool bDoLocal = true;
	const bool bSetupUndo = false;
	for (const FRigElementKey& ControlKey : SortedControlKeys)
	{
		const FName ControlName = ControlKey.Name;
		if (!ControlRig->IsControlSelected(ControlName))
		{
			continue;
		}
		FRigControlCopy* CopyRigControl = MirrorTable.GetControl(ControlRig,*this, ControlName,bDoMirror);
		if (CopyRigControl)
		{
			FRigControlCopy* InitialFound = nullptr;
			const int32 Index = InitialPose.FindControlIndex(ControlName);
			if (Index != INDEX_NONE)
			{
				InitialFound = &(InitialPose.CopyOfControls[Index]);
			}
			if (InitialFound && InitialFound->ControlType == CopyRigControl->ControlType)
			{
				if ((CopyRigControl->ControlType == ERigControlType::Transform || CopyRigControl->ControlType == ERigControlType::EulerTransform ||
					CopyRigControl->ControlType == ERigControlType::TransformNoScale || CopyRigControl->ControlType == ERigControlType::Position ||
					CopyRigControl->ControlType == ERigControlType::Rotator || CopyRigControl->ControlType == ERigControlType::Scale
					))
				{
					//if not in default parent space we need to move it to default parent space first and then reset the global transforms
					bool bHasNonDefaultParent = false;
					FRigElementKey SpaceKey = Hierarchy->GetActiveParent(ControlKey);
					if (SpaceKey != Hierarchy->GetDefaultParentKey())
					{
						bHasNonDefaultParent = true;
						Hierarchy->SwitchToDefaultParent(ControlKey);
						ControlRig->Evaluate_AnyThread();
					}
					
					FRigControlElement* ControlElement = Hierarchy->Find<FRigControlElement>(ControlKey);
					if (!ControlElement)
					{
						continue;
					}

					int32 AdditiveControlIndex = INDEX_NONE;
					if (ControlRig->IsAdditive())
					{
						AdditiveControlIndex = ControlsAfterBackwardsSolve.GetIndex(ControlKey);
					}

					if (bDoMirror == false)
					{
						if (bDoLocal == true)    // -V547  
						{
							FTransform Val = CopyRigControl->LocalTransform;
							FTransform InitialVal = InitialFound->LocalTransform;
							BlendTransforms(InitialVal, Val);

							if (AdditiveControlIndex != INDEX_NONE)
							{
								const FRigPoseElement& AnimPose = ControlsAfterBackwardsSolve[AdditiveControlIndex];
								Val = Val.GetRelativeTransform(AnimPose.LocalTransform);
							}

							ControlRig->SetControlLocalTransform(ControlName, Val, true,Context,bSetupUndo, true/* bFixEulerFlips*/);
						}
						else
						{
							FTransform Val = CopyRigControl->GlobalTransform;
							FTransform InitialVal = InitialFound->GlobalTransform;
							BlendTransforms(InitialVal, Val);
							if (AdditiveControlIndex != INDEX_NONE)
							{
								const FRigPoseElement& AnimPose = ControlsAfterBackwardsSolve[AdditiveControlIndex];
								Val = Val.GetRelativeTransform(AnimPose.GlobalTransform);
							}
							ControlRig->SetControlGlobalTransform(ControlName, Val, true,Context,bSetupUndo, false /*bPrintPython*/, true/* bFixEulerFlips*/);
						}
					}
					else
					{				
						FTransform GlobalTransform;
						FTransform LocalTransform;
						bool bIsMatched = MirrorTable.IsMatched(ControlRig, CopyRigControl->Name);
						const FName NewName = CopyRigControl->Name;
						FControlRigPoseMirrorContext MirrorContext;
						MirrorContext.bIsMatched = bIsMatched;
						MirrorContext.bDoLocal = bDoLocal;
						//if matched calculator translation/rotation factors to see if we need to flip any axis there.
						if (bIsMatched == true)
						{
							FTransform OrigTransform = Hierarchy->GetTransform(ControlElement, ERigTransformType::InitialGlobal);
							if (FRigControlElement* NewElement = ControlRig->FindControl(NewName))
							{
								FTransform NewTransform = Hierarchy->GetTransform(NewElement, ERigTransformType::InitialGlobal);
								MirrorContext.TranslationFactor = UE::AIE::GetFactors(OrigTransform, NewTransform, MirrorAxis, false /*bUseCross*/);
								MirrorContext.RotationFactor = UE::AIE::GetFactors(OrigTransform, NewTransform, MirrorAxis, true /*bUseCross*/);
							}
						}
						MirrorTable.GetMirrorTransform(*CopyRigControl, MirrorContext, GlobalTransform, LocalTransform);


						BlendTransforms(InitialFound->GlobalTransform, GlobalTransform);
						BlendTransforms(InitialFound->LocalTransform, LocalTransform);

						SetControlMirrorTransform(bDoLocal,ControlRig, ControlName, bIsMatched, GlobalTransform,LocalTransform,bDoKey,Context,bSetupUndo);							
					}
					if (bHasNonDefaultParent == true)
					{
						FTransform GlobalTransform = Hierarchy->GetGlobalTransform(ControlKey);
						Hierarchy->SwitchToParent(ControlKey, SpaceKey);
						FTransform Transform(GlobalTransform);
						if (AdditiveControlIndex != INDEX_NONE)
						{
							const FRigPoseElement& AnimPose = ControlsAfterBackwardsSolve[AdditiveControlIndex];
							Transform = Transform.GetRelativeTransform(AnimPose.LocalTransform);
						}

						ControlRig->SetControlGlobalTransform(ControlName, Transform, true, Context, bSetupUndo, false /*bPrintPython*/, true/* bFixEulerFlips*/);
					}
				}
				else if(CopyRigControl->ControlType == ERigControlType::Float || 
						CopyRigControl->ControlType == ERigControlType::ScaleFloat)
				{
					float InitialVal = InitialFound->Value.Get<float>();
					float Val = CopyRigControl->Value.Get<float>();
					Val = bDoAdditive == false ? FMath::Lerp(InitialVal, Val, BlendValue) : InitialVal + (Val * BlendValue);
					ControlRig->SetControlValue<float>(ControlName, Val, true, Context, bSetupUndo);
				}
				else if (CopyRigControl->ControlType == ERigControlType::Vector2D)
				{
					FVector3f InitialVal = InitialFound->Value.Get<FVector3f>();
					FVector3f Val = CopyRigControl->Value.Get<FVector3f>();
					Val = bDoAdditive == false ? FMath::Lerp(InitialVal, Val, BlendValue) : InitialVal + (Val * BlendValue);
					ControlRig->SetControlValue<FVector3f>(ControlName, Val, true, Context, bSetupUndo);
				}
			}
		}
	}
}

int32 FControlRigControlPose::FindControlIndex(const FName& Name) const
{
	const int32* CachedIndex = CopyOfControlsNameToIndex.Find(Name);
	if (!CachedIndex)
	{
		return INDEX_NONE;
	}

	const bool bIsCachedIndexCurrent = CopyOfControls.IsValidIndex(*CachedIndex) &&
		CopyOfControls[*CachedIndex].Name == Name;
	if (bIsCachedIndexCurrent)
	{
		return *CachedIndex;
	}

	return CopyOfControls.IndexOfByPredicate([&Name](const FRigControlCopy& Control) { return Control.Name == Name; });
}

bool FControlRigControlPose::ContainsName(const FName& Name) const
{
	return FindControlIndex(Name) != INDEX_NONE;
}

void FControlRigControlPose::ReplaceControlName(const FName& Name, const FName& NewName)
{
	const int32 Index = FindControlIndex(Name);
	if (Index != INDEX_NONE)
	{
		FRigControlCopy& Control = CopyOfControls[Index];
		Control.Name = NewName;
		CopyOfControlsNameToIndex.Remove(Name);
		CopyOfControlsNameToIndex.Add(Control.Name, Index);
	}
}

TArray<FName> FControlRigControlPose::GetControlNames() const
{
	TArray<FName> Controls;
	Controls.Reserve(CopyOfControls.Num());
	for (const FRigControlCopy& Control : CopyOfControls)
	{
		Controls.Add(Control.Name);
	}
	return Controls;
}

void FControlRigControlPose::SetUpControlMap()
{
	CopyOfControlsNameToIndex.Reset();

	for (int32 Index = 0; Index < CopyOfControls.Num(); ++Index)
	{
		const FRigControlCopy& Control = CopyOfControls[Index];
		CopyOfControlsNameToIndex.Add(Control.Name, Index);
	}
}

void FControlRigControlPose::PostSerialize(const FArchive& Ar)
{
	// Rebuild after load, undo, redo and duplicate, so the cache matches the CopyOfControls they wrote
	if (Ar.IsLoading())
	{
		SetUpControlMap();
	}
}


UControlRigPoseAsset::UControlRigPoseAsset(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
}

void UControlRigPoseAsset::PostLoad()
{
	Super::PostLoad();
	Pose.SetUpControlMap();
}

#if WITH_EDITOR
void UControlRigPoseAsset::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Rebuild after a details panel edits Pose in place, so the cache matches Pose.CopyOfControls
	Pose.SetUpControlMap();
}
#endif

void UControlRigPoseAsset::SavePose(UControlRig* InControlRig, bool bUseAll, bool bSaveValues)
{
	if (!InControlRig || !InControlRig->GetHierarchy())
	{
		RaisePoseScriptError(TEXT("SavePose: The Control Rig is null"));
		return;
	}
	if (!bUseAll && InControlRig->CurrentControlSelection().IsEmpty()
		&& RaisePoseScriptErrorIfScripted(TEXT("SavePose: No controls are selected on the Control Rig and bUseAll is false, so the pose would be empty")))
	{
		return;
	}
	Pose.SavePose(InControlRig,bUseAll, bSaveValues);
}

void UControlRigPoseAsset::PastePose(UControlRig* InControlRig, bool bDoKey, bool bDoMirror, bool bDoAdditive)
{
	PastePose(InControlRig, bDoKey, bDoMirror, bDoAdditive, nullptr);
}

void UControlRigPoseAsset::PastePose(UControlRig* InControlRig, bool bDoKey, bool bDoMirror, bool bDoAdditive, const TSet<FName>* InSelectedControls)
{
	if (!InControlRig || !InControlRig->GetHierarchy())
	{
		RaisePoseScriptError(TEXT("PastePose: The Control Rig is null"));
		return;
	}
	if ((InSelectedControls == nullptr || bDoAdditive) && InControlRig->CurrentControlSelection().IsEmpty()
		&& RaisePoseScriptErrorIfScripted(TEXT("PastePose: No controls are selected on the Control Rig; the pose only pastes onto selected controls (see SelectControls)")))
	{
		return;
	}
#if WITH_EDITOR
	FScopedTransaction ScopedTransaction(LOCTEXT("PastePoseTransaction", "Paste Pose"));
	InControlRig->Modify();
#endif
	if (bDoAdditive == false)
	{
		Pose.PastePose(InControlRig, bDoKey, bDoMirror, InSelectedControls);
	}
	else //if additive we blend with 1 since that uses current pose
	{
		FControlRigControlPose TempPose;
		GetCurrentPose(InControlRig, TempPose);
		Pose.BlendWithInitialPoses(TempPose, InControlRig, bDoKey, bDoMirror, 1.0, bDoAdditive);
		InControlRig->Evaluate_AnyThread();
		Pose.BlendWithInitialPoses(TempPose, InControlRig, bDoKey, bDoMirror, 1.0, bDoAdditive);

	}
}

void UControlRigPoseAsset::SelectControls(UControlRig* InControlRig, bool bDoMirror, bool bClearSelection)
{
	if (!InControlRig || !InControlRig->GetHierarchy())
	{
		RaisePoseScriptError(TEXT("SelectControls: The Control Rig is null"));
		return;
	}
	const TArray<FName> PoseControlNames = Pose.GetControlNames();
	const bool bAnyControlExists = PoseControlNames.ContainsByPredicate([InControlRig](const FName& Name)
		{
			return InControlRig->GetHierarchy()->Find<FRigControlElement>(FRigElementKey(Name, ERigElementType::Control)) != nullptr;
		});
	if (!bAnyControlExists
		&& RaisePoseScriptErrorIfScripted(TEXT("SelectControls: None of the pose's controls exist on the Control Rig")))
	{
		return;
	}

#if WITH_EDITOR
	FScopedTransaction ScopedTransaction(LOCTEXT("SelectControlTransaction", "Select Control"));
	InControlRig->Modify();
#endif

	const bool bSelect = true;
	const bool bUndo = true;

	if (bClearSelection)
	{
		InControlRig->ClearControlSelection(bUndo);
	}
	FControlRigPoseMirrorTable MirrorTable;
	FControlRigControlPose TempPose;
	if (bDoMirror)
	{
		TempPose.SavePose(InControlRig, true , false/*no values*/);
	}
	for (const FName& Name : PoseControlNames)
	{
		if (bDoMirror)
		{
			if (FRigControlElement* ControlElement = InControlRig->GetHierarchy()->Find<FRigControlElement>((FRigElementKey(Name, ERigElementType::Control))))
			{
				if (ControlElement->IsAnimationChannel())
				{
					continue;
				}
			}
			FRigControlCopy* CopyRigControl = MirrorTable.GetControl(InControlRig, TempPose, Name, bDoMirror);
			if (CopyRigControl)
			{
				InControlRig->SelectControl(CopyRigControl->Name, bSelect, bUndo);
			}
			else
			{
				InControlRig->SelectControl(Name, bSelect, bUndo);
			}
		}
		else
		{
			InControlRig->SelectControl(Name, bSelect, bUndo);
		}
	}
}

void UControlRigPoseAsset::GetCurrentPose(UControlRig* InControlRig, FControlRigControlPose& OutPose)
{
	if (!InControlRig || !InControlRig->GetHierarchy())
	{
		RaisePoseScriptError(TEXT("GetCurrentPose: The Control Rig is null"));
		return;
	}
	OutPose.SavePose(InControlRig, true);
}


TArray<FRigControlCopy> UControlRigPoseAsset::GetCurrentPose(UControlRig* InControlRig) 
{
	FControlRigControlPose TempPose;
	if (InControlRig)
	{
		TempPose.SavePose(InControlRig,true);
	}
	return TempPose.GetPoses();
}

void UControlRigPoseAsset::BlendWithInitialPoses(FControlRigControlPose& InitialPose, UControlRig* InControlRig, bool bDoKey, bool bDoMirror, float BlendValue, bool bDoAdditive)
{
	Pose.BlendWithInitialPoses(InitialPose, InControlRig, bDoKey, bDoMirror, BlendValue, bDoAdditive);
}

TArray<FName> UControlRigPoseAsset::GetControlNames() const
{
	return Pose.GetControlNames();
}

void UControlRigPoseAsset::ReplaceControlName(const FName& CurrentName, const FName& NewName)
{
	if (!Pose.ContainsName(CurrentName)
		&& RaisePoseScriptErrorIfScripted(FString::Printf(TEXT("ReplaceControlName: The pose has no control named '%s'"), *CurrentName.ToString())))
	{
		return;
	}
	if (NewName.IsNone()
		&& RaisePoseScriptErrorIfScripted(TEXT("ReplaceControlName: The new control name is empty")))
	{
		return;
	}
	if (NewName != CurrentName && Pose.ContainsName(NewName)
		&& RaisePoseScriptErrorIfScripted(FString::Printf(TEXT("ReplaceControlName: The pose already has a control named '%s'"), *NewName.ToString())))
	{
		return;
	}
	Pose.ReplaceControlName(CurrentName, NewName);
}

bool UControlRigPoseAsset::DoesMirrorMatch(UControlRig* ControlRig, const FName& ControlName)
{
	if (!ControlRig || !ControlRig->GetHierarchy())
	{
		RaisePoseScriptError(TEXT("DoesMirrorMatch: The Control Rig is null"));
		return false;
	}
	return (MirrorMatchTable.IsMatched(ControlRig,ControlName));
}


#undef LOCTEXT_NAMESPACE

