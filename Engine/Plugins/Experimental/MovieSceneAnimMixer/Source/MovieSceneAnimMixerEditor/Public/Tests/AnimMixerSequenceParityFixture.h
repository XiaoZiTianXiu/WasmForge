// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimMixerBakeEvaluation.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/MirrorDataTable.h"
#include "Animation/SkeletalMeshActor.h"
#include "Animation/Skeleton.h"
#include "Channels/MovieSceneByteChannel.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"
#include "EntitySystem/MovieSceneEntitySystemRunner.h"
#include "Evaluation/MovieScenePlaybackManager.h"
#include "Features/IModularFeatures.h"
#include "LevelSequence.h"
#include "LevelSequencePlayer.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "MovieSceneAnimBusSection.h"
#include "MovieSceneAnimMixerModule.h"
#include "MovieSceneMirroringDecoration.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneRootMotionSection.h"
#include "PreviewScene.h"
#include "MovieSceneAnimCrossfadeTransitionSection.h"
#include "MovieSceneAnimInertialDeadBlendTransitionSection.h"
#include "Sections/MovieSceneSkeletalAnimationSection.h"
#include "Systems/MovieSceneAnimMixerSystem.h"

/**
 * Shared scaffolding for anim mixer backend parity tests.
 *
 * Sections that contribute to the mixer live in several plugins of their own, and each needs the
 * same thing to be tested: a real sequence on a real mesh, evaluated once through each backend.
 * Header only, so a test module picks it up without the mixer having to ship a test library.
 */
namespace UE::MovieScene::Tests
{

static constexpr EAutomationTestFlags GSequenceParityTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

static const TCHAR* GUseAnimOpsCVarName = TEXT("Sequencer.AnimMixer.UseAnimOps");

/** Selects a backend for the whole session, which is how a parity test runs the same content twice. */
inline void SetAnimMixerBackend(bool bUseAnimOps)
{
	if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(GUseAnimOpsCVarName))
	{
		CVar->Set(bUseAnimOps ? 1 : 0, ECVF_SetByCode);
	}
}

/**
 * Hand-authored sequences evaluate as a reference pose while the sequencer backed data model is
 * registered, because only a real import sets up its control rig track. Suspending it makes them
 * fall back to the direct track model, whose keys evaluate and compress.
 */
struct FScopedLegacyAnimDataModel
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

/**
 * Builds an animation that actually moves every bone, so that a difference between the two backends
 * shows up as a difference in the resulting pose rather than being hidden by a reference pose.
 *
 * Variant shifts the motion so overlapping sections contribute distinguishable poses.
 */
