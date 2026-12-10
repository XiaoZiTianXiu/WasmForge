// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "AnimGenOfflineCharacterContext.h"
#include "AnimGenOfflineFootContactCalibration.h"
#include "AnimGenOfflineGenerationTiming.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineGenerationJobData.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineRegistry.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineRetargetTask.h"
#include "AnimGenOfflineWorkerProcess.h"
#include "Channels/MovieSceneStringChannel.h"
#include "ISequencer.h"
#include "MovieScene.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "UObject/StrongObjectPtr.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflinePoseGeneratorEditor"

UAnimGenOfflinePoseGenerator* UAnimGenOfflinePoseGeneratorEditor::GetPoseGenerator() const
{
	return PoseGenerator;
}

void UAnimGenOfflinePoseGeneratorEditor::SetPoseGenerator(UAnimGenOfflinePoseGenerator* InPoseGenerator)
{
	PoseGenerator = InPoseGenerator;
}

void UAnimGenOfflinePoseGeneratorEditor::Init()
{
	if (PoseGenerator)
	{
		PoseGenerator->Init();
	}
}

USkeletalMesh* UAnimGenOfflinePoseGeneratorEditor::GetGenerationSkeletalMesh() const
{
	const UAnimGenOfflinePoseGenerator* Generator = GetPoseGenerator();
	if (!Generator)
	{
		return nullptr;
	}

	const FSoftObjectPath MeshPath = Generator->GetGenerationSkeletalMeshPath();
	if (MeshPath.IsNull())
	{
		return nullptr;
	}

	USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(MeshPath.TryLoad());
	if (!SkeletalMesh)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflinePoseGeneratorEditor::GetGenerationSkeletalMesh() - Generator {Generator} names a generation mesh at {MeshPath} but it could not be loaded.",
			Generator->GetClass()->GetName(), MeshPath.ToString());
	}

	return SkeletalMesh;
}

void UAnimGenOfflinePoseGeneratorEditor::UpdateBounds(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer)
{
	using namespace UE::AnimGenOffline;
	FBox NewBounds;

	if (!GetPoseGenerator())
	{
		return;
	}

	const TRange<FFrameNumber> Range = Section.GetRange();
	if (Range.IsDegenerate() || Range.IsEmpty() || !Range.HasLowerBound() || !Range.HasUpperBound())
	{
		GetPoseGenerator()->SetBounds(NewBounds);
		return;
	}

	const UMovieScene* MovieScene = Section.GetMovieScene();
	if (ensure(MovieScene))
	{
		AActor* Actor = FAnimGenOfflineEditorHelpers::FindActorForSection(Section, Sequencer);
		if (ensure(Actor))
		{
			const FFrameRate SampleRate(15, 1); // We use a low rate as we don't need it super accurate.
			TArray<FTransform> Transforms;
			TArray<FFrameNumber> FrameNumbers;
			FAnimGenOfflineHelpers::GenerateFrameNumbers(Range, SampleRate, MovieScene->GetTickResolution(), FrameNumbers);
			FAnimGenOfflineEditorHelpers::SampleActorTransforms(Actor, Sequencer, SampleRate, FrameNumbers, Transforms);

			for (int32 FrameIndex = 0; FrameIndex < Transforms.Num(); ++FrameIndex)
			{
				NewBounds += Transforms[FrameIndex].GetTranslation();
			}
		}
	}

	GetPoseGenerator()->SetBounds(NewBounds);
}

void UAnimGenOfflinePoseGeneratorEditor::Render(const FSceneView* View, const FViewport* Viewport, const FDebugDrawer& Drawer)
{
	// Base does nothing. Subclasses draw with the ready to use Drawer, for example
	// UDrawDebugLibrary::DrawDebugLine(Drawer, Start, End) or Drawer.DrawLines(Segments, Color, Thickness, true).
}

void UAnimGenOfflinePoseGeneratorEditor::CustomizeFootContactDetails(IDetailCategoryBuilder& Category, UAnimGenOfflineGeneratorSection& Section)
{
}

