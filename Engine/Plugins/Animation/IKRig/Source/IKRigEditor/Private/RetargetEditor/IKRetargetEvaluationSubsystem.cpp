// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RetargetEditor/IKRetargetEvaluationSubsystem.h"

#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "IKRigAssetVisibility.h"
#include "IKRigEditor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "RetargetEditor/IKRetargeterController.h"
#include "RetargetEditor/IKRetargetFrameEvaluator.h"
#include "RetargetEditor/IKRetargetScopedEditorInstances.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "Retargeter/IKRetargetProfile.h"
#include "Retargeter/RetargetOps/RetargetCurvesOp.h"
#include "Rig/IKRigDefinition.h"
#include "Rig/IKRigProcessor.h"
#include "RigEditor/IKRigController.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IKRetargetEvaluationSubsystem)

UAsyncFunctionResultIKRetargetBatchResults* UIKRetargetEvaluationSubsystem::RunBatchRetargetAsync(const FIKRetargetBatchOperationInputs& Inputs)
{
	return UIKRetargetBatchOperation::RunBatchRetargetAsync(Inputs, TEXT("RunBatchRetargetAsync"));
}

void UIKRetargetEvaluationSubsystem::Deinitialize()
{
	UIKRetargetBatchOperation::AbortAsyncBatches(TEXT("RunBatchRetargetAsync: The editor is shutting down, so the batch was stopped."));
	Super::Deinitialize();
}

namespace IKRetargetEvaluationPrivate
{
	// A refused call logs a warning for native callers and raises a script error, which only reaches Python and Blueprint callers.
	static void RefuseScriptCall(const TCHAR* InFunctionName, const FString& InReason)
	{
		UE_LOGF(LogIKRigEditor, Warning, "%ls: %ls", InFunctionName, *InReason);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: %s"), InFunctionName, *InReason));
	}

	// False, after refusing the call, if any of InHiddenAssets is given: assets in a folder the project's folder permissions do not let anyone
	// see (which UEFN restricts), which a script cannot read, as the Content Browser does not show them
	static bool CheckNoHiddenAssets(const TCHAR* InFunctionName, TConstArrayView<FString> InHiddenAssets)
	{
		if (InHiddenAssets.IsEmpty())
		{
			return true;
		}
		RefuseScriptCall(InFunctionName, UE::IKRigEditor::Private::GetHiddenAssetsReason(InHiddenAssets));
		return false;
	}

	static bool CheckAssetIsVisible(const TCHAR* InFunctionName, const UObject* InAsset)
	{
		if (!InAsset || UE::IKRigEditor::Private::IsAssetVisible(InAsset))
		{
			return true;
		}
		return CheckNoHiddenAssets(InFunctionName, TArray<FString>{ InAsset->GetPathName() });
	}

	// Reads the component-space transform of each of the given bones from a pose. Refuses the call if the pose lacks one of them.
	static bool ReadComponentPose(
		const TCHAR* InFunctionName,
		const FAnimPose& InPose,
		const TArray<FName>& InBoneNames,
		const USkeletalMesh& InMesh,
		TArray<FTransform>& OutComponentPose)
	{
		TArray<FName> PoseBoneNames;
		UAnimPoseExtensions::GetBoneNames(InPose, PoseBoneNames);
		const TSet<FName> PoseBones(PoseBoneNames);
		OutComponentPose.SetNum(InBoneNames.Num());
		for (int32 BoneIndex = 0; BoneIndex < InBoneNames.Num(); ++BoneIndex)
		{
			if (!PoseBones.Contains(InBoneNames[BoneIndex]))
			{
				RefuseScriptCall(InFunctionName, FString::Printf(TEXT("The pose has no bone %s, which the mesh %s has. Make the pose from that mesh or its skeleton."),
					*InBoneNames[BoneIndex].ToString(), *InMesh.GetName()));
				return false;
			}
			OutComponentPose[BoneIndex] = UAnimPoseExtensions::GetBonePose(InPose, InBoneNames[BoneIndex], EAnimPoseSpaces::World);
		}
		return true;
	}