static UAnimSequence* MakeTestAnimSequence(
	USkeleton* Skeleton,
	float DurationSeconds,
	int32 Variant,
	bool bAdditive = false,
	bool bEnableRootMotion = true,
	FName ExtraCurveName = NAME_None)
{
	constexpr int32 Fps = 30;

	const FScopedLegacyAnimDataModel ScopedLegacyModel;

	UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
	Sequence->SetSkeleton(Skeleton);
	Sequence->bEnableRootMotion = bEnableRootMotion;

	// Set before the data is compressed, because what is cached depends on whether the animation is
	// a pose or a difference from one.
	if (bAdditive)
	{
		Sequence->AdditiveAnimType = AAT_LocalSpaceBase;
		Sequence->RefPoseType = ABPT_RefPose;
	}

	const FFrameRate FrameRate(Fps, 1);
	const int32 NumFrames = FMath::Max(1, FMath::CeilToInt(DurationSeconds * Fps));
	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();

	IAnimationDataController& Controller = Sequence->GetController();
	Controller.OpenBracket(NSLOCTEXT("AnimMixerSequenceParity", "InitSequence", "InitSequence"), false);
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
			const float KeyTime = static_cast<float>(Key) / static_cast<float>(Fps);
			const float Phase = KeyTime * (1.0f + 0.25f * Variant) + 0.37f * Variant + 0.11f * BoneIndex;

			const FVector Offset(
				10.0f * FMath::Sin(Phase),
				7.0f * FMath::Cos(Phase * 1.3f),
				3.0f * FMath::Sin(Phase * 0.7f));

			const FQuat Rotation = FQuat(FVector::UpVector, 0.4f * FMath::Sin(Phase))
				* FQuat(FVector::RightVector, 0.25f * FMath::Cos(Phase * 0.9f));

			PosKeys.Add(FVector3f(RefTransform.GetTranslation() + Offset));
			RotKeys.Add(FQuat4f((Rotation * RefTransform.GetRotation()).GetNormalized()));
			ScaleKeys.Add(FVector3f(RefTransform.GetScale3D()));
		}

		Controller.AddBoneCurve(BoneName, false);
		Controller.SetBoneTrackKeys(BoneName, PosKeys, RotKeys, ScaleKeys, false);
	}

	// A curve the skeleton does not declare. An animation carrying one is an ordinary thing to meet, and
	// it is what reaches a blend's handling of values only one of its two sides has.
	if (!ExtraCurveName.IsNone())
	{
		const FAnimationCurveIdentifier CurveId(ExtraCurveName, ERawCurveTrackTypes::RCT_Float);
		Controller.AddCurve(CurveId, AACF_DefaultCurve, false);

		TArray<FRichCurveKey> CurveKeys;
		CurveKeys.Emplace(0.0f, 0.5f);
		CurveKeys.Emplace(DurationSeconds, 0.5f);
		Controller.SetCurveKeys(CurveId, CurveKeys, false);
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

/** A real level sequence, driving a real mixer track on a real skeletal mesh actor. */
struct FMixerSequenceFixture
{
	FPreviewScene PreviewScene;
	UWorld* World = nullptr;
	ASkeletalMeshActor* Actor = nullptr;
	ULevelSequence* Sequence = nullptr;
	UMovieScene* MovieScene = nullptr;
	UMovieSceneAnimationMixerTrack* MixerTrack = nullptr;
	ULevelSequencePlayer* Player = nullptr;
	FGuid Binding;

	static constexpr int32 TickResolution = 24000;
	static constexpr int32 DisplayRate = 30;

	FString FailureReason;

	bool Setup(const TCHAR* MeshPath = TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"))
	{
		// Defaults to a mesh shipped with the engine, so the test does not depend on project content.
		USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, MeshPath);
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
		Actor->RegisterAllComponents();

		Sequence = NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Sequence->Initialize();

		MovieScene = Sequence->GetMovieScene();
		MovieScene->SetDisplayRate(FFrameRate(DisplayRate, 1));
		MovieScene->SetTickResolutionDirectly(FFrameRate(TickResolution, 1));
		MovieScene->SetPlaybackRange(FFrameNumber(0), TickResolution * 3);

		Binding = MovieScene->AddPossessable(TEXT("MixerTestActor"), Actor->GetClass());
		Sequence->BindPossessableObject(Binding, *Actor, World);

		MixerTrack = MovieScene->AddTrack<UMovieSceneAnimationMixerTrack>(Binding);
		if (!MixerTrack)
		{
			FailureReason = TEXT("The mixer track could not be added to the sequence.");
			return false;
		}

		return true;
	}

	USkeleton* GetSkeleton() const
	{
		return Actor->GetSkeletalMeshComponent()->GetSkeletalMeshAsset()->GetSkeleton();
	}

	/** Adds an animation section on its own layer, which is what makes the mixer blend rather than replace. */
	UMovieSceneSkeletalAnimationSection* AddAnimationLayer(UAnimSequence* Anim, int32 RowIndex, float Weight)
	{
		UMovieSceneSkeletalAnimationSection* Section =
			Cast<UMovieSceneSkeletalAnimationSection>(MixerTrack->AddNewAnimationOnRow(FFrameNumber(0), Anim, RowIndex));
		if (!Section)
		{
			return nullptr;
		}

		Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(TickResolution * 3)));
		Section->Params.Weight.SetDefault(Weight);
		return Section;
	}

	/** Adds an animation section over an explicit span, for arrangements whose sections overlap in time. */
	UMovieSceneSkeletalAnimationSection* AddAnimationSpan(
		UAnimSequence* Anim,
		int32 RowIndex,
		float Weight,
		int32 StartTick,
		int32 EndTick)
	{
		UMovieSceneSkeletalAnimationSection* Section =
			Cast<UMovieSceneSkeletalAnimationSection>(MixerTrack->AddNewAnimationOnRow(FFrameNumber(StartTick), Anim, RowIndex));
		if (!Section)
		{
			return nullptr;
		}

		Section->SetRange(TRange<FFrameNumber>(FFrameNumber(StartTick), FFrameNumber(EndTick)));
		Section->Params.Weight.SetDefault(Weight);
		return Section;
	}

	/**
	 * Crossfades one section into another over the span where they overlap.
	 *
	 * The two sections have to share a row and each extend past the overlap, which is what the mixer
	 * treats as a transition rather than as two independent contributions.
	 */
	template<typename TransitionType>
	TransitionType* AddTransition(
		UMovieSceneSkeletalAnimationSection* From,
		UMovieSceneSkeletalAnimationSection* To)
	{
		if (!From || !To)
		{
			return nullptr;
		}

		// Authoring a transition means letting the row produce one from the sections that overlap on
		// it, which is what the track does for a user dragging sections together. Creating the section
		// directly would skip whatever the row decides about the pair.
		MixerTrack->UpdateTransitionsForRow(From->GetRowIndex());

		return Cast<TransitionType>(MixerTrack->FindTransitionForPair(From, To));
	}

	/** Swaps a transition for one of another type, replacing the section as the context menu does. */
	UMovieSceneAnimTransitionSectionBase* ChangeTransitionType(
		UMovieSceneAnimTransitionSectionBase* Transition,
		UClass* NewTransitionClass)
	{
		if (!Transition || !NewTransitionClass)
		{
			return nullptr;
		}

		UMovieSceneSection* From = Transition->FromSection;
		UMovieSceneSection* To = Transition->ToSection;

		MixerTrack->RemoveSection(*Transition);
		return MixerTrack->CreateTransitionSectionOfType(From, To, NewTransitionClass);
	}

	/** Adds a second mixer track that writes its result to a named bus instead of to the mesh. */
	UMovieSceneAnimationMixerTrack* AddBusWriterTrack(FName BusName, UAnimSequence* Anim)
	{
		UMovieSceneAnimationMixerTrack* WriterTrack = MovieScene->AddTrack<UMovieSceneAnimationMixerTrack>(Binding);
		if (!WriterTrack)
		{
			return nullptr;
		}

		WriterTrack->MixedAnimationTarget = TInstancedStruct<FMovieSceneAnimBusTarget>::Make(BusName);

		UMovieSceneSkeletalAnimationSection* Section =
			Cast<UMovieSceneSkeletalAnimationSection>(WriterTrack->AddNewAnimationOnRow(FFrameNumber(0), Anim, 0));
		if (!Section)
		{
			return nullptr;
		}

		Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(TickResolution * 3)));
		return WriterTrack;
	}

	/** Mirrors a section's pose, the way the mirroring decoration does when an author adds one. */
	void MirrorSection(UMovieSceneSkeletalAnimationSection* Section, UMirrorDataTable* MirrorTable)
	{
		UMovieSceneMirroringDecoration* Decoration = Section->GetOrCreateDecoration<UMovieSceneMirroringDecoration>();
		Decoration->MirrorDataTable = MirrorTable;
	}

	/** Pulls a named bus into the main track, which is how one mixer consumes another's pose. */
	UMovieSceneAnimBusSection* AddBusReaderSection(FName BusName, int32 RowIndex, float Weight)
	{
		UMovieSceneAnimBusSection* Section = NewObject<UMovieSceneAnimBusSection>(MixerTrack, NAME_None, RF_Transactional);
		Section->BusName = BusName;
		Section->Weight.SetDefault(Weight);
		Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(TickResolution * 3)));
		Section->SetRowIndex(RowIndex);

		MixerTrack->AddSection(*Section);
		return Section;
	}

	/** Adds the root motion target that decides where the mixer's root motion is sent. */
	UMovieSceneRootMotionSection* AddRootMotionSection(EMovieSceneRootMotionDestination Destination)
	{
		UMovieSceneRootMotionSection* Section =
			NewObject<UMovieSceneRootMotionSection>(MixerTrack, NAME_None, RF_Transactional);

		// The destination channel is private, so it is set the way the UI sets it.
		TArrayView<FMovieSceneByteChannel*> Channels =
			Section->GetChannelProxy().GetChannels<FMovieSceneByteChannel>();
		if (Channels.Num() == 0)
		{
			return nullptr;
		}
		Channels[0]->SetDefault(static_cast<uint8>(Destination));

		Section->SetRange(TRange<FFrameNumber>::All());

		MixerTrack->AddSection(*Section);
		return Section;
	}

	/**
	 * Evaluates one frame the way playback does and reads back where the actor ended up.
	 *
	 * Root motion bound for the actor or the component leaves the pose entirely, so no amount of
	 * bone comparison can see it.
	 *
	 * The mixer's result only runs when the component ticks its animation, which a real editor does
	 * every frame and nothing here does otherwise. The store step's game thread work then runs
	 * inline, because no module tick function is batching it, so the actor has already moved by the
	 * time this returns.
	 */
	FTransform EvaluateAndReadActorTransform(bool bUseAnimOps, int32 FrameNumber)
	{
		SetAnimMixerBackend(bUseAnimOps);

		FMovieSceneRootEvaluationTemplateInstance& Template = Player->GetEvaluationTemplate();
		TSharedPtr<FMovieSceneEntitySystemRunner> Runner = Template.GetRunner();

		const FFrameRate Rate(TickResolution, 1);
		const FFrameTime Time(FFrameNumber(FrameNumber * (TickResolution / DisplayRate)));

		FMovieSceneContext Context(FMovieSceneEvaluationRange(Time, Rate), EMovieScenePlayerStatus::Playing);
		Runner->QueueUpdate(Context, Template.GetRootInstanceHandle());
		Runner->Flush();

		USkeletalMeshComponent* Component = Actor->GetSkeletalMeshComponent();
		Component->TickAnimation(1.0f / DisplayRate, false);
		Component->RefreshBoneTransforms();

		return Actor->GetActorTransform();
	}


	bool StartPlayer()
	{
		Player = NewObject<ULevelSequencePlayer>(GetTransientPackage());
		if (!Player)
		{
			FailureReason = TEXT("A level sequence player could not be created.");
			return false;
		}

		Player->InitializeForTick(World);
		Player->Initialize(Sequence, World->PersistentLevel, FLevelSequenceCameraSettings());

		// The bake re-enters an evaluation that has already run once, so the sequence has to be
		// evaluated normally first to allocate its instance and import its entities.
		FMovieSceneRootEvaluationTemplateInstance& Template = Player->GetEvaluationTemplate();
		TSharedPtr<FMovieSceneEntitySystemRunner> Runner = Template.GetRunner();
		if (!Runner.IsValid() || !Template.GetEntitySystemLinker())
		{
			FailureReason = TEXT("The player produced no evaluation linker.");
			return false;
		}

		FMovieSceneContext Context(
			FMovieSceneEvaluationRange(FFrameTime(0), FFrameRate(TickResolution, 1)),
			EMovieScenePlayerStatus::Playing);
		Runner->QueueUpdate(Context, Template.GetRootInstanceHandle());
		Runner->Flush();

		return true;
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

	/**
	 * Evaluates a frame with the frame before it as the previous time, so the evaluation covers a
	 * window rather than an instant.
	 *
	 * Anything deriving from how far time moved needs that window: a notify is looked up against it,
	 * and an evaluation whose previous time is not behind its current one reads as a loop, which
	 * suppresses notifies entirely.
	 */
	TArray<FTransform> EvaluateRangeAndReadMeshPose(bool bUseAnimOps, int32 FrameNumber)
	{
		SetAnimMixerBackend(bUseAnimOps);

		FMovieSceneRootEvaluationTemplateInstance& Template = Player->GetEvaluationTemplate();
		TSharedPtr<FMovieSceneEntitySystemRunner> Runner = Template.GetRunner();

		const FFrameRate Rate(TickResolution, 1);
		const int32 TicksPerFrame = TickResolution / DisplayRate;
		const FFrameTime Current(FFrameNumber(FrameNumber * TicksPerFrame));
		const FFrameTime Previous(FFrameNumber(FMath::Max(0, FrameNumber - 1) * TicksPerFrame));

		FMovieSceneContext Context(
			FMovieSceneEvaluationRange(Current, Previous, Rate), EMovieScenePlayerStatus::Playing);
		Runner->QueueUpdate(Context, Template.GetRootInstanceHandle());
		Runner->Flush();

		RefreshMeshPose();

		return Actor->GetSkeletalMeshComponent()->GetBoneSpaceTransforms();
	}

	TArray<FTransform> EvaluateAndReadMeshPose(bool bUseAnimOps, int32 FrameNumber)
	{
		SetAnimMixerBackend(bUseAnimOps);

		FMovieSceneRootEvaluationTemplateInstance& Template = Player->GetEvaluationTemplate();
		TSharedPtr<FMovieSceneEntitySystemRunner> Runner = Template.GetRunner();

		const FFrameRate Rate(TickResolution, 1);
		const FFrameTime Time(FFrameNumber(FrameNumber * (TickResolution / DisplayRate)));

		FMovieSceneContext Context(FMovieSceneEvaluationRange(Time, Rate), EMovieScenePlayerStatus::Playing);
		Runner->QueueUpdate(Context, Template.GetRootInstanceHandle());
		Runner->Flush();

		RefreshMeshPose();

		return Actor->GetSkeletalMeshComponent()->GetBoneSpaceTransforms();
	}

	/**
	 * Turns the evaluation the mixer just published into bone transforms on the component.
	 *
	 * Evaluating leaves the pose on the anim instance. Ticking the whole component rather than
	 * only its animation is what carries that through to the transforms read back here, and is
	 * what lets a run of frames be read one after another rather than only the first.
	 */
	void RefreshMeshPose()
	{
		USkeletalMeshComponent* Component = Actor->GetSkeletalMeshComponent();
		Component->TickComponent(0.0f, ELevelTick::LEVELTICK_All, nullptr);
		Component->RefreshBoneTransforms();
		Component->UpdateComponentToWorld();
	}

	/**
	 * Evaluates one frame the way playback does and reads the pose back off the mesh.
	 *
	 * The bake path captures the mixer's result before a target applies it. This goes out through the
	 * anim instance takeover instead, covering the standalone evaluator, the incoming pose it layers
	 * over, and the conversion in both directions.
	 *
	 * One frame only, and deliberately. The target system ticks the mesh itself but gates that on
	 * PoseTickedThisFrame, which is not true in a commandlet with no world tick, so the pose is only
	 * refreshed by the explicit tick below. Asking for several frames in a row reads the same
	 * evaluation more than once and compares stale state against itself.
	 */
	TArray<FTransform> EvaluateOnceAndReadMeshPose(bool bUseAnimOps)
	{
		SetAnimMixerBackend(bUseAnimOps);

		FMovieSceneRootEvaluationTemplateInstance& Template = Player->GetEvaluationTemplate();
		TSharedPtr<FMovieSceneEntitySystemRunner> Runner = Template.GetRunner();

		const FFrameRate Rate(TickResolution, 1);
		FMovieSceneContext Context(
			FMovieSceneEvaluationRange(FFrameTime(0), Rate), EMovieScenePlayerStatus::Playing);
		Runner->QueueUpdate(Context, Template.GetRootInstanceHandle());
		Runner->Flush();

		RefreshMeshPose();

		return Actor->GetSkeletalMeshComponent()->GetBoneSpaceTransforms();
	}

	/** Bakes a run of frames through whichever backend the console variable selects. */
	TArray<AnimMixerBakeEvaluation::FBakeResult> Bake(bool bUseAnimOps, int32 NumSamples)
	{
		SetAnimMixerBackend(bUseAnimOps);

		FMovieSceneRootEvaluationTemplateInstance& Template = Player->GetEvaluationTemplate();

		AnimMixerBakeEvaluation::FBakeSequenceRef SequenceRef;
		SequenceRef.RootInstanceHandle = Template.GetRootInstanceHandle();

		const FFrameTime FrameStep(TickResolution / DisplayRate);
		return AnimMixerBakeEvaluation::EvaluateRange(
			Template.GetEntitySystemLinker(),
			SequenceRef,
			MixerTrack,
			FFrameTime(0),
			FrameStep,
			NumSamples);
	}
};

