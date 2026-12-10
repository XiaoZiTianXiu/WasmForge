// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Animation/AnimComposite.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimData/AnimDataModel.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/Skeleton.h"
#include "Features/IModularFeatures.h"
#include "Misc/MemStack.h"
#include "Modules/ModuleManager.h"
#include "ReferenceSkeleton.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescContainer.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimNodeFactory.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFNetArchive.h"
#include "UAF/AnimNodes/UAFCompositePlayerNode.h"
#include "UAF/AnimNodes/UAFAssetPlayerNode.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/PoseAttribute/UAFPoseAttributeRequest.h"
#include "UAF/PoseAttribute/UAFPoseAttributeRequestComponent.h"
#include "UAFAnimNodeDescFactory.h"
#include "UObject/StrongObjectPtr.h"

#include <limits>

namespace UE::UAF::AnimNode::Tests::CompositePlayer
{
	static const FName CurveName(TEXT("CompositeTestCurve"));
	static constexpr float FrameRate = 30.0f;

	// Match the synthetic animation setup used by NotifyHandlerTests: do not require Control Rig
	// generated data models for these headless animation samples. Restore every provider on exit.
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

	// A 2 second sequence. The root moves at RootSpeed, the probe bone at 100 units per second from ProbeOffset,
	// and the curve rises from 0 to 20.
	static UAnimSequence* MakeSequence(USkeleton* Skeleton, float RootSpeed, float ProbeOffset)
	{
		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage());
		Sequence->SetSkeleton(Skeleton);
		Sequence->bEnableRootMotion = true;
		IAnimationDataController& Controller = Sequence->GetController();
		Controller.OpenBracket(NSLOCTEXT("UAFCompositeTest", "Setup", "Setup composite test"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(30, 1), false);
		Controller.SetNumberOfFrames(60, false);
		for (int32 Bone = 0; Bone < 2; ++Bone)
		{
			const FName Name = Bone == 0 ? FName(TEXT("Root")) : FName(TEXT("Probe"));
			TArray<FVector3f> Positions;
			TArray<FVector3f> Scales;
			TArray<FQuat4f> Rotations;
			for (int32 Key = 0; Key <= 60; ++Key)
			{
				const float Time = Key / FrameRate;
				Positions.Add(FVector3f(Bone == 0 ? RootSpeed * Time : ProbeOffset + 100.0f * Time, 0.0f, 0.0f));
				Rotations.Add(FQuat4f::Identity);
				Scales.Add(FVector3f::OneVector);
			}
			Controller.AddBoneCurve(Name, false);
			Controller.SetBoneTrackKeys(Name, Positions, Rotations, Scales, false);
		}
		const FAnimationCurveIdentifier Curve(CurveName, ERawCurveTrackTypes::RCT_Float);
		Controller.AddCurve(Curve, AACF_DefaultCurve, false);
		Controller.SetCurveKeys(Curve, {FRichCurveKey(0.0f, 0.0f), FRichCurveKey(2.0f, 20.0f)}, false);
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);
		Sequence->CacheDerivedDataForCurrentPlatform();
		Sequence->WaitOnExistingCompression();
		return Sequence;
	}

	// An empty composite. The editor derives the length from the track, so a test sets it explicitly.
	static UAnimComposite* MakeComposite(USkeleton* Skeleton, float Length)
	{
		UAnimComposite* Composite = NewObject<UAnimComposite>(GetTransientPackage());
		Composite->SetSkeleton(Skeleton);
		Composite->bLoop = false;
		IAnimationDataController& Controller = Composite->GetController();
		Controller.OpenBracket(NSLOCTEXT("UAFCompositeTest", "Composite", "Setup composite"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(30, 1), false);
		Controller.SetNumberOfFrames(FMath::RoundToInt32(Length * FrameRate), false);
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);
		return Composite;
	}

	static void AddSegment(UAnimComposite* Composite, UAnimSequenceBase* Animation, float StartPos, float AnimStartTime, float AnimEndTime, float AnimPlayRate, int32 LoopingCount)
	{
		FAnimSegment& Segment = Composite->AnimationTrack.AnimSegments.AddDefaulted_GetRef();
		Segment.SetAnimReference(Animation);
		Segment.StartPos = StartPos;
		Segment.AnimStartTime = AnimStartTime;
		Segment.AnimEndTime = AnimEndTime;
		Segment.AnimPlayRate = AnimPlayRate;
		Segment.LoopingCount = LoopingCount;
	}

	// Gives the composite its own linear curve, which overrides the segment curve of the same name
	static void AddCompositeCurve(UAnimComposite* Composite, float StartValue, float EndValue)
	{
		IAnimationDataController& Controller = Composite->GetController();
		Controller.OpenBracket(NSLOCTEXT("UAFCompositeTest", "Curve", "Add composite curve"), false);
		const FAnimationCurveIdentifier Curve(CurveName, ERawCurveTrackTypes::RCT_Float);
		Controller.AddCurve(Curve, AACF_DefaultCurve, false);
		Controller.SetCurveKeys(Curve, {FRichCurveKey(0.0f, StartValue), FRichCurveKey(Composite->GetPlayLength(), EndValue)}, false);
		Controller.CloseBracket(false);
	}

	static void AddNotify(UAnimSequenceBase* Animation, FName Name, float Time)
	{
		FAnimNotifyEvent& Event = Animation->Notifies.AddDefaulted_GetRef();
		Event.NotifyName = Name;
		Event.SetTime(Time);
	}

	/**
	 * Two segments on a 1.5 second composite:
	 * - [0, 0.5]: First, trimmed to [0.25, 1.25] at play rate 2. Sequence time = 0.25 + 2 * t.
	 * - [0.5, 1.5]: Second, reversed. Sequence time = 1.0 - (t - 0.5).
	 * The composite has its own curve, which rises 100 per second (0 to 150). The segment curves differ from it.
	 */
	struct FFixture
	{
		FMemMark Mark{FMemStack::Get()};
		FScopedLegacyModel LegacyModel;
		TStrongObjectPtr<USkeleton> Skeleton{NewObject<USkeleton>(GetTransientPackage())};
		TStrongObjectPtr<UAnimComposite> Composite;
		UAnimSequence* First = nullptr;
		UAnimSequence* Second = nullptr;

		FFixture()
		{
			{
				// The modifier rebuilds the reference skeleton when it goes out of scope. A sequence that compresses
				// before that sees an empty skeleton and fails a bone container assert.
				FReferenceSkeletonModifier Modifier(Skeleton.Get());
				Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
				Modifier.Add(FMeshBoneInfo(TEXT("Probe"), TEXT("Probe"), 0), FTransform::Identity);
			}
			First = MakeSequence(Skeleton.Get(), 10.0f, 0.0f);
			Second = MakeSequence(Skeleton.Get(), 20.0f, 1000.0f);
			Composite.Reset(MakeComposite(Skeleton.Get(), 1.5f));
			AddSegment(Composite.Get(), First, 0.0f, 0.25f, 1.25f, 2.0f, 1);
			AddSegment(Composite.Get(), Second, 0.5f, 0.0f, 1.0f, -1.0f, 1);
			AddCompositeCurve(Composite.Get(), 0.0f, 150.0f);
		}
	};

	struct FPoseSample
	{
		double ProbeX = 0.0;
		float Curve = 0.0f;
	};

	// Evaluates the op and reads the probe bone translation and the test curve from the pose it pushes
	static bool SamplePose(FAutomationTestBase& Test, USkeleton* Skeleton, FUAFDecompressAnimCompositeAnimOp& Op, FPoseSample& OutSample)
	{
		TStrongObjectPtr<UAbstractSkeletonSetBinding> Binding(NewObject<UAbstractSkeletonSetBinding>(GetTransientPackage()));
		if (!Test.TestTrue(TEXT("Skeleton binding"), Binding->SetSkeleton(Skeleton)))
		{
			return false;
		}
		TStrongObjectPtr<UAbstractSkeletonLabelBinding> Labels(NewObject<UAbstractSkeletonLabelBinding>(GetTransientPackage()));
		TOptional<FUAFAnimOpValueEvaluationContext> RootContext = FUAFAnimOpValueEvaluationContext::Create(Binding.Get(), Labels.Get(), nullptr, NAME_None);
		if (!Test.TestTrue(TEXT("Evaluation context"), RootContext.IsSet()))
		{
			return false;
		}
		FUAFAnimOpValueEvaluator Evaluator(nullptr, MoveTemp(*RootContext), 0);
		Op.EvaluateValues(Evaluator);
		const FPoseValueBundleCoWRef Pose = Evaluator.GetEvaluationStack().Pop();

		const auto* Bones = Pose.Get().FindBoneTransforms();
		if (!Test.TestNotNull(TEXT("Bone values present"), Bones))
		{
			return false;
		}
		const FAttributeSetIndex ProbeIndex = Bones->GetTypedSet().GetIndex(Bones->GetTypedSet().FindBindingIndex(TEXT("Probe")));
		if (!Test.TestTrue(TEXT("Probe bone is mapped"), static_cast<bool>(ProbeIndex)))
		{
			return false;
		}
		OutSample.ProbeX = Bones->GetValue(ProbeIndex).Value.GetTranslation().X;

		const auto* Curves = Pose.Get().GetUnboundValueMaps().Find<FFloatAnimationAttribute>();
		if (!Test.TestNotNull(TEXT("Curve values present"), Curves))
		{
			return false;
		}
		const auto* Curve = Curves->Find(CurveName);
		if (!Test.TestNotNull(TEXT("Test curve present"), Curve))
		{
			return false;
		}
		OutSample.Curve = Curve->Value;
		return true;
	}

	static bool SampleAt(FAutomationTestBase& Test, USkeleton* Skeleton, UAnimComposite* Composite, float Time, FPoseSample& OutSample)
	{
		FUAFDecompressAnimCompositeAnimOp Op;
		Op.Initialize(Composite, Time, false, true, true);
		return SamplePose(Test, Skeleton, Op, OutSample);
	}

	// UAnimComposite does not export its override, so call it through the base class virtual
	static FTransform ExtractEngineRootMotion(const UAnimComposite* Composite, double StartTime, double EndTime, const FAnimExtractContext& Context)
	{
		const UAnimSequenceBase* Animation = Composite;
		return Animation->ExtractRootMotionFromRange(StartTime, EndTime, Context);
	}

	static TArray<FName> EvaluateNotifyNames(FUAFDecompressAnimCompositeAnimOp& Op, FUAFNotifyEvaluationResult& OutResult)
	{
		FUAFAnimOpNotifyEvaluator Evaluator(nullptr, OutResult);
		Op.EvaluateNotifies(Evaluator);
		TArray<FName> Names;
		for (const FUAFNotifyDispatchEntry& Entry : OutResult.Notifies)
		{
			const FAnimNotifyEvent* Event = Entry.Ref.GetNotify();
			Names.Add(Event ? Event->NotifyName : NAME_None);
		}
		return Names;
	}

	static FUAFAnimNodeTimelineState GetTimelineState(const FUAFAnimNodePtr& Node)
	{
		FUAFAnimNodeTimelineState State;
		CastChecked<IUAFAnimNodeTimeline>(Node.GetReference())->GetTimelineState(State);
		return State;
	}

	static void SetTime(const FUAFAnimNodePtr& Node, float Time)
	{
		FUAFAnimNodeTimelineInitParams InitParams;
		InitParams.Type = EUAFAnimNodeTimelineInitType::Time;
		InitParams.Offset = Time;
		CastChecked<IUAFAnimNodeTimeline>(Node.GetReference())->SetTimelineInitParams(InitParams);
	}

	static TArray<uint8> SaveToBuffer(FUAFAnimNode& Node)
	{
		TArray<uint8> Buffer;
		FUAFNetArchive Writer(Buffer, true);
		SaveAnimNodeState(Writer, Node);
		return Buffer;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegistration, "Animation.UAF.AnimNode.Composite.Registration", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FRegistration::RunTest(const FString& Parameters)
	{
		FModuleManager::Get().LoadModuleChecked(TEXT("UAFAnimNode"));
		FModuleManager::Get().LoadModuleChecked(TEXT("UAFAnimNodeEditor"));
		FFixture Fixture;
		TestTrue(TEXT("Runtime factory accepts composites"), FUAFAnimNodeFactory::IsAssetRegistered(UAnimComposite::StaticClass()));
		FUAFAnimNodeDataFactory::FAssetFilterContext Filter;
		Filter.bAllowModifiers = false;
		TestTrue(TEXT("Run Anim Node asset filter accepts composites"), FUAFAnimNodeDataFactory::IsAssetAllowed(Fixture.Composite.Get(), Filter));
		const TInstancedStruct<FUAFAnimNodeDesc> Desc = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDataFromObjectForSlot(Fixture.Composite.Get(), Filter);
		if (!TestTrue(TEXT("Editor produces a composite descriptor"), Desc.GetScriptStruct() == FUAFCompositePlayerNodeDesc::StaticStruct()))
		{
			return false;
		}
		TestTrue(TEXT("Descriptor keeps the selected composite"), Desc.Get<FUAFCompositePlayerNodeDesc>().Composite == Fixture.Composite.Get());
		FUAFAnimNodeReferenceCollector References;
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, References, 0.1f);
		const FUAFAnimNodePtr Direct = FUAFAnimNodeFactory::CreateUAFAnimNodeFromObject(Fixture.Composite.Get(), Context);
		if (!TestTrue(TEXT("Runtime factory constructs a player"), Direct.IsValid()))
		{
			return false;
		}
		TestTrue(TEXT("Runtime player type is composite"), Direct->GetTypeId() == FUAFCompositePlayerNode::AnimNodeTypeId);
		FUAFAnimNodeDescEx RunNode;
		RunNode.Build(Desc, {});
		const FUAFAnimNodePtr FromRunNode = RunNode.Get()->CreateInstance(Context);
		TestTrue(TEXT("Run Anim Node descriptor constructs a player"), FromRunNode.IsValid());
		FUAFAssetPlayerNodeDesc AssetPlayer;
		AssetPlayer.Asset.SetConstantValue(Fixture.Composite.Get());
		const FUAFAnimNodePtr FromAssetPlayer = AssetPlayer.CreateInstance(Context);
		if (!TestTrue(TEXT("Asset Player constructs a player"), FromAssetPlayer.IsValid()))
		{
			return false;
		}
		TestTrue(TEXT("Asset Player does not silently fall back to a null pose"), FromAssetPlayer->GetTypeId() == FUAFCompositePlayerNode::AnimNodeTypeId);
		const FUAFAnimNodeTimelineState State = GetTimelineState(Direct);
		TestEqual(TEXT("Reports composite duration"), State.Duration, 1.5f);
		TestFalse(TEXT("Honors composite loop default"), State.bIsLooping);
		const FUAFAnimNodePtr ForcedLoop = MakeAnimNode<FUAFCompositePlayerNode>(Context, static_cast<const UAnimComposite*>(Fixture.Composite.Get()), EAnimAssetLoopMode::ForceLoop);
		TestTrue(TEXT("Honors a forced loop mode"), GetTimelineState(ForcedLoop).bIsLooping);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTimingAndMotion, "Animation.UAF.AnimNode.Composite.TimingAndRootMotion", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FTimingAndMotion::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		FUAFDecompressAnimCompositeAnimOp Op;
		Op.Initialize(Fixture.Composite.Get(), 0.1f, false, true, true);
		Op.AdvanceTime(0.2f);
		TestEqual(TEXT("Advances on composite timeline"), Op.GetCurrentTime(), 0.3f, 1.e-4f);
		TestTrue(TEXT("Root motion crosses forward and reversed segments"), Op.ExtractRootMotion(0.4f, 0.3f, false).GetTranslation().Equals(FVector(-2.0, 0.0, 0.0), 0.01));
		TestTrue(TEXT("Reverse traversal reverses motion"), Op.ExtractRootMotion(0.7f, -0.3f, false).GetTranslation().Equals(FVector(2.0, 0.0, 0.0), 0.01));
		TestEqual(TEXT("Non-looping playback finishes"), Op.AdvanceTime(2.0f), ETAA_Finished);
		TestEqual(TEXT("Stops at composite end"), Op.GetCurrentTime(), 1.5f);
		Op.Initialize(Fixture.Composite.Get(), 1.4f, true, true, true);
		TestEqual(TEXT("Looping playback wraps"), Op.AdvanceTime(0.3f), ETAA_Looped);
		TestEqual(TEXT("Wrapped time is composite-local"), Op.GetCurrentTime(), 0.2f, 1.e-4f);
		TestTrue(TEXT("Root motion combines both sides of composite loop"), Op.ExtractRootMotion(1.4f, 0.3f, true).GetTranslation().Equals(FVector(2.0, 0.0, 0.0), 0.01));
		Op.Initialize(nullptr, 0.0f, true, true, true);
		TestTrue(TEXT("Empty player has identity root motion"), Op.ExtractRootMotion(0.0f, 1.0f, true).Equals(FTransform::Identity));
		return true;
	}

	// ExtractRootMotionFromRange takes explicit start and end positions. These ranges do not loop.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRootMotionMatchesEngine, "Animation.UAF.AnimNode.Composite.RootMotionMatchesEngine", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FRootMotionMatchesEngine::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		FUAFDecompressAnimCompositeAnimOp Op;
		Op.Initialize(Fixture.Composite.Get(), 0.0f, false, true, true);
		const float Ranges[][2] = {{0.1f, 0.3f}, {0.4f, 0.7f}, {0.7f, 0.4f}, {0.0f, 1.5f}};
		for (const float* Range : Ranges)
		{
			const FAnimExtractContext Context(static_cast<double>(Range[0]), true, FDeltaTimeRecord(Range[1] - Range[0]), false);
			const FTransform Expected = ExtractEngineRootMotion(Fixture.Composite.Get(), Range[0], Range[1], Context);
			const FTransform Actual = Op.ExtractRootMotion(Range[0], Range[1] - Range[0], false);
			TestTrue(*FString::Printf(TEXT("Root motion from %.2f to %.2f matches the engine"), Range[0], Range[1]), Actual.Equals(Expected, 0.01));
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSampling, "Animation.UAF.AnimNode.Composite.PoseAndCurves", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FSampling::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		const float Times[] = {0.125f, 0.75f};
		const double ExpectedProbeX[] = {50.0, 1075.0};
		const float ExpectedCurve[] = {12.5f, 75.0f};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Times); ++Index)
		{
			FPoseSample Sample;
			if (!SampleAt(*this, Fixture.Skeleton.Get(), Fixture.Composite.Get(), Times[Index], Sample))
			{
				return false;
			}
			TestTrue(TEXT("Sampled pose respects trim, segment selection and signed rate"), FMath::IsNearlyEqual(Sample.ProbeX, ExpectedProbeX[Index], 0.01));
			TestEqual(TEXT("Composite curve overrides segment curve at composite time"), Sample.Curve, ExpectedCurve[Index], 0.01f);
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSegmentLooping, "Animation.UAF.AnimNode.Composite.SegmentLooping", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FSegmentLooping::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		// One segment that plays the first second of First twice
		TStrongObjectPtr<UAnimComposite> Composite(MakeComposite(Fixture.Skeleton.Get(), 2.0f));
		AddSegment(Composite.Get(), Fixture.First, 0.0f, 0.0f, 1.0f, 1.0f, 2);

		FPoseSample Sample;
		if (!SampleAt(*this, Fixture.Skeleton.Get(), Composite.Get(), 1.25f, Sample))
		{
			return false;
		}
		TestTrue(TEXT("The second repetition restarts the segment"), FMath::IsNearlyEqual(Sample.ProbeX, 25.0, 0.01));
		TestTrue(TEXT("A composite with no curve of its own passes the segment curve through"), FMath::IsNearlyEqual(Sample.Curve, 2.5f, 0.01f));

		FUAFDecompressAnimCompositeAnimOp Op;
		Op.Initialize(Composite.Get(), 0.5f, false, true, true);
		TestTrue(TEXT("Root motion crosses a repetition boundary"), Op.ExtractRootMotion(0.5f, 1.0f, false).GetTranslation().Equals(FVector(10.0, 0.0, 0.0), 0.01));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNestedComposite, "Animation.UAF.AnimNode.Composite.NestedComposite", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FNestedComposite::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		TStrongObjectPtr<UAnimComposite> Outer(MakeComposite(Fixture.Skeleton.Get(), 1.5f));
		AddSegment(Outer.Get(), Fixture.Composite.Get(), 0.0f, 0.0f, 1.5f, 1.0f, 1);

		FPoseSample Sample;
		if (!SampleAt(*this, Fixture.Skeleton.Get(), Outer.Get(), 0.75f, Sample))
		{
			return false;
		}
		TestTrue(TEXT("The pose comes from the sequence inside the inner composite"), FMath::IsNearlyEqual(Sample.ProbeX, 1075.0, 0.01));
		TestEqual(TEXT("The inner composite curve overrides the segment curve"), Sample.Curve, 75.0f, 0.01f);

		AddCompositeCurve(Outer.Get(), 99.0f, 99.0f);
		if (!SampleAt(*this, Fixture.Skeleton.Get(), Outer.Get(), 0.75f, Sample))
		{
			return false;
		}
		TestEqual(TEXT("The outer composite curve overrides the inner composite curve"), Sample.Curve, 99.0f);

		FUAFDecompressAnimCompositeAnimOp Op;
		Op.Initialize(Outer.Get(), 0.0f, false, true, true);
		TestTrue(TEXT("Root motion reaches the sequences inside the inner composite"), Op.ExtractRootMotion(0.4f, 0.3f, false).GetTranslation().Equals(FVector(-2.0, 0.0, 0.0), 0.01));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOutOfRange, "Animation.UAF.AnimNode.Composite.OutOfRange", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FOutOfRange::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		FUAFDecompressAnimCompositeAnimOp Op;
		Op.Initialize(Fixture.Composite.Get(), -1.0f, false, true, true);
		TestEqual(TEXT("A negative start time clamps to the start"), Op.GetCurrentTime(), 0.0f);
		FPoseSample Sample;
		if (!SamplePose(*this, Fixture.Skeleton.Get(), Op, Sample))
		{
			return false;
		}
		TestTrue(TEXT("The clamped start samples the trimmed start of the first segment"), FMath::IsNearlyEqual(Sample.ProbeX, 25.0, 0.01));

		Op.Initialize(Fixture.Composite.Get(), 5.0f, false, true, true);
		TestEqual(TEXT("A start time past the end clamps to the end"), Op.GetCurrentTime(), 1.5f);
		FPoseSample PastEnd;
		FPoseSample AtEnd;
		if (!SamplePose(*this, Fixture.Skeleton.Get(), Op, PastEnd) || !SampleAt(*this, Fixture.Skeleton.Get(), Fixture.Composite.Get(), 1.5f, AtEnd))
		{
			return false;
		}
		TestTrue(TEXT("A time past the end samples the same pose as the end"), FMath::IsNearlyEqual(PastEnd.ProbeX, AtEnd.ProbeX, 0.01));

		FUAFAnimNodeReferenceCollector References;
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, References, 0.1f);
		const FUAFAnimNodePtr Player = MakeAnimNode<FUAFCompositePlayerNode>(Context, static_cast<const UAnimComposite*>(Fixture.Composite.Get()), EAnimAssetLoopMode::Auto);
		SetTime(Player, 5.0f);
		TestEqual(TEXT("A timeline time past the end clamps to the end"), GetTimelineState(Player).CurrentTime, 1.5f);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNotifies, "Animation.UAF.AnimNode.Composite.Notifies", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FNotifies::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		AddNotify(Fixture.Composite.Get(), TEXT("CompositeNotify"), 0.2f);
		AddNotify(Fixture.First, TEXT("SequenceNotify"), 0.5f); // Maps to composite time 0.125.
		FUAFDecompressAnimCompositeAnimOp Op;
		Op.Initialize(Fixture.Composite.Get(), 0.1f, false, true, true);
		Op.SetCapturedNotifyState(0.35f, true);
		Op.AdvanceTime(0.2f);
		FUAFNotifyEvaluationResult Result;
		const TArray<FName> Names = EvaluateNotifyNames(Op, Result);
		TestEqual(TEXT("Emits composite and segment notify once each"), Names.Num(), 2);
		TestTrue(TEXT("Emits the composite notify"), Names.Contains(FName(TEXT("CompositeNotify"))));
		TestTrue(TEXT("Emits the segment notify"), Names.Contains(FName(TEXT("SequenceNotify"))));
		for (const FUAFNotifyDispatchEntry& Entry : Result.Notifies)
		{
			TestTrue(TEXT("Dispatch retains composite source identity"), Entry.SourceAnim == Fixture.Composite.Get());
			TestEqual(TEXT("Dispatch preserves blend weight"), Entry.Weight, 0.35f);
			TestTrue(TEXT("Dispatch preserves blend-out state"), Entry.bIsBlendingOut);
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNotifiesAcrossSegments, "Animation.UAF.AnimNode.Composite.NotifiesAcrossSegments", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FNotifiesAcrossSegments::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		AddNotify(Fixture.First, TEXT("BeforeBoundary"), 1.15f); // Maps to composite time 0.45.
		AddNotify(Fixture.Second, TEXT("AfterBoundary"), 0.85f); // Maps to composite time 0.65.
		AddNotify(Fixture.Second, TEXT("OutsideUpdate"), 0.2f); // Maps to composite time 1.3.
		FUAFDecompressAnimCompositeAnimOp Op;
		Op.Initialize(Fixture.Composite.Get(), 0.4f, false, true, true);
		Op.AdvanceTime(0.3f);
		FUAFNotifyEvaluationResult Result;
		const TArray<FName> Names = EvaluateNotifyNames(Op, Result);
		TestEqual(TEXT("One update across the segment boundary emits the notify of each segment"), Names.Num(), 2);
		TestTrue(TEXT("Emits the notify before the boundary"), Names.Contains(FName(TEXT("BeforeBoundary"))));
		TestTrue(TEXT("Emits the notify after the boundary"), Names.Contains(FName(TEXT("AfterBoundary"))));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseAttributeRequests, "Animation.UAF.AnimNode.Composite.PoseAttributeRequests", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FPoseAttributeRequests::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		FUAFAnimNodeReferenceCollector References;
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, References, 0.1f);

		// The component resolves a view for a node from the requests of its parents
		const FUAFAnimNodePtr Player = MakeAnimNode<FUAFCompositePlayerNode>(Context, static_cast<const UAnimComposite*>(Fixture.Composite.Get()), EAnimAssetLoopMode::Auto);
		FUAFScalePlayRateNodeDesc RateDesc;
		const FUAFAnimNodePtr Parent = MakeAnimNodeWithDesc<FUAFScalePlayRateNode>(Context, RateDesc, Player);

		const FName CurveRequestName(TEXT("UAF::Test::CompositeCurve"));
		const FName RootMotionRequestName(TEXT("UAF::Test::CompositeRootMotion"));
		FUAFPoseAttributeRequestComponent Requests;
		{
			FInstancedStruct CurveRequest;
			CurveRequest.InitializeAs<FUAFCurveSampleRequest>(CurveRequestName);
			CurveRequest.GetMutable<FUAFCurveSampleRequest>().CurveName = CurveName;
			CurveRequest.GetMutable<FUAFCurveSampleRequest>().SampleOffsetTime = 0.2f;
			TestTrue(TEXT("Curve request registers"), Requests.AddRequest(Parent.GetReference(), MoveTemp(CurveRequest)) != INDEX_NONE);

			FInstancedStruct RootMotionRequest;
			RootMotionRequest.InitializeAs<FUAFRootMotionDeltaRequest>(RootMotionRequestName);
			RootMotionRequest.GetMutable<FUAFRootMotionDeltaRequest>().SampleOffsetTime = 0.3f;
			TestTrue(TEXT("Root motion request registers"), Requests.AddRequest(Parent.GetReference(), MoveTemp(RootMotionRequest)) != INDEX_NONE);
		}
		const FUAFPoseAttributeRequestsView* View = Requests.ResolveView(*Player);
		if (!TestNotNull(TEXT("The player resolves its parent's requests"), View))
		{
			return false;
		}

		FUAFDecompressAnimCompositeAnimOp Op;
		Op.Initialize(Fixture.Composite.Get(), 0.4f, false, true, true);
		Op.SetPoseAttributeRequestsView(View);

		TStrongObjectPtr<UAbstractSkeletonSetBinding> Binding(NewObject<UAbstractSkeletonSetBinding>(GetTransientPackage()));
		if (!TestTrue(TEXT("Skeleton binding"), Binding->SetSkeleton(Fixture.Skeleton.Get())))
		{
			return false;
		}
		TStrongObjectPtr<UAbstractSkeletonLabelBinding> Labels(NewObject<UAbstractSkeletonLabelBinding>(GetTransientPackage()));
		TOptional<FUAFAnimOpValueEvaluationContext> RootContext = FUAFAnimOpValueEvaluationContext::Create(Binding.Get(), Labels.Get(), nullptr, NAME_None);
		if (!TestTrue(TEXT("Evaluation context"), RootContext.IsSet()))
		{
			return false;
		}
		FUAFAnimOpValueEvaluator Evaluator(nullptr, MoveTemp(*RootContext), 0);
		Op.EvaluateValues(Evaluator);
		const FPoseValueBundleCoWRef Pose = Evaluator.GetEvaluationStack().Pop();

		const auto* Floats = Pose.Get().GetUnboundValueMaps().Find<FFloatAnimationAttribute>();
		const auto* CurveValue = Floats ? Floats->Find(CurveRequestName) : nullptr;
		// Test the pointer itself, because static analysis does not know that TestNotNull returns false for null
		TestNotNull(TEXT("The curve request is fulfilled"), CurveValue);
		if (CurveValue != nullptr)
		{
			// The request samples 0.2 seconds ahead of 0.4, where the composite curve is 60. Without the offset it is 40.
			TestEqual(TEXT("The curve request samples the composite's own curve at the offset time"), CurveValue->Value, 60.0f, 0.01f);
		}

		const auto* Transforms = Pose.Get().GetUnboundValueMaps().Find<FTransformAnimationAttribute>();
		const auto* RootMotionValue = Transforms ? Transforms->Find(RootMotionRequestName) : nullptr;
		TestNotNull(TEXT("The root motion request is fulfilled"), RootMotionValue);
		if (RootMotionValue != nullptr)
		{
			const FAnimExtractContext ExtractContext(0.4, true, FDeltaTimeRecord(0.3f), false);
			const FTransform Expected = ExtractEngineRootMotion(Fixture.Composite.Get(), 0.4, 0.7, ExtractContext);
			TestTrue(TEXT("The root motion request crosses the segment boundary"), RootMotionValue->Value.Equals(Expected, 0.01));
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FZeroLength, "Animation.UAF.AnimNode.Composite.ZeroLength", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FZeroLength::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		// A composite with no segments has no length
		TStrongObjectPtr<UAnimComposite> Empty(NewObject<UAnimComposite>(GetTransientPackage()));
		Empty->SetSkeleton(Fixture.Skeleton.Get());
		if (!TestEqual(TEXT("The composite has no length"), Empty->GetPlayLength(), 0.0f))
		{
			return false;
		}

		// Nodes such as the override asset slot and the chooser player wait for the finished state, so a
		// composite with no length must report it, as a sequence with no length does
		FUAFDecompressAnimCompositeAnimOp Op;
		Op.Initialize(Empty.Get(), 0.0f, false, true, true);
		TestEqual(TEXT("A non-looping composite with no length finishes on its first update"), Op.AdvanceTime(0.1f), ETAA_Finished);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNonFiniteDelta, "Animation.UAF.AnimNode.Composite.NonFiniteDelta", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FNonFiniteDelta::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		AddNotify(Fixture.Composite.Get(), TEXT("CompositeNotify"), 0.2f);
		FUAFDecompressAnimCompositeAnimOp Op;
		Op.Initialize(Fixture.Composite.Get(), 0.1f, false, true, true);
		Op.AdvanceTime(0.2f);

		// An update with a delta that is not a number must not move the time, and must not apply the
		// notifies and root motion of the previous update again
		Op.AdvanceTime(std::numeric_limits<float>::quiet_NaN());
		TestEqual(TEXT("The time does not move"), Op.GetCurrentTime(), 0.3f, 1.e-4f);
		TestEqual(TEXT("The update records no interval"), Op.GetPreviousTime(), Op.GetCurrentTime());
		FUAFNotifyEvaluationResult Result;
		const TArray<FName> Names = EvaluateNotifyNames(Op, Result);
		TestEqual(TEXT("The notify of the previous update does not fire again"), Names.Num(), 0);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSerializationRoundTrip, "Animation.UAF.AnimNode.Composite.SerializationRoundTrip", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FSerializationRoundTrip::RunTest(const FString& Parameters)
	{
		FFixture Fixture;
		// What a clone reads back. First, so it outlives the nodes that may point into it.
		TArray<TInstancedStruct<FUAFAnimNodeDesc>> RestoredDescs;
		FUAFAnimNodeReferenceCollector References;
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, References, 0.1f);

		constexpr float CapturedTime = 0.35f;
		TArray<uint8> Buffer;
		{
			const FUAFAnimNodePtr Source = MakeAnimNode<FUAFCompositePlayerNode>(Context, static_cast<const UAnimComposite*>(Fixture.Composite.Get()), EAnimAssetLoopMode::ForceLoop);
			SetTime(Source, CapturedTime);
			Buffer = SaveToBuffer(*Source);
		}

		FUAFNetArchive Reader(Buffer, false);
		const FUAFAnimNodePtr Clone = CloneAnimNodeTree(Reader, Context, RestoredDescs);
		if (!TestTrue(TEXT("The buffer alone produced a player"), Clone.IsValid()))
		{
			return false;
		}
		TestTrue(TEXT("The clone is a composite player"), Clone->GetTypeId() == FUAFCompositePlayerNode::AnimNodeTypeId);
		const FUAFAnimNodeTimelineState State = GetTimelineState(Clone);
		TestEqual(TEXT("The clone carries the captured time"), State.CurrentTime, CapturedTime);
		TestEqual(TEXT("The clone resolves the composite, so it knows the duration"), State.Duration, 1.5f);
		TestTrue(TEXT("The clone keeps the forced loop"), State.bIsLooping);
		TestTrue(TEXT("The clone has its output AnimOp wired"), Clone->GetPostAnimOp() != nullptr);
		TestTrue(TEXT("Re-capturing the clone reproduces the buffer"), SaveToBuffer(*Clone) == Buffer);
		return true;
	}
}
#endif