	// Makes a pose for the mesh's skeleton from the component-space transforms of the mesh's bones (bones only the skeleton has keep its reference pose).
	static FAnimPose MakeAnimPose(
		const USkeletalMesh& InMesh,
		const TArray<FName>& InBoneNames,
		const TArray<FTransform>& InComponentPose)
	{
		FAnimPose Pose;
		const USkeleton* Skeleton = InMesh.GetSkeleton();
		if (!Skeleton)
		{
			return Pose; // the callers refuse a mesh with no skeleton first
		}
		// GetReferencePose only reads the skeleton
		UAnimPoseExtensions::GetReferencePose(const_cast<USkeleton*>(Skeleton), Pose);
		TArray<FName> PoseBoneNames;
		UAnimPoseExtensions::GetBoneNames(Pose, PoseBoneNames);

		// SetBonePose regenerates every world space transform of the pose each time it is called, which makes setting a whole pose bone by bone
		// O(bones^3). FAnimPose has no bulk setter and its arrays are protected, so write the local transforms in one pass through its reflected
		// LocalSpacePoses array (parallel to its bone names) and let a single SetBonePose regenerate the world space transforms once.
		static const FArrayProperty* LocalSpacePosesProperty = CastField<FArrayProperty>(FAnimPose::StaticStruct()->FindPropertyByName(TEXT("LocalSpacePoses")));
		ensureMsgf(LocalSpacePosesProperty, TEXT("FAnimPose::LocalSpacePoses was not found, so retargeted poses are written bone by bone, which is much slower."));
		TArray<FTransform>* LocalSpacePoses = LocalSpacePosesProperty ? LocalSpacePosesProperty->ContainerPtrToValuePtr<TArray<FTransform>>(&Pose) : nullptr;
		const bool bCanWriteInOnePass = LocalSpacePoses && LocalSpacePoses->Num() == PoseBoneNames.Num() && !PoseBoneNames.IsEmpty();

		TMap<FName, int32> PoseBoneIndices;
		PoseBoneIndices.Reserve(PoseBoneNames.Num());
		for (int32 PoseBoneIndex = 0; PoseBoneIndex < PoseBoneNames.Num(); ++PoseBoneIndex)
		{
			PoseBoneIndices.Add(PoseBoneNames[PoseBoneIndex], PoseBoneIndex);
		}

		TMap<FName, int32> MeshBoneIndices;
		MeshBoneIndices.Reserve(InBoneNames.Num());
		for (int32 BoneIndex = 0; BoneIndex < InBoneNames.Num(); ++BoneIndex)
		{
			MeshBoneIndices.Add(InBoneNames[BoneIndex], BoneIndex);
		}

		// The pose composes local transforms in the skeleton's hierarchy, which can have bones the mesh lacks between a mesh bone and its parent
		// in the mesh. So walk the pose's bones (parents come first) and take each local transform relative to the bone's parent in the skeleton:
		// a mesh bone gets its component-space transform from the processor, a bone only the skeleton has keeps its reference local transform.
		const FReferenceSkeleton& SkeletonHierarchy = Skeleton->GetReferenceSkeleton();
		TArray<FTransform> PoseComponentTransforms;
		TArray<FTransform> PoseLocalTransforms;
		PoseComponentTransforms.SetNum(PoseBoneNames.Num());
		PoseLocalTransforms.SetNum(PoseBoneNames.Num());
		for (int32 PoseBoneIndex = 0; PoseBoneIndex < PoseBoneNames.Num(); ++PoseBoneIndex)
		{
			const FName BoneName = PoseBoneNames[PoseBoneIndex];
			const int32 SkeletonBoneIndex = SkeletonHierarchy.FindBoneIndex(BoneName);
			const int32 SkeletonParentIndex = SkeletonBoneIndex == INDEX_NONE ? INDEX_NONE : SkeletonHierarchy.GetParentIndex(SkeletonBoneIndex);
			const int32* ParentPoseIndex = SkeletonParentIndex == INDEX_NONE ? nullptr : PoseBoneIndices.Find(SkeletonHierarchy.GetBoneName(SkeletonParentIndex));
			const FTransform ParentComponentTransform = (ParentPoseIndex && *ParentPoseIndex < PoseBoneIndex) ? PoseComponentTransforms[*ParentPoseIndex] : FTransform::Identity;

			if (const int32* MeshBoneIndex = MeshBoneIndices.Find(BoneName))
			{
				PoseComponentTransforms[PoseBoneIndex] = InComponentPose[*MeshBoneIndex];
				PoseLocalTransforms[PoseBoneIndex] = PoseComponentTransforms[PoseBoneIndex].GetRelativeTransform(ParentComponentTransform);
			}
			else
			{
				PoseLocalTransforms[PoseBoneIndex] = bCanWriteInOnePass
					? (*LocalSpacePoses)[PoseBoneIndex]
					: UAnimPoseExtensions::GetBonePose(Pose, BoneName, EAnimPoseSpaces::Local);
				PoseComponentTransforms[PoseBoneIndex] = PoseLocalTransforms[PoseBoneIndex] * ParentComponentTransform;
			}
		}

		if (bCanWriteInOnePass)
		{
			*LocalSpacePoses = PoseLocalTransforms;
			UAnimPoseExtensions::SetBonePose(Pose, (*LocalSpacePoses)[0], PoseBoneNames[0], EAnimPoseSpaces::Local);
		}
		else
		{
			for (int32 PoseBoneIndex = 0; PoseBoneIndex < PoseBoneNames.Num(); ++PoseBoneIndex)
			{
				UAnimPoseExtensions::SetBonePose(Pose, PoseLocalTransforms[PoseBoneIndex], PoseBoneNames[PoseBoneIndex], EAnimPoseSpaces::Local);
			}
		}
		return Pose;
	}

	// Reads the curves of a pose as two parallel arrays.
	static void GetPoseCurves(const FAnimPose& InPose, TArray<FName>& OutCurveNames, TArray<float>& OutCurveValues)
	{
		UAnimPoseExtensions::GetCurveNames(InPose, OutCurveNames);
		OutCurveValues.Reset(OutCurveNames.Num());
		for (const FName& CurveName : OutCurveNames)
		{
			OutCurveValues.Add(UAnimPoseExtensions::GetCurveWeight(InPose, CurveName));
		}
	}

	// Writes the curves of a pose. FAnimPose has no curve setter and its arrays are protected, so they are written through its reflected
	// CurveNames and CurveValues arrays (the same way MakeAnimPose writes the local transforms).
	static void SetPoseCurves(FAnimPose& InOutPose, TArray<FName>&& InCurveNames, TArray<float>&& InCurveValues)
	{
		static const FArrayProperty* CurveNamesProperty = CastField<FArrayProperty>(FAnimPose::StaticStruct()->FindPropertyByName(TEXT("CurveNames")));
		static const FArrayProperty* CurveValuesProperty = CastField<FArrayProperty>(FAnimPose::StaticStruct()->FindPropertyByName(TEXT("CurveValues")));
		if (!ensureMsgf(CurveNamesProperty && CurveValuesProperty, TEXT("FAnimPose::CurveNames or CurveValues was not found, so retargeted poses carry no curves.")))
		{
			return;
		}
		*CurveNamesProperty->ContainerPtrToValuePtr<TArray<FName>>(&InOutPose) = MoveTemp(InCurveNames);
		*CurveValuesProperty->ContainerPtrToValuePtr<TArray<float>>(&InOutPose) = MoveTemp(InCurveValues);
	}

	// Runs one frame's curves through the retargeter's enabled curve ops, in stack order, the way the batch retarget's ApplyCurveOps runs
	// every frame of an animation through them, and writes the result into the pose.
	static void RetargetCurvesIntoPose(const FIKRetargetProcessor& InProcessor, const TArray<FName>& InCurveNames, const TArray<float>& InCurveValues, FAnimPose& InOutPose)
	{
		FIKRetargetCurvesOpBase::FCurveData CurveData;
		CurveData.Names = InCurveNames;
		CurveData.Flags.Init(0, InCurveNames.Num());
		CurveData.Colors.Init(FLinearColor::White, InCurveNames.Num());
		FIKRetargetCurvesOpBase::FFrameValues FrameValues;
		TArray<TOptional<float>>& Values = FrameValues.AddDefaulted_GetRef();
		for (const float CurveValue : InCurveValues)
		{
			Values.Add(CurveValue);
		}

		for (const FInstancedStruct& OpStruct : InProcessor.GetRetargetOps())
		{
			const UScriptStruct* OpType = OpStruct.GetScriptStruct();
			if (OpType && OpType->IsChildOf(FIKRetargetCurvesOpBase::StaticStruct()))
			{
				const FIKRetargetCurvesOpBase& CurvesOp = OpStruct.Get<FIKRetargetCurvesOpBase>();
				if (CurvesOp.IsEnabled())
				{
					FIKRetargetCurvesOpBase::FCurveData OutCurveData;
					FIKRetargetCurvesOpBase::FFrameValues OutFrameValues;
					CurvesOp.ProcessAnimSequenceCurves(MoveTemp(CurveData), MoveTemp(FrameValues), OutCurveData, OutFrameValues);
					CurveData = MoveTemp(OutCurveData);
					FrameValues = MoveTemp(OutFrameValues);
				}
			}
		}

		TArray<FName> OutCurveNames;
		TArray<float> OutCurveValues;
		for (int32 CurveIndex = 0; !FrameValues.IsEmpty() && CurveIndex < CurveData.Names.Num(); ++CurveIndex)
		{
			if (FrameValues[0].IsValidIndex(CurveIndex) && FrameValues[0][CurveIndex].IsSet())
			{
				OutCurveNames.Add(CurveData.Names[CurveIndex]);
				OutCurveValues.Add(FrameValues[0][CurveIndex].GetValue());
			}
		}
		SetPoseCurves(InOutPose, MoveTemp(OutCurveNames), MoveTemp(OutCurveValues));
	}

	// The checks the retarget functions make before they set up a processor: the meshes (passed in, or the IK Rigs' preview meshes as the batch
	// retarget uses, not the retargeter's own preview meshes), the override sets, and that the retargeter would run with these meshes (which also
	// keeps the processor away from the asserts ValidateRetargeter reports).
	static bool PrepareToRetarget(
		const TCHAR* InFunctionName,
		UIKRetargeter* InRetargeter,
		const TArray<FName>& InOverrideSetNames,
		USkeletalMesh* InSourceMesh,
		USkeletalMesh* InTargetMesh,
		USkeletalMesh*& OutSourceMesh,
		USkeletalMesh*& OutTargetMesh)
	{
		if (!InRetargeter)
		{
			RefuseScriptCall(InFunctionName, TEXT("No IK Retargeter was given."));
			return false;
		}

		// the retargeter, its IK Rigs and the meshes must be visible, which is checked before they are loaded
		if (!CheckNoHiddenAssets(InFunctionName, UE::IKRigEditor::Private::GetHiddenRetargetAssets(InRetargeter, InSourceMesh, InTargetMesh)))
		{
			return false;
		}

		const UIKRigDefinition* SourceIKRig = InRetargeter->GetIKRig(ERetargetSourceOrTarget::Source);
		const UIKRigDefinition* TargetIKRig = InRetargeter->GetIKRig(ERetargetSourceOrTarget::Target);
		OutSourceMesh = InSourceMesh ? InSourceMesh : (SourceIKRig ? SourceIKRig->GetPreviewMesh() : nullptr);
		OutTargetMesh = InTargetMesh ? InTargetMesh : (TargetIKRig ? TargetIKRig->GetPreviewMesh() : nullptr);
		if (!OutSourceMesh || !OutTargetMesh)
		{
			RefuseScriptCall(InFunctionName, FString::Printf(TEXT("There is no %s skeletal mesh. Pass one in, or give the %s IK Rig a preview mesh."),
				OutSourceMesh ? TEXT("target") : TEXT("source"), OutSourceMesh ? TEXT("target") : TEXT("source")));
			return false;
		}
		for (const USkeletalMesh* Mesh : { OutSourceMesh, OutTargetMesh })
		{
			if (!Mesh->GetSkeleton())
			{
				RefuseScriptCall(InFunctionName, FString::Printf(TEXT("The skeletal mesh %s has no skeleton, so a pose cannot be made for it."), *Mesh->GetName()));
				return false;
			}
		}

		const UIKRetargeterController* Controller = UIKRetargeterController::GetController(InRetargeter);

		for (const FName& OverrideSetName : InOverrideSetNames)
		{
			if (!InRetargeter->GetOverrideSetByName(OverrideSetName))
			{
				RefuseScriptCall(InFunctionName, FString::Printf(TEXT("Override set does not exist: %s."), *OverrideSetName.ToString()));
				return false;
			}
		}

		const FIKRetargeterValidationReport Report = Controller->ValidateRetargeter(OutSourceMesh, OutTargetMesh);
		if (!Report.bIsReady)
		{
			RefuseScriptCall(InFunctionName, FString::Printf(TEXT("The retargeter would not run with these meshes: %s"),
				Report.Errors.IsEmpty() ? TEXT("see ValidateRetargeter().") : *FString::Join(Report.Errors, TEXT(" "))));
			return false;
		}

		return true;
	}

	// Sets a processor up the way the batch retarget does (with the asset's settings profile). Refuses the call if it cannot be set up.
	static bool InitializeProcessor(
		const TCHAR* InFunctionName,
		FIKRetargetProcessor& InOutProcessor,
		const UIKRetargeter& InRetargeter,
		const USkeletalMesh& InSourceMesh,
		const USkeletalMesh& InTargetMesh)
	{
		FRetargetProfile Profile;
		Profile.FillProfileWithAssetSettings(&InRetargeter);
		FRetargetInitParameters Params;
		Params.SourceSkeletalMesh = &InSourceMesh;
		Params.TargetSkeletalMesh = &InTargetMesh;
		Params.RetargeterAsset = &InRetargeter;
		Params.CustomProfile = &Profile;
		Params.bSuppressWarnings = true;
		InOutProcessor.Initialize(Params);
		if (!InOutProcessor.IsInitialized())
		{
			RefuseScriptCall(InFunctionName, TEXT("The retargeter could not be set up with these meshes."));
			return false;
		}
		return true;
	}

	// Retargets an animation in order from frame 0 to InEndFrame, as the batch retarget does, so that ops that carry state from frame to frame
	// match it, and returns the target pose of each frame from InStartFrame. The range must already be checked against the animation.
	static TArray<FAnimPose> RetargetFrameRange(
		const TCHAR* InFunctionName,
		UIKRetargeter* InRetargeter,
		UAnimSequence& InSequence,
		const int32 InStartFrame,
		const int32 InEndFrame,
		const TArray<FName>& InOverrideSetNames,
		USkeletalMesh* InSourceMesh,
		USkeletalMesh* InTargetMesh)
	{
		USkeletalMesh* SourceMesh = nullptr;
		USkeletalMesh* TargetMesh = nullptr;
		if (!PrepareToRetarget(InFunctionName, InRetargeter, InOverrideSetNames, InSourceMesh, InTargetMesh, SourceMesh, TargetMesh))
		{
			return {};
		}

		// a processor that is gone when this returns, so the asset's ops are pointed back at what they pointed at before
		const UE::IKRigEditor::Private::FScopedEditorInstancePointers KeepEditorInstances(*InRetargeter);
		FIKRetargetProcessor Processor;
		if (!InitializeProcessor(InFunctionName, Processor, *InRetargeter, *SourceMesh, *TargetMesh))
		{
			return {};
		}

		const FRetargetSkeleton& TargetSkeleton = Processor.GetSkeleton(ERetargetSourceOrTarget::Target);
		UE::IKRigEditor::Private::FRetargetFrameEvaluator Evaluator(Processor, *InRetargeter, InOverrideSetNames);
		Evaluator.BeginSequence(InSequence);

		// the animation's float curves, the ones the batch retarget processes with the curve ops
		const TArray<FFloatCurve>& FloatCurves = InSequence.GetDataModel()->GetFloatCurves();
		TArray<FName> CurveNames;
		TArray<float> CurveValues;
		CurveNames.Reserve(FloatCurves.Num());
		for (const FFloatCurve& FloatCurve : FloatCurves)
		{
			CurveNames.Add(FloatCurve.GetName());
		}

		TArray<FAnimPose> Poses;
		Poses.Reserve(InEndFrame - InStartFrame + 1);
		for (int32 FrameIndex = 0; FrameIndex <= InEndFrame; ++FrameIndex)
		{
			const TArray<FTransform>& TargetComponentPose = Evaluator.EvaluateFrame(FrameIndex);
			if (FrameIndex >= InStartFrame)
			{
				FAnimPose& Pose = Poses.Add_GetRef(MakeAnimPose(*TargetMesh, TargetSkeleton.BoneNames, TargetComponentPose));
				const float FrameTime = static_cast<float>(InSequence.GetTimeAtFrame(FrameIndex));
				CurveValues.Reset(FloatCurves.Num());
				for (const FFloatCurve& FloatCurve : FloatCurves)
				{
					CurveValues.Add(FloatCurve.Evaluate(FrameTime));
				}
				RetargetCurvesIntoPose(Processor, CurveNames, CurveValues, Pose);
			}
		}
		return Poses;
	}
}

