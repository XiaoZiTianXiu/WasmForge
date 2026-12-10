// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/Reverse.h"
#include "AnimMixerBakeHelper.h"
#include "AnimMixerFocusedInstance.h"
#include "AnimMixerBoneMatching.h"
#include "AnimMixerTrailHierarchy.h"
#include "AnimationMixerTrackEditMode.h"
#include "MixerRootMotionTrail.h"
#include "Animation/AnimData/AnimDataModel.h"
#include "Exporters/AnimSeqExportOption.h"
#include "ISequencer.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "ISequencerModule.h"
#include "Modules/ModuleManager.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/SkeletalMeshActor.h"
#include "Animation/Skeleton.h"
#include "Channels/MovieSceneByteChannel.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneTimeWarpChannel.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"
#include "EntitySystem/MovieSceneEntitySystemRunner.h"
#include "Evaluation/MovieSceneEvaluationTemplateInstance.h"
#include "Features/IModularFeatures.h"
#include "LevelSequence.h"
#include "LevelSequencePlayer.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneRootMotionSection.h"
#include "MovieSceneRootMotionTargetDecoration.h"
#include "MovieSceneSignedObject.h"
#include "PreviewScene.h"
#include "Sections/MovieSceneSubSection.h"
#include "Sections/MovieSceneSkeletalAnimationSection.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Systems/MovieSceneAnimMixerSystem.h"
#include "Systems/MovieSceneRootMotionSystem.h"
#include "Tests/AnimMixerSequenceParityFixture.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneSubTrack.h"
#include "Variants/MovieScenePlayRateCurve.h"

/**
 * The accumulated offset cache is keyed and valued in the mixer track's own sequence space, so
 * playing that sequence nested inside another one must not change it. Every case here builds one
 * inner sequence, evaluates it twice - once as the root, once through a sub-section - and requires
 * the two caches to agree.
 *
 * Comparing the two runs makes the expected values fall out of the same code rather than being
 * hand-computed, and keeps each case readable as the one thing that varies: how the sub-section
 * maps time.
 */
namespace UE::MovieScene::Tests
{

static constexpr EAutomationTestFlags GRootMotionSubSequenceTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

/**
 * Builds an animation whose root bone travels a fixed distance along X and ends where it started
 * in every other respect, so that looping it accumulates a predictable amount of displacement and
 * a mis-timed bake shows up as a wrong per-loop delta rather than as noise.
 *
 * FirstBoneRotation turns bone 1 in component space throughout, which points that bone somewhere the
 * root does not. Bone 1's parent must be the root.
 *
 * RootTurnDegrees turns the root about component up across the clip, so the root motion changes heading.
 */
static UAnimSequence* MakeRootMotionAnimSequence(USkeleton* Skeleton, float DurationSeconds, float TravelDistance, const FQuat& FirstBoneRotation = FQuat::Identity, float RootTurnDegrees = 0.0f)
{
	constexpr int32 Fps = 30;

	const FScopedLegacyAnimDataModel ScopedLegacyModel;

	UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
	Sequence->SetSkeleton(Skeleton);
	Sequence->bEnableRootMotion = true;

	const FFrameRate FrameRate(Fps, 1);
	const int32 NumFrames = FMath::Max(1, FMath::CeilToInt(DurationSeconds * Fps));
	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();

	IAnimationDataController& Controller = Sequence->GetController();
	Controller.OpenBracket(NSLOCTEXT("RootMotionSubSequence", "InitSequence", "InitSequence"), false);
	Controller.InitializeModel();
	Controller.SetFrameRate(FrameRate, false);
	Controller.SetNumberOfFrames(NumFrames, false);

	for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
	{
		const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);
		const FTransform RefTransform = RefSkeleton.GetRefBonePose()[BoneIndex];

		TArray<FVector3f> PosKeys;
		TArray<FQuat4f> RotKeys;
		TArray<FVector3f> ScaleKeys;
		PosKeys.Reserve(NumFrames + 1);
		RotKeys.Reserve(NumFrames + 1);
		ScaleKeys.Reserve(NumFrames + 1);

		for (int32 Key = 0; Key <= NumFrames; ++Key)
		{
			const float Alpha = static_cast<float>(Key) / static_cast<float>(NumFrames);

			FVector Offset = FVector::ZeroVector;
			if (BoneIndex == 0)
			{
				Offset.X = TravelDistance * Alpha;
			}
			else
			{
				// Enough motion on the other bones that a pose difference is visible, but nothing
				// that feeds back into the root.
				Offset.Z = 2.0f * FMath::Sin(Alpha * 2.0f * PI + 0.11f * BoneIndex);
			}

			FQuat BoneRotation = RefTransform.GetRotation();
			if (BoneIndex == 0)
			{
				BoneRotation = FQuat(FVector::UpVector, FMath::DegreesToRadians(RootTurnDegrees * Alpha)) * BoneRotation;
			}
			else if (BoneIndex == 1)
			{
				// Expressed in the parent's frame so the turn is about component up, whatever way the
				// root's reference pose is oriented.
				const FQuat ParentRotation = RefSkeleton.GetRefBonePose()[RefSkeleton.GetParentIndex(BoneIndex)].GetRotation();
				BoneRotation = ParentRotation.Inverse() * FirstBoneRotation * ParentRotation * BoneRotation;
			}

			PosKeys.Add(FVector3f(RefTransform.GetTranslation() + Offset));
			RotKeys.Add(FQuat4f(BoneRotation));
			ScaleKeys.Add(FVector3f(RefTransform.GetScale3D()));
		}

		Controller.AddBoneCurve(BoneName, false);
		Controller.SetBoneTrackKeys(BoneName, PosKeys, RotKeys, ScaleKeys, false);
	}

	// Imports mark the model populated before closing, and without it the authored tracks never
	// reach the samplers.
	Controller.NotifyPopulated();
	Controller.CloseBracket(false);

	// Samplers read the compressed side, which is still empty until this runs.
	Sequence->CacheDerivedDataForCurrentPlatform();
	Sequence->WaitOnExistingCompression();

	return Sequence;
}

/** How a case nests the inner sequence. Defaults describe a plain sub-section at the origin. */
struct FSubSequenceLayout
{
	/** Root tick at which the sub-section starts. */
	int32 StartTick = 0;

	/** Display-rate frames trimmed off the front of the inner sequence. */
	int32 StartFrameOffsetFrames = 0;

	/** Constant playback rate. Ignored when PlayRateCurve is set. */
	double TimeScale = 1.0;

	/** When set, replaces TimeScale with a non-linear warp. */
	UMovieScenePlayRateCurve* PlayRateCurve = nullptr;

	/** Plays the inner range repeatedly for the length of the sub-section. */
	bool bCanLoop = false;

	/** Wraps the sub-section in a second sub-sequence level. */
	bool bNestTwice = false;

	/** Tick resolution for the sequences that wrap the inner one. */
	int32 OuterTickResolution = 24000;

	/** Tick resolution for the inner sequence. Differs from the outer one only where that is the
	 *  thing under test, since the baseline run always uses the default. */
	int32 InnerTickResolution = 24000;

	/** Multiplies the sub-section's length. bCanLoop replays the inner range within whatever length
	 *  the section has, so more than one outer pass needs the section to be longer than the range. */
	int32 DurationMultiplier = 1;
};

/**
 * Builds an inner sequence carrying the mixer track, optionally nests it, and exposes the pieces
 * the cases assert on.
 */
struct FRootMotionSubSequenceFixture
{
	FPreviewScene PreviewScene;
	UWorld* World = nullptr;
	ASkeletalMeshActor* Actor = nullptr;

	ULevelSequence* InnerSequence = nullptr;
	UMovieScene* InnerMovieScene = nullptr;
	UMovieSceneAnimationMixerTrack* MixerTrack = nullptr;
	UMovieSceneSkeletalAnimationSection* AnimSection = nullptr;
	UMovieSceneRootMotionSection* RootMotionSection = nullptr;

	/** The sequence handed to the player: the inner one, or the outermost wrapper. */
	ULevelSequence* TopLevelSequence = nullptr;
	ULevelSequencePlayer* Player = nullptr;

	/** The sub-section wrapping the inner sequence, when nested. */
	UMovieSceneSubSection* SubSection = nullptr;

	/**
	 * A root tick at which the inner sequence is playing. The rebuild only runs for tracks the
	 * mixer currently holds entries for, so evaluating outside the sub-section's range would leave
	 * the cache untouched and every comparison trivially equal.
	 */
	int32 RootTickInsideInner = 0;

	FString FailureReason;

	static constexpr int32 InnerTickResolution = 24000;
	static constexpr int32 DisplayRate = 30;

	/** Three loops, so the cache holds two loop boundaries rather than an easy single one. */
	static constexpr int32 NumLoops = 3;

	static constexpr float TravelDistance = 100.0f;

	/** One second of animation expressed in whatever tick resolution the inner sequence uses. */
	int32 TicksPerLoop = InnerTickResolution;

	/** How far the root turns over each loop. Set before SetupInner. */
	float RootTurnDegrees = 0.0f;

	/** When not identity, the mesh hangs off a separate root component at this transform, as on a character. Set before SetupInner. */
	FTransform MeshRelativeTransform = FTransform::Identity;

	bool SetupInner(int32 InnerTickRes = InnerTickResolution)
	{
		USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
		if (!Mesh || !Mesh->GetSkeleton())
		{
			FailureReason = TEXT("No engine skeletal mesh with a skeleton was available.");
			return false;
		}

		World = PreviewScene.GetWorld();
		if (!World)
		{
			FailureReason = TEXT("The preview scene produced no world.");
			return false;
		}

		Actor = World->SpawnActor<ASkeletalMeshActor>(ASkeletalMeshActor::StaticClass(), FTransform::Identity);
		if (!Actor)
		{
			FailureReason = TEXT("A skeletal mesh actor could not be spawned.");
			return false;
		}
		Actor->GetSkeletalMeshComponent()->SetSkeletalMeshAsset(Mesh);
		if (!MeshRelativeTransform.Equals(FTransform::Identity))
		{
			USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("CharacterRoot"));
			Actor->AddInstanceComponent(Root);
			Root->RegisterComponent();
			Actor->SetRootComponent(Root);
			Actor->GetSkeletalMeshComponent()->AttachToComponent(Root, FAttachmentTransformRules::KeepRelativeTransform);
			Actor->GetSkeletalMeshComponent()->SetRelativeTransform(MeshRelativeTransform);
		}
		Actor->RegisterAllComponents();

		InnerSequence = NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		InnerSequence->Initialize();

		InnerMovieScene = InnerSequence->GetMovieScene();
		InnerMovieScene->SetDisplayRate(FFrameRate(DisplayRate, 1));
		InnerMovieScene->SetTickResolutionDirectly(FFrameRate(InnerTickRes, 1));

		// The animation is one second long whatever the resolution, so a loop is one second of ticks.
		TicksPerLoop = InnerTickRes;
		const int32 SectionTicks = TicksPerLoop * NumLoops;
		InnerMovieScene->SetPlaybackRange(FFrameNumber(0), SectionTicks);

		const FGuid Binding = InnerMovieScene->AddPossessable(TEXT("MixerTestActor"), Actor->GetClass());
		InnerSequence->BindPossessableObject(Binding, *Actor, World);

		MixerTrack = InnerMovieScene->AddTrack<UMovieSceneAnimationMixerTrack>(Binding);
		if (!MixerTrack)
		{
			FailureReason = TEXT("The mixer track could not be added to the inner sequence.");
			return false;
		}

		UAnimSequence* Anim = MakeRootMotionAnimSequence(
			Actor->GetSkeletalMeshComponent()->GetSkeletalMeshAsset()->GetSkeleton(),
			1.0f,
			TravelDistance,
			FQuat::Identity,
			RootTurnDegrees);

		AnimSection = Cast<UMovieSceneSkeletalAnimationSection>(
			MixerTrack->AddNewAnimationOnRow(FFrameNumber(0), Anim, 0));
		if (!AnimSection)
		{
			FailureReason = TEXT("The animation section could not be added to the mixer track.");
			return false;
		}

		// Extending past the animation's own length is what makes it loop, which is the thing the
		// accumulated offset cache exists to describe.
		AnimSection->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(SectionTicks)));

		// Accumulated is the default loop mode, so creating the decoration is enough to opt in.
		// It also brings the target decoration onto the track.
		AnimSection->GetOrCreateDecoration<UMovieSceneRootMotionSettingsDecoration>();

		// The target decoration owns the root motion section the cache lives on; a separately
		// constructed one would never be the section the rebuild writes to.
		UMovieSceneRootMotionTargetDecoration* Target =
			MixerTrack->GetOrCreateDecoration<UMovieSceneRootMotionTargetDecoration>();
		RootMotionSection = Target ? Target->GetRootMotionSection() : nullptr;
		if (!RootMotionSection)
		{
			FailureReason = TEXT("The mixer track produced no root motion section.");
			return false;
		}

		TArrayView<FMovieSceneByteChannel*> Channels =
			RootMotionSection->GetChannelProxy().GetChannels<FMovieSceneByteChannel>();
		if (Channels.Num() == 0)
		{
			FailureReason = TEXT("The root motion section exposed no destination channel.");
			return false;
		}
		Channels[0]->SetDefault(static_cast<uint8>(EMovieSceneRootMotionDestination::Actor));

		TopLevelSequence = InnerSequence;
		return true;
	}

	/** Wraps the inner sequence per Layout. Call after SetupInner and before StartPlayer. */
	bool Nest(const FSubSequenceLayout& Layout)
	{
		const int32 InnerDurationTicks =
			InnerMovieScene->GetPlaybackRange().Size<FFrameNumber>().Value;

		// Length in outer ticks that covers the whole inner range at the requested rate.
		const double RateForDuration = Layout.PlayRateCurve ? 1.0 : Layout.TimeScale;
		const double InnerSeconds =
			static_cast<double>(InnerDurationTicks) / static_cast<double>(InnerMovieScene->GetTickResolution().Numerator);
		const int32 OuterDurationTicks = FMath::CeilToInt32(
			InnerSeconds * static_cast<double>(Layout.OuterTickResolution) / FMath::Max(RateForDuration, UE_KINDA_SMALL_NUMBER))
			* FMath::Max(1, Layout.DurationMultiplier);

		ULevelSequence* Wrapper = MakeWrapper(
			InnerSequence, Layout.StartTick, OuterDurationTicks, Layout.OuterTickResolution, &Layout);
		if (!Wrapper)
		{
			return false;
		}

		if (Layout.bNestTwice)
		{
			FSubSequenceLayout OuterLayout;
			OuterLayout.OuterTickResolution = Layout.OuterTickResolution;
			Wrapper = MakeWrapper(
				Wrapper,
				Layout.StartTick,
				OuterDurationTicks + Layout.StartTick,
				Layout.OuterTickResolution,
				nullptr);
			if (!Wrapper)
			{
				return false;
			}
		}

		TopLevelSequence = Wrapper;
		RootTickInsideInner = Layout.StartTick + OuterDurationTicks / 2;
		return true;
	}

	bool StartPlayer()
	{
		Player = NewObject<ULevelSequencePlayer>(GetTransientPackage());
		Player->InitializeForTick(World);
		Player->Initialize(TopLevelSequence, World->PersistentLevel, FLevelSequenceCameraSettings());

		FMovieSceneRootEvaluationTemplateInstance& Template = Player->GetEvaluationTemplate();
		if (!Template.GetRunner().IsValid() || !Template.GetEntitySystemLinker())
		{
			FailureReason = TEXT("The player produced no evaluation linker.");
			return false;
		}

		EvaluateAt(0);
		return true;
	}

	/** Evaluates the top-level sequence at a root tick and lets the mesh apply the result. */
	void EvaluateAt(int32 RootTick)
	{
		FMovieSceneRootEvaluationTemplateInstance& Template = Player->GetEvaluationTemplate();
		TSharedPtr<FMovieSceneEntitySystemRunner> Runner = Template.GetRunner();

		const FFrameRate Rate = TopLevelSequence->GetMovieScene()->GetTickResolution();
		FMovieSceneContext Context(
			FMovieSceneEvaluationRange(FFrameTime(FFrameNumber(RootTick)), Rate),
			EMovieScenePlayerStatus::Playing);

		Runner->QueueUpdate(Context, Template.GetRootInstanceHandle());
		Runner->Flush();

		USkeletalMeshComponent* Component = Actor->GetSkeletalMeshComponent();
		Component->TickAnimation(1.0f / DisplayRate, false);
		Component->RefreshBoneTransforms();
	}

	/**
	 * Marks the cache dirty and evaluates, which is what an edit does. The mixer system rebuilds the
	 * cache once an evaluation has run, so it needs a flush rather than a direct call.
	 */
	void RebuildCache()
	{
		RebuildCacheAt(RootTickInsideInner);
	}

	/**
	 * Rebuilds with the playhead at a chosen root tick. The rebuild harvests its breadcrumb trail
	 * from the context of the evaluation it follows, so which tick that is decides which loop
	 * iteration the trail describes - the thing these cases vary.
	 */
	void RebuildCacheAt(int32 RootTick)
	{
		// Get the inner sequence playing before marking the cache dirty, so the mixer has entries
		// for the track by the time it looks for dirty ones.
		EvaluateAt(RootTick);
		MixerTrack->InvalidateAccumulatedOffsetCache();
		EvaluateAt(RootTick);
	}

	/** Root ticks spanning the played span of the inner sequence, one per display-rate frame. */
	TArray<int32> PlayedRootTicks() const
	{
		const FFrameRate OuterRate = TopLevelSequence->GetMovieScene()->GetTickResolution();
		const int32 TicksPerFrame = FMath::Max(1, OuterRate.Numerator / DisplayRate);

		// Half a loop either side of the midpoint is enough to cross two boundaries without
		// depending on exactly where the sub-section was placed.
		const int32 SpanTicks = OuterRate.Numerator * NumLoops;
		const int32 Start = FMath::Max(0, RootTickInsideInner - SpanTicks / 2);

		TArray<int32> Ticks;
		for (int32 Tick = Start; Tick < Start + SpanTicks; Tick += TicksPerFrame)
		{
			Ticks.Add(Tick);
		}
		return Ticks;
	}

	/**
	 * Walks the playhead and reads where the actor ended up at each step. Root motion bound for the
	 * actor leaves the pose entirely, so this is the only observable that covers the whole path from
	 * cache to applied transform.
	 */
	TArray<FVector> SampleActorPath(bool bReverse)
	{
		TArray<int32> Ticks = PlayedRootTicks();
		if (bReverse)
		{
			Algo::Reverse(Ticks);
		}

		TArray<FVector> Path;
		Path.Reserve(Ticks.Num());
		for (int32 Tick : Ticks)
		{
			EvaluateAt(Tick);
			Path.Add(Actor->GetActorLocation());
		}
		return Path;
	}

	/**
	 * Adds a second animation section for the chaining, keep-state and bone-match cases.
	 *
	 * Bone matching needs the target to overlap something on a row at or below it, because the
	 * match is computed against the pose underneath; the chaining cases want it adjacent instead.
	 */
	UMovieSceneSkeletalAnimationSection* AddFollowingSection(
		EMovieSceneRootMotionTransformMode Mode,
		int32 RowIndex = 0,
		bool bOverlapFirstSection = false,
		const FQuat& FirstBoneRotation = FQuat::Identity)
	{
		UAnimSequence* Anim = MakeRootMotionAnimSequence(
			Actor->GetSkeletalMeshComponent()->GetSkeletalMeshAsset()->GetSkeleton(), 1.0f, TravelDistance, FirstBoneRotation);

		const int32 FirstEnd = TicksPerLoop * NumLoops;
		const int32 Start = bOverlapFirstSection ? FirstEnd - TicksPerLoop * 2 : FirstEnd;

		UMovieSceneSkeletalAnimationSection* Section = Cast<UMovieSceneSkeletalAnimationSection>(
			MixerTrack->AddNewAnimationOnRow(FFrameNumber(Start), Anim, RowIndex));
		if (!Section)
		{
			return nullptr;
		}
		Section->SetRange(TRange<FFrameNumber>(FFrameNumber(Start), FFrameNumber(Start + TicksPerLoop)));

		UMovieSceneRootMotionSettingsDecoration* Settings =
			Section->GetOrCreateDecoration<UMovieSceneRootMotionSettingsDecoration>();
		Settings->TransformMode.SetDefault(static_cast<uint8>(Mode));
		return Section;
	}

	/** Settings decoration on the first animation section. */
	UMovieSceneRootMotionSettingsDecoration* GetAnimSectionSettings() const
	{
		return AnimSection->FindDecoration<UMovieSceneRootMotionSettingsDecoration>();
	}

	/** Attaches the actor to a parent actor placed at ParentTransform, as a character riding a vehicle. Call after SetupInner. */
	void AttachToParent(const FTransform& ParentTransform)
	{
		AActor* Parent = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity);
		USceneComponent* ParentRoot = NewObject<USceneComponent>(Parent, TEXT("ParentRoot"));
		Parent->SetRootComponent(ParentRoot);
		ParentRoot->RegisterComponent();
		ParentRoot->SetWorldTransform(ParentTransform);
		Actor->AttachToActor(Parent, FAttachmentTransformRules::KeepRelativeTransform);
	}

	/** World transform of what the actor is attached to, which root motion is relative to. */
	FTransform GetActorParentToWorld() const
	{
		const USceneComponent* Parent = Actor->GetRootComponent()->GetAttachParent();
		return Parent ? Parent->GetComponentTransform() : FTransform::Identity;
	}

	/**
	 * Creates a real Sequencer over the top-level sequence and, when nested, drills into the
	 * sub-section so the focused sequence is the one carrying the mixer track. The editor bake
	 * entry points take an ISequencer and read the focused instance from it, so this is what lets
	 * those paths be exercised rather than approximated.
	 */
	TSharedPtr<ISequencer> CreateSequencer(bool bFocusSubSection)
	{
		FSequencerInitParams InitParams;
		InitParams.RootSequence = TopLevelSequence;
		InitParams.bEditWithinLevelEditor = false;
		InitParams.PlaybackContext = TAttribute<UObject*>::CreateLambda([this]() -> UObject* { return World; });

		ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer");
		TSharedPtr<ISequencer> Sequencer = SequencerModule.CreateSequencer(InitParams);
		if (!Sequencer)
		{
			FailureReason = TEXT("Sequencer could not be created for the test sequence.");
			return nullptr;
		}

		if (bFocusSubSection)
		{
			if (!SubSection)
			{
				FailureReason = TEXT("No sub-section to focus.");
				return nullptr;
			}
			Sequencer->FocusSequenceInstance(*SubSection);
		}

		if (Sequencer->GetFocusedMovieSceneSequence() != InnerSequence)
		{
			FailureReason = TEXT("Sequencer did not end up focused on the sequence holding the mixer track.");
			return nullptr;
		}

		// A freshly created Sequencer has no evaluation instance until it evaluates once, and a
		// sub-sequence only gets one while the playhead is inside the section that plays it, so
		// park the playhead there before evaluating.
		Sequencer->SetGlobalTime(FFrameTime(FFrameNumber(RootTickInsideInner)));
		Sequencer->ForceEvaluate();

		if (!UE::Sequencer::GetFocusedBakeSequence(Sequencer).IsValid())
		{
			FailureReason = TEXT("Sequencer produced no evaluation instance for the focused sequence.");
			return nullptr;
		}

		return Sequencer;
	}

	/** The instance the mixer track lives in, which is what the bake entry points take. */
	UE::MovieScene::FInstanceHandle GetMixerInstanceHandle() const
	{
		using namespace UE::MovieScene;

		FMovieSceneRootEvaluationTemplateInstance& Template = Player->GetEvaluationTemplate();
		const FInstanceHandle RootHandle = Template.GetRootInstanceHandle();
		if (TopLevelSequence == InnerSequence)
		{
			return RootHandle;
		}

		// Find the instance playing the inner sequence, whatever depth it ended up at.
		const FInstanceRegistry* Registry = Template.GetEntitySystemLinker()->GetInstanceRegistry();
		for (const FSequenceInstance& Instance : Registry->GetSparseInstances())
		{
			const TSharedRef<const FSharedPlaybackState> State = Instance.GetSharedPlaybackState();
			if (State->GetSequence(Instance.GetSequenceID()) == InnerSequence)
			{
				return Instance.GetInstanceHandle();
			}
		}
		return RootHandle;
	}

	/**
	 * Names the inner sequence for the bake entry points. Resolved from the compiled hierarchy rather
	 * than a live instance, so it stays usable with the playhead outside the sub-section.
	 */
	UE::MovieScene::AnimMixerBakeEvaluation::FBakeSequenceRef GetMixerSequenceRef() const
	{
		using namespace UE::MovieScene;

		FMovieSceneRootEvaluationTemplateInstance& Template = Player->GetEvaluationTemplate();

		AnimMixerBakeEvaluation::FBakeSequenceRef SequenceRef;
		SequenceRef.RootInstanceHandle = Template.GetRootInstanceHandle();

		if (TopLevelSequence == InnerSequence)
		{
			return SequenceRef;
		}

		if (const FMovieSceneSequenceHierarchy* Hierarchy = Template.GetHierarchy())
		{
			for (const TPair<FMovieSceneSequenceID, FMovieSceneSubSequenceData>& Pair : Hierarchy->AllSubSequenceData())
			{
				if (Pair.Value.GetSequence() == InnerSequence)
				{
					SequenceRef.SequenceID = Pair.Key;
					break;
				}
			}
		}
		return SequenceRef;
	}

	/** Accumulated offsets sampled at every loop boundary plus the section start, in inner ticks. */
	TArray<FTransform> SampleCache() const
	{
		TArray<FTransform> Samples;
		for (int32 Loop = 0; Loop <= NumLoops; ++Loop)
		{
			// One tick past the boundary, so the sample sees the entry the boundary produced.
			const FFrameTime SampleTime(FFrameNumber(Loop * TicksPerLoop + 1));
			Samples.Add(RootMotionSection->GetAnimSpaceAccumulatedOffsetAt(SampleTime));
		}
		return Samples;
	}

	void Teardown()
	{
		if (Player)
		{
			Player->Stop();
			Player->GetEvaluationTemplate().TearDown();
			Player = nullptr;
		}
	}

private:
	ULevelSequence* MakeWrapper(
		UMovieSceneSequence* Inner,
		int32 StartTick,
		int32 DurationTicks,
		int32 TickResolution,
		const FSubSequenceLayout* Layout)
	{
		ULevelSequence* Wrapper = NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Wrapper->Initialize();

		UMovieScene* WrapperMovieScene = Wrapper->GetMovieScene();
		WrapperMovieScene->SetDisplayRate(FFrameRate(DisplayRate, 1));
		WrapperMovieScene->SetTickResolutionDirectly(FFrameRate(TickResolution, 1));
		WrapperMovieScene->SetPlaybackRange(FFrameNumber(0), StartTick + DurationTicks);

		UMovieSceneSubTrack* SubTrack = WrapperMovieScene->AddTrack<UMovieSceneSubTrack>();
		UMovieSceneSubSection* NewSubSection = SubTrack->AddSequence(Inner, FFrameNumber(StartTick), DurationTicks);
		if (!NewSubSection)
		{
			FailureReason = TEXT("The sub-section could not be added to the wrapper sequence.");
			return nullptr;
		}

		// Remember the one wrapping the mixer's own sequence; that is what a Sequencer focuses into.
		if (Inner == InnerSequence)
		{
			SubSection = NewSubSection;
		}

		if (Layout)
		{
			NewSubSection->Parameters.StartFrameOffset = FFrameNumber(Layout->StartFrameOffsetFrames);
			NewSubSection->Parameters.bCanLoop = Layout->bCanLoop;

			if (Layout->PlayRateCurve)
			{
				NewSubSection->Parameters.TimeScale.Set(Layout->PlayRateCurve);
			}
			else
			{
				NewSubSection->Parameters.TimeScale.Set(Layout->TimeScale);
			}
		}

		return Wrapper;
	}
};

/** Cache samples must agree entry for entry, since both runs describe the same inner timeline. */
static void CompareCaches(
	FAutomationTestBase& Test,
	const TArray<FTransform>& RootRun,
	const TArray<FTransform>& SubRun,
	const TCHAR* CaseName)
{
	constexpr double PositionTolerance = 0.05;

	if (!Test.TestEqual(
		FString::Printf(TEXT("%s: cache sample count"), CaseName),
		SubRun.Num(), RootRun.Num()))
	{
		return;
	}

	// A cache of nothing but identity would compare equal while proving nothing, so require the
	// root run to have actually accumulated something first.
	bool bRootRunAccumulated = false;
	for (const FTransform& Sample : RootRun)
	{
		if (!Sample.GetTranslation().IsNearlyZero())
		{
			bRootRunAccumulated = true;
			break;
		}
	}
	Test.TestTrue(
		FString::Printf(TEXT("%s: the root-sequence run accumulated a non-zero offset"), CaseName),
		bRootRunAccumulated);

	for (int32 Index = 0; Index < RootRun.Num(); ++Index)
	{
		const FVector RootTranslation = RootRun[Index].GetTranslation();
		const FVector SubTranslation = SubRun[Index].GetTranslation();

		// Rotation is not asserted on directly, but a wrong anchor shows up there first, so log it
		// alongside a mismatch rather than leaving only the translation to diagnose from.
		if (!SubTranslation.Equals(RootTranslation, PositionTolerance))
		{
			Test.AddInfo(FString::Printf(
				TEXT("%s: sample %d root rotation=(%s) sub rotation=(%s)"),
				CaseName, Index,
				*RootRun[Index].GetRotation().Rotator().ToString(),
				*SubRun[Index].GetRotation().Rotator().ToString()));
		}

		Test.TestTrue(
			FString::Printf(
				TEXT("%s: accumulated offset at loop %d matches the root-sequence run (root %s, sub %s)"),
				CaseName, Index, *RootTranslation.ToString(), *SubTranslation.ToString()),
			SubTranslation.Equals(RootTranslation, PositionTolerance));
	}
}

/**
 * Per-case variation. ConfigureInner runs against both the baseline and the nested run, so the two
 * describe the same inner sequence; Rebuild lets a case choose where the playhead sits when the
 * cache is built.
 */
struct FCaseHooks
{
	TFunction<void(FRootMotionSubSequenceFixture&)> ConfigureInner;
	TFunction<void(FRootMotionSubSequenceFixture&)> Rebuild;
};

/** Builds and rebuilds one run, returning false and reporting on setup failure. */
static bool PrepareRun(
	FAutomationTestBase& Test,
	FRootMotionSubSequenceFixture& Fixture,
	const FSubSequenceLayout* Layout,
	const FCaseHooks& Hooks,
	const TCHAR* CaseName,
	const TCHAR* RunName)
{
	const int32 InnerTickRes = Layout ? Layout->InnerTickResolution : FRootMotionSubSequenceFixture::InnerTickResolution;
	if (!Fixture.SetupInner(InnerTickRes))
	{
		Test.AddError(FString::Printf(TEXT("%s: %s setup failed: %s"), CaseName, RunName, *Fixture.FailureReason));
		return false;
	}
	if (Hooks.ConfigureInner)
	{
		Hooks.ConfigureInner(Fixture);
	}
	if (Layout && !Fixture.Nest(*Layout))
	{
		Test.AddError(FString::Printf(TEXT("%s: %s nesting failed: %s"), CaseName, RunName, *Fixture.FailureReason));
		return false;
	}
	if (!Fixture.StartPlayer())
	{
		Test.AddError(FString::Printf(TEXT("%s: %s player failed: %s"), CaseName, RunName, *Fixture.FailureReason));
		return false;
	}

	if (Hooks.Rebuild)
	{
		Hooks.Rebuild(Fixture);
	}
	else
	{
		Fixture.RebuildCache();
	}
	return true;
}

/** Runs one layout against a root-sequence baseline. */
static void RunCacheComparison(
	FAutomationTestBase& Test,
	const FSubSequenceLayout& Layout,
	const TCHAR* CaseName,
	const FCaseHooks& Hooks = {})
{
	TArray<FTransform> RootRun;
	{
		FRootMotionSubSequenceFixture Fixture;
		if (!PrepareRun(Test, Fixture, nullptr, Hooks, CaseName, TEXT("root baseline")))
		{
			return;
		}
		RootRun = Fixture.SampleCache();
		Fixture.Teardown();
	}

	TArray<FTransform> SubRun;
	{
		FRootMotionSubSequenceFixture Fixture;
		if (!PrepareRun(Test, Fixture, &Layout, Hooks, CaseName, TEXT("sub-sequence")))
		{
			return;
		}
		SubRun = Fixture.SampleCache();
		Fixture.Teardown();
	}

	CompareCaches(Test, RootRun, SubRun, CaseName);
}

/**
 * Asserts the actor advances smoothly. A mis-timed loop delta shows up as one step far larger than
 * the rest, which is exactly what "it teleports at the loop points" looks like.
 */