void UAnimGenOfflinePoseGeneratorEditor::GetGlobalSettingIds(TArray<FName>& OutSettingIds) const
{
	using namespace UE::AnimGenOffline;

	if (!PoseGenerator)
	{
		return;
	}

	const int32 NumIdsBeforeDrawToggles = OutSettingIds.Num();
	if (PoseGenerator->GetSupportsFootContacts())
	{
		OutSettingIds.Add(GlobalSettingIds::DrawFootContacts);
	}
	if (PoseGenerator->GetSupportsTargetPoses())
	{
		OutSettingIds.Add(GlobalSettingIds::DrawTargetPoses);
		OutSettingIds.Add(GlobalSettingIds::DrawTargetTransforms);
	}
	if (PoseGenerator->GetSupportsTrajectoryDrivenActor())
	{
		OutSettingIds.Add(GlobalSettingIds::DrawGeneratedTrajectory);
	}

	// The all-sections toggle only matters when at least one draw toggle is present.
	if (OutSettingIds.Num() > NumIdsBeforeDrawToggles)
	{
		OutSettingIds.Add(GlobalSettingIds::DrawAllSections);
	}
}

void UAnimGenOfflinePoseGeneratorEditor::ExtendActorTabMenu(FMenuBuilder& MenuBuilder,
                                                            const UE::AnimGenOffline::FAnimGenOfflineActorTabMenuContext& Context)
{
}

void UAnimGenOfflinePoseGeneratorEditor::OnActiveSectionChanged(UAnimGenOfflineGeneratorSection* NewSection,
                                                                TWeakPtr<ISequencer> InSequencer)
{
	// Default no-op. Subclasses override to react to selection changes (e.g. start or stop
	// live-preview sampling).
}

int32 UAnimGenOfflinePoseGeneratorEditor::GenerateFrameData(UAnimGenOfflineGeneratorSection& Section,
                                                            const FReferenceSkeleton& RefSkeleton,
                                                            ISequencer& Sequencer,
                                                            FAnimGenOfflineFrameData& OutFrameData)
{
	using namespace UE::AnimGenOffline;

	// Async-capable generators gather inputs, run the out-of-process worker (blocking here, for the
	// synchronous and batch callers), then finalize. The interactive path instead drives the worker
	// without blocking through the generation manager. Synchronous generators override this method.
	if (!SupportsAsyncGeneration())
	{
		ensureMsgf(false, TEXT("Override GenerateFrameData(), or SupportsAsyncGeneration() plus the phase methods."));
		return -1;
	}

	// The blocking path serves explicit user and batch generates, so pre-flight as interactive.
	if (!CanStartGeneration(/*bInteractive*/ true))
	{
		return -1;
	}

	FAnimGenOfflineInferenceInput Input;
	if (!GatherInputs(Section, RefSkeleton, Sequencer, Input, /*bCanReuseTrajectory*/ false))
	{
		return -1;
	}

	FAnimGenOfflineWorkerLaunchConfig Config;
	GetInferenceWorkerConfig(Config.WorkerScriptPath, Config.ExtraPythonPaths);

	FAnimGenOfflineWorkerPool* Pool = FAnimGenOfflineModule::GetWorkerPool();
	FAnimGenOfflineWorkerProcess* Worker = Pool != nullptr ? Pool->FindOrAddWorker(Config) : nullptr;
	if (!Worker)
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "GenerateFrameData() - The inference worker is unavailable.");
		return -1;
	}

	// This spin blocks the game thread, so the manager ticker cannot pump the pool. The callback
	// drains the other warm workers' pipes here so their Python processes never stall on stdout.
	FAnimGenOfflineInferenceOutput Output;
	const bool bWorkerSucceeded = Worker->RunBlocking(Config, Input, Output, [this, Pool]()
		{
			TickInference();
			Pool->PollAll();
		});
	if (!bWorkerSucceeded || !IsPythonSuccess(Output.ResultCode))
	{
		HandleGenerationError(Output);
		return -1;
	}

	return FinalizeFrameData(Section, RefSkeleton, Input, Output, OutFrameData);
}

bool UAnimGenOfflinePoseGeneratorEditor::SupportsAsyncGeneration() const
{
	return false;
}

bool UAnimGenOfflinePoseGeneratorEditor::CanStartGeneration(bool bInteractive)
{
	using namespace UE::AnimGenOffline;

	UAnimGenOfflinePoseGenerator* Generator = GetPoseGenerator();
	UAnimGenOfflineGeneratorSection* Section = Generator
		? Generator->GetTypedOuter<UAnimGenOfflineGeneratorSection>()
		: nullptr;
	if (!Section)
	{
		return true;
	}

	Section->UpdateGenerationWarnings();
	if (!Section->CanGenerateAnimation())
	{
		return false;
	}

	// Refuse before any sampling or worker submit when the character cannot be bridged to the generation
	// skeleton. Generating anyway would silently constrain the model at the wrong proportions. Authored
	// retargeters on both directions replace the auto pair entirely, so its failure no longer applies.
	const bool bHasBothOverrides =
		!Section->GetRetargeter().IsNull() && !Section->GetReverseRetargeter().IsNull();
	const FAnimGenOfflineRetargetPair* RetargetPair = GetRetargetPairForSection(*Section);
	if (!bHasBothOverrides && RetargetPair && !RetargetPair->bIsValid)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflinePoseGeneratorEditor::CanStartGeneration() - {Reason}", RetargetPair->FailureReason.ToString());

		if (bInteractive)
		{
			FAnimGenOfflineEditorHelpers::ShowNotification(
				LOCTEXT("RetargetUnavailableTitle", "Cannot retarget to this character"),
				RetargetPair->FailureReason,
				SNotificationItem::CS_Fail);
		}

		return false;
	}

	return true;
}

bool UAnimGenOfflinePoseGeneratorEditor::GatherInputs(UAnimGenOfflineGeneratorSection& Section,
                                                      const FReferenceSkeleton& RefSkeleton,
                                                      ISequencer& Sequencer,
                                                      FAnimGenOfflineInferenceInput& OutInput,
                                                      bool bCanReuseTrajectory)
{
	ensureMsgf(false, TEXT("GatherInputs() must be overridden by async-capable generators."));
	return false;
}

void UAnimGenOfflinePoseGeneratorEditor::GetInferenceWorkerConfig(FString& OutWorkerScriptPath, TArray<FString>& OutExtraPythonPaths) const
{
	ensureMsgf(false, TEXT("GetInferenceWorkerConfig() must be overridden by async-capable generators."));
	OutWorkerScriptPath.Reset();
	OutExtraPythonPaths.Reset();
}

int32 UAnimGenOfflinePoseGeneratorEditor::FinalizeFrameData(UAnimGenOfflineGeneratorSection& Section,
                                                            const FReferenceSkeleton& RefSkeleton,
                                                            const FAnimGenOfflineInferenceInput& Input,
                                                            const FAnimGenOfflineInferenceOutput& Output,
                                                            FAnimGenOfflineFrameData& OutFrameData)
{
	ensureMsgf(false, TEXT("FinalizeFrameData() must be overridden by async-capable generators."));
	return -1;
}

void UAnimGenOfflinePoseGeneratorEditor::TickInference()
{
	// Default no-op. Override to service worker side requests that need the editor process.
}

bool UAnimGenOfflinePoseGeneratorEditor::HandleGenerationError(const FAnimGenOfflineInferenceOutput& Output)
{
	return false;
}

FText UAnimGenOfflinePoseGeneratorEditor::GetStatusText(int32 StatusCode) const
{
	// Status codes are generator-defined, so the base class cannot interpret them.
	return FText();
}

UE::AnimGenOffline::EAnimGenOfflineGenerationStage UAnimGenOfflinePoseGeneratorEditor::GetGenerationStage(int32 StatusCode) const
{
	using namespace UE::AnimGenOffline;
	return StatusCode == 0 ? EAnimGenOfflineGenerationStage::Generating : EAnimGenOfflineGenerationStage::Preparing;
}

namespace UE::AnimGenOffline
{
	const TCHAR* LexToString(EAnimGenOfflineGenerationStage Stage)
	{
		switch (Stage)
		{
		case EAnimGenOfflineGenerationStage::Queued:
			return TEXT("queued");
		case EAnimGenOfflineGenerationStage::StartingWorker:
			return TEXT("starting_worker");
		case EAnimGenOfflineGenerationStage::Downloading:
			return TEXT("downloading");
		case EAnimGenOfflineGenerationStage::LoadingModel:
			return TEXT("loading_model");
		case EAnimGenOfflineGenerationStage::EncodingText:
			return TEXT("encoding_text");
		case EAnimGenOfflineGenerationStage::Generating:
			return TEXT("generating");
		case EAnimGenOfflineGenerationStage::Retargeting:
			return TEXT("retargeting");
		case EAnimGenOfflineGenerationStage::Baking:
			return TEXT("baking");
		case EAnimGenOfflineGenerationStage::Preparing:
			return TEXT("preparing");
		default:
			return TEXT("idle");
		}
	}
}

FText UAnimGenOfflinePoseGeneratorEditor::GetGenerationPhaseText(int32 StatusCode) const
{
	if (StatusCode == UE::AnimGenOffline::FAnimGenOfflineWorkerProcess::InitializingStatusCode)
	{
		return LOCTEXT("InitializingWorkerPhase", "Initializing...");
	}
	if (StatusCode != 0)
	{
		return FText::Format(
			LOCTEXT("InitializingGeneratorPhase", "Initializing {0}"),
			GetGeneratorDisplayName());
	}
	return LOCTEXT("GeneratingAnimationDataPhase", "Generating animation data");
}

FText UAnimGenOfflinePoseGeneratorEditor::GetStatusNotificationText(int32 StatusCode) const
{
	// Status codes are generator-defined, so the base class cannot interpret them.
	return FText();
}

bool UAnimGenOfflinePoseGeneratorEditor::ShouldShowStatusAsNotification(int32 StatusCode) const
{
	// Status codes are generator-defined, so the base class cannot interpret them.
	return false;
}

FText UAnimGenOfflinePoseGeneratorEditor::GetLoadPhaseNotificationTitle() const
{
	return LOCTEXT("LoadPhaseNotificationTitle", "Initializing animation model");
}

void UAnimGenOfflinePoseGeneratorEditor::PostGenerate(int32 ReturnCode)
{
	// Default no-op. Override in subclasses to react to the GenerateFrameData result
	// (e.g. show an error dialog on a specific failure code).
}

bool UAnimGenOfflinePoseGeneratorEditor::PrepareGeneration(const UAnimGenOfflineGeneratorSection& Section,
                                                           FFrameRate ModelFrameRate, const UMovieScene*& OutMovieScene, int32& OutNumFrames) const
{
	using namespace UE::AnimGenOffline;

	OutMovieScene = Section.GetTypedOuter<UMovieScene>();
	if (!OutMovieScene)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflinePoseGeneratorEditor::PrepareGeneration() - Section has no owning MovieScene!");
		return false;
	}

	const float DurationSeconds = Section.GetDurationInSeconds();
	if (DurationSeconds <= 0.0f)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflinePoseGeneratorEditor::PrepareGeneration() - Invalid duration ({Duration} seconds)!",
			DurationSeconds);
		return false;
	}

	// Authoritative frame count at the model rate via exact FFrameRate math, matching the trajectory count.
	OutNumFrames = FAnimGenOfflineHelpers::CalcNumFramesForRange(OutMovieScene, Section.GetRange(), ModelFrameRate);
	return true;
}

bool UAnimGenOfflinePoseGeneratorEditor::Generate(ISequencer& Sequencer)
{
	using namespace UE::AnimGenOffline;

	USkeletalMesh* GenerationMesh = ResolveGenerationMesh(Sequencer);
	if (!GenerationMesh)
	{
		return false;
	}

	UAnimGenOfflinePoseGenerator* CurrentPoseGenerator = GetPoseGenerator();
	if (CurrentPoseGenerator == nullptr)
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "UAnimGenOfflinePoseGeneratorEditor::Generate() - No pose generator has been set.");
		return false;
	}

	UAnimGenOfflineGeneratorSection* Section = CurrentPoseGenerator->GetTypedOuter<UAnimGenOfflineGeneratorSection>();
	if (Section == nullptr)
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "UAnimGenOfflinePoseGeneratorEditor::Generate() - The pose generator has no owning section.");
		return false;
	}

	Section->UpdateGenerationWarnings();
	if (!Section->CanGenerateAnimation())
	{
		return false;
	}

	FString CharacterIdentity;
	FText CharacterError;
	if (!FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(*Section, Sequencer, CharacterError) ||
		!FAnimGenOfflineCharacterContext::GetIdentity(*Section, Sequencer, CharacterIdentity, CharacterError))
	{
		return false;
	}

	// Mark the section and generator dirty so frame data and per-generation state revert on undo.
	// Set RF_Transactional first. Older assets may lack it, making Modify() a silent no-op.
	Section->Modify();
	CurrentPoseGenerator->SetFlags(RF_Transactional);
	CurrentPoseGenerator->Modify();

	// Keep the entry state aside: pre-flight failures return before writing into the mirror, and a
	// transient failure must not cost the section its previous data, only a success replaces it.
	FAnimGenOfflineFrameData PreviousFrameData = Section->GetFrameData();
	FAnimGenOfflineFootContactDebugData PreviousFootContacts = Section->GetFootContactDebugData();

	// Build the frame data buffer. Subclasses return 0 on success or a plugin-defined failure code.
	// PostGenerate is then called with that code so subclasses can react.
	const FReferenceSkeleton& RefSkeleton = GenerationMesh->GetSkeleton()->GetReferenceSkeleton();
	const int32 GenerateResult = GenerateFrameData(*Section, RefSkeleton, Sequencer, Section->GetFrameData());
	PostGenerate(GenerateResult);
	if (GenerateResult != 0 || !Section->GetFrameData().IsValid() ||
		!FAnimGenOfflineCharacterContext::MatchesIdentity(*Section, Sequencer, CharacterIdentity))
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflinePoseGeneratorEditor::Generate() - Failed to generate animation frame data for this section.");

		// Pre-flight failures never touched the mirror and a failed write scribbled on it, so putting
		// the entry state back covers both. The baked sequence was not written yet, so the section
		// stays fully consistent, with its stored variations intact.
		Section->SetFrameData(MoveTemp(PreviousFrameData));
		Section->SetFootContactDebugData(MoveTemp(PreviousFootContacts));
		return false;
	}

	Section->GetFrameData().CharacterIdentity = MoveTemp(CharacterIdentity);
	if (!ApplyFrameDataToAnimSequence(*Section, GenerationMesh, Sequencer))
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflinePoseGeneratorEditor::Generate() - Failed to bake the generated frame data into the anim sequence.");

		// Restore the entry data to match the animation that remains published after a failed bake.
		Section->SetFrameData(MoveTemp(PreviousFrameData));
		Section->SetFootContactDebugData(MoveTemp(PreviousFootContacts));
		return false;
	}

	// The fresh single result replaced the frame data mirror and the baked sequence, so variations of
	// an earlier batched generation are stale now and a later switch would resurrect old data.
	Section->ClearGeneratedVariations();
	return true;
}

