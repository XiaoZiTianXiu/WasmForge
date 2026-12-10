// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "CQTest.h"
#include "UAFMontageSlotInertializationTestTypes.h"
#include "NotifyHandlerTestTypes.h"

#include "AnimNode/UAFRunAnimNodeComponent.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Component/AnimNextComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Features/IModularFeatures.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimNodes/Montage/UAFMontageSlotNode.h"
#include "UAF/Notify/UAFNotifyAssetInfo.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::UAF::Tests::MontageSlotInertialization
{
	constexpr float DeltaTime = 1.0f / 30.0f;
	constexpr float InertializationDuration = 0.2f;

	// The montage pose sits far from the input pose, so which one the slot outputs is unambiguous
	const FVector InputPoseOffset(100.0, 0.0, 0.0);
	const FVector MontagePoseOffset(0.0, 100.0, 0.0);

	// The default sequencer-backed data model evaluates hand-authored transient sequences as reference pose.
	// Suspending the model-class features makes new sequences fall back to the legacy direct-track model, whose authored keys evaluate.
	struct FScopedLegacyAnimDataModel final
	{
		TArray<UE::Anim::DataModel::IAnimationDataModels*> SuspendedFeatures;

		FScopedLegacyAnimDataModel()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			const FName FeatureName = UE::Anim::DataModel::IAnimationDataModels::GetModularFeatureName();
			SuspendedFeatures = Features.GetModularFeatureImplementations<UE::Anim::DataModel::IAnimationDataModels>(FeatureName);
			for (UE::Anim::DataModel::IAnimationDataModels* Feature : SuspendedFeatures)
			{
				Features.UnregisterModularFeature(FeatureName, Feature);
			}
		}

		~FScopedLegacyAnimDataModel()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			const FName FeatureName = UE::Anim::DataModel::IAnimationDataModels::GetModularFeatureName();
			for (UE::Anim::DataModel::IAnimationDataModels* Feature : SuspendedFeatures)
			{
				Features.RegisterModularFeature(FeatureName, Feature);
			}
		}
	};

	// Creates a transient sequence holding every bone at its reference pose moved by InOffset.
	// Every bone is keyed, so whichever bone the probe reads first carries the offset.
	UAnimSequence* CreateOffsetPoseSequence(USkeleton* InSkeleton, const FVector& InOffset, float InDurationSeconds)
	{
		const FScopedLegacyAnimDataModel ScopedLegacyModel;

		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Sequence->SetSkeleton(InSkeleton);

		constexpr int32 FramesPerSecond = 30;
		const int32 NumFrames = FMath::Max(1, FMath::CeilToInt(InDurationSeconds * FramesPerSecond));
		const FReferenceSkeleton& RefSkeleton = InSkeleton->GetReferenceSkeleton();

		IAnimationDataController& Controller = Sequence->GetController();
		Controller.OpenBracket(NSLOCTEXT("UAFMontageSlotInertializationTest", "InitSequence", "InitSequence"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(FramesPerSecond, 1), false);
		Controller.SetNumberOfFrames(NumFrames, false);

		for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
		{
			const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);
			const FTransform& RefTransform = RefSkeleton.GetRefBonePose()[BoneIndex];

			TArray<FVector3f> PosKeys;
			TArray<FQuat4f> RotKeys;
			TArray<FVector3f> ScaleKeys;
			for (int32 Key = 0; Key <= NumFrames; ++Key)
			{
				PosKeys.Add(FVector3f(RefTransform.GetTranslation() + InOffset));
				RotKeys.Add(FQuat4f(RefTransform.GetRotation()));
				ScaleKeys.Add(FVector3f(RefTransform.GetScale3D()));
			}

			Controller.AddBoneCurve(BoneName, false);
			Controller.SetBoneTrackKeys(BoneName, PosKeys, RotKeys, ScaleKeys, false);
		}

		// Without it the authored tracks never reach the samplers
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);

		// Samplers read the compressed data, so compress the authored tracks synchronously
		Sequence->CacheDerivedDataForCurrentPlatform();
		Sequence->WaitOnExistingCompression();
		return Sequence;
	}

	TInstancedStruct<FUAFAnimNodeDesc> MakeProbedSlotDesc(UAnimSequence* InInputSequence, bool bInSupportInertialization)
	{
		TInstancedStruct<FUAFAnimNodeDesc> InputDesc;
		FUAFSequencePlayerNodeDesc& Input = InputDesc.InitializeAs<FUAFSequencePlayerNodeDesc>();
		Input.Sequence = InInputSequence;
		Input.LoopMode = EAnimAssetLoopMode::ForceLoop;

		TInstancedStruct<FUAFAnimNodeDesc> SlotDesc;
		FUAFMontageSlotNodeDesc& Slot = SlotDesc.InitializeAs<FUAFMontageSlotNodeDesc>();
		Slot.SlotName = FAnimSlotGroup::DefaultSlotName;
		Slot.bSupportInertialization = bInSupportInertialization;
		Slot.Input = FUAFAnimNodeDescEx::Make(InputDesc, {});

		TInstancedStruct<FUAFAnimNodeDesc> ProbeDesc;
		FUAFTestMontageSlotProbeNodeDesc& Probe = ProbeDesc.InitializeAs<FUAFTestMontageSlotProbeNodeDesc>();
		Probe.Input = SlotDesc;
		return ProbeDesc;
	}

	FMontageBlendSettings MakeInertialBlendSettings()
	{
		FMontageBlendSettings Settings(InertializationDuration);
		Settings.BlendMode = EMontageBlendMode::Inertialization;
		return Settings;
	}

	// How far the slot output has moved from the input pose towards the montage pose, 0 at the input pose and 1 at the montage pose
	double GetMontagePoseAlpha(const FVector& InTranslation, const FVector& InInputPoseTranslation)
	{
		const FVector OffsetDelta = MontagePoseOffset - InputPoseOffset;
		return FVector::DotProduct(InTranslation - InInputPoseTranslation, OffsetDelta) / OffsetDelta.SizeSquared();
	}
}