/** How far apart two backends may land before the difference stops being arithmetic reordering. */
static constexpr double GPositionTolerance = 0.05;
static constexpr double GRotationTolerance = 0.001;
static constexpr double GCurveTolerance = 0.001;

/**
 * Whether a bone-space pose differs from the skeleton's reference pose.
 *
 * Bone-space translations are parent-relative, so a bone offset from its parent has a non-zero one
 * at the reference pose. Telling an evaluated pose from an unevaluated one means comparing against
 * the reference pose itself.
 */
static bool PoseDiffersFromReferencePose(
	const USkeletalMeshComponent* Component,
	const TArray<FTransform>& BoneSpacePose)
{
	const USkeletalMesh* Mesh = Component ? Component->GetSkeletalMeshAsset() : nullptr;
	if (!Mesh)
	{
		return false;
	}

	const TArray<FTransform>& RefPose = Mesh->GetRefSkeleton().GetRefBonePose();
	const int32 NumBones = FMath::Min(RefPose.Num(), BoneSpacePose.Num());
	for (int32 Bone = 0; Bone < NumBones; ++Bone)
	{
		if (!BoneSpacePose[Bone].GetTranslation().Equals(RefPose[Bone].GetTranslation(), GPositionTolerance))
		{
			return true;
		}

		if ((1.0 - FMath::Abs(BoneSpacePose[Bone].GetRotation() | RefPose[Bone].GetRotation())) > GRotationTolerance)
		{
			return true;
		}
	}

	return false;
}