FAnimPose UIKRetargetEvaluationSubsystem::RetargetPose(
	UIKRetargeter* InRetargeter,
	const FAnimPose& InSourcePose,
	const TArray<FName>& InOverrideSetNames,
	USkeletalMesh* InSourceMesh,
	USkeletalMesh* InTargetMesh) const
{
	using namespace IKRetargetEvaluationPrivate;
	static const TCHAR* FunctionName = TEXT("RetargetPose");

	USkeletalMesh* SourceMesh = nullptr;
	USkeletalMesh* TargetMesh = nullptr;
	if (!PrepareToRetarget(FunctionName, InRetargeter, InOverrideSetNames, InSourceMesh, InTargetMesh, SourceMesh, TargetMesh))
	{
		return FAnimPose();
	}

	// a processor that is gone when this returns, so the asset's ops are pointed back at what they pointed at before
	const UE::IKRigEditor::Private::FScopedEditorInstancePointers KeepEditorInstances(*InRetargeter);
	FIKRetargetProcessor Processor;
	if (!InitializeProcessor(FunctionName, Processor, *InRetargeter, *SourceMesh, *TargetMesh))
	{
		return FAnimPose();
	}

	TArray<FTransform> SourceComponentPose;
	if (!ReadComponentPose(FunctionName, InSourcePose, Processor.GetSkeleton(ERetargetSourceOrTarget::Source).BoneNames, *SourceMesh, SourceComponentPose))
	{
		return FAnimPose();
	}

	// one pose, retargeted as the first frame of a playback
	UE::IKRigEditor::Private::FRetargetFrameEvaluator Evaluator(Processor, *InRetargeter, InOverrideSetNames);
	Processor.OnPlaybackReset();
	const TArray<FTransform>& TargetComponentPose = Evaluator.EvaluatePose(SourceComponentPose);

	const FRetargetSkeleton& TargetSkeleton = Processor.GetSkeleton(ERetargetSourceOrTarget::Target);
	FAnimPose Result = MakeAnimPose(*TargetMesh, TargetSkeleton.BoneNames, TargetComponentPose);
	TArray<FName> CurveNames;
	TArray<float> CurveValues;
	GetPoseCurves(InSourcePose, CurveNames, CurveValues);
	RetargetCurvesIntoPose(Processor, CurveNames, CurveValues, Result);
	return Result;
}