USkeletalMesh* UAnimGenOfflinePoseGeneratorEditor::ResolveGenerationMesh(ISequencer& Sequencer) const
{
	using namespace UE::AnimGenOffline;

	if (!GetPoseGenerator())
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "UAnimGenOfflinePoseGeneratorEditor::ResolveGenerationMesh() - No pose generator has been set.");
		return nullptr;
	}

	UAnimGenOfflineGeneratorSection* Section = GetPoseGenerator()->GetTypedOuter<UAnimGenOfflineGeneratorSection>();
	if (!Section)
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "UAnimGenOfflinePoseGeneratorEditor::ResolveGenerationMesh() - Failed to find section.");
		return nullptr;
	}

	const USkeletalMeshComponent* SkeletalMeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(Section, Sequencer);
	if (!SkeletalMeshComponent)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflinePoseGeneratorEditor::ResolveGenerationMesh() - Failed to find a Skeletal Mesh Component for our AnimGenOffline section. Is the AnimGenOffline track a child of an actor with skeletal mesh?");
		return nullptr;
	}

	USkeletalMesh* SkeletalMesh = SkeletalMeshComponent->GetSkeletalMeshAsset();
	USkeletalMesh* GenerationMesh = GetGenerationSkeletalMesh();
	if (!SkeletalMesh && !GenerationMesh)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflinePoseGeneratorEditor::ResolveGenerationMesh() - The skeletal mesh component has no skeletal mesh asset set up.");
		return nullptr;
	}

	if (!GenerationMesh)
	{
		GenerationMesh = SkeletalMesh;
	}

	if (!GenerationMesh->GetSkeleton())
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflinePoseGeneratorEditor::ResolveGenerationMesh() - Failed to find skeleton to use during generation.");
		return nullptr;
	}

	return GenerationMesh;
}

namespace
{
	void UpdateFootContactDirections(
		UAnimGenOfflineGeneratorSection& Section,
		ISequencer& Sequencer,
		const UAnimSequence& Animation,
		const TArray<FTransform>& Trajectory)
	{
		using namespace UE::AnimGenOffline;
		FAnimGenOfflineFootContactDebugData ContactData = Section.GetFootContactDebugData();
		if (!ContactData.IsValid() || ContactData.GetNumFootPairs() == 0)
		{
			return;
		}
		ContactData.ResetWorldDirections();
		if (USkeletalMesh* CharacterMesh = GetCharacterSkeletalMesh(Section, Sequencer))
		{
			TArray<FName> ContactBoneNames;
			ContactBoneNames.SetNum(ContactData.GetNumContactPoints());
			for (int32 PointIndex = 0; PointIndex < ContactBoneNames.Num(); ++PointIndex)
			{
				ContactBoneNames[PointIndex] = ResolveCharacterBoneName(
					Section, Sequencer, ContactData.GetContactPoint(PointIndex).Name);
			}
			CaptureFootContactDirections(*CharacterMesh, Animation, ContactBoneNames, Trajectory, ContactData);
		}
		Section.SetFootContactDebugData(MoveTemp(ContactData));
	}

