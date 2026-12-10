// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimRootMotionProvider.h"
#include "Animation/AnimSequence.h"
#include "Animation/BoneReference.h"
#include "Animation/Skeleton.h"
#include "BoneContainer.h"
#include "BoneControllers/AnimNode_OrientationWarping.h"
#include "BoneControllers/BoneControllerTypes.h"
#include "BoneIndices.h"
#include "BonePose.h"
#include "Components/SkeletalMeshComponent.h"
#include "CoreGlobals.h"
#include "Features/IModularFeatures.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AssertionMacros.h"
#include "Misc/AutomationTest.h"
#include "Misc/CString.h"
#include "Misc/FrameRate.h"
#include "Misc/MemStack.h"
#include "Misc/OutputDeviceRedirector.h"
#include "ReferenceSkeleton.h"
#include "Tests/EnsureScope.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <limits>

namespace UE::AnimationWarping::OrientationWarpingLookAheadTests
{
	static constexpr int32 FrameRate = 30;
	static constexpr float RootSpeed = 100.0f;
	static constexpr float LookAheadTime = 0.4f;
	static constexpr float Tolerance = 0.01f;
	static const FVector CurrentRootMotionDelta(10.0, 0.0, 0.0);

	// Hand-authored transient sequences evaluate as the reference pose with the default sequencer data model.
	// Suspend the model providers so new sequences use the legacy model, whose authored keys compress.
	struct FScopedLegacyAnimDataModel
	{
		TArray<UE::Anim::DataModel::IAnimationDataModels*> Providers;

		FScopedLegacyAnimDataModel()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			const FName FeatureName = UE::Anim::DataModel::IAnimationDataModels::GetModularFeatureName();
			Providers = Features.GetModularFeatureImplementations<UE::Anim::DataModel::IAnimationDataModels>(FeatureName);
			for (UE::Anim::DataModel::IAnimationDataModels* Provider : Providers)
			{
				Features.UnregisterModularFeature(FeatureName, Provider);
			}
		}

