// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Animation/AnimSequence.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimRootMotionProvider.h"
#include "Animation/Skeleton.h"
#include "Features/IModularFeatures.h"
#include "Misc/MemStack.h"
#include "ReferenceSkeleton.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescContainer.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFNetArchive.h"
#include "UAF/AnimNodes/UAFSequenceSamplerNode.h"
#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::UAF::AnimNode::Tests::SequenceSampler
{
	static const FName CurveName(TEXT("SamplerTestCurve"));
	static constexpr int32 FrameRate = 30;
	static constexpr int32 NumFrames = 60;
	static constexpr float SequenceLength = 2.0f;
	static constexpr float MovingRootSpeed = 50.0f;

	// Do not require Control Rig generated data models for these headless samples. Restores every provider on exit.
	struct FScopedLegacyModel
	{
		TArray<UE::Anim::DataModel::IAnimationDataModels*> Providers;

		FScopedLegacyModel()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			const FName Name = UE::Anim::DataModel::IAnimationDataModels::GetModularFeatureName();
			Providers = Features.GetModularFeatureImplementations<UE::Anim::DataModel::IAnimationDataModels>(Name);
			for (UE::Anim::DataModel::IAnimationDataModels* Provider : Providers)
			{
				Features.UnregisterModularFeature(Name, Provider);
			}
		}

		~FScopedLegacyModel()
		{
			for (UE::Anim::DataModel::IAnimationDataModels* Provider : Providers)
			{
				IModularFeatures::Get().RegisterModularFeature(UE::Anim::DataModel::IAnimationDataModels::GetModularFeatureName(), Provider);
			}
		}
	};

	// A 2 second sequence at 30 frames per second. The probe bone moves 100 units per second from ProbeOffset,
	// so the pose reads back the time it was sampled at. The curve rises from 0 to 20.
	// A non-zero RootSpeed moves the root and enables root motion.
	static UAnimSequence* MakeSequence(USkeleton* Skeleton, float ProbeOffset, float RootSpeed = 0.0f)
	{
		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage());
		Sequence->SetSkeleton(Skeleton);
		Sequence->bEnableRootMotion = RootSpeed != 0.0f;
		IAnimationDataController& Controller = Sequence->GetController();
		Controller.OpenBracket(NSLOCTEXT("UAFSequenceSamplerTest", "Setup", "Setup sequence sampler test"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(FrameRate, 1), false);
		Controller.SetNumberOfFrames(NumFrames, false);
		for (int32 Bone = 0; Bone < 2; ++Bone)
		{
			const FName Name = Bone == 0 ? FName(TEXT("Root")) : FName(TEXT("Probe"));
			TArray<FVector3f> Positions;
			TArray<FVector3f> Scales;
			TArray<FQuat4f> Rotations;
			for (int32 Key = 0; Key <= NumFrames; ++Key)
			{
				const float Time = static_cast<float>(Key) / FrameRate;
				Positions.Add(FVector3f(Bone == 0 ? RootSpeed * Time : ProbeOffset + 100.0f * Time, 0.0f, 0.0f));
				Rotations.Add(FQuat4f::Identity);
				Scales.Add(FVector3f::OneVector);
			}
			Controller.AddBoneCurve(Name, false);
			Controller.SetBoneTrackKeys(Name, Positions, Rotations, Scales, false);
		}
		const FAnimationCurveIdentifier Curve(CurveName, ERawCurveTrackTypes::RCT_Float);
		Controller.AddCurve(Curve, AACF_DefaultCurve, false);
		Controller.SetCurveKeys(Curve, {FRichCurveKey(0.0f, 0.0f), FRichCurveKey(SequenceLength, 20.0f)}, false);
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);
		Sequence->CacheDerivedDataForCurrentPlatform();
		Sequence->WaitOnExistingCompression();
		return Sequence;
	}

	static void AddNotify(UAnimSequenceBase* Animation, FName Name, float Time)
	{
		FAnimNotifyEvent& Event = Animation->Notifies.AddDefaulted_GetRef();
		Event.NotifyName = Name;
		Event.SetTime(Time);
	}

	struct FFixture
	{
		FMemMark Mark{FMemStack::Get()};
		FScopedLegacyModel LegacyModel;
		TStrongObjectPtr<USkeleton> Skeleton{NewObject<USkeleton>(GetTransientPackage())};
		TStrongObjectPtr<UAnimSequence> First;
		TStrongObjectPtr<UAnimSequence> Second;
		TStrongObjectPtr<UAnimSequence> Moving;

		FFixture()
		{
			{
				// The modifier rebuilds the reference skeleton when it goes out of scope. A sequence that compresses
				// before that sees an empty skeleton and fails a bone container assert.
				FReferenceSkeletonModifier Modifier(Skeleton.Get());
				Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
				Modifier.Add(FMeshBoneInfo(TEXT("Probe"), TEXT("Probe"), 0), FTransform::Identity);
			}
			First.Reset(MakeSequence(Skeleton.Get(), 0.0f));
			Second.Reset(MakeSequence(Skeleton.Get(), 1000.0f));
			Moving.Reset(MakeSequence(Skeleton.Get(), 0.0f, MovingRootSpeed));
		}

		FUAFSequenceSamplerNodeDesc MakeDesc(EUAFSequenceSampleMode SampleMode = EUAFSequenceSampleMode::Time) const
		{
			FUAFSequenceSamplerNodeDesc Desc;
			Desc.Sequence.SetConstantValue(First.Get());
			Desc.SampleMode = SampleMode;
			return Desc;
		}
	};

	struct FPoseSample
	{
		double ProbeX = 0.0;
		float Curve = 0.0f;

		// Identity when the sequence has no root motion
		FTransform RootMotion = FTransform::Identity;
	};

	static FUAFSequenceSamplerNode& AsSampler(const FUAFAnimNodePtr& Node)
	{
		check(Node.IsValid() && Node->GetTypeId() == FUAFSequenceSamplerNode::AnimNodeTypeId);
		return static_cast<FUAFSequenceSamplerNode&>(*Node.GetReference());
	}

	// Evaluates the node's output AnimOp and reads the probe bone translation and the test curve from the pose it pushes
	static bool SamplePose(FAutomationTestBase& Test, USkeleton* Skeleton, FUAFAnimNode& Node, FPoseSample& OutSample)
	{
		FUAFAnimOp* AnimOp = Node.GetPostAnimOp();
		// Explicit null checks rather than TestNotNull, which static analysis cannot see through
		if (AnimOp == nullptr || AnimOp == FUAFNullAnimOp::Get())
		{
			Test.AddError(TEXT("The sampler does not output a decompressed pose"));
			return false;
		}

		TStrongObjectPtr<UAbstractSkeletonSetBinding> Binding(NewObject<UAbstractSkeletonSetBinding>(GetTransientPackage()));
		if (!Test.TestTrue(TEXT("Skeleton binding"), Binding->SetSkeleton(Skeleton)))
		{
			return false;
		}
		// Adds the root motion attribute, which a binding created as an asset gets from its factory
		Binding->AddDefaultAttributes();
		TStrongObjectPtr<UAbstractSkeletonLabelBinding> Labels(NewObject<UAbstractSkeletonLabelBinding>(GetTransientPackage()));
		TOptional<FUAFAnimOpValueEvaluationContext> RootContext = FUAFAnimOpValueEvaluationContext::Create(Binding.Get(), Labels.Get(), nullptr, NAME_None);
		if (!Test.TestTrue(TEXT("Evaluation context"), RootContext.IsSet()))
		{
			return false;
		}
		FUAFAnimOpValueEvaluator Evaluator(nullptr, MoveTemp(*RootContext), 0);
		AnimOp->EvaluateValues(Evaluator);
		const FPoseValueBundleCoWRef Pose = Evaluator.GetEvaluationStack().Pop();

		const auto* Bones = Pose.Get().FindBoneTransforms();
		if (Bones == nullptr)
		{
			Test.AddError(TEXT("The pose has no bone values"));
			return false;
		}
		const FAttributeSetIndex ProbeIndex = Bones->GetTypedSet().GetIndex(Bones->GetTypedSet().FindBindingIndex(TEXT("Probe")));
		if (!Test.TestTrue(TEXT("Probe bone is mapped"), static_cast<bool>(ProbeIndex)))
		{
			return false;
		}
		OutSample.ProbeX = Bones->GetValue(ProbeIndex).Value.GetTranslation().X;

		const auto* Curves = Pose.Get().GetUnboundValueMaps().Find<FFloatAnimationAttribute>();
		const auto* Curve = Curves ? Curves->Find(CurveName) : nullptr;
		if (Curve == nullptr)
		{
			Test.AddError(TEXT("The pose is missing the test curve"));
			return false;
		}
		OutSample.Curve = Curve->Value;

		OutSample.RootMotion = FTransform::Identity;
		if (const FTypedSetSchema* AttributeSet = Pose.Get().GetNamedSet().FindTypedSet<FTransformAnimationAttribute>())
		{
			const FAttributeSetIndex RootMotionIndex = AttributeSet->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName);
			const TBoundValueMap<FTransformAnimationAttribute>* RootMotionMap = Pose.Get().GetBoundValueMaps().Find<FTransformAnimationAttribute>(FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>());
			if (RootMotionIndex.IsValid() && RootMotionMap != nullptr)
			{
				OutSample.RootMotion = RootMotionMap->GetValue(RootMotionIndex).Value;
			}
		}
		return true;
	}

	static TArray<FName> EvaluateNotifyNames(FUAFAnimNode& Node)
	{
		TArray<FName> Names;
		if (FUAFAnimOp* AnimOp = Node.GetPostAnimOp())
		{
			FUAFNotifyEvaluationResult Result;
			FUAFAnimOpNotifyEvaluator Evaluator(nullptr, Result);
			AnimOp->EvaluateNotifies(Evaluator);
			for (const FUAFNotifyDispatchEntry& Entry : Result.Notifies)
			{
				const FAnimNotifyEvent* Event = Entry.Ref.GetNotify();
				Names.Add(Event ? Event->NotifyName : NAME_None);
			}
		}
		return Names;
	}

	// Runs one update in a context of its own, as each frame does. Reusing a context across updates would trip
	// the check that a node does not swap its output AnimOp after its post update.
	// The context the test keeps alive owns node construction and destruction.
	static void Update(FUAFAnimNodeReferenceCollector& References, FUAFAnimNode& Node, float PlayRate = 1.0f)
	{
		FUAFAnimGraphUpdateContext UpdateContext(nullptr, nullptr, References, 0.1f);
		UpdateContext.PushPlayRate(PlayRate);
		UpdateGraph(UpdateContext, Node);
		UpdateContext.PopPlayRate();
	}

	static TArray<uint8> SaveToBuffer(FUAFAnimNode& Node)
	{
		TArray<uint8> Buffer;
		FUAFNetArchive Writer(Buffer, true);
		SaveAnimNodeState(Writer, Node);
		return Buffer;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSamplerResolveSampleTime, "Animation.UAF.AnimNode.SequenceSampler.ResolveSampleTime", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FSequenceSamplerResolveSampleTime::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		const UAnimSequence& Sequence = *Fixture.First;
		TestEqual(TEXT("The sequence has a key per frame plus the last"), Sequence.GetNumberOfSampledKeys(), NumFrames + 1);

		TestEqual(TEXT("A time inside the sequence is kept"), FUAFSequenceSamplerNode::ResolveSampleTime(Sequence, EUAFSequenceSampleMode::Time, 0.75f, 0), 0.75f);
		TestEqual(TEXT("A negative time clamps to the start"), FUAFSequenceSamplerNode::ResolveSampleTime(Sequence, EUAFSequenceSampleMode::Time, -1.0f, 0), 0.0f);
		TestEqual(TEXT("A time past the end clamps to the end"), FUAFSequenceSamplerNode::ResolveSampleTime(Sequence, EUAFSequenceSampleMode::Time, 5.0f, 0), SequenceLength);

		TestEqual(TEXT("A keyframe maps to its time at the sampling frame rate"), FUAFSequenceSamplerNode::ResolveSampleTime(Sequence, EUAFSequenceSampleMode::Keyframe, 0.0f, 15), 0.5f, 1.e-6f);
		TestEqual(TEXT("The last keyframe maps to the end"), FUAFSequenceSamplerNode::ResolveSampleTime(Sequence, EUAFSequenceSampleMode::Keyframe, 0.0f, NumFrames), SequenceLength, 1.e-6f);
		TestEqual(TEXT("A negative keyframe clamps to the start"), FUAFSequenceSamplerNode::ResolveSampleTime(Sequence, EUAFSequenceSampleMode::Keyframe, 0.0f, -3), 0.0f);
		TestEqual(TEXT("A keyframe past the end clamps to the end"), FUAFSequenceSamplerNode::ResolveSampleTime(Sequence, EUAFSequenceSampleMode::Keyframe, 0.0f, 1000), SequenceLength);
		TestEqual(TEXT("Keyframe mode ignores the time input"), FUAFSequenceSamplerNode::ResolveSampleTime(Sequence, EUAFSequenceSampleMode::Keyframe, 1.0f, 0), 0.0f);
		TestEqual(TEXT("Time mode ignores the keyframe input"), FUAFSequenceSamplerNode::ResolveSampleTime(Sequence, EUAFSequenceSampleMode::Time, 0.0f, 30), 0.0f);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSamplerCreation, "Animation.UAF.AnimNode.SequenceSampler.Creation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FSequenceSamplerCreation::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		FUAFSequenceSamplerNodeDesc Desc = Fixture.MakeDesc();
		FUAFSequenceSamplerNodeDesc EmptyDesc;
		FUAFAnimNodeReferenceCollector References;
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, References, 0.1f);

		TestTrue(TEXT("The desc reports its sequence to the asset selector"), Desc.GetAsset() == Fixture.First.Get());
		TestTrue(TEXT("The sequence property only accepts sequences"), Desc.Sequence.GetObjectClass() == UAnimSequence::StaticClass());

		const FUAFAnimNodePtr Node = Desc.CreateInstance(Context);
		if (!TestTrue(TEXT("The desc builds a sampler"), Node.IsValid() && Node->GetTypeId() == FUAFSequenceSamplerNode::AnimNodeTypeId))
		{
			return false;
		}
		TestTrue(TEXT("The sampler holds the sequence"), AsSampler(Node).GetSequence() == Fixture.First.Get());

		const FUAFAnimNodePtr Empty = EmptyDesc.CreateInstance(Context);
		if (!TestTrue(TEXT("A desc without a sequence still builds a sampler"), Empty.IsValid()))
		{
			return false;
		}
		TestTrue(TEXT("A sampler without a sequence outputs the null pose"), Empty->GetPostAnimOp() == FUAFNullAnimOp::Get());