	// Captured character feet use the trajectory from the same bake, even before its frame data is published.
	// This places markers on the retargeted feet instead of the generation skeleton.
	void UpdateFootContactPositionsFromCapture(UAnimGenOfflineGeneratorSection& Section,
	                                           const UE::AnimGenOffline::FAnimGenOfflineRetargetBoneCapture& BoneCapture,
	                                           const TArray<int32>& CapturedContactPoints,
	                                           const TArray<FTransform>& TrajectoryTransforms)
	{
		if (CapturedContactPoints.IsEmpty())
		{
			return;
		}

		FAnimGenOfflineFootContactDebugData FootContactData = Section.GetFootContactDebugData();
		const int32 NumContactFrames = FootContactData.GetNumFrames();
		if (TrajectoryTransforms.Num() < NumContactFrames)
		{
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"UpdateFootContactPositionsFromCapture() - Trajectory holds {NumTrajectory} frames but the contact data covers {NumContact}, so the markers keep the generation skeleton positions.",
				TrajectoryTransforms.Num(), NumContactFrames);
			return;
		}

		// The capture arrays are parallel to the requested points, but the bake owns their sizing, so
		// a short outer array must be treated as a failed capture rather than trusted blindly.
		if (BoneCapture.ComponentSpacePositions.Num() < CapturedContactPoints.Num())
		{
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"UpdateFootContactPositionsFromCapture() - The bake returned {NumCaptured} capture arrays for {NumRequested} requested points, so the markers keep the generation skeleton positions.",
				BoneCapture.ComponentSpacePositions.Num(), CapturedContactPoints.Num());
			return;
		}

		TArray<FVector> DenseWorldPositions;
		DenseWorldPositions.SetNumUninitialized(NumContactFrames);
		bool bAnyPointUpdated = false;
		for (int32 CaptureIndex = 0; CaptureIndex < CapturedContactPoints.Num(); ++CaptureIndex)
		{
			// An empty array means the bake could not find the bone on the target skeleton, or baked
			// a sequence without sampled frames. A shorter non-empty array means the bake produced
			// fewer frames than the contact data covers.
			const TArray<FVector>& ComponentPositions = BoneCapture.ComponentSpacePositions[CaptureIndex];
			if (ComponentPositions.Num() < NumContactFrames)
			{
				if (!ComponentPositions.IsEmpty())
				{
					UE_LOGFMT(LogAnimGenOffline, Warning,
						"UpdateFootContactPositionsFromCapture() - The bake captured {NumCaptured} frames but the contact data covers {NumContact}, so the marker keeps the generation skeleton positions.",
						ComponentPositions.Num(), NumContactFrames);
				}
				continue;
			}

			for (int32 FrameIndex = 0; FrameIndex < NumContactFrames; ++FrameIndex)
			{
				DenseWorldPositions[FrameIndex] = TrajectoryTransforms[FrameIndex].TransformPosition(ComponentPositions[FrameIndex]);
			}
			bAnyPointUpdated |= FootContactData.SetWorldPositions(CapturedContactPoints[CaptureIndex], DenseWorldPositions);
		}

		if (bAnyPointUpdated)
		{
			Section.SetFootContactDebugData(MoveTemp(FootContactData));
		}
	}
}