static void CheckActorPathIsSmooth(FAutomationTestBase& Test, const TArray<FVector>& Path, const TCHAR* CaseName)
{
	if (!Test.TestTrue(
		FString::Printf(TEXT("%s: the actor path has enough samples to judge"), CaseName),
		Path.Num() >= 8))
	{
		return;
	}

	TArray<double> Steps;
	Steps.Reserve(Path.Num() - 1);
	for (int32 Index = 1; Index < Path.Num(); ++Index)
	{
		Steps.Add((Path[Index] - Path[Index - 1]).Size());
	}

	TArray<double> Sorted = Steps;
	Sorted.Sort();
	const double MedianStep = Sorted[Sorted.Num() / 2];

	// A still actor would make every step zero and pass trivially.
	if (!Test.TestTrue(
		FString::Printf(TEXT("%s: the actor actually moved (median step %.3f)"), CaseName, MedianStep),
		MedianStep > 0.1))
	{
		return;
	}

	double LargestStep = 0.0;
	int32 LargestIndex = INDEX_NONE;
	for (int32 Index = 0; Index < Steps.Num(); ++Index)
	{
		if (Steps[Index] > LargestStep)
		{
			LargestStep = Steps[Index];
			LargestIndex = Index;
		}
	}

	// Generous, because a loop boundary lands mid-frame and one step legitimately covers a little
	// more ground than its neighbours. A dropped or mis-timed loop delta is a whole loop of travel,
	// which is far outside this.
	Test.TestTrue(
		FString::Printf(
			TEXT("%s: no step is an outlier (largest %.3f at sample %d, median %.3f)"),
			CaseName, LargestStep, LargestIndex, MedianStep),
		LargestStep < MedianStep * 4.0);
}

} // namespace UE::MovieScene::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceBasicTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.Basic",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceBasicTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	FSubSequenceLayout Layout;
	Layout.StartTick = 24000 * 2;

	RunCacheComparison(*this, Layout, TEXT("Basic"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceAtOriginTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.AtOrigin",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceAtOriginTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// Nested but with the two time spaces coinciding, which separates "nesting is handled" from
	// "the offset is handled" when a case above it fails.
	FSubSequenceLayout Layout;
	Layout.StartTick = 0;

	RunCacheComparison(*this, Layout, TEXT("AtOrigin"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceStartOffsetTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.StartOffset",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceStartOffsetTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// Trimming the front of the inner sequence makes the two spaces differ by something other than
	// the sub-section's start, so an implementation that only subtracts the start still fails.
	FSubSequenceLayout Layout;
	Layout.StartTick = 24000;
	Layout.StartFrameOffsetFrames = 7;

	RunCacheComparison(*this, Layout, TEXT("StartOffset"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceTimeScaleTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.TimeScale",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceTimeScaleTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// A fractional rate is deliberate: halves and doubles can pass while a scale factor is being
	// applied in the wrong direction or dropped on a rounding path.
	const double Rates[] = { 0.5, 2.0, 0.37 };
	for (double Rate : Rates)
	{
		FSubSequenceLayout Layout;
		Layout.StartTick = 24000;
		Layout.TimeScale = Rate;

		RunCacheComparison(*this, Layout, *FString::Printf(TEXT("TimeScale %.2f"), Rate));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceTickResolutionTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.TickResolutionMismatch",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceTickResolutionTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// The bake builds its context at the root's frame rate, so a differing inner resolution scales
	// every converted time. That shows up as drift growing per loop rather than a constant shift.
	FSubSequenceLayout Layout;
	Layout.StartTick = 60000;
	Layout.OuterTickResolution = 60000;
	Layout.InnerTickResolution = 12000;

	RunCacheComparison(*this, Layout, TEXT("TickResolutionMismatch"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceNestedTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.NestedTwoLevels",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceNestedTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// The inverse walks the whole stack, so one level working does not show the recursion does.
	FSubSequenceLayout Layout;
	Layout.StartTick = 24000;
	Layout.bNestTwice = true;

	RunCacheComparison(*this, Layout, TEXT("NestedTwoLevels"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceLoopingTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.LoopingSubSection",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceLoopingTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// A looping sub-section is the case where one inner time has several root solutions. The cache
	// describes the inner timeline, which restarts on each outer loop, so it must still match the
	// root-sequence run.
	FSubSequenceLayout Layout;
	Layout.StartTick = 24000;
	Layout.bCanLoop = true;

	// bCanLoop replays the inner range within the section's length, so the section has to be longer
	// than that range for a second pass to exist at all.
	Layout.DurationMultiplier = 2;

	RunCacheComparison(*this, Layout, TEXT("LoopingSubSection"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequencePlayRateCurveTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.PlayRateCurveWarp",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequencePlayRateCurveTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// A non-linear warp routes the inverse through the curve's integral rather than a scale factor.
	UMovieScenePlayRateCurve* Curve = NewObject<UMovieScenePlayRateCurve>(GetTransientPackage(), NAME_None, RF_Transient);
	Curve->PlayRate.Domain = UE::MovieScene::ETimeWarpChannelDomain::PlayRate;

	// Ramps from slow to fast, so no constant rate reproduces it.
	TArray<FFrameNumber> Times = { FFrameNumber(0), FFrameNumber(24000 * 3) };
	TArray<FMovieSceneDoubleValue> Values = { FMovieSceneDoubleValue(0.5), FMovieSceneDoubleValue(1.5) };
	Values[0].InterpMode = RCIM_Linear;
	Values[1].InterpMode = RCIM_Linear;
	Curve->PlayRate.Set(Times, Values);

	FSubSequenceLayout Layout;
	Layout.StartTick = 24000;
	Layout.PlayRateCurve = Curve;

	RunCacheComparison(*this, Layout, TEXT("PlayRateCurveWarp"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceRebuildPlayheadTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.RebuildPlayheadPosition",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceRebuildPlayheadTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// The breadcrumb trail comes from the context of the evaluation the rebuild follows. These place
	// the playhead where that context would matter most: exactly on a loop boundary, and right after
	// a jump. The cache describes the whole timeline either way, so it must not move.
	FSubSequenceLayout Layout;
	Layout.StartTick = 24000 * 2;

	{
		FCaseHooks Hooks;
		Hooks.Rebuild = [](FRootMotionSubSequenceFixture& Fixture)
		{
			Fixture.RebuildCacheAt(Fixture.RootTickInsideInner);
		};
		RunCacheComparison(*this, Layout, TEXT("RebuildMidRange"), Hooks);
	}

	{
		FCaseHooks Hooks;
		Hooks.Rebuild = [](FRootMotionSubSequenceFixture& Fixture)
		{
			// The nested run's sub-section starts two loops in, so this is a boundary in both runs.
			Fixture.RebuildCacheAt(FRootMotionSubSequenceFixture::InnerTickResolution * 2);
		};
		RunCacheComparison(*this, Layout, TEXT("RebuildOnLoopBoundary"), Hooks);
	}

	{
		FCaseHooks Hooks;
		Hooks.Rebuild = [](FRootMotionSubSequenceFixture& Fixture)
		{
			// Jump the playhead a long way, then rebuild without settling first.
			Fixture.EvaluateAt(0);
			Fixture.EvaluateAt(Fixture.RootTickInsideInner + FRootMotionSubSequenceFixture::InnerTickResolution);
			Fixture.RebuildCacheAt(Fixture.RootTickInsideInner);
		};
		RunCacheComparison(*this, Layout, TEXT("RebuildAfterJump"), Hooks);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceLoopingRebuildTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.RebuildOnSecondOuterLoop",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceLoopingRebuildTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// A looping sub-section is where one inner time has several root solutions, so rebuilding while
	// on a later outer iteration is the case where the breadcrumb trail decides which one is picked.
	FSubSequenceLayout Layout;
	Layout.StartTick = 24000;
	Layout.bCanLoop = true;

	// Twice the inner range, so there genuinely is a second pass to rebuild during. With the
	// multiplier applied, RootTickInsideInner lands at the start of that second pass.
	Layout.DurationMultiplier = 2;

	FCaseHooks Hooks;
	Hooks.Rebuild = [](FRootMotionSubSequenceFixture& Fixture)
	{
		Fixture.RebuildCacheAt(Fixture.RootTickInsideInner + Fixture.TicksPerLoop / 2);
	};

	RunCacheComparison(*this, Layout, TEXT("RebuildOnSecondOuterLoop"), Hooks);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceReverseTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.ReversePlayback",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceReverseTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// Solving backwards relies on the inverse's direction flags, which forward playback never
	// exercises. Walking the playhead down before the rebuild leaves a trail taken in reverse.
	FSubSequenceLayout Layout;
	Layout.StartTick = 24000 * 2;

	FCaseHooks Hooks;
	Hooks.Rebuild = [](FRootMotionSubSequenceFixture& Fixture)
	{
		Fixture.SampleActorPath(true);
		Fixture.RebuildCacheAt(Fixture.RootTickInsideInner);
	};

	RunCacheComparison(*this, Layout, TEXT("ReversePlayback"), Hooks);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceKeepStateTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.KeepState",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceKeepStateTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// Keep-state adds an end-of-section entry, which is baked at a different time from the loop
	// boundaries and so converts separately.
	FSubSequenceLayout Layout;
	Layout.StartTick = 24000;

	FCaseHooks Hooks;
	Hooks.ConfigureInner = [](FRootMotionSubSequenceFixture& Fixture)
	{
		if (UMovieSceneRootMotionSettingsDecoration* Settings = Fixture.GetAnimSectionSettings())
		{
			Settings->KeepStateChannel.SetDefault(static_cast<uint8>(EMovieSceneRootMotionKeepState::KeepState));
		}
	};

	RunCacheComparison(*this, Layout, TEXT("KeepState"), Hooks);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceChainedSectionsTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.ChainedSections",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceChainedSectionsTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// A following AccumulatedOffset section chains off the first one's end, which adds a
	// cross-section anchor entry to the cache on top of the loop boundaries.
	FSubSequenceLayout Layout;
	Layout.StartTick = 24000;

	FCaseHooks Hooks;
	Hooks.ConfigureInner = [](FRootMotionSubSequenceFixture& Fixture)
	{
		if (UMovieSceneRootMotionSettingsDecoration* Settings = Fixture.GetAnimSectionSettings())
		{
			Settings->KeepStateChannel.SetDefault(static_cast<uint8>(EMovieSceneRootMotionKeepState::KeepState));
		}
		Fixture.AddFollowingSection(EMovieSceneRootMotionTransformMode::AccumulatedOffset);
	};

	RunCacheComparison(*this, Layout, TEXT("ChainedSections"), Hooks);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceOverrideModeTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.OverrideModeSkipsCache",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceOverrideModeTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// Override opts out of accumulation entirely. Both runs should agree that there is nothing
	// cached, which guards against the conversion inventing entries where the feature is off.
	FRootMotionSubSequenceFixture Fixture;
	FSubSequenceLayout Layout;
	Layout.StartTick = 24000;

	if (!Fixture.SetupInner())
	{
		AddError(FString::Printf(TEXT("OverrideModeSkipsCache: setup failed: %s"), *Fixture.FailureReason));
		return true;
	}
	if (UMovieSceneRootMotionSettingsDecoration* Settings = Fixture.GetAnimSectionSettings())
	{
		Settings->TransformMode.SetDefault(static_cast<uint8>(EMovieSceneRootMotionTransformMode::Override));
	}
	if (!Fixture.Nest(Layout) || !Fixture.StartPlayer())
	{
		AddError(FString::Printf(TEXT("OverrideModeSkipsCache: setup failed: %s"), *Fixture.FailureReason));
		return true;
	}
	Fixture.RebuildCache();

	for (const FTransform& Sample : Fixture.SampleCache())
	{
		TestTrue(
			TEXT("OverrideModeSkipsCache: Override mode leaves no accumulated offset"),
			Sample.Equals(FTransform::Identity));
	}

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceActorPathTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.ActorPathIsSmooth",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceActorPathTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// The cache comparisons stop at the cache. This walks the playhead and reads the actor, which is
	// the observable behind the original report: smooth walking, then a jump at each loop point.
	{
		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner() || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("ActorPathIsSmooth root: setup failed: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.RebuildCache();
		CheckActorPathIsSmooth(*this, Fixture.SampleActorPath(false), TEXT("ActorPath root sequence"));
		Fixture.Teardown();
	}

	{
		FSubSequenceLayout Layout;
		Layout.StartTick = 24000 * 2;

		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner() || !Fixture.Nest(Layout) || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("ActorPathIsSmooth sub: setup failed: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.RebuildCache();
		CheckActorPathIsSmooth(*this, Fixture.SampleActorPath(false), TEXT("ActorPath sub-sequence"));
		Fixture.Teardown();
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceBakeRangeTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.EvaluateRange",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceBakeRangeTest::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::AnimMixerBakeEvaluation;

	// EvaluateRange converts every sample individually and keeps one entry per sample. This is the
	// path bake-to-anim-sequence and the trails use, so it is covered directly rather than through
	// the editor widgets that call it.
	constexpr int32 NumSamples = 16;

	auto SampleRange = [](FRootMotionSubSequenceFixture& Fixture, TArray<FTransform>& OutRoots, TArray<FFrameTime>& OutTimes)
	{
		UMovieSceneEntitySystemLinker* Linker = Fixture.Player->GetEvaluationTemplate().GetEntitySystemLinker();

		const FFrameTime Step(FFrameNumber(Fixture.TicksPerLoop * FRootMotionSubSequenceFixture::NumLoops / NumSamples));
		TArray<FBakeResult> Results = EvaluateRange(
			Linker, Fixture.GetMixerSequenceRef(), Fixture.MixerTrack, FFrameTime(FFrameNumber(0)), Step, NumSamples);

		for (const FBakeResult& Result : Results)
		{
			OutRoots.Add(Result.RootMotionTransform);
			OutTimes.Add(Result.Time);
		}
	};

	TArray<FTransform> RootRoots;
	TArray<FFrameTime> RootTimes;
	{
		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner() || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("EvaluateRange root: setup failed: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.RebuildCache();
		SampleRange(Fixture, RootRoots, RootTimes);
		Fixture.Teardown();
	}

	TArray<FTransform> SubRoots;
	TArray<FFrameTime> SubTimes;
	{
		FSubSequenceLayout Layout;
		Layout.StartTick = 24000 * 2;

		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner() || !Fixture.Nest(Layout) || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("EvaluateRange sub: setup failed: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.RebuildCache();
		SampleRange(Fixture, SubRoots, SubTimes);
		Fixture.Teardown();
	}

	if (!TestEqual(TEXT("EvaluateRange: one result per requested sample"), SubRoots.Num(), NumSamples))
	{
		return true;
	}
	TestEqual(TEXT("EvaluateRange: the baseline produced the same number of samples"), RootRoots.Num(), SubRoots.Num());

	for (int32 Index = 0; Index < SubRoots.Num() && Index < RootRoots.Num(); ++Index)
	{
		TestEqual(
			FString::Printf(TEXT("EvaluateRange: sample %d is reported in the caller's time space"), Index),
			SubTimes[Index].FrameNumber.Value, RootTimes[Index].FrameNumber.Value);

		TestTrue(
			FString::Printf(
				TEXT("EvaluateRange: sample %d root motion matches the baseline (root %s, sub %s)"),
				Index,
				*RootRoots[Index].GetTranslation().ToString(),
				*SubRoots[Index].GetTranslation().ToString()),
			SubRoots[Index].GetTranslation().Equals(RootRoots[Index].GetTranslation(), 0.05));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceEditorBakeTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.EditorBakeToAnimSequence",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceEditorBakeTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// Drives the real editor entry point through a real Sequencer, once with the mixer's sequence
	// as the root and once drilled into it as a sub-section. The exported animation is the user
	// visible artifact, so comparing the two covers the whole path rather than its pieces.
	auto Export = [](FRootMotionSubSequenceFixture& Fixture, bool bFocusSubSection, TArray<FVector>& OutRootTrack) -> bool
	{
		TSharedPtr<ISequencer> Sequencer = Fixture.CreateSequencer(bFocusSubSection);
		if (!Sequencer)
		{
			return false;
		}

		UAnimSequence* Baked = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Baked->SetSkeleton(Fixture.Actor->GetSkeletalMeshComponent()->GetSkeletalMeshAsset()->GetSkeleton());

		UAnimSeqExportOption* Options = NewObject<UAnimSeqExportOption>(GetTransientPackage(), NAME_None, RF_Transient);
		Options->bTransactRecording = false;

		const bool bExported = UE::Sequencer::AnimMixerBake::ExportMixerToAnimSequence(
			Sequencer, Baked, Options, Fixture.Actor->GetSkeletalMeshComponent(), Fixture.MixerTrack);

		Sequencer->Close();
		if (!bExported)
		{
			Fixture.FailureReason = TEXT("ExportMixerToAnimSequence reported failure.");
			return false;
		}

		const IAnimationDataModel* Model = Baked->GetDataModel();
		if (!Model)
		{
			Fixture.FailureReason = TEXT("The exported animation has no data model.");
			return false;
		}

		TArray<FName> TrackNames;
		Model->GetBoneTrackNames(TrackNames);
		if (TrackNames.Num() == 0)
		{
			Fixture.FailureReason = TEXT("The exported animation has no bone tracks.");
			return false;
		}

		TArray<FTransform> RootTransforms;
		Model->GetBoneTrackTransforms(TrackNames[0], RootTransforms);
		for (const FTransform& Key : RootTransforms)
		{
			OutRootTrack.Add(Key.GetTranslation());
		}
		return true;
	};

	TArray<FVector> RootRun;
	{
		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner() || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("EditorBake root: setup failed: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.RebuildCache();
		if (!Export(Fixture, false, RootRun))
		{
			AddError(FString::Printf(TEXT("EditorBake root: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.Teardown();
	}

	TArray<FVector> SubRun;
	{
		FSubSequenceLayout Layout;
		Layout.StartTick = 24000 * 2;

		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner() || !Fixture.Nest(Layout) || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("EditorBake sub: setup failed: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.RebuildCache();
		if (!Export(Fixture, true, SubRun))
		{
			AddError(FString::Printf(TEXT("EditorBake sub: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.Teardown();
	}

	if (!TestEqual(TEXT("EditorBake: both exports have the same key count"), SubRun.Num(), RootRun.Num()))
	{
		return true;
	}

	// An export of nothing but the origin would compare equal while proving nothing.
	bool bMoved = false;
	for (const FVector& Key : RootRun)
	{
		if (!Key.IsNearlyZero())
		{
			bMoved = true;
			break;
		}
	}
	TestTrue(TEXT("EditorBake: the baseline export contains root motion"), bMoved);

	double LargestDelta = 0.0;
	int32 WorstKey = INDEX_NONE;
	for (int32 Index = 0; Index < RootRun.Num(); ++Index)
	{
		const double Delta = (SubRun[Index] - RootRun[Index]).Size();
		if (Delta > LargestDelta)
		{
			LargestDelta = Delta;
			WorstKey = Index;
		}
	}

	if (RootRun.Num() >= 3)
	{
		// A dropped final sample shows up as the key snapping back towards the reference pose,
		// which is a far bigger jump than the per-frame step either run is taking.
		const int32 Last = RootRun.Num() - 1;
		const double StepBefore = (RootRun[Last - 1] - RootRun[Last - 2]).Size();
		const double Tolerance = FMath::Max(StepBefore * 2.0, 1.0);

		TestTrue(
			FString::Printf(
				TEXT("EditorBake: the sub-sequence's final key stays continuous (%s after %s, per-frame step %.3f)"),
				*SubRun[Last].ToString(), *SubRun[Last - 1].ToString(), StepBefore),
			(SubRun[Last] - SubRun[Last - 1]).Size() <= Tolerance);
	}

	if (LargestDelta >= 0.05)
	{
		for (int32 Index = FMath::Max(0, RootRun.Num() - 4); Index < RootRun.Num(); ++Index)
		{
			AddInfo(FString::Printf(
				TEXT("EditorBake: key %3d root=(%s) sub=(%s)"),
				Index, *RootRun[Index].ToString(), *SubRun[Index].ToString()));
		}
	}

	TestTrue(
		FString::Printf(
			TEXT("EditorBake: the sub-sequence export matches the baseline (largest delta %.3f at key %d of %d)"),
			LargestDelta, WorstKey, RootRun.Num()),
		LargestDelta < 0.05);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceScriptingRecenterTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.ScriptingRecenterRootTransform",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceScriptingRecenterTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// Re-center is the entry point an animator drives by hand, and the only one that resolves its
	// sequencer from the global current-sequencer rather than taking one. Registering the test's
	// sequencer there lets the real function run. It is invoked by reflection, which is also how
	// Blueprint and Python reach it, so no module dependency on the scripting layer is needed.
	UClass* ExtensionClass = FindObject<UClass>(
		nullptr, TEXT("/Script/MovieSceneAnimMixerScripting.MovieSceneRootMotionDecorationExtensions"));
	if (!ExtensionClass)
	{
		AddError(TEXT("ScriptingRecenter: the scripting extension class is not loaded."));
		return true;
	}
	UFunction* Function = ExtensionClass->FindFunctionByName(TEXT("RecenterRootTransform"));
	if (!Function)
	{
		AddError(TEXT("ScriptingRecenter: RecenterRootTransform was not found on the extension class."));
		return true;
	}

	struct FRecenterParams
	{
		UMovieSceneRootMotionSettingsDecoration* Settings = nullptr;
		UMovieSceneSection* Section = nullptr;
		bool bReturnValue = false;
	};

	// The same instant inside the animation in both runs, expressed in each one's root space.
	const int32 InnerTick = 24000 + 24000 / 3;
	const int32 SubStartTick = 24000 * 2;

	auto Recenter = [ExtensionClass, Function](
		FRootMotionSubSequenceFixture& Fixture, bool bFocusSubSection, int32 RootTick, FVector& OutOrigin) -> bool
	{
		TSharedPtr<ISequencer> Sequencer = Fixture.CreateSequencer(bFocusSubSection);
		if (!Sequencer)
		{
			return false;
		}

		ULevelSequenceEditorBlueprintLibrary::SetSequencer(Sequencer.ToSharedRef());
		Sequencer->SetGlobalTime(FFrameTime(FFrameNumber(RootTick)));
		Sequencer->ForceEvaluate();

		UMovieSceneRootMotionSettingsDecoration* Settings =
			Fixture.AnimSection->FindDecoration<UMovieSceneRootMotionSettingsDecoration>();
		Settings->RootOriginLocation = FVector::ZeroVector;

		FRecenterParams Params;
		Params.Settings = Settings;
		Params.Section = Fixture.AnimSection;
		ExtensionClass->GetDefaultObject()->ProcessEvent(Function, &Params);

		OutOrigin = Settings->RootOriginLocation;

		ULevelSequenceEditorBlueprintLibrary::SetSequencer(Sequencer.ToSharedRef());
		Sequencer->Close();

		if (!Params.bReturnValue)
		{
			Fixture.FailureReason = TEXT("RecenterRootTransform reported failure.");
			return false;
		}
		return true;
	};

	FVector RootOrigin;
	{
		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner() || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("ScriptingRecenter root: setup failed: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.RebuildCache();
		if (!Recenter(Fixture, false, InnerTick, RootOrigin))
		{
			AddError(FString::Printf(TEXT("ScriptingRecenter root: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.Teardown();
	}

	FVector SubOrigin;
	{
		FSubSequenceLayout Layout;
		Layout.StartTick = SubStartTick;

		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner() || !Fixture.Nest(Layout) || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("ScriptingRecenter sub: setup failed: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.RebuildCache();
		if (!Recenter(Fixture, true, SubStartTick + InnerTick, SubOrigin))
		{
			AddError(FString::Printf(TEXT("ScriptingRecenter sub: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.Teardown();
	}

	TestTrue(
		FString::Printf(TEXT("ScriptingRecenter: the baseline origin is non-zero (%s)"), *RootOrigin.ToString()),
		!RootOrigin.IsNearlyZero());

	TestTrue(
		FString::Printf(
			TEXT("ScriptingRecenter: the sub-sequence origin matches the baseline (root %s, sub %s)"),
			*RootOrigin.ToString(), *SubOrigin.ToString()),
		SubOrigin.Equals(RootOrigin, 0.05));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceEditModePoseTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.EditorEditModePose",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceEditModePoseTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// The edit mode's pose cache is what positions the gizmo and draws the section's skeleton, and
	// it bakes through the same entry point. Render is its only production caller and needs a live
	// scene view, so the evaluation is driven directly.
	auto EvaluatePose = [](FRootMotionSubSequenceFixture& Fixture, bool bFocusSubSection, FTransform& OutRootMotion) -> bool
	{
		TSharedPtr<ISequencer> Sequencer = Fixture.CreateSequencer(bFocusSubSection);
		if (!Sequencer)
		{
			return false;
		}

		UAnimationMixerTrackEditMode* EditMode =
			NewObject<UAnimationMixerTrackEditMode>(GetTransientPackage(), NAME_None, RF_Transient);
		EditMode->SetSequencer(Sequencer);

		// A frame well inside the second loop, so a mistimed bake lands on a different pose.
		const FFrameNumber Frame(Fixture.TicksPerLoop + Fixture.TicksPerLoop / 3);

		UAnimationMixerTrackEditMode::FCachedSectionPose& Pose = EditMode->GetOrEvaluateSectionPose(
			Fixture.AnimSection, Fixture.MixerTrack, Fixture.Actor->GetSkeletalMeshComponent(), Frame);

		OutRootMotion = Pose.RootMotionTransform;
		const bool bValid = Pose.RefPoseHandle.IsValid();

		Sequencer->Close();
		if (!bValid)
		{
			Fixture.FailureReason = TEXT("The edit mode produced no usable pose.");
			return false;
		}
		return true;
	};

	FTransform RootPose;
	{
		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner() || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("EditModePose root: setup failed: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.RebuildCache();
		if (!EvaluatePose(Fixture, false, RootPose))
		{
			AddError(FString::Printf(TEXT("EditModePose root: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.Teardown();
	}

	FTransform SubPose;
	{
		FSubSequenceLayout Layout;
		Layout.StartTick = 24000 * 2;

		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner() || !Fixture.Nest(Layout) || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("EditModePose sub: setup failed: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.RebuildCache();
		if (!EvaluatePose(Fixture, true, SubPose))
		{
			AddError(FString::Printf(TEXT("EditModePose sub: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.Teardown();
	}

	TestTrue(
		FString::Printf(TEXT("EditModePose: the baseline pose has root motion (%s)"), *RootPose.GetTranslation().ToString()),
		!RootPose.GetTranslation().IsNearlyZero());

	TestTrue(
		FString::Printf(
			TEXT("EditModePose: the sub-sequence pose matches the baseline (root %s, sub %s)"),
			*RootPose.GetTranslation().ToString(), *SubPose.GetTranslation().ToString()),
		SubPose.GetTranslation().Equals(RootPose.GetTranslation(), 0.05));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceEditorTrailTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.EditorRootMotionTrail",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceEditorTrailTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// The root motion trail is what the animator sees drawn in the viewport, and it bakes through
	// the same entry points. Driving the real hierarchy over a real Sequencer covers both of its
	// bake sites - the per-frame one and the batched re-bake.
	auto SampleTrail = [](FRootMotionSubSequenceFixture& Fixture, bool bFocusSubSection, TArray<FVector>& OutPath) -> bool
	{
		TSharedPtr<ISequencer> Sequencer = Fixture.CreateSequencer(bFocusSubSection);
		if (!Sequencer)
		{
			return false;
		}

		UE::Sequencer::FAnimMixerTrailHierarchy Hierarchy(Sequencer);
		Hierarchy.Initialize();
		Hierarchy.RequestRebakeAll();
		Hierarchy.Update();

		bool bFoundTrail = false;
		for (const TPair<FGuid, TUniquePtr<UE::SequencerAnimTools::FTrail>>& Pair : Hierarchy.GetAllTrails())
		{
			UE::Sequencer::FMixerRootMotionTrail* Trail =
				static_cast<UE::Sequencer::FMixerRootMotionTrail*>(Pair.Value.Get());
			if (!Trail)
			{
				continue;
			}
			TSharedPtr<UE::AIE::FArrayOfTransforms>& Transforms = Trail->GetCalculatedTransforms();
			if (!Transforms.IsValid())
			{
				continue;
			}
			for (const FTransform& Transform : Transforms->Transforms)
			{
				OutPath.Add(Transform.GetTranslation());
			}
			bFoundTrail = true;
			break;
		}

		Hierarchy.Destroy();
		Sequencer->Close();

		if (!bFoundTrail)
		{
			Fixture.FailureReason = TEXT("The trail hierarchy produced no mixer root motion trail.");
			return false;
		}
		return true;
	};

	TArray<FVector> RootRun;
	{
		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner() || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("EditorTrail root: setup failed: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.RebuildCache();
		if (!SampleTrail(Fixture, false, RootRun))
		{
			AddError(FString::Printf(TEXT("EditorTrail root: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.Teardown();
	}

	TArray<FVector> SubRun;
	{
		FSubSequenceLayout Layout;
		Layout.StartTick = 24000 * 2;

		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner() || !Fixture.Nest(Layout) || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("EditorTrail sub: setup failed: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.RebuildCache();
		if (!SampleTrail(Fixture, true, SubRun))
		{
			AddError(FString::Printf(TEXT("EditorTrail sub: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.Teardown();
	}

	if (!TestEqual(TEXT("EditorTrail: both trails have the same sample count"), SubRun.Num(), RootRun.Num()))
	{
		return true;
	}

	bool bMoved = false;
	for (const FVector& Point : RootRun)
	{
		if (!Point.IsNearlyZero())
		{
			bMoved = true;
			break;
		}
	}
	TestTrue(TEXT("EditorTrail: the baseline trail contains motion"), bMoved);

	double LargestDelta = 0.0;
	int32 WorstSample = INDEX_NONE;
	for (int32 Index = 0; Index < RootRun.Num(); ++Index)
	{
		const double Delta = (SubRun[Index] - RootRun[Index]).Size();
		if (Delta > LargestDelta)
		{
			LargestDelta = Delta;
			WorstSample = Index;
		}
	}

	TestTrue(
		FString::Printf(
			TEXT("EditorTrail: the sub-sequence trail matches the baseline (largest delta %.3f at sample %d of %d)"),
			LargestDelta, WorstSample, RootRun.Num()),
		LargestDelta < 0.05);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceSequenceChoiceTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.SequenceChoice",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceSequenceChoiceTest::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::AnimMixerBakeEvaluation;

	// Every editor entry point that bakes - bake to anim sequence, the root motion trails, the
	// track edit mode's pose cache, the scripting re-center - reduces to one choice: which instance
	// handle it builds its time space from. They all used to pass the root instance, which is what
	// made them wrong inside a sub-sequence. This pins the consequence of that choice so the call
	// sites cannot quietly regress to it.
	FFrameTime BaselineTime;
	FTransform BaselineRoot;
	{
		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner() || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("SequenceChoice baseline: setup failed: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.RebuildCache();

		UMovieSceneEntitySystemLinker* Linker = Fixture.Player->GetEvaluationTemplate().GetEntitySystemLinker();

		FBakeFilter Filter;
		Filter.IncludeOnlySections.Add(FObjectKey(Fixture.AnimSection));
		Filter.bSkipRootMotionConversion = true;

		BaselineTime = FFrameTime(FFrameNumber(Fixture.TicksPerLoop + Fixture.TicksPerLoop / 3));
		BaselineRoot = EvaluateAtTime(Linker, Fixture.GetMixerSequenceRef(), Fixture.MixerTrack, BaselineTime, Filter).RootMotionTransform;
		Fixture.Teardown();
	}

	FSubSequenceLayout Layout;
	Layout.StartTick = 24000 * 2;

	FRootMotionSubSequenceFixture Fixture;
	if (!Fixture.SetupInner() || !Fixture.Nest(Layout) || !Fixture.StartPlayer())
	{
		AddError(FString::Printf(TEXT("SequenceChoice: setup failed: %s"), *Fixture.FailureReason));
		return true;
	}
	Fixture.RebuildCache();

	UMovieSceneEntitySystemLinker* Linker = Fixture.Player->GetEvaluationTemplate().GetEntitySystemLinker();
	const FBakeSequenceRef MixerSequence = Fixture.GetMixerSequenceRef();

	FBakeSequenceRef RootSequence;
	RootSequence.RootInstanceHandle = Fixture.Player->GetEvaluationTemplate().GetRootInstanceHandle();

	if (!TestTrue(
			TEXT("SequenceChoice: the mixer's sequence is not the root sequence"),
			MixerSequence.SequenceID != MovieSceneSequenceID::Root))
	{
		return true;
	}

	FBakeFilter Filter;
	Filter.IncludeOnlySections.Add(FObjectKey(Fixture.AnimSection));
	Filter.bSkipRootMotionConversion = true;

	const FTransform ViaMixer = EvaluateAtTime(Linker, MixerSequence, Fixture.MixerTrack, BaselineTime, Filter).RootMotionTransform;
	const FTransform ViaRoot = EvaluateAtTime(Linker, RootSequence, Fixture.MixerTrack, BaselineTime, Filter).RootMotionTransform;

	TestTrue(
		FString::Printf(
			TEXT("SequenceChoice: the mixer's instance reproduces the baseline (%s vs %s)"),
			*ViaMixer.GetTranslation().ToString(), *BaselineRoot.GetTranslation().ToString()),
		ViaMixer.GetTranslation().Equals(BaselineRoot.GetTranslation(), 0.05));

	TestFalse(
		FString::Printf(
			TEXT("SequenceChoice: the root instance does not (%s vs %s)"),
			*ViaRoot.GetTranslation().ToString(), *BaselineRoot.GetTranslation().ToString()),
		ViaRoot.GetTranslation().Equals(BaselineRoot.GetTranslation(), 0.05));

	Fixture.Teardown();
	return true;
}

/**
 * A bake has to give the same pose wherever the playhead is parked, including outside the section
 * that plays the sequence being baked - which is where that sequence has no instance.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequencePlayheadOutsideTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.PlayheadOutsideSection",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequencePlayheadOutsideTest::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::AnimMixerBakeEvaluation;

	FSubSequenceLayout Layout;
	Layout.StartTick = 24000 * 2;

	FRootMotionSubSequenceFixture Fixture;
	if (!Fixture.SetupInner() || !Fixture.Nest(Layout) || !Fixture.StartPlayer())
	{
		AddError(FString::Printf(TEXT("PlayheadOutsideSection: setup failed: %s"), *Fixture.FailureReason));
		return true;
	}
	Fixture.RebuildCache();

	UMovieSceneEntitySystemLinker* Linker = Fixture.Player->GetEvaluationTemplate().GetEntitySystemLinker();
	const FBakeSequenceRef SequenceRef = Fixture.GetMixerSequenceRef();

	FBakeFilter Filter;
	Filter.IncludeOnlySections.Add(FObjectKey(Fixture.AnimSection));
	Filter.bSkipRootMotionConversion = true;

	const FFrameTime SampleTime(FFrameNumber(FRootMotionSubSequenceFixture::InnerTickResolution / 2));

	Fixture.EvaluateAt(Fixture.RootTickInsideInner);
	const FTransform Inside =
		EvaluateAtTime(Linker, SequenceRef, Fixture.MixerTrack, SampleTime, Filter).RootMotionTransform;

	// Park the playhead before the sub-section, which tears the inner instance down.
	Fixture.EvaluateAt(0);

	if (!TestFalse(
			TEXT("PlayheadOutsideSection: the inner sequence has no live instance out here"),
			Fixture.GetMixerInstanceHandle() != Fixture.Player->GetEvaluationTemplate().GetRootInstanceHandle()))
	{
		return true;
	}

	const FBakeResult Outside = EvaluateAtTime(Linker, SequenceRef, Fixture.MixerTrack, SampleTime, Filter);

	TestTrue(TEXT("PlayheadOutsideSection: the bake still produces a pose"), Outside.IsValid());

	TestTrue(
		FString::Printf(
			TEXT("PlayheadOutsideSection: same pose as with the playhead inside (%s vs %s)"),
			*Outside.RootMotionTransform.GetTranslation().ToString(), *Inside.GetTranslation().ToString()),
		Outside.RootMotionTransform.GetTranslation().Equals(Inside.GetTranslation(), 0.05));

	Fixture.Teardown();
	return true;
}

/**
 * Root motion goes to the actor while a transform track also animates it, and the playhead jumps into a gap
 * between two animation sections. The actor must keep following the transform track there: on its own with
 * Reset To Origin, and anchored through the held root motion offset with Persist Previous Transform. A world
 * space section places its root without the actor's transform, so what it leaves held is the actor's location
 * where it ended.
 *
 * The track moves the actor along Y while the animation only moves its root along X, so Y is the transform
 * track's value wherever an animation space root is right, and X is the root motion offset that is held.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionGapFollowsTransformTrackTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.GapFollowsTransformTrack",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionGapFollowsTransformTrackTest::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	enum class EHeld
	{
		// Nothing held in the gap: the actor is the transform track's value.
		Nothing,
		// The animation space offset the first section ended on, on top of the transform track's value.
		AnimationSpaceOffset,
		// The actor's location where the first section ended.
		EndLocation,
	};
	struct FCase
	{
		const TCHAR* Name;
		EMovieSceneRootMotionGapBehavior GapBehavior;
		bool bKeepState;
		EMovieSceneRootMotionSpace Space;
		EHeld Held;
	};
	const FCase Cases[] =
	{
		{ TEXT("ResetToOrigin"), EMovieSceneRootMotionGapBehavior::ResetToOrigin, false, EMovieSceneRootMotionSpace::AnimationSpace, EHeld::Nothing },
		{ TEXT("PersistPreviousTransform"), EMovieSceneRootMotionGapBehavior::PersistPreviousTransform, false, EMovieSceneRootMotionSpace::AnimationSpace, EHeld::Nothing },
		{ TEXT("ResetToOrigin, keep state"), EMovieSceneRootMotionGapBehavior::ResetToOrigin, true, EMovieSceneRootMotionSpace::AnimationSpace, EHeld::Nothing },
		{ TEXT("PersistPreviousTransform, keep state"), EMovieSceneRootMotionGapBehavior::PersistPreviousTransform, true, EMovieSceneRootMotionSpace::AnimationSpace, EHeld::AnimationSpaceOffset },
		{ TEXT("ResetToOrigin, keep state, world space"), EMovieSceneRootMotionGapBehavior::ResetToOrigin, true, EMovieSceneRootMotionSpace::WorldSpace, EHeld::Nothing },
		{ TEXT("PersistPreviousTransform, keep state, world space"), EMovieSceneRootMotionGapBehavior::PersistPreviousTransform, true, EMovieSceneRootMotionSpace::WorldSpace, EHeld::EndLocation },
	};

	constexpr double TrackTravelY = 300.0;

	// How far the root moves in one frame, which is how far the last evaluated frame of a section can be from where it ends.
	constexpr double OneFrameTolerance = FRootMotionSubSequenceFixture::TravelDistance / FRootMotionSubSequenceFixture::DisplayRate + 0.5;

	for (const FCase& Case : Cases)
	{
		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner())
		{
			AddError(FString::Printf(TEXT("%s: setup failed: %s"), Case.Name, *Fixture.FailureReason));
			continue;
		}

		const int32 Loop = Fixture.TicksPerLoop;
		const int32 End = Loop * FRootMotionSubSequenceFixture::NumLoops;
		const int32 TicksPerFrame = Loop / FRootMotionSubSequenceFixture::DisplayRate;

		// One loop of animation, a one loop gap, then one more loop of animation.
		Fixture.AnimSection->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(Loop)));
		UMovieSceneSkeletalAnimationSection* SecondSection = Cast<UMovieSceneSkeletalAnimationSection>(
			Fixture.MixerTrack->AddNewAnimationOnRow(FFrameNumber(Loop * 2), Fixture.AnimSection->Params.Animation, 0));
		if (!SecondSection)
		{
			AddError(FString::Printf(TEXT("%s: the second animation section could not be added."), Case.Name));
			Fixture.Teardown();
			continue;
		}
		SecondSection->SetRange(TRange<FFrameNumber>(FFrameNumber(Loop * 2), FFrameNumber(End)));
		SecondSection->GetOrCreateDecoration<UMovieSceneRootMotionSettingsDecoration>();

		for (UMovieSceneSkeletalAnimationSection* Section : { Fixture.AnimSection, SecondSection })
		{
			UMovieSceneRootMotionSettingsDecoration* Settings = Section->FindDecoration<UMovieSceneRootMotionSettingsDecoration>();
			Settings->RootMotionSpace.SetDefault(static_cast<uint8>(Case.Space));
		}
		if (Case.bKeepState)
		{
			Fixture.GetAnimSectionSettings()->KeepStateChannel.SetDefault(static_cast<uint8>(EMovieSceneRootMotionKeepState::KeepState));
		}

		Fixture.RootMotionSection->GapBehavior = Case.GapBehavior;

		UMovieScene3DTransformTrack* TransformTrack =
			Fixture.InnerMovieScene->AddTrack<UMovieScene3DTransformTrack>(Fixture.MixerTrack->FindObjectBindingGuid());
		UMovieScene3DTransformSection* TransformSection = Cast<UMovieScene3DTransformSection>(TransformTrack->CreateNewSection());
		TransformSection->SetRange(TRange<FFrameNumber>::All());
		TransformTrack->AddSection(*TransformSection);
		FMovieSceneDoubleChannel* LocationY = TransformSection->GetChannelProxy().GetChannel<FMovieSceneDoubleChannel>(1);
		LocationY->AddLinearKey(FFrameNumber(0), 0.0);
		LocationY->AddLinearKey(FFrameNumber(End), TrackTravelY);

		if (!Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("%s: %s"), Case.Name, *Fixture.FailureReason));
			Fixture.Teardown();
			continue;
		}

		auto TrackY = [End](int32 Tick)
		{
			return TrackTravelY * static_cast<double>(Tick) / static_cast<double>(End);
		};
		auto TestNear = [this, &Case](const TCHAR* What, int32 Tick, double Actual, double Expected, double Tolerance)
		{
			TestTrue(
				FString::Printf(TEXT("%s: at tick %d %s (%.2f, expected %.2f)"), Case.Name, Tick, What, Actual, Expected),
				FMath::IsNearlyEqual(Actual, Expected, Tolerance));
		};

		// Inside the first section, then its last frame, which is where it leaves the actor.
		const bool bAnimationSpace = Case.Space == EMovieSceneRootMotionSpace::AnimationSpace;
		for (int32 Tick : { Loop / 2, Loop - TicksPerFrame })
		{
			Fixture.EvaluateAt(Tick);
			if (bAnimationSpace)
			{
				TestNear(TEXT("the actor follows the transform track in Y"), Tick, Fixture.Actor->GetActorLocation().Y, TrackY(Tick), 0.5);
			}
		}
		const FVector EndOfFirstSection = Fixture.Actor->GetActorLocation();
		TestTrue(FString::Printf(TEXT("%s: the first section moved the root (X %.2f)"), Case.Name, EndOfFirstSection.X), EndOfFirstSection.X > 10.0);

		// Jumping into the gap, then moving within it.
		for (int32 Tick : { Loop + Loop / 4, Loop + Loop * 3 / 4 })
		{
			Fixture.EvaluateAt(Tick);
			const FVector Location = Fixture.Actor->GetActorLocation();
			switch (Case.Held)
			{
			case EHeld::Nothing:
				TestNear(TEXT("the actor is the transform track's value in X"), Tick, Location.X, 0.0, 0.5);
				TestNear(TEXT("the actor is the transform track's value in Y"), Tick, Location.Y, TrackY(Tick), 0.5);
				break;
			case EHeld::AnimationSpaceOffset:
				TestNear(TEXT("the actor holds the offset the section ended on in X"), Tick, Location.X, EndOfFirstSection.X, OneFrameTolerance);
				TestNear(TEXT("the actor follows the transform track in Y"), Tick, Location.Y, TrackY(Tick), 0.5);
				break;
			case EHeld::EndLocation:
				TestNear(TEXT("the actor holds where the section ended in X"), Tick, Location.X, EndOfFirstSection.X, OneFrameTolerance);
				TestNear(TEXT("the actor holds where the section ended in Y"), Tick, Location.Y, EndOfFirstSection.Y, OneFrameTolerance);
				break;
			}
		}

		// Jumping into the second section.
		const int32 InSecondSection = Loop * 2 + Loop / 2;
		Fixture.EvaluateAt(InSecondSection);
		if (bAnimationSpace)
		{
			TestNear(TEXT("the actor follows the transform track in Y"), InSecondSection, Fixture.Actor->GetActorLocation().Y, TrackY(InSecondSection), 0.5);
		}

		Fixture.Teardown();
	}

	return true;
}

/**
 * An edit marks the accumulated offset cache out of date, and the next evaluation must already show it: the cache is
 * rebuilt within that evaluation, not on a later one. A section chained on the first one's end through Accumulated
 * Offset reads where the first ended from the cache, so moving the first section's offset moves it only once the
 * cache is rebuilt. Evaluated through the player's runner and through a Sequencer, which are the two ways an edited
 * sequence is shown.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceEditAppliesTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.EditAppliesInSameEvaluation",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceEditAppliesTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	constexpr double OffsetChange = 50.0;

	for (const bool bThroughSequencer : { false, true })
	{
		const TCHAR* CaseName = bThroughSequencer ? TEXT("Sequencer") : TEXT("Player");

		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner())
		{
			AddError(FString::Printf(TEXT("%s: setup failed: %s"), CaseName, *Fixture.FailureReason));
			continue;
		}
		UMovieSceneRootMotionSettingsDecoration* FirstSettings = Fixture.GetAnimSectionSettings();
		FirstSettings->TransformMode.SetDefault(static_cast<uint8>(EMovieSceneRootMotionTransformMode::Offset));
		FirstSettings->KeepStateChannel.SetDefault(static_cast<uint8>(EMovieSceneRootMotionKeepState::KeepState));
		if (!Fixture.AddFollowingSection(EMovieSceneRootMotionTransformMode::AccumulatedOffset) || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("%s: setup failed: %s"), CaseName, *Fixture.FailureReason));
			Fixture.Teardown();
			continue;
		}

		const int32 FollowingSectionStart = Fixture.TicksPerLoop * FRootMotionSubSequenceFixture::NumLoops;
		const int32 InFollowingSection = FollowingSectionStart + Fixture.TicksPerLoop / 2;

		// Sequencer keeps its time inside the playback range, so the range has to cover the chained section.
		Fixture.InnerMovieScene->SetPlaybackRange(FFrameNumber(0), FollowingSectionStart + Fixture.TicksPerLoop);

		TSharedPtr<ISequencer> Sequencer;
		if (bThroughSequencer)
		{
			Sequencer = Fixture.CreateSequencer(false);
			if (!TestTrue(FString::Printf(TEXT("%s: a Sequencer opens on the fixture"), CaseName), Sequencer.IsValid()))
			{
				Fixture.Teardown();
				continue;
			}
		}
		auto Evaluate = [&Fixture, &Sequencer, InFollowingSection]()
		{
			if (Sequencer)
			{
				Sequencer->SetGlobalTime(FFrameTime(FFrameNumber(InFollowingSection)));
				Sequencer->ForceEvaluate();

				// Root motion reaches the actor when the mesh updates its animation, as EvaluateAt does for the player.
				USkeletalMeshComponent* Component = Fixture.Actor->GetSkeletalMeshComponent();
				Component->TickAnimation(1.0f / FRootMotionSubSequenceFixture::DisplayRate, false);
				Component->RefreshBoneTransforms();
			}
			else
			{
				Fixture.EvaluateAt(InFollowingSection);
			}
			return Fixture.Actor->GetActorLocation();
		};

		// Settle on the built cache first.
		Evaluate();
		const FVector Before = Evaluate();
		TestFalse(FString::Printf(TEXT("%s: the cache is current before the edit"), CaseName), Fixture.MixerTrack->HasDirtyAccumulatedOffsetCache());

		// The chained section's anchor as the cache holds it, read without evaluating.
		auto ChainAnchor = [&Fixture, InFollowingSection]()
		{
			return Fixture.RootMotionSection->GetAnimSpaceAccumulatedOffsetAt(FFrameTime(FFrameNumber(InFollowingSection))).GetTranslation();
		};
		const FVector AnchorBefore = ChainAnchor();

		// Edit the first section the way the details panel does, which is what marks the cache out of date. An open
		// Sequencer holds signature changes back until its next tick, which releases them before it evaluates.
		FirstSettings->Modify();
		FirstSettings->Location[0].SetDefault(OffsetChange);
		UMovieSceneSignedObject::ResetImplicitScopedModifyDefer();
		if (!TestTrue(FString::Printf(TEXT("%s: the edit marks the cache out of date"), CaseName), Fixture.MixerTrack->HasDirtyAccumulatedOffsetCache()))
		{
			if (Sequencer)
			{
				Sequencer->Close();
			}
			Fixture.Teardown();
			continue;
		}
		TestTrue(FString::Printf(TEXT("%s: the cache still holds the anchor from before the edit"), CaseName), ChainAnchor().Equals(AnchorBefore, 0.01));

		const FVector AfterOneEvaluation = Evaluate();
		const FVector AfterTwoEvaluations = Evaluate();

		TestFalse(FString::Printf(TEXT("%s: the evaluation rebuilt the cache"), CaseName), Fixture.MixerTrack->HasDirtyAccumulatedOffsetCache());
		TestTrue(
			FString::Printf(TEXT("%s: the first evaluation after the edit moves the chained section by the offset change (moved %s)"),
				CaseName, *(AfterOneEvaluation - Before).ToString()),
			FMath::IsNearlyEqual((AfterOneEvaluation - Before).Size(), OffsetChange, 0.5));
		TestTrue(
			FString::Printf(TEXT("%s: evaluating again changes nothing (%s, then %s)"), CaseName, *AfterOneEvaluation.ToString(), *AfterTwoEvaluations.ToString()),
			AfterTwoEvaluations.Equals(AfterOneEvaluation, 0.01));

		if (Sequencer)
		{
			Sequencer->Close();
		}
		Fixture.Teardown();
	}

	return true;
}

/**
 * The rebuild runs from an update queued after the one that found the cache out of date. The runner can drop that
 * update before it runs, as stopping a sequence does, and the rebuild must then be queued again by the next
 * evaluation rather than left waiting for an update that will never come.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceDroppedRebuildTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.DroppedRebuildIsQueuedAgain",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceDroppedRebuildTest::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FRootMotionSubSequenceFixture Fixture;
	if (!Fixture.SetupInner() || !Fixture.StartPlayer())
	{
		AddError(FString::Printf(TEXT("Setup failed: %s"), *Fixture.FailureReason));
		Fixture.Teardown();
		return true;
	}
	Fixture.RebuildCache();

	FMovieSceneRootEvaluationTemplateInstance& Template = Fixture.Player->GetEvaluationTemplate();
	TSharedPtr<FMovieSceneEntitySystemRunner> Runner = Template.GetRunner();
	const FRootInstanceHandle Root = Template.GetRootInstanceHandle();

	// Evaluate with the cache out of date, stopping once finalization has queued the rebuild's update and before
	// anything runs it.
	Fixture.MixerTrack->InvalidateAccumulatedOffsetCache();
	const FFrameRate Rate = Fixture.TopLevelSequence->GetMovieScene()->GetTickResolution();
	Runner->QueueUpdate(FMovieSceneContext(FMovieSceneEvaluationRange(FFrameTime(FFrameNumber(Fixture.RootTickInsideInner)), Rate), EMovieScenePlayerStatus::Playing), Root);
	constexpr ERunnerFlushState ThroughFinalization = ERunnerFlushState::Start | ERunnerFlushState::ConditionalRecompile | ERunnerFlushState::Import
		| ERunnerFlushState::ReimportAfterCompile | ERunnerFlushState::Spawn | ERunnerFlushState::Instantiation | ERunnerFlushState::Evaluation
		| ERunnerFlushState::Finalization;
	Runner->Flush(0.0, ThroughFinalization);
	if (!TestTrue(TEXT("The rebuild's update is still queued"), Runner->HasQueuedUpdates(Root)))
	{
		Runner->Flush();
		Fixture.Teardown();
		return true;
	}

	// Drop it before it runs.
	Runner->DiscardQueuedUpdates(Root);
	Runner->Flush();
	TestTrue(TEXT("The dropped update left the cache out of date"), Fixture.MixerTrack->HasDirtyAccumulatedOffsetCache());

	Fixture.EvaluateAt(Fixture.RootTickInsideInner);
	TestFalse(TEXT("The next evaluation queued the rebuild again and ran it"), Fixture.MixerTrack->HasDirtyAccumulatedOffsetCache());

	Fixture.Teardown();
	return true;
}

/**
 * The rebuild evaluates at the time of the update that queued it. A root can have later updates queued in the same
 * flush, and the runner runs those first, so the rebuild has to wait for the last of them or the flush ends at an
 * earlier time than the caller asked for.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceRebuildKeepsLatestTimeTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.RebuildKeepsLatestQueuedTime",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceRebuildKeepsLatestTimeTest::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FRootMotionSubSequenceFixture Fixture;
	if (!Fixture.SetupInner() || !Fixture.StartPlayer())
	{
		AddError(FString::Printf(TEXT("Setup failed: %s"), *Fixture.FailureReason));
		Fixture.Teardown();
		return true;
	}
	Fixture.RebuildCache();

	FMovieSceneRootEvaluationTemplateInstance& Template = Fixture.Player->GetEvaluationTemplate();
	TSharedPtr<FMovieSceneEntitySystemRunner> Runner = Template.GetRunner();
	const FRootInstanceHandle Root = Template.GetRootInstanceHandle();
	const FFrameRate Rate = Fixture.TopLevelSequence->GetMovieScene()->GetTickResolution();

	// Two updates queued before one flush, with the cache out of date for the first of them.
	const FFrameTime EarlierTime(FFrameNumber(Fixture.RootTickInsideInner - 1));
	const FFrameTime LaterTime(FFrameNumber(Fixture.RootTickInsideInner));
	Fixture.MixerTrack->InvalidateAccumulatedOffsetCache();
	Runner->QueueUpdate(FMovieSceneContext(FMovieSceneEvaluationRange(EarlierTime, Rate), EMovieScenePlayerStatus::Playing), Root);
	Runner->QueueUpdate(FMovieSceneContext(FMovieSceneEvaluationRange(LaterTime, Rate), EMovieScenePlayerStatus::Playing), Root);
	Runner->Flush();

	TestFalse(TEXT("The flush rebuilt the cache"), Fixture.MixerTrack->HasDirtyAccumulatedOffsetCache());

	const FFrameTime EndTime = Template.GetEntitySystemLinker()->GetInstanceRegistry()->GetContext(Root).GetTime();
	TestEqual(TEXT("The flush ends at the time of the last update queued"), EndTime.GetFrame().Value, LaterTime.GetFrame().Value);

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceBoneMatchTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.BoneMatch",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceBoneMatchTest::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// Bone matching bakes at section times through the same entry points, so it was wrong in a
	// sub-sequence for the same reason. It takes a plain instance handle rather than a sequencer,
	// so it can be driven directly.
	auto ComputeMatch = [](FRootMotionSubSequenceFixture& Fixture, FMovieSceneBoneMatchData& OutMatch) -> bool
	{
		// Row 1 so the first section sits underneath it, overlapping so there is a pose there to
		// match against at the target's start.
		UMovieSceneSkeletalAnimationSection* Target =
			Fixture.AddFollowingSection(EMovieSceneRootMotionTransformMode::BoneMatch, 1, true);
		if (!Target)
		{
			return false;
		}

		const FReferenceSkeleton& RefSkeleton =
			Fixture.Actor->GetSkeletalMeshComponent()->GetSkeletalMeshAsset()->GetSkeleton()->GetReferenceSkeleton();
		if (RefSkeleton.GetNum() == 0)
		{
			return false;
		}

		FMovieSceneBoneMatchData Settings;
		Settings.BoneName = RefSkeleton.GetBoneName(0);
		Settings.MatchTimeMode = EBoneMatchTimeMode::AtStartOfSelectedSection;
		Settings.bMatchLocationX = true;
		Settings.bMatchLocationY = true;
		Settings.bMatchLocationZ = true;

		AnimMixerBoneMatching::FBoneMatchingContext Context;
		Context.Linker = Fixture.Player->GetEvaluationTemplate().GetEntitySystemLinker();
		Context.SequenceRef = Fixture.GetMixerSequenceRef();
		Context.MixerTrack = Fixture.MixerTrack;
		Context.CurrentTime = FFrameTime(FFrameNumber(Fixture.TicksPerLoop));

		OutMatch = AnimMixerBoneMatching::ComputeBoneMatch(Target, Settings, Context);
		return true;
	};

	FMovieSceneBoneMatchData RootMatch;
	{
		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner() || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("BoneMatch root: setup failed: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.RebuildCache();
		if (!ComputeMatch(Fixture, RootMatch))
		{
			AddError(TEXT("BoneMatch root: the target section could not be built."));
			return true;
		}
		Fixture.Teardown();
	}

	FMovieSceneBoneMatchData SubMatch;
	{
		FSubSequenceLayout Layout;
		Layout.StartTick = 24000 * 2;

		FRootMotionSubSequenceFixture Fixture;
		if (!Fixture.SetupInner() || !Fixture.Nest(Layout) || !Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("BoneMatch sub: setup failed: %s"), *Fixture.FailureReason));
			return true;
		}
		Fixture.RebuildCache();
		if (!ComputeMatch(Fixture, SubMatch))
		{
			AddError(TEXT("BoneMatch sub: the target section could not be built."));
			return true;
		}
		Fixture.Teardown();
	}

	// A match that failed to resolve would compare equal as two identities, so require the baseline
	// to have produced a usable one.
	if (!TestTrue(TEXT("BoneMatch: the baseline produced a valid match"), RootMatch.bIsValid))
	{
		return true;
	}
	TestTrue(TEXT("BoneMatch: the sub-sequence produced a valid match"), SubMatch.bIsValid);

	TestTrue(
		FString::Printf(
			TEXT("BoneMatch: match transform matches the baseline (root %s, sub %s)"),
			*RootMatch.MatchTransform.GetTranslation().ToString(),
			*SubMatch.MatchTransform.GetTranslation().ToString()),
		SubMatch.MatchTransform.GetTranslation().Equals(RootMatch.MatchTransform.GetTranslation(), 0.05));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceBoneMatchRotationReferenceTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.BoneMatchRotationReference",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceBoneMatchRotationReferenceTest::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// The target's matched bone points 40 degrees away from where the underlying pose's does while
	// both roots face the same way, like a foot that is turned out differently in two clips. Matching
	// yaw on the bone turns the section by that difference; matching yaw on the root motion keeps the
	// underlying heading. Either way the bone's location still lands on the underlying bone.
	constexpr double BoneYawDegrees = 40.0;
	constexpr double YawToleranceDegrees = 0.5;
	constexpr double LocationTolerance = 0.05;

	FRootMotionSubSequenceFixture Fixture;
	if (!Fixture.SetupInner() || !Fixture.StartPlayer())
	{
		AddError(FString::Printf(TEXT("Setup failed: %s"), *Fixture.FailureReason));
		return true;
	}
	Fixture.RebuildCache();

	const FReferenceSkeleton& RefSkeleton =
		Fixture.Actor->GetSkeletalMeshComponent()->GetSkeletalMeshAsset()->GetSkeleton()->GetReferenceSkeleton();
	if (RefSkeleton.GetNum() < 2)
	{
		AddError(TEXT("The test mesh needs a bone below the root."));
		return true;
	}

	UMovieSceneSkeletalAnimationSection* Target = Fixture.AddFollowingSection(
		EMovieSceneRootMotionTransformMode::BoneMatch, 1, true,
		FQuat(FVector::UpVector, FMath::DegreesToRadians(BoneYawDegrees)));
	if (!Target)
	{
		AddError(TEXT("The target section could not be built."));
		return true;
	}

	AnimMixerBoneMatching::FBoneMatchingContext Context;
	Context.Linker = Fixture.Player->GetEvaluationTemplate().GetEntitySystemLinker();
	Context.SequenceRef = Fixture.GetMixerSequenceRef();
	Context.MixerTrack = Fixture.MixerTrack;

	auto ComputeMatch = [&](EBoneMatchRotationReference RotationReference, AnimMixerBoneMatching::FBoneMatchDiagnostics& OutDiagnostics)
	{
		FMovieSceneBoneMatchData Settings;
		Settings.BoneName = RefSkeleton.GetBoneName(1);
		Settings.MatchTimeMode = EBoneMatchTimeMode::AtStartOfSelectedSection;
		Settings.bMatchLocationX = true;
		Settings.bMatchLocationY = true;
		Settings.bMatchRotationZ = true;
		Settings.RotationReference = RotationReference;
		return AnimMixerBoneMatching::ComputeBoneMatch(Target, Settings, Context, &OutDiagnostics);
	};

	auto TestBoneLocationMatched = [&](const TCHAR* What, const FMovieSceneBoneMatchData& Match, const AnimMixerBoneMatching::FBoneMatchDiagnostics& Diagnostics)
	{
		// At runtime the section's root becomes raw root * MatchTransform.
		const FTransform MatchedBone = Diagnostics.SectionBoneRelativeToRoot * (Diagnostics.SectionRootCS * Match.MatchTransform);
		const FVector Delta = MatchedBone.GetTranslation() - Diagnostics.UnderlyingBoneCS.GetTranslation();
		TestTrue(
			FString::Printf(TEXT("%s: the matched bone lands on the underlying bone in X and Y (off by %s)"), What, *Delta.ToString()),
			FMath::Abs(Delta.X) <= LocationTolerance && FMath::Abs(Delta.Y) <= LocationTolerance);
	};

	AnimMixerBoneMatching::FBoneMatchDiagnostics BoneDiagnostics;
	const FMovieSceneBoneMatchData BoneMatch = ComputeMatch(EBoneMatchRotationReference::MatchedBone, BoneDiagnostics);
	AnimMixerBoneMatching::FBoneMatchDiagnostics RootDiagnostics;
	const FMovieSceneBoneMatchData RootMatch = ComputeMatch(EBoneMatchRotationReference::RootMotion, RootDiagnostics);

	if (!TestTrue(TEXT("Both matches are valid"), BoneMatch.bIsValid && RootMatch.bIsValid))
	{
		Fixture.Teardown();
		return true;
	}

	TestNearlyEqual(TEXT("Matched Bone turns the section by the bone's heading difference"),
		BoneMatch.MatchTransform.Rotator().Yaw, -BoneYawDegrees, YawToleranceDegrees);
	TestNearlyEqual(TEXT("Root Motion keeps the underlying heading"),
		RootMatch.MatchTransform.Rotator().Yaw, 0.0, YawToleranceDegrees);
	TestBoneLocationMatched(TEXT("Matched Bone"), BoneMatch, BoneDiagnostics);
	TestBoneLocationMatched(TEXT("Root Motion"), RootMatch, RootDiagnostics);

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceSingleBakeSessionTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.SingleBakeSession",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceSingleBakeSessionTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::AnimMixerBakeEvaluation;

	// The fixture's section loops three times in accumulated mode, so a rebuild takes several samples.
	FRootMotionSubSequenceFixture Fixture;
	if (!Fixture.SetupInner() || !Fixture.StartPlayer())
	{
		AddError(FString::Printf(TEXT("Setup failed: %s"), *Fixture.FailureReason));
		return true;
	}
	Fixture.RebuildCache();

	Fixture.MixerTrack->InvalidateAccumulatedOffsetCache();
	const int32 CounterBeforeRebuild = GetBakeScopeCounterForTesting();
	Fixture.EvaluateAt(Fixture.RootTickInsideInner);
	const int32 CounterAfterRebuild = GetBakeScopeCounterForTesting();

	TestEqual(
		TEXT("Rebuilding the accumulated offset cache opens exactly one bake session"),
		CounterAfterRebuild - CounterBeforeRebuild, 1);

	const TArray<FRootMotionAccumulatedOffset>& Cache = Fixture.RootMotionSection->AccumulatedOffsetCache;
	// A seed entry at the section start, then one per loop boundary.
	TestTrue(TEXT("The rebuilt cache has the section start and every loop boundary"), Cache.Num() >= FRootMotionSubSequenceFixture::NumLoops);

	UMovieSceneRootMotionSettingsDecoration* Settings =
		Fixture.AnimSection->FindDecoration<UMovieSceneRootMotionSettingsDecoration>();
	if (TestNotNull(TEXT("The animation section has root motion settings"), Settings))
	{
		TestTrue(TEXT("The initial root transform was baked"), Settings->bInitialRootTransformValid);
		TestFalse(
			TEXT("The initial root transform is not left at identity"),
			Settings->InitialRootTransform.Equals(FTransform::Identity));
		TestFalse(
			TEXT("The loop-start root transform is not left at identity"),
			Settings->LoopStartRootTransform.Equals(FTransform::Identity));
	}

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootOffsetDragFollowsWorldDragTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.RootOffsetDragFollowsWorldDrag",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootOffsetDragFollowsWorldDragTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::AnimMixerBakeEvaluation;

	// The root control gizmo and the trail keys map a world drag through the evaluation at the keyed frame.
	// Where root motion has turned the root, keying that drag must move the root, where the edit mode draws
	// it, by the drag itself.
	struct FCase
	{
		const TCHAR* Name;
		EMovieSceneRootMotionDestination Destination;
		EMovieSceneRootMotionSpace Space;
		bool bKeyActorTurn = false;
		bool bCharacterMesh = false;
		EMovieSceneRootMotionTransformMode Mode = EMovieSceneRootMotionTransformMode::Offset;
		// The actor rides a moved, turned and scaled parent, which root motion is relative to.
		bool bAttached = false;
	};
	const FCase Cases[] = {
		{ TEXT("Actor destination"), EMovieSceneRootMotionDestination::Actor, EMovieSceneRootMotionSpace::AnimationSpace },
		{ TEXT("Root bone destination"), EMovieSceneRootMotionDestination::RootBone, EMovieSceneRootMotionSpace::AnimationSpace },
		{ TEXT("World space"), EMovieSceneRootMotionDestination::Actor, EMovieSceneRootMotionSpace::WorldSpace },
		{ TEXT("Keyed actor turn"), EMovieSceneRootMotionDestination::Actor, EMovieSceneRootMotionSpace::AnimationSpace, true },
		{ TEXT("Character, actor destination"), EMovieSceneRootMotionDestination::Actor, EMovieSceneRootMotionSpace::AnimationSpace, false, true },
		{ TEXT("Character, root bone destination"), EMovieSceneRootMotionDestination::RootBone, EMovieSceneRootMotionSpace::AnimationSpace, false, true },
		{ TEXT("Character, root bone destination in world space"), EMovieSceneRootMotionDestination::RootBone, EMovieSceneRootMotionSpace::WorldSpace, false, true },
		{ TEXT("Override mode"), EMovieSceneRootMotionDestination::Actor, EMovieSceneRootMotionSpace::AnimationSpace, false, false, EMovieSceneRootMotionTransformMode::Override },
		{ TEXT("Override mode, character, root bone destination"), EMovieSceneRootMotionDestination::RootBone, EMovieSceneRootMotionSpace::AnimationSpace, false, true, EMovieSceneRootMotionTransformMode::Override },
		{ TEXT("Attached, actor destination"), EMovieSceneRootMotionDestination::Actor, EMovieSceneRootMotionSpace::AnimationSpace, false, false, EMovieSceneRootMotionTransformMode::Offset, true },
		{ TEXT("Attached, character, root bone destination"), EMovieSceneRootMotionDestination::RootBone, EMovieSceneRootMotionSpace::AnimationSpace, false, true, EMovieSceneRootMotionTransformMode::Offset, true },
	};
	const FVector WorldDrag(100.0, -40.0, 25.0);

	// Turned and scaled like a character's mesh under its capsule, so the root bone renders through a transform
	// the actor does not have.
	const FTransform CharacterMeshTransform(FRotator(0.0, -90.0, 0.0), FVector(0.0, 0.0, -90.0), FVector(1.5));
	const FTransform ParentTransform(FRotator(0.0, 35.0, 0.0), FVector(250.0, -120.0, 40.0), FVector(1.25));

	for (const FCase& Case : Cases)
	{
		FRootMotionSubSequenceFixture Fixture;
		Fixture.RootTurnDegrees = 90.0f;
		Fixture.MeshRelativeTransform = Case.bCharacterMesh ? CharacterMeshTransform : FTransform::Identity;
		if (!Fixture.SetupInner())
		{
			AddError(FString::Printf(TEXT("%s: setup failed: %s"), Case.Name, *Fixture.FailureReason));
			continue;
		}
		if (Case.bAttached)
		{
			Fixture.AttachToParent(ParentTransform);
		}
		Fixture.RootMotionSection->GetChannelProxy().GetChannels<FMovieSceneByteChannel>()[0]->SetDefault(static_cast<uint8>(Case.Destination));
		UMovieSceneRootMotionSettingsDecoration* Settings = Fixture.AnimSection->FindDecoration<UMovieSceneRootMotionSettingsDecoration>();
		Settings->RootMotionSpace.SetDefault(static_cast<uint8>(Case.Space));
		Settings->TransformMode.SetDefault(static_cast<uint8>(Case.Mode));
		if (Case.bKeyActorTurn)
		{
			// The actor's keyed transform is what the offset converts through, so its turn makes the mapping
			// differ from frame to frame.
			UMovieScene3DTransformTrack* TransformTrack = Fixture.InnerMovieScene->AddTrack<UMovieScene3DTransformTrack>(Fixture.MixerTrack->FindObjectBindingGuid());
			UMovieScene3DTransformSection* TransformSection = Cast<UMovieScene3DTransformSection>(TransformTrack->CreateNewSection());
			TransformSection->SetRange(TRange<FFrameNumber>::All());
			TransformTrack->AddSection(*TransformSection);
			FMovieSceneDoubleChannel* Yaw = TransformSection->GetChannelProxy().GetChannel<FMovieSceneDoubleChannel>(5);
			Yaw->AddLinearKey(FFrameNumber(0), 0.0);
			Yaw->AddLinearKey(FFrameNumber(Fixture.TicksPerLoop * 2), 90.0);
		}
		if (!Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("%s: %s"), Case.Name, *Fixture.FailureReason));
			continue;
		}
		Fixture.RebuildCache();

		UMovieSceneEntitySystemLinker* Linker = Fixture.Player->GetEvaluationTemplate().GetEntitySystemLinker();
		FBakeFilter SoloFilter;
		SoloFilter.IncludeOnlySections.Add(FObjectKey(Fixture.AnimSection));
		auto Evaluate = [&Fixture, Linker, &SoloFilter](FFrameNumber Frame)
		{
			return EvaluateAtTime(Linker, Fixture.GetMixerSequenceRef(), Fixture.MixerTrack, FFrameTime(Frame), SoloFilter);
		};

		// In the second loop, where the accumulated root carries the first loop's turn, so the offset maps
		// differently from the playhead at the start.
		const FFrameNumber Frame(Fixture.TicksPerLoop + Fixture.TicksPerLoop * 6 / 10);
		const FBakeResult AtStart = Evaluate(FFrameNumber(0));
		const FBakeResult Before = Evaluate(Frame);
		if (!TestTrue(FString::Printf(TEXT("%s: the section evaluates"), Case.Name), AtStart.IsValid() && Before.IsValid()))
		{
			Fixture.Teardown();
			continue;
		}
		// Override replaces the root outright, so it has no loop anchor to carry the turn.
		if (Case.Mode != EMovieSceneRootMotionTransformMode::Override)
		{
			const double AnchorTurnDegrees = FMath::RadiansToDegrees(
				AtStart.AnimSpaceAccumulatedTransform.GetRotation().AngularDistance(Before.AnimSpaceAccumulatedTransform.GetRotation()));
			TestTrue(FString::Printf(TEXT("%s: the second loop's anchor carries the first loop's turn (%.1f degrees)"), Case.Name, AnchorTurnDegrees),
				AnchorTurnDegrees > 30.0);
		}

		// Where the root renders: a component-space root on the root bone through the mesh, and anything else as the
		// actor's root, under whatever the actor is attached to.
		USkeletalMeshComponent* MeshComponent = Fixture.Actor->GetSkeletalMeshComponent();
		UMovieSceneAnimMixerSystem* MixerSystem = Linker->FindSystem<UMovieSceneAnimMixerSystem>();
		TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotionData = MixerSystem ? MixerSystem->FindRootMotion(FObjectKey(MeshComponent)) : nullptr;
		const FTransform ActorParentToWorld = Fixture.GetActorParentToWorld();
		auto DrawnRoot = [&RootMotionData, MeshComponent, ActorParentToWorld](const FBakeResult& Result)
		{
			return RootMotionData && RootMotionData->bComponentSpaceRoot
				? RootMotionData->ConvertWorldSpaceRootToComponentSpace(Result.RootMotionTransform) * MeshComponent->GetComponentTransform()
				: Result.RootMotionTransform * ActorParentToWorld;
		};
		if (Case.Destination == EMovieSceneRootMotionDestination::RootBone
			&& !TestTrue(FString::Printf(TEXT("%s: the root motion data is a component-space root"), Case.Name), RootMotionData && RootMotionData->bComponentSpaceRoot))
		{
			Fixture.Teardown();
			continue;
		}

		// A trail key is dragged with the playhead elsewhere, so it evaluates the key's own frame.
		if (Case.bKeyActorTurn)
		{
			if (TSharedPtr<ISequencer> Sequencer = Fixture.CreateSequencer(false))
			{
				const UE::Sequencer::FOffsetDragFrame AtKeyFrame = UAnimationMixerTrackEditMode::EvaluateDragFrame(Sequencer, Fixture.AnimSection, Frame);
				TestTrue(TEXT("Trail key: the drag maps through the key's frame, not the playhead's"),
					AtKeyFrame.AnimRootToWorld.Equals(Before.AnimRootToWorld, 1.e-3) && !AtKeyFrame.AnimRootToWorld.Equals(AtStart.AnimRootToWorld, 1.e-3));
				Sequencer->Close();
			}
			else
			{
				AddError(TEXT("Trail key: no Sequencer could be opened on the fixture."));
			}
		}

		// Drag once inside the first loop and once in the second, where the loop anchor carries the first loop's turn.
		for (const FFrameNumber DragFrame : { FFrameNumber(Fixture.TicksPerLoop * 6 / 10), Frame })
		{
			const FBakeResult BeforeDrag = Evaluate(DragFrame);
			UE::Sequencer::FOffsetDragState Drag;
			Drag.SnapshotFromDecoration(Settings, FFrameTime(DragFrame));
			const UE::Sequencer::FOffsetDragFrame DragFrameEvaluation{ BeforeDrag.AnimSpaceAccumulatedTransform, BeforeDrag.AnimRootToWorld };
			Drag.AccumulateWorldDelta(WorldDrag, FRotator::ZeroRotator, UE::Sequencer::FOffsetDragState::ComputeOffsetToWorld(
				Fixture.AnimSection, Settings, DragFrame, Drag.GetCurrentLocationOffset(), false, DragFrameEvaluation));
			UAnimationMixerTrackEditMode::KeyOffsetChannels(Settings, Drag.GetCurrentLocationOffset(), Drag.GetCurrentRotationOffset(), DragFrame, false);
			Fixture.AnimSection->MarkAsChanged();
			Fixture.RebuildCache();

			const FBakeResult AfterDrag = Evaluate(DragFrame);
			const FVector Moved = DrawnRoot(AfterDrag).GetTranslation() - DrawnRoot(BeforeDrag).GetTranslation();
			TestTrue(FString::Printf(TEXT("%s, loop %d: the root moved by the world drag %s (moved %s)"),
				Case.Name, DragFrame.Value / Fixture.TicksPerLoop + 1, *WorldDrag.ToString(), *Moved.ToString()),
				Moved.Equals(WorldDrag, 0.5));
			TestTrue(FString::Printf(TEXT("%s, loop %d: the bake's rendered root is where the root renders (%s, renders at %s)"),
				Case.Name, DragFrame.Value / Fixture.TicksPerLoop + 1, *AfterDrag.RenderedRootTransform.GetTranslation().ToString(),
				*DrawnRoot(AfterDrag).GetTranslation().ToString()),
				AfterDrag.RenderedRootTransform.GetTranslation().Equals(DrawnRoot(AfterDrag).GetTranslation(), 0.5));
		}

		Fixture.Teardown();
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootOffsetDragKeyedSecondLoopTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.RootOffsetDragKeyedSecondLoop",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootOffsetDragKeyedSecondLoopTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::AnimMixerBakeEvaluation;

	// A drag in a later loop edits a key there. The offset reaches the root through that loop's anchor and through
	// each earlier one, which is built from the offset just before its boundary, so how much the edit moves the root
	// depends on how much it changes the curve at every boundary before the key as well as at the key.
	enum class EKeyLayout
	{
		// Keys at the last boundary before the drag and at the dragged frame: the edit leaves every boundary unchanged.
		HeldAtBoundary,
		// Keys at the section start and the dragged frame: the edit changes each boundary part of the way.
		SpanningBoundary,
		// X spans from the section start, Y from just before the last boundary, Z is not keyed.
		MixedAxes,
		// Keys at the section start and end only: the drag adds a key, which re-tangents the curve around it.
		InsertsKey,
	};
	struct FCase
	{
		const TCHAR* Name;
		EMovieSceneRootMotionDestination Destination;
		EMovieSceneRootMotionSpace Space;
		EKeyLayout Layout;
		ERichCurveInterpMode Interp;
		// Loops before the dragged frame, so 2 crosses two boundaries.
		int32 DragLoop = 1;
		// A mesh tilted and scaled unevenly under its root, so its rotation does not commute with the root's turn.
		bool bTiltedMesh = false;
		// A constant offset rotation, so the loop anchors are conjugated by it.
		double OffsetYaw = 0.0;
		// The actor rides a moved, turned and scaled parent, which root motion is relative to.
		bool bAttached = false;
	};
	const FCase Cases[] = {
		{ TEXT("Root bone, held at boundary, linear"), EMovieSceneRootMotionDestination::RootBone, EMovieSceneRootMotionSpace::AnimationSpace, EKeyLayout::HeldAtBoundary, RCIM_Linear },
		{ TEXT("Root bone, spanning boundary, linear"), EMovieSceneRootMotionDestination::RootBone, EMovieSceneRootMotionSpace::AnimationSpace, EKeyLayout::SpanningBoundary, RCIM_Linear },
		{ TEXT("Root bone, spanning boundary, cubic"), EMovieSceneRootMotionDestination::RootBone, EMovieSceneRootMotionSpace::AnimationSpace, EKeyLayout::SpanningBoundary, RCIM_Cubic },
		{ TEXT("Root bone in world space, held at boundary, linear"), EMovieSceneRootMotionDestination::RootBone, EMovieSceneRootMotionSpace::WorldSpace, EKeyLayout::HeldAtBoundary, RCIM_Linear },
		{ TEXT("Root bone in world space, spanning boundary, cubic"), EMovieSceneRootMotionDestination::RootBone, EMovieSceneRootMotionSpace::WorldSpace, EKeyLayout::SpanningBoundary, RCIM_Cubic },
		{ TEXT("Actor, held at boundary, linear"), EMovieSceneRootMotionDestination::Actor, EMovieSceneRootMotionSpace::AnimationSpace, EKeyLayout::HeldAtBoundary, RCIM_Linear },
		{ TEXT("Actor, spanning boundary, cubic"), EMovieSceneRootMotionDestination::Actor, EMovieSceneRootMotionSpace::AnimationSpace, EKeyLayout::SpanningBoundary, RCIM_Cubic },
		{ TEXT("Root bone, mixed axes, third loop"), EMovieSceneRootMotionDestination::RootBone, EMovieSceneRootMotionSpace::AnimationSpace, EKeyLayout::MixedAxes, RCIM_Cubic, 2 },
		{ TEXT("Actor, spanning boundaries, third loop, offset rotation"), EMovieSceneRootMotionDestination::Actor, EMovieSceneRootMotionSpace::AnimationSpace, EKeyLayout::SpanningBoundary, RCIM_Cubic, 2, false, 30.0 },
		{ TEXT("Root bone, tilted mesh, spanning boundaries, third loop, offset rotation"), EMovieSceneRootMotionDestination::RootBone, EMovieSceneRootMotionSpace::AnimationSpace, EKeyLayout::SpanningBoundary, RCIM_Linear, 2, true, -45.0 },
		{ TEXT("Root bone in world space, tilted mesh, mixed axes"), EMovieSceneRootMotionDestination::RootBone, EMovieSceneRootMotionSpace::WorldSpace, EKeyLayout::MixedAxes, RCIM_Linear, 1, true },
		{ TEXT("Actor, tilted mesh, inserts key"), EMovieSceneRootMotionDestination::Actor, EMovieSceneRootMotionSpace::AnimationSpace, EKeyLayout::InsertsKey, RCIM_Cubic, 1, true, 20.0 },
		{ TEXT("Root bone, inserts key, third loop"), EMovieSceneRootMotionDestination::RootBone, EMovieSceneRootMotionSpace::AnimationSpace, EKeyLayout::InsertsKey, RCIM_Cubic, 2 },
		{ TEXT("Component, spanning boundary, cubic"), EMovieSceneRootMotionDestination::Component, EMovieSceneRootMotionSpace::AnimationSpace, EKeyLayout::SpanningBoundary, RCIM_Cubic },
		{ TEXT("Component, attached, spanning boundary, cubic"), EMovieSceneRootMotionDestination::Component, EMovieSceneRootMotionSpace::AnimationSpace, EKeyLayout::SpanningBoundary, RCIM_Cubic, 1, false, 0.0, true },
		{ TEXT("Actor, attached, inserts key"), EMovieSceneRootMotionDestination::Actor, EMovieSceneRootMotionSpace::AnimationSpace, EKeyLayout::InsertsKey, RCIM_Cubic, 1, false, 0.0, true },
	};
	const FVector WorldDrag(100.0, -40.0, 25.0);
	const FTransform CharacterMeshTransform(FRotator(0.0, -90.0, 0.0), FVector(0.0, 0.0, -90.0), FVector(1.5));
	const FTransform TiltedMeshTransform(FRotator(20.0, -90.0, 15.0), FVector(10.0, 0.0, -90.0), FVector(1.5, 1.2, 0.8));
	const FTransform ParentTransform(FRotator(0.0, 35.0, 0.0), FVector(250.0, -120.0, 40.0), FVector(1.25));

	for (const FCase& Case : Cases)
	{
		FRootMotionSubSequenceFixture Fixture;
		Fixture.RootTurnDegrees = 90.0f;
		Fixture.MeshRelativeTransform = Case.bTiltedMesh ? TiltedMeshTransform : CharacterMeshTransform;
		if (!Fixture.SetupInner())
		{
			AddError(FString::Printf(TEXT("%s: setup failed: %s"), Case.Name, *Fixture.FailureReason));
			continue;
		}
		if (Case.bAttached)
		{
			Fixture.AttachToParent(ParentTransform);
		}
		Fixture.RootMotionSection->GetChannelProxy().GetChannels<FMovieSceneByteChannel>()[0]->SetDefault(static_cast<uint8>(Case.Destination));
		UMovieSceneRootMotionSettingsDecoration* Settings = Fixture.AnimSection->FindDecoration<UMovieSceneRootMotionSettingsDecoration>();
		Settings->RootMotionSpace.SetDefault(static_cast<uint8>(Case.Space));
		Settings->TransformMode.SetDefault(static_cast<uint8>(EMovieSceneRootMotionTransformMode::Offset));

		Settings->Rotation[2].SetDefault(Case.OffsetYaw);

		const FFrameNumber DragFrame(Fixture.TicksPerLoop * Case.DragLoop + Fixture.TicksPerLoop / 2);
		const FFrameNumber LastBoundary(Fixture.TicksPerLoop * Case.DragLoop);
		const FFrameNumber SectionLast(Fixture.TicksPerLoop * FRootMotionSubSequenceFixture::NumLoops - 1);
		auto AddKey = [&Case](FMovieSceneDoubleChannel& Channel, FFrameNumber Time, double Value)
		{
			if (Case.Interp == RCIM_Linear)
			{
				Channel.AddLinearKey(Time, Value);
			}
			else
			{
				Channel.AddCubicKey(Time, Value, RCTM_Auto);
			}
		};
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			FMovieSceneDoubleChannel& Channel = Settings->Location[Axis];
			if (Case.Layout == EKeyLayout::MixedAxes)
			{
				if (Axis < 2)
				{
					AddKey(Channel, Axis == 0 ? FFrameNumber(0) : LastBoundary - Fixture.TicksPerLoop / 4, 10.0 * Axis);
					AddKey(Channel, DragFrame, -5.0 * Axis);
				}
				continue;
			}

			switch (Case.Layout)
			{
			case EKeyLayout::HeldAtBoundary:
				AddKey(Channel, LastBoundary, 10.0 * Axis);
				AddKey(Channel, DragFrame, -5.0 * Axis);
				break;
			case EKeyLayout::InsertsKey:
				AddKey(Channel, FFrameNumber(0), 10.0 * Axis);
				AddKey(Channel, SectionLast, 30.0 - 10.0 * Axis);
				break;
			default:
				AddKey(Channel, FFrameNumber(0), 10.0 * Axis);
				AddKey(Channel, DragFrame, -5.0 * Axis);
				break;
			}
		}
		const bool bShouldAutoKey = Case.Layout == EKeyLayout::InsertsKey;

		if (!Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("%s: %s"), Case.Name, *Fixture.FailureReason));
			continue;
		}
		Fixture.RebuildCache();

		UMovieSceneEntitySystemLinker* Linker = Fixture.Player->GetEvaluationTemplate().GetEntitySystemLinker();
		FBakeFilter SoloFilter;
		SoloFilter.IncludeOnlySections.Add(FObjectKey(Fixture.AnimSection));
		auto Evaluate = [&Fixture, Linker, &SoloFilter](FFrameNumber Frame)
		{
			return EvaluateAtTime(Linker, Fixture.GetMixerSequenceRef(), Fixture.MixerTrack, FFrameTime(Frame), SoloFilter);
		};

		// Where the root renders, following the store: for the root bone destination it renders through the mesh; for
		// the component destination the mesh is placed at the root under its parent and the root bone is reset.
		USkeletalMeshComponent* MeshComponent = Fixture.Actor->GetSkeletalMeshComponent();
		UMovieSceneAnimMixerSystem* MixerSystem = Linker->FindSystem<UMovieSceneAnimMixerSystem>();
		TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotionData = MixerSystem ? MixerSystem->FindRootMotion(FObjectKey(MeshComponent)) : nullptr;
		const FTransform MeshRelative = Fixture.MeshRelativeTransform;
		const FTransform MeshParent = MeshComponent->GetAttachParent() ? MeshComponent->GetAttachParent()->GetComponentTransform() : FTransform::Identity;
		const FTransform ActorParentToWorld = Fixture.GetActorParentToWorld();
		auto DrawnRoot = [&RootMotionData, &Case, MeshRelative, MeshParent, ActorParentToWorld](const FBakeResult& Result)
		{
			if (!RootMotionData || !RootMotionData->bComponentSpaceRoot)
			{
				return Result.RootMotionTransform * ActorParentToWorld;
			}
			const FTransform ComponentSpaceRoot = RootMotionData->ConvertWorldSpaceRootToComponentSpace(Result.RootMotionTransform);
			if (Case.Destination == EMovieSceneRootMotionDestination::Component)
			{
				return FTransform(ComponentSpaceRoot.GetRotation(), ComponentSpaceRoot.GetTranslation(), MeshRelative.GetScale3D()) * MeshParent;
			}
			return ComponentSpaceRoot * (MeshRelative * MeshParent);
		};

		const FBakeResult AtStart = Evaluate(FFrameNumber(0));
		const FBakeResult BeforeDrag = Evaluate(DragFrame);
		if (!TestTrue(FString::Printf(TEXT("%s: the section evaluates"), Case.Name), AtStart.IsValid() && BeforeDrag.IsValid()))
		{
			Fixture.Teardown();
			continue;
		}
		const double AnchorTurnDegrees = FMath::RadiansToDegrees(
			AtStart.AnimSpaceAccumulatedTransform.GetRotation().AngularDistance(BeforeDrag.AnimSpaceAccumulatedTransform.GetRotation()));
		TestTrue(FString::Printf(TEXT("%s: the second loop's anchor carries the first loop's turn (%.1f degrees)"), Case.Name, AnchorTurnDegrees),
			AnchorTurnDegrees > 30.0);

		UE::Sequencer::FOffsetDragState Drag;
		Drag.SnapshotFromDecoration(Settings, FFrameTime(DragFrame));
		const UE::Sequencer::FOffsetDragFrame DragFrameEvaluation{ BeforeDrag.AnimSpaceAccumulatedTransform, BeforeDrag.AnimRootToWorld };
		const UE::Sequencer::FOffsetDragMapping Mapping = UE::Sequencer::FOffsetDragState::ComputeOffsetToWorld(
			Fixture.AnimSection, Settings, DragFrame, Drag.GetCurrentLocationOffset(), bShouldAutoKey, DragFrameEvaluation);
		Drag.AccumulateWorldDelta(WorldDrag, FRotator::ZeroRotator, Mapping);
		UAnimationMixerTrackEditMode::KeyOffsetChannels(Settings, Drag.GetCurrentLocationOffset(), Drag.GetCurrentRotationOffset(), DragFrame, bShouldAutoKey);
		Fixture.AnimSection->MarkAsChanged();
		Fixture.RebuildCache();

		const FBakeResult AfterDrag = Evaluate(DragFrame);
		if (bShouldAutoKey)
		{
			TestTrue(FString::Printf(TEXT("%s: the drag added a key"), Case.Name),
				Settings->Location[0].GetData().FindKey(DragFrame) != INDEX_NONE);
		}
		const FVector Moved = DrawnRoot(AfterDrag).GetTranslation() - DrawnRoot(BeforeDrag).GetTranslation();
		TestTrue(FString::Printf(TEXT("%s: the root moved by the world drag %s (moved %s)"), Case.Name, *WorldDrag.ToString(), *Moved.ToString()),
			Moved.Equals(WorldDrag, 0.5));

		// The trail draws the rendered root, so a key sits where the character is at that frame.
		TestTrue(FString::Printf(TEXT("%s: the bake's rendered root is where the edit mode draws the root"), Case.Name),
			AfterDrag.RenderedRootTransform.GetTranslation().Equals(DrawnRoot(AfterDrag).GetTranslation(), 0.5));

		Fixture.Teardown();
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootOffsetDragStepsTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.RootOffsetDragSteps",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootOffsetDragStepsTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::AnimMixerBakeEvaluation;

	// The gizmo drags in small steps (ApplyOffsetDragStep). Each maps through the section evaluated at the keyed frame
	// after the previous step keyed and invalidated the anchor cache, which Sequencer rebuilds when it next evaluates,
	// or not before the next step when deltas arrive faster than it evaluates. The root must stay on the drag after
	// every step, and moving the root must leave the rotation channels alone. When the drag ends (SettleOffsetKeys),
	// the keys it edited must have the tangents their channels give them, with the root where the drag left it.
	const FVector StepDrag(10.0, -4.0, 2.5);
	const FRotator StepTurn(0.0, 6.0, 0.0);
	constexpr int32 NumSteps = 10;

	struct FRunResult
	{
		bool bValid = false;
		FVector DroppedOffset = FVector::ZeroVector;
		FVector DroppedRoot = FVector::ZeroVector;
	};

	// Drags the root by Move per step at a frame between keys, so the first step adds a key there. When bTurn, each step
	// also turns the offset, in the same call, or with bSplitTurns in a call of its own followed by an anchor rebuild,
	// so each move can be measured from where the turn left the root. With bOffsetXYOnly, Move is instead the change in
	// offset X and Y, turned into the root drag that makes, so the drag leaves offset Z unchanged.
	auto RunDrag = [this, &StepTurn](const TCHAR* Name, FVector Move, bool bEvaluateBetweenSteps, bool bTurn, bool bSplitTurns, bool bOffsetXYOnly = false)
	{
		FRunResult RunResult;
		FRootMotionSubSequenceFixture Fixture;
		Fixture.RootTurnDegrees = 90.0f;
		if (!Fixture.SetupInner())
		{
			AddError(FString::Printf(TEXT("%s: setup failed: %s"), Name, *Fixture.FailureReason));
			return RunResult;
		}
		UMovieSceneRootMotionSettingsDecoration* Settings = Fixture.AnimSection->FindDecoration<UMovieSceneRootMotionSettingsDecoration>();
		Settings->TransformMode.SetDefault(static_cast<uint8>(EMovieSceneRootMotionTransformMode::Offset));
		// Keyed either side of the dragged frame, as on a playhead between keys, location and yaw both, so a key
		// added at the dragged frame re-tangents the curve.
		const FFrameNumber DragFrame(Fixture.TicksPerLoop * 7 / 5);
		const FFrameNumber LaterKey(Fixture.TicksPerLoop * 3 / 2);
		for (FMovieSceneDoubleChannel& Channel : Settings->Location)
		{
			Channel.AddCubicKey(FFrameNumber(0), 0.0, RCTM_Auto);
			Channel.AddCubicKey(LaterKey, 30.0, RCTM_Auto);
			Channel.AutoSetTangents();
		}
		Settings->Rotation[2].AddCubicKey(FFrameNumber(0), 0.0, RCTM_Auto);
		Settings->Rotation[2].AddCubicKey(LaterKey, 20.0, RCTM_Auto);
		Settings->Rotation[2].AutoSetTangents();
		// Roll is keyed too but never turned, so no step should key it.
		Settings->Rotation[0].AddCubicKey(FFrameNumber(0), 0.0, RCTM_Auto);
		Settings->Rotation[0].AddCubicKey(LaterKey, 5.0, RCTM_Auto);
		Settings->Rotation[0].AutoSetTangents();
		if (!Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("%s: %s"), Name, *Fixture.FailureReason));
			return RunResult;
		}
		Fixture.RebuildCache();

		TSharedPtr<ISequencer> Sequencer = Fixture.CreateSequencer(false);
		if (!TestTrue(FString::Printf(TEXT("%s: a Sequencer opens on the fixture"), Name), Sequencer.IsValid()))
		{
			Fixture.Teardown();
			return RunResult;
		}
		Sequencer->SetLocalTime(FFrameTime(DragFrame));

		UMovieSceneEntitySystemLinker* Linker = Fixture.Player->GetEvaluationTemplate().GetEntitySystemLinker();
		FBakeFilter SoloFilter;
		SoloFilter.IncludeOnlySections.Add(FObjectKey(Fixture.AnimSection));
		// Measured with the cache rebuilt, as the next render sees it.
		auto RootAt = [&Fixture, Linker, &SoloFilter](FFrameNumber Frame)
		{
			Fixture.RebuildCache();
			return EvaluateAtTime(Linker, Fixture.GetMixerSequenceRef(), Fixture.MixerTrack, FFrameTime(Frame), SoloFilter).RootMotionTransform.GetTranslation();
		};

		const FVector Start = RootAt(DragFrame);
		UE::Sequencer::FOffsetDragState Drag;
		Drag.SnapshotFromDecoration(Settings, FFrameTime(DragFrame));
		if (bOffsetXYOnly)
		{
			const UE::Sequencer::FOffsetDragMapping Mapping = UE::Sequencer::FOffsetDragState::ComputeOffsetToWorld(Fixture.AnimSection, Settings, DragFrame,
				Drag.GetCurrentLocationOffset(), true, UAnimationMixerTrackEditMode::EvaluateDragFrame(Sequencer, Fixture.AnimSection, DragFrame));
			Move = Mapping.OffsetToWorld.TransformVector(FVector(Move.X, Move.Y, 0.0));
		}
		double WorstError = 0.0;
		for (int32 Step = 1; Step <= NumSteps; ++Step)
		{
			if (bTurn && bSplitTurns)
			{
				UAnimationMixerTrackEditMode::ApplyOffsetDragStep(Sequencer, Fixture.AnimSection, Settings, DragFrame, Drag, FVector::ZeroVector, StepTurn, true);
				const FVector Turned = RootAt(DragFrame);
				UAnimationMixerTrackEditMode::ApplyOffsetDragStep(Sequencer, Fixture.AnimSection, Settings, DragFrame, Drag, Move, FRotator::ZeroRotator, true);
				const FVector Moved = RootAt(DragFrame) - Turned;
				WorstError = FMath::Max(WorstError, (Moved - Move).Size());
				AddInfo(FString::Printf(TEXT("%s, step %d: moved %s after the turn, expected %s"), Name, Step, *Moved.ToString(), *Move.ToString()));
				continue;
			}

			UAnimationMixerTrackEditMode::ApplyOffsetDragStep(Sequencer, Fixture.AnimSection, Settings, DragFrame, Drag,
				Move, bTurn ? StepTurn : FRotator::ZeroRotator, true);
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
			if (bEvaluateBetweenSteps)
			{
				Sequencer->ForceEvaluate();
			}

			if (!bTurn && (bEvaluateBetweenSteps || Step == NumSteps))
			{
				const FVector Moved = RootAt(DragFrame) - Start;
				WorstError = FMath::Max(WorstError, (Moved - Move * Step).Size());
				AddInfo(FString::Printf(TEXT("%s, step %d: moved %s, expected %s"), Name, Step, *Moved.ToString(), *(Move * Step).ToString()));
			}
		}
		if (!bTurn || bSplitTurns)
		{
			TestTrue(FString::Printf(TEXT("%s: the root stays on the drag (worst error %.3f)"), Name, WorstError), WorstError < 0.5);
		}
		auto LeftAlone = [DragFrame](FMovieSceneDoubleChannel& Channel)
		{
			TMovieSceneChannelData<FMovieSceneDoubleValue> Data = Channel.GetData();
			return Data.GetTimes().Num() == 2 && Data.FindKey(DragFrame) == INDEX_NONE;
		};
		if (!bTurn)
		{
			TestTrue(FString::Printf(TEXT("%s: moving the root leaves the rotation keys alone"), Name), LeftAlone(Settings->Rotation[2]));
		}
		TestTrue(FString::Printf(TEXT("%s: a rotation axis the drag does not turn is not keyed"), Name), LeftAlone(Settings->Rotation[0]));
		if (bOffsetXYOnly)
		{
			TestTrue(FString::Printf(TEXT("%s: an axis the drag does not move is not keyed"), Name), LeftAlone(Settings->Location[2]));
		}

		// Whether a channel's curve is what recomputing its auto tangents gives, sampled through the keyed range.
		auto HasOwnTangents = [&Fixture](const FMovieSceneDoubleChannel& Channel)
		{
			FMovieSceneDoubleChannel Retangented = Channel;
			Retangented.AutoSetTangents();
			for (int32 Sixteenth = 1; Sixteenth < 24; ++Sixteenth)
			{
				const FFrameTime Time(FFrameNumber(Fixture.TicksPerLoop * Sixteenth / 16));
				double Value = 0.0;
				double RetangentedValue = 0.0;
				Channel.Evaluate(Time, Value);
				Retangented.Evaluate(Time, RetangentedValue);
				if (!FMath::IsNearlyEqual(Value, RetangentedValue, 1.e-6))
				{
					return false;
				}
			}
			return true;
		};
		TestFalse(FString::Printf(TEXT("%s: until the drag ends, the key it added keeps the tangents it was added with"), Name),
			Move.IsZero() ? HasOwnTangents(Settings->Rotation[2]) : HasOwnTangents(Settings->Location[0]) && HasOwnTangents(Settings->Location[1]));

		RunResult.DroppedRoot = RootAt(DragFrame);
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			Settings->Location[Axis].Evaluate(FFrameTime(DragFrame), RunResult.DroppedOffset[Axis]);
		}

		UAnimationMixerTrackEditMode::SettleOffsetKeys(Sequencer, Fixture.AnimSection, Settings, DragFrame, true);
		const FVector Settled = RootAt(DragFrame);
		TestTrue(FString::Printf(TEXT("%s: ending the drag leaves the root where the drag left it (moved %s)"), Name, *(Settled - RunResult.DroppedRoot).ToString()),
			(Settled - RunResult.DroppedRoot).Size() < 0.01);
		bool bAllOwnTangents = true;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			bAllOwnTangents &= HasOwnTangents(Settings->Location[Axis]) && HasOwnTangents(Settings->Rotation[Axis]);
		}
		TestTrue(FString::Printf(TEXT("%s: ending the drag gives the keys the tangents their channels give them"), Name), bAllOwnTangents);

		RunResult.bValid = true;
		Sequencer->Close();
		Fixture.Teardown();
		return RunResult;
	};

	RunDrag(TEXT("Evaluated between steps"), StepDrag, true, false, false);
	RunDrag(TEXT("Not evaluated between steps"), StepDrag, false, false, false);
	RunDrag(TEXT("Moving offset X and Y only"), FVector(StepDrag.X, StepDrag.Y, 0.0), false, false, false, true);
	// Location is keyed either side but not at the dragged frame, so putting the root back adds a location key there.
	RunDrag(TEXT("Turned only"), FVector::ZeroVector, false, true, false);
	const FRunResult Split = RunDrag(TEXT("Turned, then moved, measured between"), StepDrag, false, true, true);
	const FRunResult Combined = RunDrag(TEXT("Turned and moved in each step"), StepDrag, false, true, false);
	if (Split.bValid && Combined.bValid)
	{
		// A move in the same step as a turn maps through the anchors the turn produces, as a move after a rebuild does.
		TestTrue(FString::Printf(TEXT("Turned and moved in each step: the offset matches turning, rebuilding, then moving (%s, %s)"),
			*Combined.DroppedOffset.ToString(), *Split.DroppedOffset.ToString()), Combined.DroppedOffset.Equals(Split.DroppedOffset, 1.e-3));
		TestTrue(FString::Printf(TEXT("Turned and moved in each step: the root matches turning, rebuilding, then moving (%s, %s)"),
			*Combined.DroppedRoot.ToString(), *Split.DroppedRoot.ToString()), Combined.DroppedRoot.Equals(Split.DroppedRoot, 0.01));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootOffsetDragSelectedRootsTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.RootOffsetDragSelectedRoots",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootOffsetDragSelectedRootsTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::AnimMixerBakeEvaluation;

	// With two sections selected, the gizmo drag moves each section's root by the drag, through that section's own
	// mapping and from its own offset. When the second section is anchored on the first (AccumulatedOffset after a
	// KeepState section), editing the first moves the second as well, which its own step and its settle must allow for.
	auto RunCase = [this](const TCHAR* Name, bool bChained)
	{
		FRootMotionSubSequenceFixture Fixture;
		Fixture.RootTurnDegrees = 90.0f;
		if (!Fixture.SetupInner())
		{
			AddError(FString::Printf(TEXT("%s: setup failed: %s"), Name, *Fixture.FailureReason));
			return;
		}
		UMovieSceneRootMotionSettingsDecoration* FirstSettings = Fixture.GetAnimSectionSettings();
		FirstSettings->TransformMode.SetDefault(static_cast<uint8>(EMovieSceneRootMotionTransformMode::Offset));
		if (bChained)
		{
			FirstSettings->KeepStateChannel.SetDefault(static_cast<uint8>(EMovieSceneRootMotionKeepState::KeepState));
		}
		// The second section plays the second loop's time on the row above, with an offset of its own.
		UMovieSceneSkeletalAnimationSection* Second = Fixture.AddFollowingSection(
			bChained ? EMovieSceneRootMotionTransformMode::AccumulatedOffset : EMovieSceneRootMotionTransformMode::Offset, 1, true);
		if (!TestNotNull(FString::Printf(TEXT("%s: the second section is added"), Name), Second))
		{
			return;
		}
		UMovieSceneRootMotionSettingsDecoration* SecondSettings = Second->FindDecoration<UMovieSceneRootMotionSettingsDecoration>();
		SecondSettings->Location[0].SetDefault(40.0);
		SecondSettings->Rotation[2].SetDefault(-30.0);
		// Keyed either side of the dragged frame, so the drag adds keys that settling re-tangents.
		for (UMovieSceneRootMotionSettingsDecoration* Settings : { FirstSettings, SecondSettings })
		{
			for (FMovieSceneDoubleChannel& Channel : Settings->Location)
			{
				Channel.AddCubicKey(FFrameNumber(Fixture.TicksPerLoop / 2), 0.0, RCTM_Auto);
				Channel.AddCubicKey(FFrameNumber(Fixture.TicksPerLoop * 7 / 4), 20.0, RCTM_Auto);
				Channel.AutoSetTangents();
			}
		}

		if (!Fixture.StartPlayer())
		{
			AddError(FString::Printf(TEXT("%s: %s"), Name, *Fixture.FailureReason));
			return;
		}
		Fixture.RebuildCache();

		TSharedPtr<ISequencer> Sequencer = Fixture.CreateSequencer(false);
		if (!TestTrue(FString::Printf(TEXT("%s: a Sequencer opens on the fixture"), Name), Sequencer.IsValid()))
		{
			Fixture.Teardown();
			return;
		}
		const FFrameNumber DragFrame(Fixture.TicksPerLoop + Fixture.TicksPerLoop / 2);
		Sequencer->SetLocalTime(FFrameTime(DragFrame));

		UMovieSceneEntitySystemLinker* Linker = Fixture.Player->GetEvaluationTemplate().GetEntitySystemLinker();
		auto RootAt = [&Fixture, Linker, DragFrame](UMovieSceneSection* Section)
		{
			Fixture.RebuildCache();
			FBakeFilter SoloFilter;
			SoloFilter.IncludeOnlySections.Add(FObjectKey(Section));
			return EvaluateAtTime(Linker, Fixture.GetMixerSequenceRef(), Fixture.MixerTrack, FFrameTime(DragFrame), SoloFilter).RootMotionTransform.GetTranslation();
		};

		const FVector FirstStart = RootAt(Fixture.AnimSection);
		const FVector SecondStart = RootAt(Second);
		if (bChained)
		{
			// The setup has to chain for this case to mean anything: moving the first section moves the second.
			FMovieSceneDoubleChannel& FirstY = FirstSettings->Location[1];
			FMovieSceneDoubleChannel SavedY = FirstY;
			for (FMovieSceneDoubleValue& Value : FirstY.GetData().GetValues())
			{
				Value.Value += 10.0;
			}
			const FVector Spilled = RootAt(Second) - SecondStart;
			FirstY = SavedY;
			RootAt(Second);
			TestTrue(FString::Printf(TEXT("%s: moving the first section's offset moves the second's root (by %s)"), Name, *Spilled.ToString()),
				Spilled.Size() > 1.0);
		}

		UAnimationMixerTrackEditMode* EditMode = NewObject<UAnimationMixerTrackEditMode>(GetTransientPackage(), NAME_None, RF_Transient);
		EditMode->SetSequencer(Sequencer);
		EditMode->OnSequencerSectionSelectionChanged({ Second, Fixture.AnimSection });

		const FVector StepDrag(10.0, -4.0, 2.5);
		constexpr int32 NumSteps = 5;
		if (!TestTrue(FString::Printf(TEXT("%s: the drag starts on both selected roots"), Name), EditMode->BeginDragInternal()))
		{
			Sequencer->Close();
			Fixture.Teardown();
			return;
		}
		for (int32 Step = 0; Step < NumSteps; ++Step)
		{
			EditMode->ApplyRootDrag(StepDrag, FRotator::ZeroRotator);
		}
		EditMode->EndDragInternal();

		const FVector FirstMoved = RootAt(Fixture.AnimSection) - FirstStart;
		const FVector SecondMoved = RootAt(Second) - SecondStart;
		TestTrue(FString::Printf(TEXT("%s: the first section's root moved by the drag (moved %s)"), Name, *FirstMoved.ToString()),
			FirstMoved.Equals(StepDrag * NumSteps, 0.5));
		TestTrue(FString::Printf(TEXT("%s: the second section's root moved by the drag (moved %s)"), Name, *SecondMoved.ToString()),
			SecondMoved.Equals(StepDrag * NumSteps, 0.5));

		EditMode->SetSequencer(nullptr);
		Sequencer->Close();
		Fixture.Teardown();
	};

	RunCase(TEXT("Separate sections"), false);
	RunCase(TEXT("Second anchored on the first"), true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootOffsetDragFollowsWidgetTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.RootOffsetDragFollowsWidget",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootOffsetDragFollowsWidgetTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;

	// The translate gizmo asks for the move from where the widget is to where the mouse projects, and the widget is
	// where the edit mode's evaluation of the section draws the root. Every step marks the anchor cache out of date,
	// and Sequencer does not evaluate between mouse moves, so that evaluation must still see the anchors the step
	// produced. With keys spanning the loop boundary the anchor's translation moves with the offset, so a widget
	// drawn from the anchors before the step would be in the wrong place, and the next step would chase it.
	FRootMotionSubSequenceFixture Fixture;
	Fixture.RootTurnDegrees = 90.0f;
	if (!Fixture.SetupInner())
	{
		AddError(FString::Printf(TEXT("Setup failed: %s"), *Fixture.FailureReason));
		return true;
	}
	UMovieSceneRootMotionSettingsDecoration* Settings = Fixture.GetAnimSectionSettings();
	Settings->TransformMode.SetDefault(static_cast<uint8>(EMovieSceneRootMotionTransformMode::Offset));
	const FFrameNumber DragFrame(Fixture.TicksPerLoop * 7 / 5);
	for (FMovieSceneDoubleChannel& Channel : Settings->Location)
	{
		Channel.AddCubicKey(FFrameNumber(0), 0.0, RCTM_Auto);
		Channel.AddCubicKey(FFrameNumber(Fixture.TicksPerLoop * 3 / 2), 0.0, RCTM_Auto);
	}
	if (!Fixture.StartPlayer())
	{
		AddError(Fixture.FailureReason);
		return true;
	}
	Fixture.RebuildCache();

	TSharedPtr<ISequencer> Sequencer = Fixture.CreateSequencer(false);
	if (!TestTrue(TEXT("A Sequencer opens on the fixture"), Sequencer.IsValid()))
	{
		Fixture.Teardown();
		return true;
	}
	Sequencer->SetLocalTime(FFrameTime(DragFrame));

	UAnimationMixerTrackEditMode* EditMode = NewObject<UAnimationMixerTrackEditMode>(GetTransientPackage(), NAME_None, RF_Transient);
	EditMode->SetSequencer(Sequencer);
	EditMode->OnSequencerSectionSelectionChanged({ Fixture.AnimSection });
	USkeletalMeshComponent* Mesh = Fixture.Actor->GetSkeletalMeshComponent();
	auto Widget = [EditMode, &Fixture, Mesh, DragFrame]()
	{
		return EditMode->GetOrEvaluateSectionPose(Fixture.AnimSection, Fixture.MixerTrack, Mesh, DragFrame).RootBoneLocation;
	};

	const FVector Start = Widget();
	const FVector StepDrag(10.0, -4.0, 2.5);
	constexpr int32 NumSteps = 10;
	if (!TestTrue(TEXT("The drag starts on the selected root"), EditMode->BeginDragInternal()))
	{
		Sequencer->Close();
		Fixture.Teardown();
		return true;
	}
	double WorstError = 0.0;
	for (int32 Step = 1; Step <= NumSteps; ++Step)
	{
		const FVector Target = Start + StepDrag * Step;
		EditMode->ApplyRootDrag(Target - Widget(), FRotator::ZeroRotator);
		const FVector Drawn = Widget();
		WorstError = FMath::Max(WorstError, (Drawn - Target).Size());
		AddInfo(FString::Printf(TEXT("Step %d: widget at %s, mouse at %s"), Step, *(Drawn - Start).ToString(), *(Target - Start).ToString()));
	}
	TestTrue(FString::Printf(TEXT("The widget follows the mouse at every step (worst error %.3f)"), WorstError), WorstError < 0.5);
	EditMode->EndDragInternal();

	// Where Sequencer's own evaluation renders the root, once it has rebuilt the anchors.
	Fixture.RebuildCache();
	EditMode->InvalidateAllCachedPoses();
	const FVector Rendered = Widget();
	TestTrue(FString::Printf(TEXT("The root ends where the mouse did (moved %s)"), *(Rendered - Start).ToString()),
		(Rendered - Start).Equals(StepDrag * NumSteps, 0.5));

	EditMode->SetSequencer(nullptr);
	Sequencer->Close();
	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootMotionSubSequenceBakeRebuildsAnchorsTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.BakeRebuildsAnchors",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootMotionSubSequenceBakeRebuildsAnchorsTest::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::AnimMixerBakeEvaluation;

	// A bake rebuilds an out-of-date anchor cache first, but not for a sequence it cannot resolve: the rebuild could
	// not bake there, and would leave an empty cache marked current.
	FRootMotionSubSequenceFixture Fixture;
	Fixture.RootTurnDegrees = 90.0f;
	if (!Fixture.SetupInner() || !Fixture.StartPlayer())
	{
		AddError(FString::Printf(TEXT("Setup failed: %s"), *Fixture.FailureReason));
		return true;
	}
	Fixture.RebuildCache();
	const TArray<FRootMotionAccumulatedOffset> Built = Fixture.RootMotionSection->AccumulatedOffsetCache;

	UMovieSceneEntitySystemLinker* Linker = Fixture.Player->GetEvaluationTemplate().GetEntitySystemLinker();
	FBakeFilter SoloFilter;
	SoloFilter.IncludeOnlySections.Add(FObjectKey(Fixture.AnimSection));
	const FFrameTime Frame(FFrameNumber(Fixture.TicksPerLoop + Fixture.TicksPerLoop / 2));

	Fixture.MixerTrack->InvalidateAccumulatedOffsetCache();
	EvaluateAtTime(Linker, FBakeSequenceRef(), Fixture.MixerTrack, Frame, SoloFilter);
	TestTrue(TEXT("A bake of an unresolved sequence leaves the cache marked out of date"), Fixture.MixerTrack->HasDirtyAccumulatedOffsetCache());
	TestEqual(TEXT("A bake of an unresolved sequence leaves the cache's entries alone"),
		Fixture.RootMotionSection->AccumulatedOffsetCache.Num(), Built.Num());

	EvaluateAtTime(Linker, Fixture.GetMixerSequenceRef(), Fixture.MixerTrack, Frame, SoloFilter);
	TestFalse(TEXT("A bake of the sequence rebuilds the out-of-date cache"), Fixture.MixerTrack->HasDirtyAccumulatedOffsetCache());
	TestEqual(TEXT("The rebuilt cache has the same entries"), Fixture.RootMotionSection->AccumulatedOffsetCache.Num(), Built.Num());

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRootOffsetDragSolveTest,
	"MovieScene.AnimMixer.RootMotionSubSequence.RootOffsetDragSolve",
	UE::MovieScene::Tests::GRootMotionSubSequenceTestFlags)

bool FRootOffsetDragSolveTest::RunTest(const FString&)
{
	using UE::Sequencer::FOffsetDragState;

	auto Rows = [](const FVector& X, const FVector& Y, const FVector& Z)
	{
		FMatrix Matrix(EForceInit::ForceInitToZero);
		Matrix.SetAxis(0, X);
		Matrix.SetAxis(1, Y);
		Matrix.SetAxis(2, Z);
		Matrix.M[3][3] = 1.0;
		return Matrix;
	};

	// Invertible, sheared and scaled: the solved offset moves the root by exactly the drag.
	const FMatrix Invertible = Rows(FVector(0.3, -1.2, 0.4), FVector(1.5, 0.2, -0.7), FVector(-0.1, 0.6, 2.0));
	const FVector Drag(100.0, -40.0, 25.0);
	const FVector Moved = Invertible.TransformVector(FOffsetDragState::SolveOffsetDelta(Invertible, Drag));
	TestTrue(FString::Printf(TEXT("Invertible: the offset moves the root by the drag (moved %s)"), *Moved.ToString()), Moved.Equals(Drag, 1.e-9));

	// The edit cannot move offset Z: X and Y reach their part of the drag and Z is left alone.
	const FMatrix NoZ = Rows(FVector(1.0, 0.0, 0.0), FVector(0.0, 2.0, 0.0), FVector::ZeroVector);
	const FVector NoZDelta = FOffsetDragState::SolveOffsetDelta(NoZ, FVector(10.0, 5.0, 7.0));
	TestTrue(FString::Printf(TEXT("Unmovable axis: it stays put (offset change %s)"), *NoZDelta.ToString()), NoZDelta.Equals(FVector(10.0, 2.5, 0.0), 1.e-9));

	// Offset X and Y move the root the same way: they share that part of the drag equally, the smallest change.
	const FMatrix SameWay = Rows(FVector(1.0, 0.0, 0.0), FVector(1.0, 0.0, 0.0), FVector(0.0, 0.0, 1.0));
	const FVector SameWayDelta = FOffsetDragState::SolveOffsetDelta(SameWay, FVector(4.0, 3.0, 2.0));
	TestTrue(FString::Printf(TEXT("Two axes alike: the smallest change that comes closest (offset change %s)"), *SameWayDelta.ToString()),
		SameWayDelta.Equals(FVector(2.0, 2.0, 2.0), 1.e-9));

	// Offset Y and Z move the root almost the same way, as when a 180 degree turn nearly cancels them. The exact
	// inverse would need an offset change of thousands for a unit drag; the direction they cannot tell apart is
	// left alone instead.
	const FMatrix NearlyAlike = Rows(FVector(1.0, 0.0, 0.0), FVector(0.0, 1.0, 1.0), FVector(0.0, 1.0, 1.0 + 1.e-4));
	const FVector NearlyAlikeDelta = FOffsetDragState::SolveOffsetDelta(NearlyAlike, FVector(1.0, 1.0, -1.0));
	TestTrue(FString::Printf(TEXT("Two axes nearly alike: a change no larger than the drag (offset change %s)"), *NearlyAlikeDelta.ToString()),
		NearlyAlikeDelta.Size() < 2.0 && FMath::IsNearlyEqual(NearlyAlikeDelta.X, 1.0, 1.e-6));

	// Weak but distinct (a hundredth as strong as the others): still solved exactly.
	const FMatrix Weak = Rows(FVector(1.0, 0.0, 0.0), FVector(0.0, 1.0, 0.0), FVector(0.0, 0.0, 0.01));
	const FVector WeakMoved = Weak.TransformVector(FOffsetDragState::SolveOffsetDelta(Weak, Drag));
	TestTrue(FString::Printf(TEXT("Weak axis: the offset still moves the root by the drag (moved %s)"), *WeakMoved.ToString()), WeakMoved.Equals(Drag, 1.e-9));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