#if UAF_TRACE_ENABLED
		TestEqual(TEXT("The debug name names the node type and the sequence"), Node->GetDebugName(), FString::Printf(TEXT("Sequence Sampler \"%s\""), *Fixture.First->GetName()));
		TestEqual(TEXT("The debug name of a sampler without a sequence names the node type"), Empty->GetDebugName(), FString(TEXT("Sequence Sampler")));
#endif

		Update(References, *Empty);
		TestTrue(TEXT("Updating a sampler without a sequence keeps the null pose"), Empty->GetPostAnimOp() == FUAFNullAnimOp::Get());
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSamplerSampleByTime, "Animation.UAF.AnimNode.SequenceSampler.SampleByTime", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FSequenceSamplerSampleByTime::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		FUAFSequenceSamplerNodeDesc Desc = Fixture.MakeDesc(EUAFSequenceSampleMode::Time);
		Desc.SampleTime = 0.5f;
		Desc.KeyframeIndex = 45;
		FUAFAnimNodeReferenceCollector References;
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, References, 0.1f);

		const FUAFAnimNodePtr Node = Desc.CreateInstance(Context);
		Update(References, *Node);
		TestEqual(TEXT("The sampler sits at the sample time"), AsSampler(Node).GetCurrentTime(), 0.5f);

		FPoseSample Sample;
		if (!SamplePose(*this, Fixture.Skeleton.Get(), *Node, Sample))
		{
			return false;
		}
		TestTrue(TEXT("The pose comes from the sample time, not the keyframe"), FMath::IsNearlyEqual(Sample.ProbeX, 50.0, 0.01));
		TestEqual(TEXT("The curve comes from the sample time"), Sample.Curve, 5.0f, 0.01f);

		// Between keyframes, the pose interpolates
		Desc.SampleTime = 0.51f;
		Update(References, *Node);
		if (!SamplePose(*this, Fixture.Skeleton.Get(), *Node, Sample))
		{
			return false;
		}
		TestTrue(TEXT("A time between keyframes interpolates"), FMath::IsNearlyEqual(Sample.ProbeX, 51.0, 0.01));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSamplerSampleByKeyframe, "Animation.UAF.AnimNode.SequenceSampler.SampleByKeyframe", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FSequenceSamplerSampleByKeyframe::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		FUAFSequenceSamplerNodeDesc Desc = Fixture.MakeDesc(EUAFSequenceSampleMode::Keyframe);
		Desc.SampleTime = 0.5f;
		Desc.KeyframeIndex = 45;
		FUAFAnimNodeReferenceCollector References;
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, References, 0.1f);

		const FUAFAnimNodePtr Node = Desc.CreateInstance(Context);
		Update(References, *Node);
		TestEqual(TEXT("The sampler sits at the keyframe time"), AsSampler(Node).GetCurrentTime(), 1.5f, 1.e-6f);

		FPoseSample Sample;
		if (!SamplePose(*this, Fixture.Skeleton.Get(), *Node, Sample))
		{
			return false;
		}
		TestTrue(TEXT("The pose comes from the keyframe, not the sample time"), FMath::IsNearlyEqual(Sample.ProbeX, 150.0, 0.01));

		Desc.KeyframeIndex = NumFrames + 10;
		Update(References, *Node);
		if (!SamplePose(*this, Fixture.Skeleton.Get(), *Node, Sample))
		{
			return false;
		}
		TestTrue(TEXT("A keyframe past the end samples the last keyframe"), FMath::IsNearlyEqual(Sample.ProbeX, 200.0, 0.01));
		return true;
	}

	// The play rate workaround this node replaces froze transitions along with the pose. The sampler must not depend on either.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSamplerIgnoresTime, "Animation.UAF.AnimNode.SequenceSampler.IgnoresDeltaTimeAndPlayRate", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FSequenceSamplerIgnoresTime::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		FUAFSequenceSamplerNodeDesc Desc = Fixture.MakeDesc();
		Desc.SampleTime = 0.5f;
		Desc.bTeleportToSamplePoint = false;
		FUAFAnimNodeReferenceCollector References;
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, References, 0.1f);

		const FUAFAnimNodePtr Node = Desc.CreateInstance(Context);
		const float PlayRates[] = {1.0f, 0.0f, 2.0f, -1.0f};
		for (const float PlayRate : PlayRates)
		{
			Update(References, *Node, PlayRate);
			Update(References, *Node, PlayRate);
			TestEqual(*FString::Printf(TEXT("The sample time holds at play rate %.1f"), PlayRate), AsSampler(Node).GetCurrentTime(), 0.5f);
		}

		// The input alone moves the sample point, even at a play rate of 0
		Desc.SampleTime = 1.25f;
		Update(References, *Node, 0.0f);
		TestEqual(TEXT("A new sample time applies at a play rate of 0"), AsSampler(Node).GetCurrentTime(), 1.25f);

		FPoseSample Sample;
		if (!SamplePose(*this, Fixture.Skeleton.Get(), *Node, Sample))
		{
			return false;
		}
		TestTrue(TEXT("The pose follows the new sample time"), FMath::IsNearlyEqual(Sample.ProbeX, 125.0, 0.01));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSamplerSequenceChange, "Animation.UAF.AnimNode.SequenceSampler.SequenceChange", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FSequenceSamplerSequenceChange::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		AddNotify(Fixture.Second.Get(), TEXT("SecondNotify"), 0.25f);
		FUAFSequenceSamplerNodeDesc Desc = Fixture.MakeDesc();
		Desc.SampleTime = 0.5f;
		Desc.bTeleportToSamplePoint = false;
		FUAFAnimNodeReferenceCollector References;
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, References, 0.1f);

		const FUAFAnimNodePtr Node = Desc.CreateInstance(Context);
		Update(References, *Node);

		// Swapping the sequence is the asset player case that stalled at a play rate of 0. It must apply on the next update.
		Desc.Sequence.SetConstantValue(Fixture.Second.Get());
		Update(References, *Node);
		TestTrue(TEXT("The sampler switches to the new sequence"), AsSampler(Node).GetSequence() == Fixture.Second.Get());
		TestEqual(TEXT("The new sequence is sampled at the current sample point"), AsSampler(Node).GetCurrentTime(), 0.5f);
		TestEqual(TEXT("Starting a new sequence does not play it from its start"), EvaluateNotifyNames(*Node).Num(), 0);

		FPoseSample Sample;
		if (!SamplePose(*this, Fixture.Skeleton.Get(), *Node, Sample))
		{
			return false;
		}
		TestTrue(TEXT("The pose comes from the new sequence alone, without a transition"), FMath::IsNearlyEqual(Sample.ProbeX, 1050.0, 0.01));

		Desc.Sequence.SetConstantValue(nullptr);
		Update(References, *Node);
		TestTrue(TEXT("Clearing the sequence outputs the null pose"), Node->GetPostAnimOp() == FUAFNullAnimOp::Get());

		Desc.Sequence.SetConstantValue(Fixture.First.Get());
		Update(References, *Node);
		TestTrue(TEXT("Setting a sequence again outputs its pose"), Node->GetPostAnimOp() != FUAFNullAnimOp::Get() && AsSampler(Node).GetSequence() == Fixture.First.Get());
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSamplerTeleportAndNotifies, "Animation.UAF.AnimNode.SequenceSampler.TeleportAndNotifies", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FSequenceSamplerTeleportAndNotifies::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		const FName MidNotify(TEXT("MidNotify"));
		const FName EndNotify(TEXT("EndNotify"));
		AddNotify(Fixture.First.Get(), MidNotify, 0.25f);
		AddNotify(Fixture.First.Get(), EndNotify, 1.95f);
		FUAFAnimNodeReferenceCollector References;
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, References, 0.1f);

		// Teleporting, the default, moves without notifies
		{
			FUAFSequenceSamplerNodeDesc Desc = Fixture.MakeDesc();
			Desc.SampleTime = 0.1f;
			const FUAFAnimNodePtr Node = Desc.CreateInstance(Context);
			Update(References, *Node);
			Desc.SampleTime = 0.4f;
			Update(References, *Node);
			TestEqual(TEXT("A teleport reaches the sample time"), AsSampler(Node).GetCurrentTime(), 0.4f);
			TestEqual(TEXT("A teleport emits no notifies"), EvaluateNotifyNames(*Node).Num(), 0);
		}

		// Without teleporting, the first update jumps and later moves play the sequence in between
		{
			FUAFSequenceSamplerNodeDesc Desc = Fixture.MakeDesc();
			Desc.SampleTime = 0.3f;
			Desc.bTeleportToSamplePoint = false;
			Desc.LoopMode = EAnimAssetLoopMode::ForceNonLoop;
			const FUAFAnimNodePtr Node = Desc.CreateInstance(Context);
			Update(References, *Node);
			TestEqual(TEXT("The first update jumps over the notify between the start and the sample time"), EvaluateNotifyNames(*Node).Num(), 0);

			Desc.SampleTime = 0.1f;
			Update(References, *Node);
			TArray<FName> Names = EvaluateNotifyNames(*Node);
			TestTrue(TEXT("Moving backward over a notify emits it"), Names.Num() == 1 && Names[0] == MidNotify);

			Update(References, *Node);
			TestEqual(TEXT("A sample point that holds emits nothing"), EvaluateNotifyNames(*Node).Num(), 0);

			// Without looping, 0.1 to 1.99 plays forward across everything in between
			Desc.SampleTime = 1.99f;
			Update(References, *Node);
			Names = EvaluateNotifyNames(*Node);
			TestTrue(TEXT("A non-looping sequence plays forward the long way"), Names.Contains(MidNotify) && Names.Contains(EndNotify));
		}

		// A looping sequence takes the shorter way around
		{
			FUAFSequenceSamplerNodeDesc Desc = Fixture.MakeDesc();
			Desc.SampleTime = 1.9f;
			Desc.bTeleportToSamplePoint = false;
			Desc.LoopMode = EAnimAssetLoopMode::ForceLoop;
			const FUAFAnimNodePtr Node = Desc.CreateInstance(Context);
			Update(References, *Node);

			Desc.SampleTime = 0.1f;
			Update(References, *Node);
			TestEqual(TEXT("Wrapping lands on the sample time"), AsSampler(Node).GetCurrentTime(), 0.1f);
			const TArray<FName> Names = EvaluateNotifyNames(*Node);
			TestTrue(TEXT("Wrapping forward emits the notify before the end"), Names.Contains(EndNotify));
			TestFalse(TEXT("Wrapping forward does not play back through the middle"), Names.Contains(MidNotify));
		}
		return true;
	}

	// Like the Animation Blueprint Evaluate Sequence node, a teleport extracts no root motion and a moving sample
	// point extracts the root motion between the previous and the new point
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSamplerRootMotion, "Animation.UAF.AnimNode.SequenceSampler.RootMotion", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FSequenceSamplerRootMotion::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		USkeleton* Skeleton = Fixture.Skeleton.Get();
		FUAFAnimNodeReferenceCollector References;
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, References, 0.1f);

		const auto TestRootMotion = [this, Skeleton](const TCHAR* What, FUAFAnimNode& Node, double ExpectedX)
		{
			FPoseSample Sample;
			if (SamplePose(*this, Skeleton, Node, Sample))
			{
				const FVector Translation = Sample.RootMotion.GetTranslation();
				TestTrue(*FString::Printf(TEXT("%ls (expected %.2f, got %.2f)"), What, ExpectedX, Translation.X), Translation.Equals(FVector(ExpectedX, 0.0, 0.0), 0.01));
			}
		};

		{
			FUAFSequenceSamplerNodeDesc Desc = Fixture.MakeDesc();
			Desc.Sequence.SetConstantValue(Fixture.Moving.Get());
			Desc.SampleTime = 0.5f;
			Desc.bTeleportToSamplePoint = false;
			Desc.LoopMode = EAnimAssetLoopMode::ForceNonLoop;
			const FUAFAnimNodePtr Node = Desc.CreateInstance(Context);

			Update(References, *Node);
			TestRootMotion(TEXT("Jumping to the first sample point extracts no root motion"), *Node, 0.0);

			Desc.SampleTime = 1.0f;
			Update(References, *Node);
			TestRootMotion(TEXT("Moving forward extracts the root motion in between"), *Node, 0.5 * MovingRootSpeed);

			Update(References, *Node);
			TestRootMotion(TEXT("A sample point that holds extracts no root motion"), *Node, 0.0);

			Desc.SampleTime = 0.6f;
			Update(References, *Node);
			TestRootMotion(TEXT("Moving backward extracts reversed root motion"), *Node, -0.4 * MovingRootSpeed);

			Desc.bTeleportToSamplePoint = true;
			Desc.SampleTime = 1.5f;
			Update(References, *Node);
			TestRootMotion(TEXT("A teleport extracts no root motion"), *Node, 0.0);
		}

		{
			FUAFSequenceSamplerNodeDesc Desc = Fixture.MakeDesc();
			Desc.Sequence.SetConstantValue(Fixture.Moving.Get());
			Desc.SampleTime = 1.9f;
			Desc.bTeleportToSamplePoint = false;
			Desc.LoopMode = EAnimAssetLoopMode::ForceLoop;
			const FUAFAnimNodePtr Node = Desc.CreateInstance(Context);
			Update(References, *Node);

			Desc.SampleTime = 0.1f;
			Update(References, *Node);
			TestRootMotion(TEXT("Wrapping a looping sequence extracts the root motion across the loop"), *Node, 0.2 * MovingRootSpeed);
		}

		{
			FUAFSequenceSamplerNodeDesc Desc = Fixture.MakeDesc();
			Desc.SampleTime = 1.5f;
			Desc.bTeleportToSamplePoint = false;
			const FUAFAnimNodePtr Node = Desc.CreateInstance(Context);
			Update(References, *Node);

			Desc.Sequence.SetConstantValue(Fixture.Moving.Get());
			Update(References, *Node);
			TestRootMotion(TEXT("Switching to a sequence with root motion extracts none on the switch"), *Node, 0.0);
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSamplerSerializationRoundTrip, "Animation.UAF.AnimNode.SequenceSampler.SerializationRoundTrip", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FSequenceSamplerSerializationRoundTrip::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		// What a clone reads back. First, so it outlives the nodes that may point into it.
		TArray<TInstancedStruct<FUAFAnimNodeDesc>> RestoredDescs;
		FUAFSequenceSamplerNodeDesc Desc = Fixture.MakeDesc();
		Desc.SampleTime = 0.7f;
		Desc.bTeleportToSamplePoint = false;
		FUAFAnimNodeReferenceCollector References;
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, References, 0.1f);

		TArray<uint8> Buffer;
		{
			const FUAFAnimNodePtr Source = Desc.CreateInstance(Context);
			Update(References, *Source);
			Buffer = SaveToBuffer(*Source);
		}

		FUAFNetArchive Reader(Buffer, false);
		const FUAFAnimNodePtr Clone = CloneAnimNodeTree(Reader, Context, RestoredDescs);
		if (!TestTrue(TEXT("The buffer alone produced a sampler"), Clone.IsValid() && Clone->GetTypeId() == FUAFSequenceSamplerNode::AnimNodeTypeId))
		{
			return false;
		}
		TestTrue(TEXT("The clone resolves the sequence"), AsSampler(Clone).GetSequence() == Fixture.First.Get());
		TestEqual(TEXT("The clone carries the sample time"), AsSampler(Clone).GetCurrentTime(), 0.7f);
		TestTrue(TEXT("The clone has its output AnimOp wired"), Clone->GetPostAnimOp() != nullptr && Clone->GetPostAnimOp() != FUAFNullAnimOp::Get());
		TestTrue(TEXT("Re-capturing the clone reproduces the buffer"), SaveToBuffer(*Clone) == Buffer);

		// The clone reads its inputs from the restored desc
		if (!TestEqual(TEXT("The clone restored its desc"), RestoredDescs.Num(), 1))
		{
			return false;
		}
		RestoredDescs[0].GetMutable<FUAFSequenceSamplerNodeDesc>().SampleTime = 1.1f;
		Update(References, *Clone);
		TestEqual(TEXT("The clone follows its restored desc"), AsSampler(Clone).GetCurrentTime(), 1.1f);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSamplerDescContainerRoundTrip, "Animation.UAF.AnimNode.SequenceSampler.DescContainerRoundTrip", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FSequenceSamplerDescContainerRoundTrip::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		TArray<TInstancedStruct<FUAFAnimNodeDesc>> RestoredDescs;
		FUAFAnimNodeReferenceCollector References;
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, References, 0.1f);

		TArray<uint8> Buffer;
		{
			// Code builds a sampler from a desc it does not keep
			FUAFSequenceSamplerNodeDesc Desc = Fixture.MakeDesc(EUAFSequenceSampleMode::Keyframe);
			Desc.KeyframeIndex = 30;
			const FUAFAnimNodePtr Source = MakeAnimNodeWithDesc<FUAFSequenceSamplerNode>(Context, Desc);
			Update(References, *Source);
			TestEqual(TEXT("A sampler built from code samples its keyframe"), static_cast<FUAFSequenceSamplerNode&>(*Source.GetReference()).GetCurrentTime(), 1.0f, 1.e-6f);
			Buffer = SaveToBuffer(*Source);
		}

		FUAFNetArchive Reader(Buffer, false);
		const FUAFAnimNodePtr Clone = CloneAnimNodeTree(Reader, Context, RestoredDescs);
		if (!TestTrue(TEXT("The buffer alone produced a node"), Clone.IsValid()))
		{
			return false;
		}
		FUAFSequenceSamplerNode& Sampler = static_cast<FUAFSequenceSamplerNode&>(*Clone.GetReference());
		Update(References, *Clone);
		TestTrue(TEXT("The clone keeps the sequence of the desc it owns"), Sampler.GetSequence() == Fixture.First.Get());
		TestEqual(TEXT("The clone keeps sampling the keyframe of the desc it owns"), Sampler.GetCurrentTime(), 1.0f, 1.e-6f);
		return true;
	}
}
#endif