bool UAnimGenOfflinePoseGeneratorEditor::ApplyFrameDataToAnimSequence(UAnimGenOfflineGeneratorSection& Section,
                                                                      USkeletalMesh* GenerationMesh,
                                                                      ISequencer& Sequencer,
                                                                      bool bApplyTrajectoryToActor) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_ApplyFrameData);
	UE::AnimGenOffline::FAnimGenOfflineGenerationTiming Timing(TEXT("AnimGenOffline_ApplyFrameData"));

	using namespace UE::AnimGenOffline;

	FText CharacterError;
	if (GenerationMesh == nullptr || !Section.GetFrameData().IsValid() ||
		!FAnimGenOfflineCharacterContext::ValidateFrameData(Section, Sequencer, Section.GetFrameData(), CharacterError))
	{
		return false;
	}

	FAnimGenOfflineFrameData FrameData = Section.GetFrameData();
	TSharedPtr<FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe> RetargetContext;
	FText RetargetError;
	const EAnimGenOfflineRetargetPreparationResult PreparationResult = PrepareFrameDataRetargetTask(
		Section, Sequencer, FrameData, Section.GetFootContactDebugData(), RetargetContext, RetargetError);
	Timing.RecordStage(TEXT("PrepareRetargetTask"));
	if (PreparationResult == EAnimGenOfflineRetargetPreparationResult::Failed)
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "Failed to prepare generated animation: {Error}", RetargetError.ToString());
		return false;
	}
	if (PreparationResult == EAnimGenOfflineRetargetPreparationResult::Ready)
	{
		ExecuteRetargetTask(RetargetContext.ToSharedRef());
		return CommitFrameDataRetargetTask(Section, Sequencer, *RetargetContext, bApplyTrajectoryToActor);
	}

	FText IdentityError;
	if (!FAnimGenOfflineCharacterContext::ValidateFrameData(Section, Sequencer, FrameData, IdentityError))
	{
		return false;
	}
	TStrongObjectPtr<UAnimSequence> AnimSequence(NewObject<UAnimSequence>(&Section));
	FAnimGenOfflineEditorHelpers::ApplyHighFidelityCompressionSettings(*AnimSequence);
	Timing.RecordStage(TEXT("CreateAndCompressionSettings"));
	USkeletalMesh* OutputMesh = Section.HasExplicitMainMesh() ? GetCharacterSkeletalMesh(Section, Sequencer) : GenerationMesh;
	if (!OutputMesh)
	{
		return false;
	}
	FrameData.ToAnimSequence(OutputMesh, *AnimSequence);
	Timing.RecordStage(TEXT("PopulateAnimation"));

	// Finish compression before Sequencer samples this sequence. A UAnimSequence returns the reference pose
	// while compressed data is building, so async compression can flash or persist a T-pose.
	AnimSequence->WaitOnExistingCompression();
	Timing.RecordStage(TEXT("WaitOnExistingCompression"));

	if (Section.HasExplicitMainMesh() && bApplyTrajectoryToActor &&
		!FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(Section, Sequencer))
	{
		return false;
	}

	UpdateFootContactDirections(Section, Sequencer, *AnimSequence, FrameData.GetTrajectoryTransforms());

	// Record which character the sequence now holds animation for. Swapping the character's mesh in
	// Sequencer leaves it on the old skeleton, and this is what makes that detectable afterwards.
	if (USkeletalMesh* CharacterMesh = GetCharacterSkeletalMesh(Section, Sequencer))
	{
		Section.SetRetargetedCharacterMesh(CharacterMesh);
	}

	// The bake writes whatever the frame data mirrors, so the sequence now holds the active variation.
	// The recorded index is non-transactional, so an undo cannot rewind it along with the active one.
	Section.SetBakedVariationIndex(Section.GetActiveVariationIndex());

	// When the trajectory holds the generated root motion, mirror it onto the actor's transform track so
	// the actor travels with the animation. Failures only cost the actor keys, never the bake, and log.
	if (bApplyTrajectoryToActor && !Section.HasExplicitMainMesh())
	{
		FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(Section, Sequencer);
	}

	Section.SetAnimSequence(*AnimSequence, FrameData.CharacterIdentity);
	Timing.RecordStage(TEXT("PublishAndApplyTrajectory"));
	return true;
}

UE::AnimGenOffline::EAnimGenOfflineRetargetPreparationResult
UAnimGenOfflinePoseGeneratorEditor::PrepareFrameDataRetargetTask(
	UAnimGenOfflineGeneratorSection& Section,
	ISequencer& Sequencer,
	FAnimGenOfflineFrameData& FrameData,
	const FAnimGenOfflineFootContactDebugData& FootContactData,
	TSharedPtr<UE::AnimGenOffline::FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe>& OutContext,
	FText& OutError) const
{
	using namespace UE::AnimGenOffline;

	if (!FAnimGenOfflineCharacterContext::ValidateFrameData(Section, Sequencer, FrameData, OutError))
	{
		return EAnimGenOfflineRetargetPreparationResult::Failed;
	}
	UIKRetargeter* Retargeter = ResolveForwardRetargeter(Section, Sequencer, OutError);
	if (Retargeter == nullptr)
	{
		return OutError.IsEmpty()
			? EAnimGenOfflineRetargetPreparationResult::NotRequired
			: EAnimGenOfflineRetargetPreparationResult::Failed;
	}

	TArray<FName> CaptureBoneNames;
	TArray<int32> CapturedContactPoints;
	if (FootContactData.IsValid())
	{
		const int32 NumContactPoints = FootContactData.GetNumContactPoints();
		CaptureBoneNames.Reserve(NumContactPoints);
		CapturedContactPoints.Reserve(NumContactPoints);
		for (int32 PointIndex = 0; PointIndex < NumContactPoints; ++PointIndex)
		{
			const FName ContactBoneName = FootContactData.GetContactPoint(PointIndex).Name;
			const FName CharacterBoneName = ResolveCharacterBoneName(Section, Sequencer, ContactBoneName);
			if (CharacterBoneName.IsNone())
			{
				continue;
			}

			CaptureBoneNames.Add(CharacterBoneName);
			CapturedContactPoints.Add(PointIndex);
		}
	}

	return PrepareRetargetTask(
		MoveTemp(FrameData),
		Retargeter,
		MoveTemp(CaptureBoneNames),
		MoveTemp(CapturedContactPoints),
		OutContext,
		OutError,
		FAnimGenOfflineEditorHelpers::GetGenerationSkeletalMesh(Section),
		GetCharacterSkeletalMesh(Section, Sequencer));
}

bool UAnimGenOfflinePoseGeneratorEditor::CommitFrameDataRetargetTask(
	UAnimGenOfflineGeneratorSection& Section,
	ISequencer& Sequencer,
	const UE::AnimGenOffline::FAnimGenOfflineRetargetTaskContext& Context,
	bool bApplyTrajectoryToActor) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_CommitFrameDataRetarget);
	UE::AnimGenOffline::FAnimGenOfflineGenerationTiming Timing(TEXT("AnimGenOffline_CommitFrameDataRetarget"));

	using namespace UE::AnimGenOffline;

	FText IdentityError;
	if (!FAnimGenOfflineCharacterContext::ValidateFrameData(Section, Sequencer, Context.SourceFrameData, IdentityError))
	{
		return false;
	}
	TStrongObjectPtr<UAnimSequence> AnimSequence(NewObject<UAnimSequence>(&Section));
	FAnimGenOfflineEditorHelpers::ApplyHighFidelityCompressionSettings(*AnimSequence);
	Timing.RecordStage(TEXT("CreateAndCompressionSettings"));

	if (!CommitRetargetTask(*AnimSequence, Context))
	{
		return false;
	}

	// Finish compression before publishing the retargeted animation to the section and Sequencer.
	Timing.RecordStage(TEXT("BuildTargetAnimation"));
	AnimSequence->WaitOnExistingCompression();
	Timing.RecordStage(TEXT("WaitOnExistingCompression"));

	if (Section.HasExplicitMainMesh() && bApplyTrajectoryToActor &&
		!FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(Section, Sequencer, &Context.SourceFrameData))
	{
		return false;
	}

	UpdateFootContactPositionsFromCapture(Section, Context.BoneCapture, Context.CapturedContactPoints,
		Context.SourceFrameData.GetTrajectoryTransforms());
	UpdateFootContactDirections(Section, Sequencer, *AnimSequence, Context.SourceFrameData.GetTrajectoryTransforms());

	if (USkeletalMesh* CharacterMesh = GetCharacterSkeletalMesh(Section, Sequencer))
	{
		Section.SetRetargetedCharacterMesh(CharacterMesh);
	}

	Section.SetBakedVariationIndex(Section.GetActiveVariationIndex());
	if (bApplyTrajectoryToActor && !Section.HasExplicitMainMesh())
	{
		FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(
			Section,
			Sequencer,
			&Context.SourceFrameData);
	}

	Section.SetAnimSequence(*AnimSequence, Context.SourceFrameData.CharacterIdentity);
	Timing.RecordStage(TEXT("PublishAndApplyTrajectory"));
	return true;
}

FText UAnimGenOfflinePoseGeneratorEditor::GetGeneratorSectionDescription() const
{
	UAnimGenOfflinePoseGenerator* Generator = GetPoseGenerator();
	if (Generator == nullptr || !Generator->GetSupportsAnimDescription())
	{
		return FText();
	}
	const FString& Description = Generator->GetAnimDescription();
	if (!Description.IsEmpty())
	{
		return FText::FromString(Description);
	}
	const FMovieSceneStringChannel* Keys = Generator->GetSupportsAnimDescriptionKeys() ? Generator->GetAnimDescriptionKeys() : nullptr;
	if (Keys != nullptr)
	{
		for (const FString& KeyText : Keys->GetData().GetValues())
		{
			if (!KeyText.IsEmpty())
			{
				return LOCTEXT("GeneratorDescriptionKeyframed", "(Keyframed Anim Description)");
			}
		}
	}
	return FText::FromString(Generator->GetDefaultAnimDescription());
}

FText UAnimGenOfflinePoseGeneratorEditor::GetGeneratorDisplayName() const
{
	const UAnimGenOfflinePoseGenerator* Generator = GetPoseGenerator();
	return Generator
		? Generator->GetClass()->GetDisplayNameText()
		: GetClass()->GetDisplayNameText();
}

bool UAnimGenOfflinePoseGeneratorEditor::AddGenerationReportFacts(FJsonObject& OutFacts) const
{
	return false;
}

#undef LOCTEXT_NAMESPACE