		~FScopedLegacyAnimDataModel()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			const FName FeatureName = UE::Anim::DataModel::IAnimationDataModels::GetModularFeatureName();
			for (UE::Anim::DataModel::IAnimationDataModels* Provider : Providers)
			{
				Features.RegisterModularFeature(FeatureName, Provider);
			}
		}
	};

	// The proxy only takes its delta time from PreUpdate, which is protected.
	// A real delta time keeps the node's root motion speed finite, so its speed threshold behaves as it does in game.
	struct FTestAnimInstanceProxy : public FAnimInstanceProxy
	{
		void RunPreUpdate(UAnimInstance* AnimInstance, const float DeltaSeconds)
		{
			PreUpdate(AnimInstance, DeltaSeconds);
		}
	};

	// Matches the forward/backward position ensure in the root motion extraction of UAnimSequence and its siblings.
	static bool IsRootMotionPositionEnsure(const FEnsureHandlerArgs& Args)
	{
		return Args.Expression != nullptr && FCStringAnsi::Strstr(Args.Expression, "bPlayingBackwards") != nullptr;
	}

	// Ensures latch per call site, so an earlier test or session that tripped the extraction ensure would hide it from the count.
	// Goes through the console command because the ResetEnsureState function is not available in every stream that this file is merged to.
	static void ReArmEnsures(FAutomationTestBase& Test)
	{
		Test.AddInfo(TEXT("This test runs core.ResetEnsureState, which re-arms every ensure in the process. An ensure that already reported can report again."));
		Test.AddInfo(TEXT("This test relies on full ensure handling. With HandleEnsurePercent in [Core.System] below 100, an ensure can skip the handler and the test can pass without detecting it."));
		IConsoleObject* ConsoleObject = IConsoleManager::Get().FindConsoleObject(TEXT("core.ResetEnsureState"));
		IConsoleCommand* ResetCommand = ConsoleObject ? ConsoleObject->AsCommand() : nullptr;
		if (ResetCommand == nullptr)
		{
			Test.AddError(TEXT("The core.ResetEnsureState console command is not registered, so ensures that already reported cannot be counted."));
			return;
		}
		ResetCommand->Execute(TArray<FString>(), nullptr, *GLog);
	}

	static FVector3f GetRootPosition(const float Time, const bool bTurns)
	{
		// The turning clip moves along +X for its first half and along +Y for its second half.
		if (bTurns && Time > 0.5f)
		{
			return FVector3f(RootSpeed * 0.5f, RootSpeed * (Time - 0.5f), 0.0f);
		}
		return FVector3f(RootSpeed * Time, 0.0f, 0.0f);
	}

	static UAnimSequence* MakeRootMotionSequence(USkeleton* Skeleton, const int32 NumFrames, const bool bTurns)
	{
		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Sequence->SetSkeleton(Skeleton);
		Sequence->bEnableRootMotion = true;

		TArray<FVector3f> Positions;
		TArray<FQuat4f> Rotations;
		TArray<FVector3f> Scales;
		for (int32 Key = 0; Key <= NumFrames; ++Key)
		{
			Positions.Add(GetRootPosition(static_cast<float>(Key) / static_cast<float>(FrameRate), bTurns));
			Rotations.Add(FQuat4f::Identity);
			Scales.Add(FVector3f::OneVector);
		}

		IAnimationDataController& Controller = Sequence->GetController();
		Controller.OpenBracket(NSLOCTEXT("OrientationWarpingLookAheadTests", "Sequence", "Create sequence"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(FrameRate, 1), false);
		Controller.SetNumberOfFrames(NumFrames, false);
		Controller.AddBoneCurve(TEXT("root"), false);
		Controller.SetBoneTrackKeys(TEXT("root"), Positions, Rotations, Scales, false);
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);

		Sequence->CacheDerivedDataForCurrentPlatform();
		Sequence->WaitOnExistingCompression();
		return Sequence;
	}

	/**
	 * A graph-driven orientation warping node on a small biped skeleton.
	 * The long clip is two seconds of straight motion along +X.
	 * The short clip is one second that turns from +X to +Y halfway through, so a look-ahead inside it changes the warp.
	 */
	struct FFixture
	{
		FScopedLegacyAnimDataModel LegacyModel;
		TStrongObjectPtr<USkeleton> Skeleton{NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient)};
		TStrongObjectPtr<UAnimSequence> LongSequence;
		TStrongObjectPtr<UAnimSequence> ShortSequence;
		TStrongObjectPtr<USkeletalMeshComponent> MeshComponent{NewObject<USkeletalMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient)};
		TStrongObjectPtr<UAnimInstance> AnimInstance{NewObject<UAnimInstance>(MeshComponent.Get(), NAME_None, RF_Transient)};
		FTestAnimInstanceProxy Proxy;
		FAnimNode_OrientationWarping Node;
		const UE::Anim::IAnimRootMotionProvider* RootMotionProvider = UE::Anim::IAnimRootMotionProvider::Get();

		FFixture()
		{
			{
				// The modifier rebuilds the reference skeleton when it goes out of scope, which must happen before a sequence on this skeleton compresses.
				FReferenceSkeletonModifier Modifier(Skeleton.Get());
				Modifier.Add(FMeshBoneInfo(TEXT("root"), TEXT("root"), INDEX_NONE), FTransform::Identity);
				Modifier.Add(FMeshBoneInfo(TEXT("pelvis"), TEXT("pelvis"), 0), FTransform::Identity);
				Modifier.Add(FMeshBoneInfo(TEXT("ik_foot_root"), TEXT("ik_foot_root"), 0), FTransform::Identity);
				Modifier.Add(FMeshBoneInfo(TEXT("ik_foot_l"), TEXT("ik_foot_l"), 2), FTransform(FVector(0.0, -10.0, 0.0)));
				Modifier.Add(FMeshBoneInfo(TEXT("ik_foot_r"), TEXT("ik_foot_r"), 2), FTransform(FVector(0.0, 10.0, 0.0)));
			}

			LongSequence.Reset(MakeRootMotionSequence(Skeleton.Get(), 2 * FrameRate, false));
			ShortSequence.Reset(MakeRootMotionSequence(Skeleton.Get(), FrameRate, true));

			TArray<FBoneIndexType> RequiredBones;
			for (int32 BoneIndex = 0; BoneIndex < Skeleton->GetReferenceSkeleton().GetNum(); ++BoneIndex)
			{
				RequiredBones.Add(static_cast<FBoneIndexType>(BoneIndex));
			}
			const UE::Anim::FCurveFilterSettings FilterSettings(UE::Anim::ECurveFilterMode::DisallowAll);
			Proxy.GetRequiredBones().InitializeTo(RequiredBones, FilterSettings, *Skeleton);
			Proxy.RunPreUpdate(AnimInstance.Get(), 1.0f / static_cast<float>(FrameRate));

			Node.Mode = EWarpingEvaluationMode::Graph;
			Node.TargetTime = LookAheadTime;
			Node.LocomotionDirection = FVector(1.0, 1.0, 0.0);
			Node.IKFootRootBone.BoneName = TEXT("ik_foot_root");
			Node.IKFootBones.Add(FBoneReference(TEXT("ik_foot_l")));
			Node.IKFootBones.Add(FBoneReference(TEXT("ik_foot_r")));

			FAnimationInitializeContext InitializeContext(&Proxy);
			Node.Initialize_AnyThread(InitializeContext);
			FAnimationCacheBonesContext CacheBonesContext(&Proxy);
			Node.CacheBones_AnyThread(CacheBonesContext);
		}

		bool IsReady(FAutomationTestBase& Test) const
		{
			if (!Test.TestEqual(TEXT("The fixture runs with a real delta time"), Proxy.GetDeltaSeconds(), 1.0f / static_cast<float>(FrameRate)))
			{
				return false;
			}
			if (!Test.TestNotNull(TEXT("The AnimationWarping root motion provider is registered"), RootMotionProvider))
			{
				return false;
			}
			return Test.TestEqual(TEXT("The short clip is one second long"), ShortSequence->GetPlayLength(), 1.0f);
		}

		// Evaluates the node with the given asset player state and returns the warped root motion translation it outputs.
		FVector Evaluate(UAnimSequence* Sequence, const float AssetTime)
		{
			FMemMark MemMark(FMemStack::Get());
			FComponentSpacePoseContext Context(&Proxy);
			Context.ResetToRefPose();
			RootMotionProvider->SetRootMotion(FTransform(CurrentRootMotionDelta), Context.CustomAttributes);

			Node.CurrentAnimAsset = Sequence;
			Node.CurrentAnimAssetTime = AssetTime;

			TArray<FBoneTransform> BoneTransforms;
			Node.EvaluateSkeletalControl_AnyThread(Context, BoneTransforms);

			FTransform WarpedRootMotion = FTransform::Identity;
			RootMotionProvider->ExtractRootMotion(Context.CustomAttributes, WarpedRootMotion);
			return WarpedRootMotion.GetTranslation();
		}
	};

	static FVector RotateAboutZ(const FVector& Vector, const double AngleDegrees)
	{
		return FQuat(FVector::UpVector, FMath::DegreesToRadians(AngleDegrees)).RotateVector(Vector);
	}

	// Locomotion is 45 degrees right of the current root motion, so without a usable look-ahead the warp is +45 degrees.
	static FVector GetWarpFromCurrentRootMotion()
	{
		return RotateAboutZ(CurrentRootMotionDelta, 45.0);
	}

	// The warp the node gives when it uses a look-ahead whose root motion delta is (DeltaX, DeltaY).
	static FVector GetWarpFromPredictedRootMotion(const double DeltaX, const double DeltaY)
	{
		const double PredictedAngleDegrees = FMath::RadiansToDegrees(FMath::Atan2(DeltaY, DeltaX));
		return RotateAboutZ(CurrentRootMotionDelta, 45.0 - PredictedAngleDegrees);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOrientationWarpingLookAheadPastSequenceEndTest, "Plugins.AnimationWarping.OrientationWarping.LookAheadPastSequenceEnd", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// A sequence swap can carry the previous clip's time onto a shorter clip for a frame.
// The look-ahead must treat that time as the end of the new clip: no ensure, and the warp falls back to the current root motion.
bool FOrientationWarpingLookAheadPastSequenceEndTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimationWarping::OrientationWarpingLookAheadTests;

	FFixture Fixture;
	if (!Fixture.IsReady(*this))
	{
		return false;
	}

	const FVector WarpFromCurrentRootMotion = GetWarpFromCurrentRootMotion();

	ReArmEnsures(*this);
	FEnsureScope EnsureScope(&IsRootMotionPositionEnsure);

	const FVector WarpInsideLongClip = Fixture.Evaluate(Fixture.LongSequence.Get(), 1.5f);
	TestEqual(TEXT("A straight look-ahead does not change the warp"), WarpInsideLongClip, WarpFromCurrentRootMotion, Tolerance);

	// Inside the short clip the look-ahead spans the turn and points 71.57 degrees right, which is closer to the locomotion direction.
	// This proves the look-ahead path is live in this setup.
	const FVector WarpInsideShortClip = Fixture.Evaluate(Fixture.ShortSequence.Get(), 0.4f);
	TestEqual(TEXT("A look-ahead across the turn warps towards the predicted root motion"), WarpInsideShortClip, GetWarpFromPredictedRootMotion(10.0, 30.0), Tolerance);

	const FVector WarpAtShortClipEnd = Fixture.Evaluate(Fixture.ShortSequence.Get(), Fixture.ShortSequence->GetPlayLength());
	TestEqual(TEXT("A look-ahead from the clip end warps by the current root motion"), WarpAtShortClipEnd, WarpFromCurrentRootMotion, Tolerance);
	TestEqual(TEXT("No ensure fires before the swap"), EnsureScope.GetCount(), 0);

	// Swap to the short clip while the asset time still belongs to the long clip.
	const FVector WarpAfterSwap = Fixture.Evaluate(Fixture.ShortSequence.Get(), 1.5f);
	TestEqual(TEXT("The look-ahead past the clip end does not ensure"), EnsureScope.GetCount(), 0);
	TestFalse(TEXT("The warped root motion after the swap is finite"), WarpAfterSwap.ContainsNaN());
	TestEqual(TEXT("The look-ahead past the clip end warps as if at the clip end"), WarpAfterSwap, WarpAtShortClipEnd, Tolerance);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOrientationWarpingLookAheadPastSequenceEndDoesNotWrapTest, "Plugins.AnimationWarping.OrientationWarping.LookAheadPastSequenceEndDoesNotWrap", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// The asset players clamp their time to the clip, so a time past the end must clamp to the end rather than wrap to the start.
// Wrapping 1.2 s on the one second clip would look ahead over [0.2, 0.6], whose root motion delta (30, 10) gives a +26.57 degree warp.
bool FOrientationWarpingLookAheadPastSequenceEndDoesNotWrapTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimationWarping::OrientationWarpingLookAheadTests;

	FFixture Fixture;
	if (!Fixture.IsReady(*this))
	{
		return false;
	}

	ReArmEnsures(*this);
	FEnsureScope EnsureScope(&IsRootMotionPositionEnsure);

	const FVector WarpAtShortClipEnd = Fixture.Evaluate(Fixture.ShortSequence.Get(), Fixture.ShortSequence->GetPlayLength());
	TestEqual(TEXT("A look-ahead from the clip end warps by the current root motion"), WarpAtShortClipEnd, GetWarpFromCurrentRootMotion(), Tolerance);

	const FVector WarpPastEnd = Fixture.Evaluate(Fixture.ShortSequence.Get(), 1.2f);
	TestEqual(TEXT("The look-ahead past the clip end does not ensure"), EnsureScope.GetCount(), 0);
	TestEqual(TEXT("The look-ahead past the clip end clamps to the clip end instead of wrapping"), WarpPastEnd, WarpAtShortClipEnd, Tolerance);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOrientationWarpingLookAheadBeforeSequenceStartTest, "Plugins.AnimationWarping.OrientationWarping.LookAheadBeforeSequenceStart", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// A negative asset time looks ahead a full TargetTime from the clip start.
// From -0.5 s with a 0.8 s look-ahead, the window is [0, 0.8], which crosses the turn with a root motion delta of (50, 30).
// A window shortened to [0, 0.3] would be straight and give the +45 degree warp from the current root motion.
bool FOrientationWarpingLookAheadBeforeSequenceStartTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimationWarping::OrientationWarpingLookAheadTests;

	FFixture Fixture;
	if (!Fixture.IsReady(*this))
	{
		return false;
	}
	Fixture.Node.TargetTime = 0.8f;

	ReArmEnsures(*this);
	FEnsureScope EnsureScope(&IsRootMotionPositionEnsure);

	const FVector WarpBeforeStart = Fixture.Evaluate(Fixture.ShortSequence.Get(), -0.5f);
	TestEqual(TEXT("The look-ahead before the clip start does not ensure"), EnsureScope.GetCount(), 0);
	TestFalse(TEXT("The warped root motion before the clip start is finite"), WarpBeforeStart.ContainsNaN());
	TestEqual(TEXT("The look-ahead before the clip start spans a full TargetTime from the clip start"), WarpBeforeStart, GetWarpFromPredictedRootMotion(50.0, 30.0), Tolerance);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOrientationWarpingLookAheadNaNTimeTest, "Plugins.AnimationWarping.OrientationWarping.LookAheadNaNTime", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// A NaN asset time clamps to the clip end, so the look-ahead is empty and the warp falls back to the current root motion.
bool FOrientationWarpingLookAheadNaNTimeTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimationWarping::OrientationWarpingLookAheadTests;

	FFixture Fixture;
	if (!Fixture.IsReady(*this))
	{
		return false;
	}

	ReArmEnsures(*this);
	FEnsureScope EnsureScope(&IsRootMotionPositionEnsure);

	const FVector WarpAtShortClipEnd = Fixture.Evaluate(Fixture.ShortSequence.Get(), Fixture.ShortSequence->GetPlayLength());
	TestEqual(TEXT("A look-ahead from the clip end warps by the current root motion"), WarpAtShortClipEnd, GetWarpFromCurrentRootMotion(), Tolerance);

	const FVector WarpAtNaN = Fixture.Evaluate(Fixture.ShortSequence.Get(), std::numeric_limits<float>::quiet_NaN());
	TestEqual(TEXT("The look-ahead from a NaN time does not ensure"), EnsureScope.GetCount(), 0);
	TestFalse(TEXT("The warped root motion from a NaN time is finite"), WarpAtNaN.ContainsNaN());
	TestEqual(TEXT("The look-ahead from a NaN time warps as if at the clip end"), WarpAtNaN, WarpAtShortClipEnd, Tolerance);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