FAnimPose UIKRetargetEvaluationSubsystem::RetargetFrame(
	UIKRetargeter* InRetargeter,
	UAnimSequence* InSequence,
	const int32 InFrameIndex,
	const TArray<FName>& InOverrideSetNames,
	USkeletalMesh* InSourceMesh,
	USkeletalMesh* InTargetMesh) const
{
	using namespace IKRetargetEvaluationPrivate;
	static const TCHAR* FunctionName = TEXT("RetargetFrame");

	if (!InSequence)
	{
		RefuseScriptCall(FunctionName, TEXT("No animation was given."));
		return FAnimPose();
	}
	if (!CheckAssetIsVisible(FunctionName, InSequence))
	{
		return FAnimPose();
	}

	// an animation with no skeleton cannot be sampled, and the batch retarget refuses it too
	if (!InSequence->GetSkeleton())
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("%s has no skeleton, so it cannot be retargeted."), *InSequence->GetName()));
		return FAnimPose();
	}

	const int32 NumFrames = InSequence->GetNumberOfSampledKeys();
	if (InFrameIndex < 0 || InFrameIndex >= NumFrames)
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("Frame %d is not in %s, which has %d frames (0 to %d)."), InFrameIndex, *InSequence->GetName(), NumFrames, NumFrames - 1));
		return FAnimPose();
	}

	TArray<FAnimPose> Poses = RetargetFrameRange(FunctionName, InRetargeter, *InSequence, InFrameIndex, InFrameIndex, InOverrideSetNames, InSourceMesh, InTargetMesh);
	return Poses.IsEmpty() ? FAnimPose() : MoveTemp(Poses[0]);
}

TArray<FAnimPose> UIKRetargetEvaluationSubsystem::RetargetFrames(
	UIKRetargeter* InRetargeter,
	UAnimSequence* InSequence,
	const int32 InStartFrame,
	const int32 InEndFrame,
	const TArray<FName>& InOverrideSetNames,
	USkeletalMesh* InSourceMesh,
	USkeletalMesh* InTargetMesh) const
{
	using namespace IKRetargetEvaluationPrivate;
	static const TCHAR* FunctionName = TEXT("RetargetFrames");

	if (!InSequence)
	{
		RefuseScriptCall(FunctionName, TEXT("No animation was given."));
		return {};
	}
	if (!CheckAssetIsVisible(FunctionName, InSequence))
	{
		return {};
	}

	// an animation with no skeleton cannot be sampled, and the batch retarget refuses it too
	if (!InSequence->GetSkeleton())
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("%s has no skeleton, so it cannot be retargeted."), *InSequence->GetName()));
		return {};
	}

	const int32 NumFrames = InSequence->GetNumberOfSampledKeys();
	const int32 EndFrame = InEndFrame == INDEX_NONE ? NumFrames - 1 : InEndFrame;
	if (InStartFrame < 0 || EndFrame < InStartFrame || EndFrame >= NumFrames)
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("Frames %d to %d are not in %s, which has %d frames (0 to %d)."),
			InStartFrame, InEndFrame, *InSequence->GetName(), NumFrames, NumFrames - 1));
		return {};
	}

	return RetargetFrameRange(FunctionName, InRetargeter, *InSequence, InStartFrame, EndFrame, InOverrideSetNames, InSourceMesh, InTargetMesh);
}