/** Compares two baked runs bone by bone, reporting the first frame and bone that disagree. */
static void CompareBakedRuns(
	FAutomationTestBase& Test,
	const TArray<AnimMixerBakeEvaluation::FBakeResult>& TaskRun,
	const TArray<AnimMixerBakeEvaluation::FBakeResult>& NodeRun,
	const TCHAR* Context)
{
	if (TaskRun.Num() != NodeRun.Num())
	{
		Test.AddError(FString::Printf(
			TEXT("%s: the two backends produced %d and %d samples."), Context, TaskRun.Num(), NodeRun.Num()));
		return;
	}

	if (TaskRun.Num() == 0)
	{
		Test.AddError(FString::Printf(TEXT("%s: the mixer produced no baked samples at all."), Context));
		return;
	}

	int32 NumComparedBones = 0;

	for (int32 Frame = 0; Frame < TaskRun.Num(); ++Frame)
	{
		const AnimMixerBakeEvaluation::FBakeResult& Task = TaskRun[Frame];
		const AnimMixerBakeEvaluation::FBakeResult& Node = NodeRun[Frame];

		if (Task.Pose.IsValid() != Node.Pose.IsValid())
		{
			Test.AddError(FString::Printf(
				TEXT("%s frame %d: one backend produced a pose and the other did not."), Context, Frame));
			return;
		}

		if (!Task.Pose.IsValid())
		{
			continue;
		}

		const int32 NumBones = Task.Pose.GetNumBones();
		if (NumBones != Node.Pose.GetNumBones())
		{
			Test.AddError(FString::Printf(
				TEXT("%s frame %d: bone counts differ, %d against %d."),
				Context, Frame, NumBones, Node.Pose.GetNumBones()));
			return;
		}

		TArray<FTransform> TaskTransforms;
		TArray<FTransform> NodeTransforms;
		TaskTransforms.SetNum(Task.Pose.LocalTransformsView.Num());
		NodeTransforms.SetNum(Node.Pose.LocalTransformsView.Num());
		Task.Pose.CopyTransformsTo(TaskTransforms);
		Node.Pose.CopyTransformsTo(NodeTransforms);

		for (int32 Bone = 0; Bone < TaskTransforms.Num(); ++Bone)
		{
			const FTransform& A = TaskTransforms[Bone];
			const FTransform& B = NodeTransforms[Bone];
			++NumComparedBones;

			if (!A.GetTranslation().Equals(B.GetTranslation(), GPositionTolerance))
			{
				Test.AddError(FString::Printf(
					TEXT("%s frame %d bone %d: translation %s against %s."),
					Context, Frame, Bone, *A.GetTranslation().ToString(), *B.GetTranslation().ToString()));
				return;
			}

			// Opposite sign quaternions are the same rotation, so compare the angle between them.
			const double RotationError = 1.0 - FMath::Abs(A.GetRotation() | B.GetRotation());
			if (RotationError > GRotationTolerance)
			{
				Test.AddError(FString::Printf(
					TEXT("%s frame %d bone %d: rotation %s against %s."),
					Context, Frame, Bone, *A.GetRotation().ToString(), *B.GetRotation().ToString()));
				return;
			}

			if (!A.GetScale3D().Equals(B.GetScale3D(), GPositionTolerance))
			{
				Test.AddError(FString::Printf(
					TEXT("%s frame %d bone %d: scale %s against %s."),
					Context, Frame, Bone, *A.GetScale3D().ToString(), *B.GetScale3D().ToString()));
				return;
			}
		}

		if (!Task.RootMotionTransform.Equals(Node.RootMotionTransform, GPositionTolerance))
		{
			Test.AddError(FString::Printf(
				TEXT("%s frame %d: root motion %s against %s."),
				Context, Frame,
				*Task.RootMotionTransform.ToString(), *Node.RootMotionTransform.ToString()));
			return;
		}

		// The mixer's own root transform bookkeeping is a float attribute, and UAF's interop carries
		// float attributes as curves, so it reaches a baked pose through a different container on
		// each backend. The root transform it describes is compared directly further down.
		static const FName RootTransformWeightName(TEXT("RootTransformWeight"));

		TMap<FName, float> TaskCurves;
		TMap<FName, float> NodeCurves;
		Task.Curves.ForEachElement([&TaskCurves](const UE::Anim::FCurveElement& Element)
		{
			if (Element.Name != RootTransformWeightName)
			{
				TaskCurves.Add(Element.Name, Element.Value);
			}
		});
		Node.Curves.ForEachElement([&NodeCurves](const UE::Anim::FCurveElement& Element)
		{
			if (Element.Name != RootTransformWeightName)
			{
				NodeCurves.Add(Element.Name, Element.Value);
			}
		});

		// A curve that is absent and a curve sitting at zero contribute the same thing, so the two
		// are compared by value with a missing entry read as zero rather than by membership.
		for (const TPair<FName, float>& Pair : TaskCurves)
		{
			const float* NodeValue = NodeCurves.Find(Pair.Key);
			const float NodeCurve = NodeValue ? *NodeValue : 0.0f;

			if (!FMath::IsNearlyEqual(Pair.Value, NodeCurve, GCurveTolerance))
			{
				Test.AddError(FString::Printf(
					TEXT("%s frame %d curve %s: %f against %f."),
					Context, Frame, *Pair.Key.ToString(), Pair.Value, NodeCurve));
				return;
			}
		}

		for (const TPair<FName, float>& Pair : NodeCurves)
		{
			if (TaskCurves.Contains(Pair.Key))
			{
				continue;
			}

			if (!FMath::IsNearlyZero(Pair.Value, GCurveTolerance))
			{
				Test.AddError(FString::Printf(
					TEXT("%s frame %d: the anim node backend produced an extra curve %s of %f."),
					Context, Frame, *Pair.Key.ToString(), Pair.Value));
				return;
			}
		}
	}

	// A run where nothing was actually compared would pass silently, which is the failure mode this
	// whole test exists to rule out.
	Test.TestTrue(
		FString::Printf(TEXT("%s: bones were actually compared"), Context),
		NumComparedBones > 0);
}

