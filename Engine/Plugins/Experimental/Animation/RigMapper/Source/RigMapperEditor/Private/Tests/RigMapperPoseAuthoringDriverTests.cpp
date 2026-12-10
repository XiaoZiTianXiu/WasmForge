// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperPoseAuthoringDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AdvancedPreviewScene.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "CrossRig/RigMapperPoseAuthoringAnimInstance.h"
#include "ControlRig.h"
#include "CrossRig/RigMapperPoseAuthoringTypes.h"
#include "Misc/AutomationTest.h"
#include "Misc/MemStack.h"
#include "ReferenceSkeleton.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"
#include "UObject/StrongObjectPtr.h"
#include "Units/Execution/RigUnit_BeginExecution.h"
#include "Units/Execution/RigUnit_PrepareForExecution.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperPoseAuthoringHierarchyTest,
	"RigMapper.CrossRig.PoseAuthoring.Hierarchy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPoseAuthoringHierarchyTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::PoseAuthoring;
	TStrongObjectPtr<UControlRig> Rig(NewObject<UControlRig>());
	Rig->Initialize();
	URigHierarchy* Hierarchy = Rig->GetHierarchy();
	if (!TestNotNull(TEXT("Transient rig owns a hierarchy"), Hierarchy))
	{
		return false;
	}
	URigHierarchyController* Controller = Hierarchy->GetController(true);
	if (!TestNotNull(TEXT("Transient hierarchy has a controller"), Controller))
	{
		return false;
	}

	FRigControlSettings FloatSettings;
	FloatSettings.ControlType = ERigControlType::Float;
	FloatSettings.AnimationType = ERigControlAnimationType::AnimationControl;
	FloatSettings.LimitEnabled = {FRigControlLimitEnabled(true, true)};
	FloatSettings.MinimumValue = FRigControlValue::Make<float>(-2.0f);
	FloatSettings.MaximumValue = FRigControlValue::Make<float>(3.0f);
	const FRigElementKey FloatKey = Controller->AddControl(TEXT("Face"), FRigElementKey(), FloatSettings,
		FRigControlValue::Make<float>(0.25f), FTransform::Identity, FTransform::Identity, false);

	FRigControlSettings VectorSettings;
	VectorSettings.ControlType = ERigControlType::Vector2D;
	VectorSettings.AnimationType = ERigControlAnimationType::AnimationControl;
	VectorSettings.LimitEnabled.Reset();
	const FRigElementKey VectorKey = Controller->AddControl(TEXT("Eye"), FRigElementKey(), VectorSettings,
		FRigControlValue::Make<FVector3f>(FVector3f(0.1f, -0.2f, 0.0f)), FTransform::Identity, FTransform::Identity, false);

	FRigControlSettings TransformSettings;
	TransformSettings.ControlType = ERigControlType::Transform;
	TransformSettings.AnimationType = ERigControlAnimationType::AnimationControl;
	TransformSettings.LimitEnabled.SetNum(9);
	TransformSettings.LimitEnabled[5] = FRigControlLimitEnabled(true, true);
	TransformSettings.MinimumValue.SetFromTransform(FTransform(FRotator(0.0, 0.0, -45.0)),
		ERigControlType::Transform, ERigControlAxis::X);
	TransformSettings.MaximumValue.SetFromTransform(FTransform(FRotator(0.0, 0.0, 45.0)),
		ERigControlType::Transform, ERigControlAxis::X);
	FRigControlValue TransformValue;
	TransformValue.SetFromTransform(FTransform::Identity, ERigControlType::Transform, ERigControlAxis::X);
	const FRigElementKey TransformKey = Controller->AddControl(TEXT("Hand"), FRigElementKey(), TransformSettings,
		TransformValue, FTransform::Identity, FTransform::Identity, false);

	FRigMapperAuthoringSide Side;
	FString Warning;
	FString Error;
	TestTrue(TEXT("Continuous controls are gathered"), GatherControlChannels(*Hierarchy, Side, Warning));
	TestEqual(TEXT("Float, vector2 and transform expand to twelve channels"), Side.Channels.Num(), 12);
	const FRigMapperPoseValue* ScaleNeutral = Side.Neutral.FindValue(TEXT("Hand.sx"));
	if (TestNotNull(TEXT("Transform scale is captured"), ScaleNeutral))
	{
		TestEqual(TEXT("Scale neutral is one, not zero"), ScaleNeutral->Value, 1.0);
	}
	// ApplyControlChannels writes clamped values back, so the neutral copy must be mutable.
	FRigMapperAuthoringSide Neutral = Side;
	for (FRigMapperAuthoringChannel& Channel : Side.Channels)
	{
		if (Channel.Name == TEXT("Face"))
		{
			TestEqual(TEXT("Slider uses rig minimum"), Channel.SliderMin, -2.0);
			TestEqual(TEXT("Slider uses rig maximum"), Channel.SliderMax, 3.0);
			Channel.Value = 1.5;
		}
		else if (Channel.Name == TEXT("Eye.tx"))
		{
			Channel.Value = -0.75;
		}
		else if (Channel.Name == TEXT("Hand.rx"))
		{
			Channel.Value = 30.0;
		}
	}
	TestTrue(TEXT("Excluded-from-fit channels are still posed"), ApplyControlChannels(*Hierarchy, Side, Error));
	TestEqual(TEXT("Float changed"), Hierarchy->GetControlValue(FloatKey).Get<float>(), 1.5f);
	TestEqual(TEXT("Vector X changed"), Hierarchy->GetControlValue(VectorKey).Get<FVector3f>().X, -0.75f);
	const FTransform Posed = Hierarchy->GetControlValue(TransformKey).GetAsTransform(ERigControlType::Transform, ERigControlAxis::X);
	TestTrue(TEXT("Euler X is roll, not pitch"), FMath::IsNearlyEqual(Posed.Rotator().Roll, 30.0, 0.001));
	TestTrue(TEXT("Transform retains neutral scale"), Posed.GetScale3D().Equals(FVector::OneVector));

	FRigMapperAuthoringSide Invalid = Side;
	Invalid.Channels[0].Value = 2.0;
	Invalid.Channels.Last().Value = std::numeric_limits<double>::quiet_NaN();
	TestFalse(TEXT("Nonfinite value rejects the whole pose"), ApplyControlChannels(*Hierarchy, Invalid, Error));
	TestEqual(TEXT("Earlier float is not partially written"), Hierarchy->GetControlValue(FloatKey).Get<float>(), 1.5f);
	Invalid = Side;
	Invalid.Channels[0].Value = 2.0;
	Invalid.Channels.Last().Value = static_cast<double>(MAX_flt) * 2.0;
	TestFalse(TEXT("Finite doubles outside the native float range reject the whole pose"), ApplyControlChannels(*Hierarchy, Invalid, Error));
	TestEqual(TEXT("Overflow rejection preserves prior controls"), Hierarchy->GetControlValue(FloatKey).Get<float>(), 1.5f);
	Invalid = Side;
	Invalid.Channels[0].Name = TEXT("face");
	TestFalse(TEXT("Wrong case is rejected"), ApplyControlChannels(*Hierarchy, Invalid, Error));
	Invalid = Side;
	const FRigMapperAuthoringChannel Duplicate = Invalid.Channels[0];
	Invalid.Channels.Add(Duplicate);
	TestFalse(TEXT("Duplicate channel is rejected"), ApplyControlChannels(*Hierarchy, Invalid, Error));
	Invalid = Side;
	Invalid.Channels[0].Value = 4.0;
	TestTrue(TEXT("Enabled limits clamp instead of rejecting the pose"), ApplyControlChannels(*Hierarchy, Invalid, Error));
	TestEqual(TEXT("Float is clamped to the enabled maximum"), Hierarchy->GetControlValue(FloatKey).Get<float>(), 3.0f);
	TestEqual(TEXT("The session channel matches the clamped hierarchy value"), Invalid.Channels[0].Value, 3.0);
	Invalid = Side;
	for (FRigMapperAuthoringChannel& Channel : Invalid.Channels)
	{
		if (Channel.Name == TEXT("Hand.rx"))
		{
			TestTrue(TEXT("Roll slider reads limit flag index five"), FMath::IsNearlyEqual(Channel.SliderMax, 45.0, 0.001));
			Channel.Value = 60.0;
		}
	}
	TestTrue(TEXT("Transform Roll limit uses the correct enabled axis"), ApplyControlChannels(*Hierarchy, Invalid, Error));
	const FTransform ClampedRoll = Hierarchy->GetControlValue(TransformKey).GetAsTransform(ERigControlType::Transform, ERigControlAxis::X);
	TestTrue(TEXT("Roll is clamped to the enabled maximum"), FMath::IsNearlyEqual(ClampedRoll.Rotator().Roll, 45.0, 0.001));

	FRigMapperAuthoringSide Partial;
	Partial.Channels.Add(Side.Channels[0]);
	Partial.Channels[0].Value = 0.5;
	TestTrue(TEXT("Partial pose does not invent missing channels"), ApplyControlChannels(*Hierarchy, Partial, Error));
	TestEqual(TEXT("Missing vector channel retains its value"), Hierarchy->GetControlValue(VectorKey).Get<FVector3f>().X, -0.75f);
	TestTrue(TEXT("Explicit neutral restoration succeeds"), ApplyControlChannels(*Hierarchy, Neutral, Error));
	TestEqual(TEXT("Actual float neutral restored"), Hierarchy->GetControlValue(FloatKey).Get<float>(), 0.25f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperPoseAuthoringInvalidSetupTest,
	"RigMapper.CrossRig.PoseAuthoring.InvalidSetup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPoseAuthoringInvalidSetupTest::RunTest(const FString& Parameters)
{
	FAdvancedPreviewScene Scene{FPreviewScene::ConstructionValues()};
	FRigMapperPoseAuthoringDriver Driver;
	FRigMapperAuthoringSide Side;
	FRigMapperAuthoringChannel& Sentinel = Side.Channels.AddDefaulted_GetRef();
	Sentinel.Name = TEXT("Preserved");
	Sentinel.Value = 0.75;
	FString Error;
	TestFalse(TEXT("No mesh cannot initialize"), Driver.Initialize(Scene, FRigMapperAuthoringRigSettings(), Side, Error));
	TestNull(TEXT("Failed setup publishes no component"), Driver.GetComponent());
	TestEqual(TEXT("Failed setup preserves caller channels"), Side.Channels.Num(), 1);
	TestEqual(TEXT("Failed setup preserves caller values"), Side.Channels[0].Value, 0.75);
	TestFalse(TEXT("Uninitialized pose is rejected"), Driver.ApplyPose(Side, Error));
	TestFalse(TEXT("Uninitialized frame sample is rejected"), Driver.SampleAnimation(0.0, Side, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperPoseAuthoringEvaluationTest,
	"RigMapper.CrossRig.PoseAuthoring.RepeatedEvaluation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPoseAuthoringEvaluationTest::RunTest(const FString& Parameters)
{
	const FTransform ChildRest(FVector(0.0, 10.0, 0.0));
	TStrongObjectPtr<USkeleton> Skeleton(NewObject<USkeleton>());
	{
		FReferenceSkeletonModifier Modifier(Skeleton.Get());
		Modifier.Add(FMeshBoneInfo(TEXT("root"), TEXT("root"), INDEX_NONE), FTransform::Identity);
		Modifier.Add(FMeshBoneInfo(TEXT("child"), TEXT("child"), 0), ChildRest);
	}
	TStrongObjectPtr<UControlRig> Rig(NewObject<UControlRig>());
	Rig->Initialize(false);
	Rig->ExecuteConstructionEvents();
	URigHierarchy* Hierarchy = Rig->GetHierarchy();
	URigHierarchyController* Controller = Hierarchy->GetController(true);
	const FRigElementKey RootKey = Controller->AddBone(TEXT("root"), FRigElementKey(), FTransform::Identity);
	const FRigElementKey ChildKey = Controller->AddBone(TEXT("child"), RootKey, ChildRest, false);
	const FRigElementKey CurveKey = Controller->AddCurve(TEXT("expression"), 0.0f, false);
	FRigControlSettings Settings;
	Settings.ControlType = ERigControlType::Float;
	Settings.AnimationType = ERigControlAnimationType::AnimationControl;
	Settings.LimitEnabled.Reset();
	const FRigElementKey ControlKey = Controller->AddControl(TEXT("amount"), FRigElementKey(), Settings,
		FRigControlValue::Make<float>(0.0f), FTransform::Identity, FTransform::Identity, false);
	// Initialize queued both construction events; ExecuteConstructionEvents above only consumed Prepare.
	// Drain PostPrepare before caching mappings, otherwise it sorts newly added elements during the first solve.
	AddInfo(FString::Printf(TEXT("PostPrepare pending before fixture finalization: %d"),
		Rig->IsRunOnceEvent(FRigUnit_PostPrepareForExecution::EventName)));
	Rig->SetEventQueue({});
	Rig->Evaluate_AnyThread();
	TestFalse(TEXT("Construction completed before mappings are cached"), Rig->IsConstructionRequired());
	TestFalse(TEXT("Post construction completed before mappings are cached"),
		Rig->IsRunOnceEvent(FRigUnit_PostPrepareForExecution::EventName));
	Rig->SetEventQueue({FRigUnit_BeginExecution::EventName});

	TStrongObjectPtr<USkeletalMeshComponent> Component(NewObject<USkeletalMeshComponent>());
	TStrongObjectPtr<URigMapperPoseAuthoringAnimInstance> Instance(
		NewObject<URigMapperPoseAuthoringAnimInstance>(Component.Get()));
	Instance->SetControlRig(Rig.Get());
	FAnimInstanceProxy& Proxy = Instance->GetProxyOnGameThread<FAnimInstanceProxy>();
	const TArray<FBoneIndexType> BoneIndices{0, 1};
	Proxy.GetRequiredBones().InitializeTo(BoneIndices, UE::Anim::FCurveFilterSettings(), *Skeleton);
	Instance->CacheBonesForTest();

	int32 SolveCount = 0;
	// A solve test double avoids compiling an asset, but exercises the production anim node's complete IO path.
	const FDelegateHandle Handle = Rig->OnExecuted_AnyThread().AddLambda(
		[&](URigVMHost* Host, const FName& EventName)
		{
			if (EventName == FRigUnit_BeginExecution::EventName)
			{
				++SolveCount;
				TestFalse(TEXT("Previous solve's curve is unset before solving"), Hierarchy->IsCurveValueSet(CurveKey));
				const float Amount = Hierarchy->GetControlValue(ControlKey).Get<float>();
				FTransform Transform = Hierarchy->GetLocalTransform(ChildKey);
				Transform.AddToTranslation(FVector(Amount, 0.0, 0.0));
				Hierarchy->SetLocalTransform(ChildKey, Transform);
				Hierarchy->SetCurveValue(CurveKey, Amount);
			}
		});
	Hierarchy->SetControlValue(ControlKey, FRigControlValue::Make<float>(2.0f));
	{
		FMemMark Mark(FMemStack::Get());
		FPoseContext First(&Proxy);
		FPoseContext Repeated(&Proxy);
		FPoseContext Neutral(&Proxy);
		Instance->EvaluatePoseForTest(First);
		Instance->EvaluatePoseForTest(Repeated);
		AddInfo(FString::Printf(TEXT("Child local: first [%s], repeated [%s], hierarchy [%s]"),
			*First.Pose[FCompactPoseBoneIndex(1)].ToString(), *Repeated.Pose[FCompactPoseBoneIndex(1)].ToString(),
			*Hierarchy->GetLocalTransform(ChildKey).ToString()));
		TestEqual(TEXT("Both forward solves execute"), SolveCount, 2);
		TestEqual(TEXT("Reset does not overwrite authored controls"), Hierarchy->GetControlValue(ControlKey).Get<float>(), 2.0f);
		TestTrue(TEXT("Full skeletal output contains the solved child transform"),
			First.Pose[FCompactPoseBoneIndex(1)].Equals(FTransform(FVector(2.0, 10.0, 0.0))));
		for (int32 BoneIndex = 0; BoneIndex < BoneIndices.Num(); ++BoneIndex)
		{
			TestTrue(TEXT("Repeated solve produces the same complete bone pose"),
				Repeated.Pose[FCompactPoseBoneIndex(BoneIndex)].Equals(First.Pose[FCompactPoseBoneIndex(BoneIndex)]));
		}
		Hierarchy->SetControlValue(ControlKey, FRigControlValue::Make<float>(0.0f));
		Instance->EvaluatePoseForTest(Neutral);
		TestEqual(TEXT("Neutral solve executes"), SolveCount, 3);
		TestTrue(TEXT("Neutral restores root"), Neutral.Pose[FCompactPoseBoneIndex(0)].Equals(FTransform::Identity));
		TestTrue(TEXT("Neutral restores child instead of keeping the prior offset"),
			Neutral.Pose[FCompactPoseBoneIndex(1)].Equals(ChildRest));
	}
	Rig->OnExecuted_AnyThread().Remove(Handle);
	return true;
}

#endif