FAnimPose UIKRetargetEvaluationSubsystem::SolveIKRig(
	UIKRigDefinition* InIKRig,
	const FAnimPose& InInputPose,
	const TArray<FIKRigGoal>& InGoals,
	USkeletalMesh* InSkeletalMesh,
	const FTransform& InComponentToWorld) const
{
	using namespace IKRetargetEvaluationPrivate;
	static const TCHAR* FunctionName = TEXT("SolveIKRig");

	if (!InIKRig)
	{
		RefuseScriptCall(FunctionName, TEXT("No IK Rig was given."));
		return FAnimPose();
	}

	// the IK Rig and the mesh must be visible; the IK Rig's own mesh is judged by its soft reference, before it is loaded
	{
		TArray<FString> HiddenAssets;
		if (!UE::IKRigEditor::Private::IsAssetVisible(InIKRig))
		{
			HiddenAssets.Add(InIKRig->GetPathName());
		}
		const FSoftObjectPath MeshPath = InSkeletalMesh ? FSoftObjectPath(InSkeletalMesh) : InIKRig->PreviewSkeletalMesh.ToSoftObjectPath();
		if (HiddenAssets.IsEmpty() && !UE::IKRigEditor::Private::IsAssetVisible(MeshPath))
		{
			HiddenAssets.Add(MeshPath.ToString());
		}
		if (!CheckNoHiddenAssets(FunctionName, HiddenAssets))
		{
			return FAnimPose();
		}
	}

	USkeletalMesh* Mesh = InSkeletalMesh ? InSkeletalMesh : InIKRig->GetPreviewMesh();
	if (!Mesh)
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("IK Rig, '%s' has no skeletal mesh to solve on. Pass one in."), *InIKRig->GetName()));
		return FAnimPose();
	}
	if (!Mesh->GetSkeleton())
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("The skeletal mesh %s has no skeleton, so a pose cannot be made for it."), *Mesh->GetName()));
		return FAnimPose();
	}

	// the same checks ValidateIKRig makes, which also keep the processor away from the asserts it reports
	const FIKRigValidationReport Report = UIKRigController::GetController(InIKRig)->ValidateIKRig(Mesh);
	if (!Report.bIsValid)
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("The IK Rig cannot run on this mesh: %s"),
			Report.Errors.IsEmpty() ? TEXT("see ValidateIKRig().") : *FString::Join(Report.Errors, TEXT(" "))));
		return FAnimPose();
	}

	// each goal given must be one of the IK Rig's, matched by name
	TMap<FName, FName> RigGoalBones;
	for (const UIKRigEffectorGoal* RigGoal : InIKRig->GetGoalArray())
	{
		if (RigGoal)
		{
			RigGoalBones.Add(RigGoal->GoalName, RigGoal->BoneName);
		}
	}
	for (const FIKRigGoal& Goal : InGoals)
	{
		if (!RigGoalBones.Contains(Goal.Name))
		{
			RefuseScriptCall(FunctionName, FString::Printf(TEXT("IK Rig, '%s' has no goal named %s."), *InIKRig->GetName(), *Goal.Name.ToString()));
			return FAnimPose();
		}
	}

	FIKRigProcessor Processor;
	Processor.Initialize(InIKRig, Mesh, FIKRigGoalContainer());
	if (!Processor.IsInitialized())
	{
		RefuseScriptCall(FunctionName, TEXT("The IK Rig could not be set up on this mesh."));
		return FAnimPose();
	}

	const FIKRigSkeleton& Skeleton = Processor.GetSkeleton();
	if (UAnimPoseExtensions::IsValid(InInputPose))
	{
		TArray<FTransform> InputComponentPose;
		if (!ReadComponentPose(FunctionName, InInputPose, Skeleton.BoneNames, *Mesh, InputComponentPose))
		{
			return FAnimPose();
		}
		Processor.SetInputPoseGlobal(InputComponentPose);
	}
	else
	{
		Processor.SetInputPoseToRefPose();
	}

	// the goals given are used as given; the others keep their bone where the input pose has it
	for (const TPair<FName, FName>& RigGoal : RigGoalBones)
	{
		const FIKRigGoal* GivenGoal = InGoals.FindByPredicate([&RigGoal](const FIKRigGoal& Goal) { return Goal.Name == RigGoal.Key; });
		FIKRigGoal Goal = GivenGoal ? *GivenGoal : FIKRigGoal(RigGoal.Key, RigGoal.Value);
		Goal.BoneName = RigGoal.Value;
		Processor.SetIKGoal(Goal);
	}

	// World-space goals are brought into component space with the transform the mesh would have in the world
	Processor.Solve(InComponentToWorld.Inverse());
	TArray<FTransform> OutputComponentPose;
	Processor.GetOutputPoseGlobal(OutputComponentPose);
	return MakeAnimPose(*Mesh, Skeleton.BoneNames, OutputComponentPose);
}