/** Restores whichever backend was selected before a test ran. */
/**
 * Largest translation difference between two baked runs, over every frame and bone they share.
 *
 * Returns a negative value when the two runs had nothing comparable in them, so a caller can tell
 * "the poses matched" apart from "no pose was produced at all".
 */
static double MeasureLargestDelta(
	const TArray<AnimMixerBakeEvaluation::FBakeResult>& RunA,
	const TArray<AnimMixerBakeEvaluation::FBakeResult>& RunB)
{
	double Largest = -1.0;

	const int32 NumFrames = FMath::Min(RunA.Num(), RunB.Num());
	for (int32 Frame = 0; Frame < NumFrames; ++Frame)
	{
		if (!RunA[Frame].Pose.IsValid() || !RunB[Frame].Pose.IsValid())
		{
			continue;
		}

		const int32 NumBones = FMath::Min(
			RunA[Frame].Pose.LocalTransformsView.Num(), RunB[Frame].Pose.LocalTransformsView.Num());
		for (int32 Bone = 0; Bone < NumBones; ++Bone)
		{
			const double Delta = FVector::Distance(
				RunA[Frame].Pose.LocalTransformsView[Bone].GetTranslation(),
				RunB[Frame].Pose.LocalTransformsView[Bone].GetTranslation());

			Largest = FMath::Max(Largest, Delta);
		}
	}

	return Largest;
}

/** The same measurement over the first frame alone, for runs baked a single sample at a time. */
static double MeasureFirstFrameDelta(
	const TArray<AnimMixerBakeEvaluation::FBakeResult>& RunA,
	const TArray<AnimMixerBakeEvaluation::FBakeResult>& RunB)
{
	if (RunA.Num() == 0 || RunB.Num() == 0)
	{
		return -1.0;
	}

	return MeasureLargestDelta(
		TArray<AnimMixerBakeEvaluation::FBakeResult>({ RunA[0] }),
		TArray<AnimMixerBakeEvaluation::FBakeResult>({ RunB[0] }));
}

struct FScopedAnimOpCVar
{
	int32 Previous = 0;

	FScopedAnimOpCVar()
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(GUseAnimOpsCVarName))
		{
			Previous = CVar->GetInt();
		}
	}

	~FScopedAnimOpCVar()
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(GUseAnimOpsCVarName))
		{
			CVar->Set(Previous, ECVF_SetByCode);
		}
	}
};

} // namespace UE::MovieScene::Tests

#endif // WITH_DEV_AUTOMATION_TESTS