// Plays and stops montages on an actor driven by a UAF system whose root is a montage slot, ticking a game world so the
// montage component, the anim instance it creates and its inertialization requests all take part.
TEST_CLASS(FUAFMontageSlotInertializationTests, "Animation.UAF.Montage")
{
	UWorld* World = nullptr;
	AActor* Actor = nullptr;
	USkeletalMeshComponent* MeshComponent = nullptr;

	// Transient and referenced by nothing else until they are played, garbage collection must not take them between the ticks of a test
	TStrongObjectPtr<UAnimSequence> InputSequence;
	TStrongObjectPtr<UAnimMontage> Montage;

	// Translation of the probed bone at the input pose, recorded before any montage plays
	FVector InputPoseTranslation = FVector::ZeroVector;

	BEFORE_EACH()
	{
		using namespace UE::UAF::Tests::MontageSlotInertialization;

		UE::UAF::FUAFTestMontageSlotProbeNode::ResetRecordings();

		USkeletalMesh* SkeletalMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
		ASSERT_THAT(IsNotNull(SkeletalMesh));
		ASSERT_THAT(IsNotNull(SkeletalMesh->GetSkeleton()));

		InputSequence.Reset(CreateOffsetPoseSequence(SkeletalMesh->GetSkeleton(), InputPoseOffset, 1.0f));
		UAnimSequence* MontageSequence = CreateOffsetPoseSequence(SkeletalMesh->GetSkeleton(), MontagePoseOffset, 10.0f);
		Montage.Reset(UAnimMontage::CreateSlotAnimationAsDynamicMontage(MontageSequence, FAnimSlotGroup::DefaultSlotName, 0.0f, 0.0f));
		ASSERT_THAT(IsNotNull(Montage.Get()));

		World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("UAFMontageSlotInertializationTest"));
		ASSERT_THAT(IsNotNull(World));
		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->BeginPlay();

		// Without a game mode nothing starts play, so actors would never begin play and the UAF component would never activate
		World->GetWorldSettings()->NotifyBeginPlay();
		ASSERT_THAT(IsTrue(World->HasBegunPlay()));

		Actor = World->SpawnActor<AActor>();
		ASSERT_THAT(IsNotNull(Actor));

		// The montage component only binds to a mesh that UAF animates rather than an anim instance
		MeshComponent = NewObject<USkeletalMeshComponent>(Actor);
		MeshComponent->SetEnableAnimation(false);
		MeshComponent->SetSkeletalMesh(SkeletalMesh);
		Actor->SetRootComponent(MeshComponent);
		MeshComponent->RegisterComponent();
	}

	AFTER_EACH()
	{
		if (World)
		{
			// Ending play first and keeping the context until the world is gone keeps the teardown free of warnings
			World->EndPlay(EEndPlayReason::Quit);
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
			World = nullptr;
		}
		Actor = nullptr;
		MeshComponent = nullptr;
		InputSequence.Reset();
		Montage.Reset();
		UE::UAF::FUAFTestMontageSlotProbeNode::ResetRecordings();
	}

	// The helpers below return false once they recorded a failure, so the test method can stop with ASSERT_THAT
	[[nodiscard]] bool StartSystem(bool bSupportInertialization)
	{
		using namespace UE::UAF::Tests::MontageSlotInertialization;

		UUAFComponent* UAFComponent = NewObject<UUAFComponent>(Actor);
		Actor->AddInstanceComponent(UAFComponent);
		UAFComponent->SetAsset(TInstancedStruct<FUAFSystemFactoryAsset>::Make<FUAFSystemFactoryAsset_AnimNode>(
			UE::UAF::FUAFAnimNodeDescEx::Make(MakeProbedSlotDesc(InputSequence.Get(), bSupportInertialization), {})));
		// The actor has begun play, so registering also begins play on the component, which activates it
		UAFComponent->RegisterComponent();

		// The slot needs one recorded output before it can inertialize, and the montage component binds to the mesh on the game thread
		Tick(2);
		const int32 NumEvaluationsBefore = UE::UAF::FUAFTestMontageSlotProbeAnimOp::RecordedTranslations.Num();
		Tick(1);
		const int32 NumEvaluationsAfter = UE::UAF::FUAFTestMontageSlotProbeAnimOp::RecordedTranslations.Num();

		if (!Assert.IsTrue(UAFComponent->IsActive(), TEXT("The UAF component did not activate"))
			|| !Assert.IsTrue(NumEvaluationsAfter > NumEvaluationsBefore, FString::Printf(TEXT("The system stopped evaluating, %d evaluations before the last tick and %d after"), NumEvaluationsBefore, NumEvaluationsAfter))
			|| !Assert.IsNotNull(MeshComponent->GetAnimInstance(), TEXT("The montage component did not create an anim instance on the mesh")))
		{
			return false;
		}

		InputPoseTranslation = UE::UAF::FUAFTestMontageSlotProbeAnimOp::RecordedTranslations.Last();
		return true;
	}

	void Tick(int32 NumTicks)
	{
		using namespace UE::UAF::Tests::MontageSlotInertialization;

		for (int32 TickIndex = 0; TickIndex < NumTicks; ++TickIndex)
		{
			// A tick function runs at most once per engine frame, and all of these ticks happen within one
			++GFrameCounter;
			World->Tick(LEVELTICK_All, DeltaTime);
		}
	}

	// Ticks once and returns how far the slot output is towards the montage pose, and whether the slot was inertializing
	[[nodiscard]] bool TickAndRecord(double& OutMontagePoseAlpha, bool& bOutInertializing)
	{
		using namespace UE::UAF::Tests::MontageSlotInertialization;

		const int32 NumUpdatesBefore = UE::UAF::FUAFTestMontageSlotProbeNode::RecordedInertialTransitions.Num();
		const int32 NumEvaluationsBefore = UE::UAF::FUAFTestMontageSlotProbeAnimOp::RecordedTranslations.Num();
		Tick(1);
		if (!Assert.IsTrue(UE::UAF::FUAFTestMontageSlotProbeNode::RecordedInertialTransitions.Num() > NumUpdatesBefore, TEXT("The slot did not update this tick"))
			|| !Assert.IsTrue(UE::UAF::FUAFTestMontageSlotProbeAnimOp::RecordedTranslations.Num() > NumEvaluationsBefore, FString::Printf(TEXT("The slot output had no bone transforms on update %d"), NumUpdatesBefore)))
		{
			return false;
		}

		OutMontagePoseAlpha = GetMontagePoseAlpha(UE::UAF::FUAFTestMontageSlotProbeAnimOp::RecordedTranslations.Last(), InputPoseTranslation);
		bOutInertializing = UE::UAF::FUAFTestMontageSlotProbeNode::RecordedInertialTransitions.Last();
		return true;
	}

	// Ticks past the inertialization and returns the last montage pose alpha. Fails if the transition outlives its duration.
	[[nodiscard]] bool TickUntilSettled(double& OutMontagePoseAlpha)
	{
		using namespace UE::UAF::Tests::MontageSlotInertialization;

		// The transition completes once its duration elapsed and the slot prunes it on the following update
		const int32 NumTicks = FMath::CeilToInt(InertializationDuration / DeltaTime) + 3;
		bool bInertializing = true;
		for (int32 TickIndex = 0; TickIndex < NumTicks; ++TickIndex)
		{
			if (!TickAndRecord(OutMontagePoseAlpha, bInertializing))
			{
				return false;
			}
		}

		return Assert.IsFalse(bInertializing, TEXT("The inertial transition was not pruned after its duration"));
	}

	// Puts a spawn modifier notify state with no SiteTag on the sequence the montage plays, over [InStart, InStart + InDuration].
	// The graph of these tests authors no injection site, so a modifier can only spawn at the implicit site of the montage player.
	[[nodiscard]] bool AddUntaggedSpawnStateToMontageSequence(float InStart, float InDuration)
	{
		UAnimSequence* Sequence = Cast<UAnimSequence>(Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference());
		if (!Assert.IsNotNull(Sequence, TEXT("The montage plays no sequence")))
		{
			return false;
		}

		FAnimNotifyEvent NotifyEvent;
		NotifyEvent.NotifyName = TEXT("TestUAFSpawnState");
		NotifyEvent.NotifyStateClass = NewObject<UUAFTestSpawnModifierNotifyState>(Sequence);
		NotifyEvent.SetTime(InStart);
		NotifyEvent.SetDuration(InDuration);
		NotifyEvent.TrackIndex = 0;
		Sequence->Notifies.Add(NotifyEvent);

		// What placing the state in the editor does
		return Assert.IsTrue(UE::UAF::Notify::UpdateNotifyAssetInfo(*Sequence), TEXT("The sequence was not flagged"))
			&& Assert.IsTrue(UE::UAF::Notify::NeedsImplicitInjectionSite(*Montage), TEXT("The montage does not read the flag of its sequence"));
	}

	TEST_METHOD(UntaggedSpawnNotify_SpawnsAtTheMontagePlayersImplicitSite)
	{
		using namespace UE::UAF::Tests::MontageSlotInertialization;

		UE::UAF::FUAFTestNotifySpawnedModifierNode::ResetCounters();
		ASSERT_THAT(IsTrue(AddUntaggedSpawnStateToMontageSequence(/*InStart*/ 0.2f, /*InDuration*/ 0.5f)));
		ASSERT_THAT(IsTrue(StartSystem(/*bSupportInertialization*/ false)));

		ASSERT_THAT(IsTrue(MeshComponent->GetAnimInstance()->Montage_Play(Montage.Get()) > 0.0f));

		// Inside the span: the montage player emitted the notify from inside its site, and the modifier spawned there
		Tick(FMath::CeilToInt(0.45f / DeltaTime));
		ASSERT_THAT(AreEqual(UE::UAF::FUAFTestNotifySpawnedModifierNode::AliveCount, 1));

		// Past the span: the notify end took the modifier out again
		Tick(FMath::CeilToInt(0.5f / DeltaTime));
		ASSERT_THAT(AreEqual(UE::UAF::FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
	}

	TEST_METHOD(UntaggedSpawnNotify_StoppedMontageTakesItsModifierWithIt)
	{
		using namespace UE::UAF::Tests::MontageSlotInertialization;

		UE::UAF::FUAFTestNotifySpawnedModifierNode::ResetCounters();
		ASSERT_THAT(IsTrue(AddUntaggedSpawnStateToMontageSequence(/*InStart*/ 0.2f, /*InDuration*/ 5.0f)));
		ASSERT_THAT(IsTrue(StartSystem(/*bSupportInertialization*/ false)));

		UAnimInstance* AnimInstance = MeshComponent->GetAnimInstance();
		ASSERT_THAT(IsTrue(AnimInstance->Montage_Play(Montage.Get()) > 0.0f));
		Tick(FMath::CeilToInt(0.45f / DeltaTime));
		ASSERT_THAT(AreEqual(UE::UAF::FUAFTestNotifySpawnedModifierNode::AliveCount, 1));

		// The montage stops inside the span. Its player and the site around it go, and the modifier with them.
		AnimInstance->Montage_Stop(0.0f, Montage.Get());
		Tick(4);
		ASSERT_THAT(AreEqual(UE::UAF::FUAFTestNotifySpawnedModifierNode::AliveCount, 0));
	}

	TEST_METHOD(InertialPlay_BlendsAwayFromTheInputPose)
	{
		using namespace UE::UAF::Tests::MontageSlotInertialization;

		ASSERT_THAT(IsTrue(StartSystem(/*bSupportInertialization*/ true)));

		const float PlayLength = MeshComponent->GetAnimInstance()->Montage_PlayWithBlendSettings(Montage.Get(), MakeInertialBlendSettings());
		ASSERT_THAT(IsTrue(PlayLength > 0.0f, TEXT("The montage did not play")));

		// The montage is at full weight right away, the inertial transition hides the snap
		double MontagePoseAlpha = 1.0;
		bool bInertializing = false;
		ASSERT_THAT(IsTrue(TickAndRecord(MontagePoseAlpha, bInertializing)));
		ASSERT_THAT(IsTrue(bInertializing, TEXT("The slot did not create an inertial transition for an inertializing montage")));
		ASSERT_THAT(IsTrue(MontagePoseAlpha < 0.1, FString::Printf(TEXT("The first update after the play should stay at the input pose, was %.3f of the way to the montage pose"), MontagePoseAlpha)));

		// Moving towards the montage pose while the offset decays
		double NextMontagePoseAlpha = 0.0;
		ASSERT_THAT(IsTrue(TickAndRecord(NextMontagePoseAlpha, bInertializing)));
		ASSERT_THAT(IsTrue(bInertializing));
		ASSERT_THAT(IsTrue(NextMontagePoseAlpha > MontagePoseAlpha, TEXT("The slot output did not move towards the montage pose")));

		double SettledMontagePoseAlpha = 0.0;
		ASSERT_THAT(IsTrue(TickUntilSettled(SettledMontagePoseAlpha)));
		ASSERT_THAT(IsNear(1.0, SettledMontagePoseAlpha, 0.01));
	}

	TEST_METHOD(InertialStop_BlendsAwayFromTheMontagePose)
	{
		using namespace UE::UAF::Tests::MontageSlotInertialization;

		ASSERT_THAT(IsTrue(StartSystem(/*bSupportInertialization*/ true)));

		UAnimInstance* AnimInstance = MeshComponent->GetAnimInstance();
		ASSERT_THAT(IsTrue(AnimInstance->Montage_PlayWithBlendSettings(Montage.Get(), MakeInertialBlendSettings()) > 0.0f));

		double MontagePoseAlpha = 0.0;
		ASSERT_THAT(IsTrue(TickUntilSettled(MontagePoseAlpha)));
		ASSERT_THAT(IsNear(1.0, MontagePoseAlpha, 0.01));

		AnimInstance->Montage_StopWithBlendSettings(MakeInertialBlendSettings(), Montage.Get());

		bool bInertializing = false;
		ASSERT_THAT(IsTrue(TickAndRecord(MontagePoseAlpha, bInertializing)));
		ASSERT_THAT(IsTrue(bInertializing, TEXT("The slot did not create an inertial transition for a montage that stopped inertializing")));
		ASSERT_THAT(IsTrue(MontagePoseAlpha > 0.9, FString::Printf(TEXT("The first update after the stop should stay at the montage pose, was %.3f of the way there"), MontagePoseAlpha)));

		ASSERT_THAT(IsTrue(TickUntilSettled(MontagePoseAlpha)));
		ASSERT_THAT(IsNear(0.0, MontagePoseAlpha, 0.01));
	}

	TEST_METHOD(WithoutSupport_InertialPlaySnaps)
	{
		using namespace UE::UAF::Tests::MontageSlotInertialization;

		ASSERT_THAT(IsTrue(StartSystem(/*bSupportInertialization*/ false)));

		ASSERT_THAT(IsTrue(MeshComponent->GetAnimInstance()->Montage_PlayWithBlendSettings(Montage.Get(), MakeInertialBlendSettings()) > 0.0f));

		double MontagePoseAlpha = 0.0;
		bool bInertializing = true;
		ASSERT_THAT(IsTrue(TickAndRecord(MontagePoseAlpha, bInertializing)));
		ASSERT_THAT(IsFalse(bInertializing, TEXT("A slot that does not support inertialization created an inertial transition")));
		ASSERT_THAT(IsNear(1.0, MontagePoseAlpha, 0.01));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS
