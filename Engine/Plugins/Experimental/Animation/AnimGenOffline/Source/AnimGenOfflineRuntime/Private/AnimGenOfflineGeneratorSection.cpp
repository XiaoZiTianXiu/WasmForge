// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineCharacterCondition.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineGeneratorComponentTypes.h"
#include "AnimGenOfflineLog.h"
#include "AnimMixerComponentTypes.h"
#include "Logging/StructuredLog.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "MovieSceneTracksComponentTypes.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "EvaluationVM/EvaluationVM.h"
#include "EvaluationVM/Tasks/DecompressionTools.h"
#include "AnimGenOfflineVersion.h"
#include "AnimGenOfflineGeneratorChangeReport.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineMovementSource.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Channels/MovieSceneStringChannel.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UnrealType.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineGeneratorSection)

#define LOCTEXT_NAMESPACE "AnimGenOfflineGeneratorSection"

UAnimGenOfflineGeneratorSection::UAnimGenOfflineGeneratorSection(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	BlendType = EMovieSceneBlendType::Absolute;
	EvalOptions.CompletionMode = EMovieSceneCompletionMode::RestoreState;

	const UMovieSceneSequence* OuterSequence = GetTypedOuter<UMovieSceneSequence>();
	if (OuterSequence && OuterSequence->GetMovieScene())
	{
		const FFrameRate TickResolution = OuterSequence->GetMovieScene()->GetTickResolution();
		const FFrameRate DisplayRate = OuterSequence->GetMovieScene()->GetDisplayRate();
		const FFrameTime EndTime = ConvertFrameTime(FFrameTime(5), DisplayRate, TickResolution);
		SectionRange.Value = TRange<FFrameNumber>(FFrameNumber(0), EndTime.FrameNumber);
	}

	MixedAnimationTarget = TInstancedStruct<FMovieSceneMixedAnimationTarget>::Make();
	UAnimGenOfflineGeneratorSection::CacheChannelProxy();
}

void UAnimGenOfflineGeneratorSection::Serialize(FArchive& Ar)
{
#if WITH_EDITORONLY_DATA
	UAnimGenOfflinePoseGenerator* PoseGeneratorBackup = PoseGenerator;
	UAnimGenOfflineTrajectoryGenerator* TrajectoryGeneratorBackup = TrajectoryGenerator;
	const FSoftObjectPath OutputAssetBackup = OutputAsset;
#endif

	// Scope guard: restore any backed up stripped data on exit.
	bool bProcessedDataOnCook = false;
	ON_SCOPE_EXIT
		{
			if (bProcessedDataOnCook)
			{
#if WITH_EDITORONLY_DATA
				PoseGenerator = PoseGeneratorBackup;
				TrajectoryGenerator = TrajectoryGeneratorBackup;
				PoseGeneratorBackup = nullptr;
				TrajectoryGeneratorBackup = nullptr;
#endif
			}

#if WITH_EDITORONLY_DATA
			if (Ar.IsSaving() && Ar.IsPersistent())
			{
				OutputAsset = OutputAssetBackup;
			}
#endif
		};

	// Strip out the pose and trajectory generators on cook. The values were already captured at the top of the function.
#if WITH_EDITOR
	if (Ar.IsSaving() && Ar.IsCooking())
	{
		bProcessedDataOnCook = true;
		PoseGenerator = nullptr;
		TrajectoryGenerator = nullptr;
	}
#endif

	// Only mirror into the path on a package save. The transaction buffer also saves, and the recorded
	// bytes would keep an empty OutputAsset that undo then restores.
#if WITH_EDITORONLY_DATA
	if (Ar.IsSaving() && Ar.IsPersistent())
	{
		OutputAssetPath = OutputAsset.ToString();
		OutputAsset.Reset();
	}
#endif

	Super::Serialize(Ar);
	Ar.UsingCustomVersion(UE::AnimGenOffline::FAnimGenOfflineVersion::GUID);
}

#if WITH_EDITOR
bool UAnimGenOfflineGeneratorSection::Modify(bool bAlwaysMarkDirty)
{
	const bool bSavedToTransactionBuffer = Super::Modify(bAlwaysMarkDirty);

#if WITH_EDITORONLY_DATA
	// Sequencer resolves the owner of every registered channel to this section, so a key add, move, delete,
	// paste or key editor edit never reaches the generator that stores the channel. Record it here as well.
	if (PoseGenerator)
	{
		// Older assets and generators created with NewObject may lack RF_Transactional, which makes Modify do nothing.
		PoseGenerator->SetFlags(RF_Transactional);
		PoseGenerator->Modify(bAlwaysMarkDirty);
	}
#endif

	return bSavedToTransactionBuffer;
}
#endif

void UAnimGenOfflineGeneratorSection::PostLoad()
{
	Super::PostLoad();
	if (HasExplicitMainMesh() && AnimSequence && !AnimSequenceCharacterIdentity.IsEmpty())
	{
		UAnimGenOfflineCharacterCondition::Install(*this, *this, AnimSequenceCharacterIdentity);
	}
	OutputAsset = OutputAssetPath;

#if WITH_EDITORONLY_DATA
	// Clamp the separately serialized active index against Variations and refresh mirrored data if the index changes.
	// PostLoad retains the saved animation. A changed selection requires another bake before it matches the restored mirror.
	if (Variations.IsEmpty())
	{
		ActiveVariationIndex = 0;
		BakedVariationIndex = 0;
	}
	else
	{
		const int32 ClampedVariationIndex = FMath::Clamp(ActiveVariationIndex, 0, Variations.Num() - 1);
		if (ClampedVariationIndex != ActiveVariationIndex)
		{
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"UAnimGenOfflineGeneratorSection::PostLoad() - Active variation index {ActiveVariationIndex} is outside the {NumVariations} stored variations of '{SectionName}'. Clamping to {ClampedVariationIndex}, switch variations or regenerate to re-bake the animation.",
				ActiveVariationIndex, Variations.Num(), GetName(), ClampedVariationIndex);
			ActiveVariationIndex = ClampedVariationIndex;
			FrameData = Variations[ClampedVariationIndex].FrameData;
			FootContactDebugData = Variations[ClampedVariationIndex].FootContactDebugData;

			// The selected variation no longer matches the stored animation. Clear its bake index so the picker can bake it again.
			BakedVariationIndex = INDEX_NONE;
		}
		else if (!Variations.IsValidIndex(BakedVariationIndex))
		{
			BakedVariationIndex = INDEX_NONE;
		}
	}
#endif

	CacheChannelProxy();
#if WITH_EDITOR
	UpdateGenerationWarnings();
#endif
}

#if WITH_EDITOR
void UAnimGenOfflineGeneratorSection::SetNeedsRegenerate(bool bInNeedsRegenerate)
{
	bNeedsRegenerate = bInNeedsRegenerate;
	if (bInNeedsRegenerate)
	{
		InputEditSerial++;
		UpdateGenerationWarnings();
	}
}

FAnimGenOfflineMainMeshConfigurationState UAnimGenOfflineGeneratorSection::CaptureMainMeshConfiguration() const
{
	FAnimGenOfflineMainMeshConfigurationState State;
	State.MainMeshBinding = MainMeshBinding;
	State.MainMeshLocator = MainMeshLocator;
	State.MainMeshToActor = MainMeshToActor;
	State.InputEditSerial = InputEditSerial;
	State.bHasExplicitMainMesh = bHasExplicitMainMesh;
	State.bMainMeshRequiresBake = bMainMeshRequiresBake;
	State.bNeedsRegenerate = bNeedsRegenerate;
	return State;
}

void UAnimGenOfflineGeneratorSection::RestoreMainMeshConfiguration(const FAnimGenOfflineMainMeshConfigurationState& State)
{
	MainMeshBinding = State.MainMeshBinding;
	MainMeshLocator = State.MainMeshLocator;
	MainMeshToActor = State.MainMeshToActor;
	InputEditSerial = State.InputEditSerial;
	bHasExplicitMainMesh = State.bHasExplicitMainMesh;
	bMainMeshRequiresBake = State.bMainMeshRequiresBake;
	bNeedsRegenerate = State.bNeedsRegenerate;
	UpdateGenerationWarnings();
	MarkAsChanged();
}

void UAnimGenOfflineGeneratorSection::UpdateGenerationWarnings()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_UpdateGenerationWarnings);
	GenerationWarnings.Reset();
	bGenerationBlocked = false;
	if (PoseGenerator)
	{
		PoseGenerator->AnalyzeWarnings(*this, GenerationWarnings);
	}
	if (GenerationWarnings.IsEmpty())
	{
		GenerationWarningText = FText::GetEmpty();
		return;
	}
	TArray<FText> Messages;
	Messages.Reserve(GenerationWarnings.Num());
	for (const FAnimGenOfflineGenerationWarning& Warning : GenerationWarnings)
	{
		bGenerationBlocked |= Warning.bBlocksGeneration;
		Messages.Add(Warning.Message);
	}
	GenerationWarningText = FText::Join(FText::FromString(TEXT("\n")), Messages);
}

TConstArrayView<FAnimGenOfflineGenerationWarning> UAnimGenOfflineGeneratorSection::GetGenerationWarnings() const
{
	return GenerationWarnings;
}

const FText& UAnimGenOfflineGeneratorSection::GetGenerationWarningText() const
{
	return GenerationWarningText;
}

FText UAnimGenOfflineGeneratorSection::GetChannelWarningText(FName ChannelName) const
{
	if (ChannelName.IsNone())
	{
		return FText::GetEmpty();
	}
	TArray<FText> Messages;
	for (const FAnimGenOfflineGenerationWarning& Warning : GenerationWarnings)
	{
		if (Warning.ChannelName == ChannelName)
		{
			Messages.Add(Warning.Message);
		}
	}
	return Messages.IsEmpty() ? FText::GetEmpty() : FText::Join(FText::FromString(TEXT("\n")), Messages);
}

bool UAnimGenOfflineGeneratorSection::HasChannelWarning(FName ChannelName) const
{
	return !ChannelName.IsNone() && GenerationWarnings.ContainsByPredicate([ChannelName](const FAnimGenOfflineGenerationWarning& Warning)
		{
			return Warning.ChannelName == ChannelName && !Warning.Message.IsEmpty();
		});
}

bool UAnimGenOfflineGeneratorSection::CanGenerateAnimation() const
{
	return PoseGenerator != nullptr && !bGenerationBlocked;
}

void UAnimGenOfflineGeneratorSection::PreEditChange(FProperty* PropertyAboutToChange)
{
	Super::PreEditChange(PropertyAboutToChange);
	if (PropertyAboutToChange != nullptr && PropertyAboutToChange->GetFName() == GetPoseGeneratorPropertyName())
	{
		PoseGeneratorBeforeChange = PoseGenerator.Get();
		bHasPoseGeneratorBeforeChange = true;
	}
}

void UAnimGenOfflineGeneratorSection::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FProperty* Property = PropertyChangedEvent.Property;
	if (!Property)
	{
		return;
	}

	if (Property->GetFName() == GetPoseGeneratorPropertyName())
	{
		CarryOverFromPreviousPoseGenerator();
		CacheChannelProxy();
	}
	else
	{
		// An edit inside the generator also announces the pose generator property first. It replaces nothing.
		PoseGeneratorBeforeChange.Reset();
		bHasPoseGeneratorBeforeChange = false;
	}

	UpdateGenerationWarnings();
	OnPostEditChangeProperty().Broadcast(PropertyChangedEvent);
}

void UAnimGenOfflineGeneratorSection::PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent)
{
	// Edits inside PoseGenerator arrive with the property chain head pointing at PoseGenerator.
	// Use the edited leaf to distinguish nested property changes from generator replacement.
	const FEditPropertyChain::TDoubleLinkedListNode* HeadNode = PropertyChangedEvent.PropertyChain.GetHead();
	const FEditPropertyChain::TDoubleLinkedListNode* TailNode = PropertyChangedEvent.PropertyChain.GetTail();
	if (HeadNode && TailNode && HeadNode != TailNode
		&& HeadNode->GetValue() && HeadNode->GetValue()->GetFName() == GetPoseGeneratorPropertyName())
	{
		FProperty* LeafProperty = TailNode->GetValue();
		FProperty* MemberProperty = HeadNode->GetNextNode() ? HeadNode->GetNextNode()->GetValue() : LeafProperty;
		PropertyChangedEvent.Property = LeafProperty;
		PropertyChangedEvent.MemberProperty = MemberProperty;
		PropertyChangedEvent.PropertyChain.SetActivePropertyNode(LeafProperty);
		PropertyChangedEvent.PropertyChain.SetActiveMemberPropertyNode(MemberProperty);
	}

	Super::PostEditChangeChainProperty(PropertyChangedEvent);
}

void UAnimGenOfflineGeneratorSection::PostEditUndo()
{
	Super::PostEditUndo();
#if WITH_EDITORONLY_DATA
	++TargetPoseDataSerial;
#endif
	if (HasExplicitMainMesh() && AnimSequence && !AnimSequenceCharacterIdentity.IsEmpty())
	{
		UAnimGenOfflineCharacterCondition::Install(*this, *this, AnimSequenceCharacterIdentity);
	}

#if WITH_EDITORONLY_DATA
	ReconciledTargetChannelKeys.Reset();

	// Restore a missing export target from the saved output path after undo, using the same recovery as PostLoad.
	if (OutputAsset.IsNull() && !OutputAssetPath.IsEmpty())
	{
		OutputAsset = OutputAssetPath;
	}
#endif
	UpdateGenerationWarnings();
}
#endif

EMovieSceneChannelProxyType UAnimGenOfflineGeneratorSection::CacheChannelProxy()
{
	FMovieSceneChannelProxyData Channels;

	// Always add a weight channel.
#if WITH_EDITOR
	FMovieSceneChannelMetaData MetaData("Weight", LOCTEXT("WeightChannelName", "Weight"));
	MetaData.bCanCollapseToTrack = false;
	Channels.Add(Weight, MetaData, TMovieSceneExternalValue<float>());
#else
	Channels.Add(Weight);
#endif

	// The keys channel of the anim description comes first, then the channels the generator registers itself.
#if WITH_EDITORONLY_DATA
	if (PoseGenerator)
	{
		PoseGenerator->RegisterAnimDescriptionChannel(Channels);
		PoseGenerator->RegisterChannels(Channels);
	}
#endif

	ChannelProxy = MakeShared<FMovieSceneChannelProxy>(MoveTemp(Channels));
	return EMovieSceneChannelProxyType::Dynamic;
}

#if WITH_EDITOR
UAnimGenOfflinePoseGenerator* UAnimGenOfflineGeneratorSection::GetPoseGenerator() const
{
	return PoseGenerator.Get();
}

UAnimGenOfflineTrajectoryGenerator* UAnimGenOfflineGeneratorSection::GetTrajectoryGenerator() const
{
	return TrajectoryGenerator.Get();
}

void UAnimGenOfflineGeneratorSection::SetSourceCharacterFavoriteId(FName InFavoriteId)
{
	Modify();
	SourceCharacterFavoriteId = InFavoriteId;
}

FName UAnimGenOfflineGeneratorSection::GetSourceCharacterFavoriteId() const
{
	return SourceCharacterFavoriteId;
}
#endif

UAnimSequence* UAnimGenOfflineGeneratorSection::GetAnimSequence() const
{
	return AnimSequence.Get();
}

const FString& UAnimGenOfflineGeneratorSection::GetAnimSequenceCharacterIdentity() const
{
	return AnimSequenceCharacterIdentity;
}

UMovieScene* UAnimGenOfflineGeneratorSection::GetMovieScene() const
{
	// The outer chain reaches the movie scene whether or not the owning track has an object binding.
	return GetTypedOuter<UMovieScene>();
}

float UAnimGenOfflineGeneratorSection::GetDurationInSeconds() const
{
	const TRange<FFrameNumber> Range = GetRange();
	if (!GetMovieScene() || !Range.HasLowerBound() || !Range.HasUpperBound())
	{
		return -1.0f;
	}

	const int32 StartFrame = Range.GetLowerBoundValue().Value;
	const int32 EndFrame = Range.GetUpperBoundValue().Value;
	const int32 DurationInFrames = EndFrame - StartFrame;

	return GetMovieScene()->GetTickResolution().AsSeconds(DurationInFrames);
}

bool UAnimGenOfflineGeneratorSection::GetIncludeInBatchExport() const
{
	return bIncludeInBatchExport;
}

bool UAnimGenOfflineGeneratorSection::GetExportStartAtOrigin() const
{
	return bStartAtOrigin;
}

const FSoftObjectPath& UAnimGenOfflineGeneratorSection::GetExportOutputAssetPath() const
{
	return OutputAsset;
}

const FString& UAnimGenOfflineGeneratorSection::GetOutputAssetPath() const
{
	return OutputAssetPath;
}

void UAnimGenOfflineGeneratorSection::CreateAnimSequence()
{
	if (!AnimSequence)
	{
		AnimSequence = NewObject<UAnimSequence>(this);
	}
}

void UAnimGenOfflineGeneratorSection::SetAnimSequence(UAnimSequence& InAnimSequence)
{
#if WITH_EDITORONLY_DATA
	SetAnimSequence(InAnimSequence, FrameData.CharacterIdentity);
#else
	SetAnimSequence(InAnimSequence, FString());
#endif
}

void UAnimGenOfflineGeneratorSection::SetAnimSequence(UAnimSequence& InAnimSequence, const FString& CharacterIdentity)
{
	check(IsInGameThread());
	check(InAnimSequence.GetOuter() == this);
#if WITH_EDITOR
	check(!InAnimSequence.IsCompressedDataOutOfDate());
#endif
#if WITH_EDITOR
	UAnimSequence* PreviousAnimation = AnimSequence;
#endif
	bMainMeshRequiresBake = false;
	AnimSequenceCharacterIdentity = CharacterIdentity;
	if (HasExplicitMainMesh())
	{
		UAnimGenOfflineCharacterCondition::Install(*this, *this, AnimSequenceCharacterIdentity);
	}
	AnimSequence = &InAnimSequence;
	MarkAsChanged();
#if WITH_EDITOR
	if (PreviousAnimation != nullptr && PreviousAnimation != &InAnimSequence)
	{
		OnAnimationRetired().Broadcast(PreviousAnimation);
	}
#endif
}

#if WITH_EDITOR
UAnimGenOfflineGeneratorSection::FAnimationRetired& UAnimGenOfflineGeneratorSection::OnAnimationRetired()
{
	static FAnimationRetired Delegate;
	return Delegate;
}

void UAnimGenOfflineGeneratorSection::ClearAnimSequence()
{
	check(IsInGameThread());
	UAnimSequence* PreviousAnimation = AnimSequence;
	AnimSequence = nullptr;
	AnimSequenceCharacterIdentity.Reset();
	MarkAsChanged();
	if (PreviousAnimation != nullptr)
	{
		OnAnimationRetired().Broadcast(PreviousAnimation);
	}
}
#endif

void UAnimGenOfflineGeneratorSection::SetExportOutputAssetPath(const FSoftObjectPath& InOutputAsset)
{
	OutputAsset = InOutputAsset;
	OutputAssetPath = InOutputAsset.ToString();
}

void UAnimGenOfflineGeneratorSection::SetStartAtOrigin(bool bStartFirstFrameAtOrigin)
{
	bStartAtOrigin = bStartFirstFrameAtOrigin;
}

void UAnimGenOfflineGeneratorSection::SetIncludeInBatchExport(bool bExportAnimEnabled)
{
	bIncludeInBatchExport = bExportAnimEnabled;
}

bool UAnimGenOfflineGeneratorSection::CheckIfCanExportAnimSequence() const
{
#if WITH_EDITORONLY_DATA
	return bIncludeInBatchExport && !bMainMeshRequiresBake && FrameData.IsValid() && AnimSequence && !OutputAssetPath.IsEmpty();
#else
	return false;
#endif
}

float UAnimGenOfflineGeneratorSection::GetTotalWeightValue(FFrameTime InTime) const
{
	float ManualWeight = 1.0f;
	Weight.Evaluate(InTime, ManualWeight);
	return ManualWeight * EvaluateEasing(InTime);
}

#if WITH_EDITORONLY_DATA
FAnimGenOfflineFrameData& UAnimGenOfflineGeneratorSection::GetFrameData()
{
	return FrameData;
}

const FAnimGenOfflineFrameData& UAnimGenOfflineGeneratorSection::GetFrameData() const
{
	return FrameData;
}

TSoftObjectPtr<UIKRetargeter>& UAnimGenOfflineGeneratorSection::GetRetargeter()
{
	return Retargeter;
}

TSoftObjectPtr<UIKRetargeter>& UAnimGenOfflineGeneratorSection::GetReverseRetargeter()
{
	return ReverseRetargeter;
}
#endif

#if WITH_EDITORONLY_DATA
void UAnimGenOfflineGeneratorSection::SetFootContactDebugData(FAnimGenOfflineFootContactDebugData InFootContactDebugData)
{
	FootContactDebugData = MoveTemp(InFootContactDebugData);
}

const FAnimGenOfflineFootContactDebugData& UAnimGenOfflineGeneratorSection::GetFootContactDebugData() const
{
	return FootContactDebugData;
}

void UAnimGenOfflineGeneratorSection::ClearFootContactDebugData()
{
	FootContactDebugData.Reset();
}

void UAnimGenOfflineGeneratorSection::SetTargetPoseData(FAnimGenOfflineTargetPoseData InData)
{
	TargetPoseData = MoveTemp(InData);
	++TargetPoseDataSerial;
}

const FAnimGenOfflineTargetPoseData& UAnimGenOfflineGeneratorSection::GetTargetPoseData() const
{
	return TargetPoseData;
}

void UAnimGenOfflineGeneratorSection::ClearTargetPoseData()
{
	TargetPoseData.Reset();
	++TargetPoseDataSerial;
}

uint32 UAnimGenOfflineGeneratorSection::GetTargetPoseDataSerial() const
{
	return TargetPoseDataSerial;
}

void UAnimGenOfflineGeneratorSection::SetTargetTransformKeyframes(TArray<FAnimGenOfflineTargetTransformKeyframe>&& InKeyframes)
{
	TargetPoseData.TransformKeyframes = MoveTemp(InKeyframes);
	++TargetPoseDataSerial;
}

void UAnimGenOfflineGeneratorSection::ClearTargetTransformKeyframes()
{
	TargetPoseData.TransformKeyframes.Reset();
	++TargetPoseDataSerial;
}

const FAnimGenOfflineTargetTransformKeyframe* UAnimGenOfflineGeneratorSection::FindTargetTransformKeyframe(FFrameNumber KeyTick) const
{
	return TargetPoseData.TransformKeyframes.FindByPredicate(
		[KeyTick](const FAnimGenOfflineTargetTransformKeyframe& Keyframe)
		{
			return Keyframe.KeyTick == KeyTick;
		});
}

bool UAnimGenOfflineGeneratorSection::SetTargetTransformKeyframe(FFrameNumber KeyTick, const FTransform& NewTransform)
{
	FAnimGenOfflineTargetTransformKeyframe* Keyframe =
		const_cast<FAnimGenOfflineTargetTransformKeyframe*>(FindTargetTransformKeyframe(KeyTick));
	if (Keyframe == nullptr)
	{
		return false;
	}
	Keyframe->Transform = NewTransform;
	++TargetPoseDataSerial;
	return true;
}

void UAnimGenOfflineGeneratorSection::SetRetargetedCharacterMesh(USkeletalMesh* Mesh)
{
	RetargetedCharacterMesh = Mesh;

	// Every fresh bake includes the retargeter IK pass and records true.
	// A false stored stamp makes the existing output require regeneration.
	MarkRetargetedWithIK();
}

const TSoftObjectPtr<USkeletalMesh>& UAnimGenOfflineGeneratorSection::GetRetargetedCharacterMesh() const
{
	return RetargetedCharacterMesh;
}

bool UAnimGenOfflineGeneratorSection::GetRetargetedWithIK() const
{
	return bRetargetedWithIK;
}

void UAnimGenOfflineGeneratorSection::MarkRetargetedWithIK()
{
	bRetargetedWithIK = true;
}

bool UAnimGenOfflineGeneratorSection::MarkTargetPoseTickForRecapture(FFrameNumber KeyTick)
{
	if (TargetPoseData.PendingRecaptureTicks.Contains(KeyTick))
	{
		return false;
	}
	TargetPoseData.PendingRecaptureTicks.Add(KeyTick);
	++TargetPoseDataSerial;
	return true;
}

bool UAnimGenOfflineGeneratorSection::IsTargetPoseTickPendingRecapture(FFrameNumber KeyTick) const
{
	return TargetPoseData.PendingRecaptureTicks.Contains(KeyTick);
}

TMap<uint8, TMap<FKeyHandle, int32>>& UAnimGenOfflineGeneratorSection::GetReconciledTargetChannelKeys()
{
	return ReconciledTargetChannelKeys;
}

bool UAnimGenOfflineGeneratorSection::ShouldShowFootContacts() const
{
	return bShowFootContacts;
}

bool UAnimGenOfflineGeneratorSection::ShouldShowRetargetDebug() const
{
	return bShowRetargetDebug;
}
#endif // WITH_EDITORONLY_DATA

UObject* UAnimGenOfflineGeneratorSection::GetSourceObject() const
{
#if WITH_EDITORONLY_DATA
	return PoseGenerator.Get();
#else
	return nullptr;
#endif
}

UObject* UAnimGenOfflineGeneratorSection::ResolveSkeletalMeshComponentBinding(UObject* InObject)
{
	// Check if we are bound directly to a skeletal mesh component.
	USkeletalMeshComponent* SkeletalMeshComponent = Cast<USkeletalMeshComponent>(InObject);
	if (SkeletalMeshComponent)
	{
		return SkeletalMeshComponent;
	}

	// Then check to see if we are controlling an actor. If so use its first skeletal mesh component.
	const AActor* Actor = Cast<AActor>(InObject);
	if (!Actor)
	{
		if (const UChildActorComponent* ChildActorComponent = Cast<UChildActorComponent>(InObject))
		{
			Actor = ChildActorComponent->GetChildActor();
		}
	}
	if (Actor)
	{
		return Actor->FindComponentByClass<USkeletalMeshComponent>();
	}
	return nullptr;
}

void UAnimGenOfflineGeneratorSection::SetDurationInSeconds(double Duration)
{
	const TRange<FFrameNumber> CurrentRange = GetRange();
	if (!CurrentRange.HasLowerBound() || !GetMovieScene())
	{
		return;
	}

	const FFrameRate TickResolution = GetMovieScene()->GetTickResolution();
	const int32 DurationInTicks = TickResolution.AsFrameTime(Duration).FloorToFrame().Value;
	const FFrameNumber StartFrame = CurrentRange.GetLowerBoundValue();
	const FFrameNumber NewEndFrame = StartFrame + DurationInTicks;
	SetRange(TRange<FFrameNumber>(StartFrame, NewEndFrame));
}

#if WITH_EDITOR
FAnimGenOfflineGeneratorSectionOnPostEditProperty& UAnimGenOfflineGeneratorSection::OnPostEditChangeProperty()
{
	return PostEditPropertyDelegate;
}

FName UAnimGenOfflineGeneratorSection::GetPoseGeneratorPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UAnimGenOfflineGeneratorSection, PoseGenerator);
}

FName UAnimGenOfflineGeneratorSection::GetTrajectoryGeneratorPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UAnimGenOfflineGeneratorSection, TrajectoryGenerator);
}

FName UAnimGenOfflineGeneratorSection::GetRetargeterPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UAnimGenOfflineGeneratorSection, Retargeter);
}

FName UAnimGenOfflineGeneratorSection::GetReverseRetargeterPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UAnimGenOfflineGeneratorSection, ReverseRetargeter);
}

FName UAnimGenOfflineGeneratorSection::GetOutputAssetPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UAnimGenOfflineGeneratorSection, OutputAsset);
}

FName UAnimGenOfflineGeneratorSection::GetIncludeInBatchExportPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UAnimGenOfflineGeneratorSection, bIncludeInBatchExport);
}

FName UAnimGenOfflineGeneratorSection::GetStartAtOriginPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UAnimGenOfflineGeneratorSection, bStartAtOrigin);
}

FName UAnimGenOfflineGeneratorSection::GetShowFootContactsPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UAnimGenOfflineGeneratorSection, bShowFootContacts);
}

FName UAnimGenOfflineGeneratorSection::GetShowRetargetDebugPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UAnimGenOfflineGeneratorSection, bShowRetargetDebug);
}
#endif // WITH_EDITOR

bool UAnimGenOfflineGeneratorSection::OwnsCharacterActor() const
{
	return bOwnsCharacterActor;
}

void UAnimGenOfflineGeneratorSection::SetOwnsCharacterActor(bool bInOwnsActor)
{
	if (bOwnsCharacterActor != bInOwnsActor)
	{
		Modify();
		bOwnsCharacterActor = bInOwnsActor;
	}
	if (UAnimGenOfflineGeneratorTrack* Track = GetTypedOuter<UAnimGenOfflineGeneratorTrack>())
	{
		if (Track->bOwnsCharacterActor != bInOwnsActor)
		{
			Track->Modify();
			Track->bOwnsCharacterActor = bInOwnsActor;
		}
	}
	if (!bInOwnsActor)
	{
		if (UMovieScene* MovieScene = GetMovieScene())
		{
			const FGuid ActorBinding = GetBindingGuid();
			if (ActorBinding.IsValid())
			{
				MovieScene->TagBinding("AnimGenOfflineAdoptedActor", UE::MovieScene::FFixedObjectBindingID(ActorBinding, MovieSceneSequenceID::Root));
			}
		}
	}
}

bool UAnimGenOfflineGeneratorSection::RequiresMainMeshBake() const
{
	return bMainMeshRequiresBake;
}

bool UAnimGenOfflineGeneratorSection::HasExplicitMainMesh() const
{
	return bHasExplicitMainMesh;
}

const FMovieSceneObjectBindingID& UAnimGenOfflineGeneratorSection::GetMainMeshBinding() const
{
	return MainMeshBinding;
}

const FAnimGenOfflineComponentLocator& UAnimGenOfflineGeneratorSection::GetMainMeshLocator() const
{
	return MainMeshLocator;
}

const FTransform& UAnimGenOfflineGeneratorSection::GetMainMeshToActor() const
{
	return MainMeshToActor;
}

void UAnimGenOfflineGeneratorSection::ConfigureMainMesh(const FGuid& ComponentBinding, const FAnimGenOfflineComponentLocator& Locator, const FTransform& ComponentToActor)
{
	ApplyMainMeshConfiguration(UE::MovieScene::FRelativeObjectBindingID(ComponentBinding), Locator, ComponentToActor);
}

void UAnimGenOfflineGeneratorSection::ApplyMainMeshConfiguration(const FMovieSceneObjectBindingID& ComponentBinding,
	const FAnimGenOfflineComponentLocator& Locator, const FTransform& ComponentToActor)
{
	const auto UpdateSection = [&ComponentBinding, &Locator, &ComponentToActor](UAnimGenOfflineGeneratorSection& Section)
	{
		const bool bTargetChanged = !Section.bHasExplicitMainMesh || Section.MainMeshLocator != Locator || !Section.MainMeshToActor.Equals(ComponentToActor);
		if (!bTargetChanged && Section.MainMeshBinding == ComponentBinding)
		{
			return;
		}
		Section.Modify();
		Section.bHasExplicitMainMesh = true;
		Section.MainMeshBinding = ComponentBinding;
		Section.MainMeshLocator = Locator;
		Section.MainMeshToActor = ComponentToActor;
		if (bTargetChanged)
		{
			Section.bMainMeshRequiresBake |= Section.AnimSequence != nullptr;
#if WITH_EDITOR
			Section.SetNeedsRegenerate(true);
#endif
		}
		Section.MarkAsChanged();
	};
	UAnimGenOfflineGeneratorTrack* OwnerTrack = GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
	TArray<UAnimGenOfflineGeneratorTrack*, TInlineAllocator<4>> CharacterTracks;
	if (OwnerTrack)
	{
		CharacterTracks.Add(OwnerTrack);
		if (const UMovieScene* MovieScene = GetMovieScene())
		{
			for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
			{
				if (!Binding.GetTracks().Contains(OwnerTrack))
				{
					continue;
				}
				for (UMovieSceneTrack* Track : Binding.GetTracks())
				{
					UAnimGenOfflineGeneratorTrack* CharacterTrack = Cast<UAnimGenOfflineGeneratorTrack>(Track);
					if (CharacterTrack && CharacterTrack != OwnerTrack)
					{
						CharacterTracks.Add(CharacterTrack);
					}
				}
				break;
			}
		}
	}
	for (UAnimGenOfflineGeneratorTrack* Track : CharacterTracks)
	{
		if (!Track)
		{
			continue;
		}
		if (Track->MainMeshBinding != ComponentBinding || Track->MainMeshLocator != Locator || !Track->MainMeshToActor.Equals(ComponentToActor))
		{
			Track->Modify();
			Track->MainMeshBinding = ComponentBinding;
			Track->MainMeshLocator = Locator;
			Track->MainMeshToActor = ComponentToActor;
			Track->MarkAsChanged();
		}
		for (UMovieSceneSection* TrackSection : Track->GetAllSections())
		{
			if (UAnimGenOfflineGeneratorSection* Section = Cast<UAnimGenOfflineGeneratorSection>(TrackSection))
			{
				UpdateSection(*Section);
			}
		}
	}
	UpdateSection(*this);
}

void UAnimGenOfflineGeneratorSection::GetReferencedBindings(TArray<FGuid>& OutBindings)
{
	Super::GetReferencedBindings(OutBindings);
	if (bHasExplicitMainMesh && MainMeshBinding.IsValid())
	{
		OutBindings.Add(MainMeshBinding.GetGuid());
	}
}

void UAnimGenOfflineGeneratorSection::OnBindingIDsUpdated(const TMap<UE::MovieScene::FFixedObjectBindingID, UE::MovieScene::FFixedObjectBindingID>& OldFixedToNewFixedMap,
	FMovieSceneSequenceID LocalSequenceID, TSharedRef<UE::MovieScene::FSharedPlaybackState> SharedPlaybackState)
{
	Super::OnBindingIDsUpdated(OldFixedToNewFixedMap, LocalSequenceID, SharedPlaybackState);
	if (bHasExplicitMainMesh)
	{
		const UE::MovieScene::FFixedObjectBindingID FixedBinding = MainMeshBinding.ResolveToFixed(LocalSequenceID, SharedPlaybackState);
		if (const UE::MovieScene::FFixedObjectBindingID* NewBinding = OldFixedToNewFixedMap.Find(FixedBinding))
		{
			const FMovieSceneObjectBindingID UpdatedBinding = NewBinding->ConvertToRelative(LocalSequenceID, SharedPlaybackState);
			ApplyMainMeshConfiguration(UpdatedBinding, MainMeshLocator, MainMeshToActor);
			SetOwnsCharacterActor(bOwnsCharacterActor);
		}
	}
}

void UAnimGenOfflineGeneratorSection::ImportEntityImpl(UMovieSceneEntitySystemLinker* EntityLinker, const FEntityImportParams& InParams,
                                                       FImportedEntity* OutImportedEntity)
{
	using namespace UE::MovieScene;
	using namespace UE::AnimGenOffline;

	const FGuid ObjectBindingID = bHasExplicitMainMesh ? MainMeshBinding.GetGuid() : InParams.GetObjectBindingID();
	if (!ObjectBindingID.IsValid() || bMainMeshRequiresBake)
	{
		return;
	}

	if (bHasExplicitMainMesh)
	{
		const UAnimGenOfflineCharacterCondition* Condition = Cast<UAnimGenOfflineCharacterCondition>(ConditionContainer.Condition);
		if (!Condition || !Condition->IsForSource(*this) || !Condition->RequiresGeneratedAnimation() ||
			AnimSequenceCharacterIdentity.IsEmpty() || Condition->GetExpectedIdentity() != AnimSequenceCharacterIdentity)
		{
			return;
		}
	}

	const FBuiltInComponentTypes* BuiltInComponents = FBuiltInComponentTypes::Get();
	const FAnimGenOfflineGeneratorComponentTypes* AnimGenOfflineComponents = FAnimGenOfflineGeneratorComponentTypes::Get();
	const FMovieSceneTracksComponentTypes* TrackComponents = FMovieSceneTracksComponentTypes::Get();
	const FAnimMixerComponentTypes* AnimMixerComponents = FAnimMixerComponentTypes::Get();

	FAnimGenOfflineGeneratorComponentData ComponentData;
	ComponentData.AnimSequence = AnimSequence;
	ComponentData.StartFrame = GetInclusiveStartFrame();
#if WITH_EDITORONLY_DATA
	ComponentData.bEvalInPlace = PoseGenerator
		? PoseGenerator->GetAnimateInPlace()
		: false;
#else
	ComponentData.bEvalInPlace = false;
#endif

	TSharedPtr<FAnimGenOfflineGeneratorEvalTask> EvalTask = MakeShared<FAnimGenOfflineGeneratorEvalTask>();
	EvalTask->ComponentData = ComponentData;

	OutImportedEntity->AddBuilder(
		FEntityBuilder()
		.Add(AnimGenOfflineComponents->Generator, ComponentData)
		.Add(BuiltInComponents->GenericObjectBinding, ObjectBindingID)
		.AddConditional(BuiltInComponents->BoundObjectResolver, ResolveSkeletalMeshComponentBinding, !bHasExplicitMainMesh)
		.AddConditional(BuiltInComponents->WeightChannel, &Weight, Weight.HasAnyData())
		.AddTag(TrackComponents->Tags.AnimMixerPoseProducer)
		.Add(AnimMixerComponents->Priority, MixedAnimationPriority)
		.Add(AnimMixerComponents->Target, MixedAnimationTarget)
		.Add(AnimMixerComponents->Task, EvalTask)
		.Add(AnimMixerComponents->NodeDesc, FAnimMixerNodeDescPtr())
	);
}

#if WITH_EDITOR
void UAnimGenOfflineGeneratorSection::SetPoseGenerator(UAnimGenOfflinePoseGenerator* InGenerator, bool bTriggerPropertyChangedEvent)
{
	// A plain assignment carries nothing over, also not what a property edit that never finished left behind or a held description.
	if (!bSwitchingPoseGenerator)
	{
		PoseGeneratorBeforeChange.Reset();
		bHasPoseGeneratorBeforeChange = false;
		if (InGenerator != nullptr && bHasHeldAnimDescription)
		{
			Modify();
			ClearHeldAnimDescription();
		}
	}
	PoseGenerator = InGenerator;
	if (PoseGenerator)
	{
		// RF_Transactional lets the generator's own property mutations (e.g. foot contact
		// debug data) participate in undo. NewObject does not set this by default.
		PoseGenerator->SetFlags(RF_Transactional);
		PoseGenerator->Init();
	}
	UpdateGenerationWarnings();

	// Trigger the property changed event.
	if (bTriggerPropertyChangedEvent)
	{
		FPropertyChangedEvent PropertyChangedEvent(FindFieldChecked<FProperty>(StaticClass(), GetPoseGeneratorPropertyName()),
			EPropertyChangeType::ValueSet);
		PostEditChangeProperty(PropertyChangedEvent);
	}
}

void UAnimGenOfflineGeneratorSection::SetTrajectoryGenerator(UAnimGenOfflineTrajectoryGenerator* InGenerator, bool bTriggerPropertyChangedEvent)
{
	TrajectoryGenerator = InGenerator;

	// Trigger the property changed event.
	if (bTriggerPropertyChangedEvent)
	{
		FPropertyChangedEvent PropertyChangedEvent(FindFieldChecked<FProperty>(StaticClass(), GetTrajectoryGeneratorPropertyName()),
			EPropertyChangeType::ValueSet);
		PostEditChangeProperty(PropertyChangedEvent);
	}
}

namespace UE::AnimGenOffline::GeneratorSwitch
{
	using FLostTicks = TMap<FFrameNumber, EAnimGenOfflineGeneratorChangeDropReason>;

	// The frame grid of a generator over a section, which snaps key ticks to model frames.
	struct FSwitchGrid
	{
		FFrameRate TickResolution;
		FFrameRate FrameRate;
		FFrameNumber StartTick;
		int32 NumFrames = 0;

		int32 FindFrameIndex(FFrameNumber Tick) const
		{
			return FAnimGenOfflineHelpers::FindGridFrameIndex(Tick, StartTick, NumFrames, TickResolution, FrameRate);
		}
	};

	// A pose target channel of the new generator with what its keys constrain. bWasCarried marks keys taken over from the old one.
	struct FSwitchPoseChannel
	{
		FName Id;
		FMovieSceneAudioTriggerChannel* Channel = nullptr;
		EAnimGenOfflineEffector Effector = EAnimGenOfflineEffector::None;
		bool bIsFullBody = false;
		bool bWasCarried = false;
	};

	// A stored target a switch removed, by the tick of its key and the reason.
	struct FDroppedTarget
	{
		FFrameNumber KeyTick;
		EAnimGenOfflineGeneratorChangeDropReason DropReason = EAnimGenOfflineGeneratorChangeDropReason::NotSupported;
	};

	// Arrays the key removal reuses for every channel.
	struct FKeyScratch
	{
		TArray<FFrameNumber> KeyTimes;
		TArray<FKeyHandle> KeyHandles;
		TArray<FKeyHandle> HandlesToDelete;
		TArray<FFrameNumber> FirstTicks;
		TArray<FFrameNumber> SecondTicks;
	};

	// Adds an entry to a switch report. A reason other than None marks a drop. NumItems is the number of ticks.
	FAnimGenOfflineGeneratorChangeEntry& AddSwitchEntry(FAnimGenOfflineGeneratorChangeReport& Report, EAnimGenOfflineGeneratorChangeItem Item,
		EAnimGenOfflineGeneratorChangeDropReason DropReason, FName ChannelId, TConstArrayView<FFrameNumber> Ticks)
	{
		FAnimGenOfflineGeneratorChangeEntry& Entry = Report.Entries.AddDefaulted_GetRef();
		Entry.Item = Item;
		Entry.DropReason = DropReason;
		Entry.ChannelId = ChannelId;
		Entry.NumItems = Ticks.Num();
		Entry.Ticks.Append(Ticks.GetData(), Ticks.Num());
		return Entry;
	}

	// Adds an entry for an input that has no keys, such as the description text or the movement source.
	void AddSingleEntry(FAnimGenOfflineGeneratorChangeReport& Report, EAnimGenOfflineGeneratorChangeItem Item, EAnimGenOfflineGeneratorChangeDropReason DropReason)
	{
		AddSwitchEntry(Report, Item, DropReason, NAME_None, TConstArrayView<FFrameNumber>()).NumItems = 1;
	}

	// Adds one drop entry per reason for the stored targets a switch removed.
	void AddDroppedTargetEntries(FAnimGenOfflineGeneratorChangeReport& Report, EAnimGenOfflineGeneratorChangeItem Item,
		TConstArrayView<FDroppedTarget> DroppedTargets, TArray<FFrameNumber>& TicksScratch)
	{
		static const EAnimGenOfflineGeneratorChangeDropReason DropReasons[] = {
			EAnimGenOfflineGeneratorChangeDropReason::NotSupported,
			EAnimGenOfflineGeneratorChangeDropReason::NoGenerator,
			EAnimGenOfflineGeneratorChangeDropReason::OutsideGrid,
			EAnimGenOfflineGeneratorChangeDropReason::SameFrame,
			EAnimGenOfflineGeneratorChangeDropReason::CharacterMeshChanged};
		for (const EAnimGenOfflineGeneratorChangeDropReason DropReason : DropReasons)
		{
			TicksScratch.Reset();
			for (const FDroppedTarget& DroppedTarget : DroppedTargets)
			{
				if (DroppedTarget.DropReason == DropReason)
				{
					TicksScratch.Add(DroppedTarget.KeyTick);
				}
			}
			if (!TicksScratch.IsEmpty())
			{
				AddSwitchEntry(Report, Item, DropReason, NAME_None, TicksScratch);
			}
		}
	}

	// Whether one of the pose target channels holds a key on exactly this tick.
	bool HasPoseKeyOnTick(TConstArrayView<FSwitchPoseChannel> PoseChannels, FFrameNumber Tick)
	{
		for (const FSwitchPoseChannel& PoseChannel : PoseChannels)
		{
			if (PoseChannel.Channel != nullptr && PoseChannel.Channel->GetTimes().Contains(Tick))
			{
				return true;
			}
		}
		return false;
	}

	// The reason the first of the ticks lost its key, or the fallback when none of them is known as lost.
	EAnimGenOfflineGeneratorChangeDropReason FindLostReason(const FLostTicks& LostTicks, TConstArrayView<FFrameNumber> Ticks,
		EAnimGenOfflineGeneratorChangeDropReason Fallback)
	{
		for (const FFrameNumber& Tick : Ticks)
		{
			if (const EAnimGenOfflineGeneratorChangeDropReason* LostReason = LostTicks.Find(Tick))
			{
				return *LostReason;
			}
		}
		return Fallback;
	}

	// Carries a description text over, and its keys when the new generator can key them. A generator that only takes
	// a text gets the text the keys hold at the section start while it has none. PreviousKeys may be null.
	void CarryOverAnimDescription(const FString& PreviousText, const FMovieSceneStringChannel* PreviousKeys, UAnimGenOfflinePoseGenerator* NewGenerator,
		EAnimGenOfflineGeneratorChangeDropReason MissingReason, FAnimGenOfflineGeneratorChangeReport& Report)
	{
		const bool bNewTakesText = NewGenerator != nullptr && NewGenerator->GetSupportsAnimDescription();
		if (NewGenerator != nullptr && bNewTakesText)
		{
			NewGenerator->SetAnimDescription(PreviousText);
		}
		if (!PreviousText.IsEmpty())
		{
			AddSingleEntry(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionText,
				bNewTakesText ? EAnimGenOfflineGeneratorChangeDropReason::None : MissingReason);
		}

		if (PreviousKeys == nullptr)
		{
			return;
		}
		const TArrayView<const FFrameNumber> KeyTimes = PreviousKeys->GetTimes();
		FMovieSceneStringChannel* NewKeys = NewGenerator != nullptr && NewGenerator->GetSupportsAnimDescriptionKeys()
			? NewGenerator->GetAnimDescriptionKeys() : nullptr;
		if (NewKeys != nullptr)
		{
			*NewKeys = *PreviousKeys;
			if (!KeyTimes.IsEmpty())
			{
				AddSwitchEntry(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionKeys, EAnimGenOfflineGeneratorChangeDropReason::None, NAME_None, KeyTimes);
			}
			return;
		}

		EAnimGenOfflineGeneratorChangeDropReason KeysDropReason = MissingReason;
		if (NewGenerator != nullptr && bNewTakesText)
		{
			const bool bTextWasEmpty = NewGenerator->GetAnimDescription().IsEmpty();
			FMovieSceneStringChannel KeysCopy = *PreviousKeys;
			NewGenerator->AdoptAnimDescriptionFromKeys(KeysCopy);
			if (bTextWasEmpty && !NewGenerator->GetAnimDescription().IsEmpty())
			{
				KeysDropReason = EAnimGenOfflineGeneratorChangeDropReason::AdoptedAsText;
			}
		}
		if (!KeyTimes.IsEmpty())
		{
			AddSwitchEntry(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionKeys, KeysDropReason, NAME_None, KeyTimes);
		}
	}

	// Carries the movement source over when both generators can choose it. Only a lost GeneratedAnimation mode is a drop.
	void CarryOverMovementSource(const UAnimGenOfflinePoseGenerator& Previous, UAnimGenOfflinePoseGenerator* NewGenerator,
		EAnimGenOfflineGeneratorChangeDropReason MissingReason, FAnimGenOfflineGeneratorChangeReport& Report)
	{
		if (!Previous.GetSupportsMovementSource())
		{
			return;
		}
		const EAnimGenOfflineMovementSource PreviousSource = Previous.GetMovementSource();
		if (NewGenerator != nullptr && NewGenerator->GetSupportsMovementSource())
		{
			NewGenerator->SetMovementSource(PreviousSource);
			AddSingleEntry(Report, EAnimGenOfflineGeneratorChangeItem::MovementSource, EAnimGenOfflineGeneratorChangeDropReason::None);
			return;
		}
		if (PreviousSource == EAnimGenOfflineMovementSource::GeneratedAnimation)
		{
			AddSingleEntry(Report, EAnimGenOfflineGeneratorChangeItem::MovementSource, MissingReason);
		}
	}

	// Assigns every pose target channel with keys to the channel of the new generator that has its id. Keys without such a
	// channel are reported as dropped and their ticks are remembered with the reason.
	void CarryOverPoseTargetKeys(UAnimGenOfflinePoseGenerator& Previous, TArrayView<FSwitchPoseChannel> NewPoseChannels,
		EAnimGenOfflineGeneratorChangeDropReason MissingReason, FAnimGenOfflineGeneratorChangeReport& Report, FLostTicks& OutLostTicks)
	{
		TArray<FAnimGenOfflinePoseTargetChannel> PreviousChannels;
		Previous.GetPoseTargetChannels(PreviousChannels);
		for (const FAnimGenOfflinePoseTargetChannel& PreviousChannel : PreviousChannels)
		{
			if (PreviousChannel.Channel == nullptr || PreviousChannel.Channel->GetNumKeys() == 0)
			{
				continue;
			}
			const FName PreviousId = PreviousChannel.Id;
			FSwitchPoseChannel* NewPoseChannel = NewPoseChannels.FindByPredicate(
				[PreviousId](const FSwitchPoseChannel& Candidate)
				{
					return Candidate.Id == PreviousId && Candidate.Channel != nullptr;
				});
			if (NewPoseChannel != nullptr && NewPoseChannel->Channel != nullptr)
			{
				*NewPoseChannel->Channel = *PreviousChannel.Channel;
				NewPoseChannel->bWasCarried = true;
				continue;
			}
			const TArrayView<const FFrameNumber> KeyTimes = PreviousChannel.Channel->GetTimes();
			AddSwitchEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, MissingReason, PreviousId, KeyTimes);
			for (const FFrameNumber& KeyTime : KeyTimes)
			{
				OutLostTicks.Add(KeyTime, MissingReason);
			}
		}
	}

	// Assigns the target transform keys to the channel of the new generator. Returns whether keys were carried. Keys the new
	// generator has no channel for are reported as dropped and their ticks are remembered with the reason.
	bool CarryOverTargetTransformKeys(UAnimGenOfflinePoseGenerator& Previous, FMovieSceneAudioTriggerChannel* NewTransformChannel,
		EAnimGenOfflineGeneratorChangeDropReason MissingReason, FAnimGenOfflineGeneratorChangeReport& Report, FLostTicks& OutLostTicks)
	{
		const FMovieSceneAudioTriggerChannel* PreviousTransformChannel = Previous.GetTargetTransformChannel();
		if (PreviousTransformChannel == nullptr || PreviousTransformChannel->GetNumKeys() == 0)
		{
			return false;
		}
		if (NewTransformChannel != nullptr)
		{
			*NewTransformChannel = *PreviousTransformChannel;
			return true;
		}
		const TArrayView<const FFrameNumber> KeyTimes = PreviousTransformChannel->GetTimes();
		AddSwitchEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetTransformKeys, MissingReason, NAME_None, KeyTimes);
		for (const FFrameNumber& KeyTime : KeyTimes)
		{
			OutLostTicks.Add(KeyTime, MissingReason);
		}
		return false;
	}

	// Deletes the keys of a channel that snap outside the grid, and those that snap to the frame of the key before them.
	// Reports both kinds and remembers their ticks with the reason.
	void RemoveKeysOffGrid(FMovieSceneAudioTriggerChannel& Channel, const FSwitchGrid& Grid, EAnimGenOfflineGeneratorChangeItem Item, FName ChannelId,
		FAnimGenOfflineGeneratorChangeReport& Report, FLostTicks& OutLostTicks, FKeyScratch& Scratch)
	{
		Scratch.KeyTimes.Reset();
		Scratch.KeyHandles.Reset();
		Scratch.HandlesToDelete.Reset();
		Scratch.FirstTicks.Reset();
		Scratch.SecondTicks.Reset();
		Channel.GetKeys(TRange<FFrameNumber>::All(), &Scratch.KeyTimes, &Scratch.KeyHandles);
		int32 PreviousFrameIndex = INDEX_NONE;
		for (int32 KeyIndex = 0; KeyIndex < Scratch.KeyTimes.Num() && KeyIndex < Scratch.KeyHandles.Num(); ++KeyIndex)
		{
			const FFrameNumber KeyTime = Scratch.KeyTimes[KeyIndex];
			const int32 FrameIndex = Grid.FindFrameIndex(KeyTime);
			if (FrameIndex == INDEX_NONE)
			{
				Scratch.FirstTicks.Add(KeyTime);
				Scratch.HandlesToDelete.Add(Scratch.KeyHandles[KeyIndex]);
				OutLostTicks.Add(KeyTime, EAnimGenOfflineGeneratorChangeDropReason::OutsideGrid);
				continue;
			}
			if (FrameIndex == PreviousFrameIndex)
			{
				Scratch.SecondTicks.Add(KeyTime);
				Scratch.HandlesToDelete.Add(Scratch.KeyHandles[KeyIndex]);
				OutLostTicks.Add(KeyTime, EAnimGenOfflineGeneratorChangeDropReason::SameFrame);
				continue;
			}
			PreviousFrameIndex = FrameIndex;
		}
		if (Scratch.HandlesToDelete.IsEmpty())
		{
			return;
		}
		Channel.DeleteKeys(Scratch.HandlesToDelete);
		if (!Scratch.FirstTicks.IsEmpty())
		{
			AddSwitchEntry(Report, Item, EAnimGenOfflineGeneratorChangeDropReason::OutsideGrid, ChannelId, Scratch.FirstTicks);
		}
		if (!Scratch.SecondTicks.IsEmpty())
		{
			AddSwitchEntry(Report, Item, EAnimGenOfflineGeneratorChangeDropReason::SameFrame, ChannelId, Scratch.SecondTicks);
		}
	}

	// Deletes the keys of a channel that lie on one of the ticks and reports them as dropped for the reason.
	void RemoveKeysOnTicks(FSwitchPoseChannel& PoseChannel, TConstArrayView<FFrameNumber> Ticks, EAnimGenOfflineGeneratorChangeDropReason DropReason,
		FAnimGenOfflineGeneratorChangeReport& Report, FKeyScratch& Scratch)
	{
		if (PoseChannel.Channel == nullptr)
		{
			return;
		}
		Scratch.KeyTimes.Reset();
		Scratch.KeyHandles.Reset();
		Scratch.HandlesToDelete.Reset();
		Scratch.FirstTicks.Reset();
		PoseChannel.Channel->GetKeys(TRange<FFrameNumber>::All(), &Scratch.KeyTimes, &Scratch.KeyHandles);
		for (int32 KeyIndex = 0; KeyIndex < Scratch.KeyTimes.Num() && KeyIndex < Scratch.KeyHandles.Num(); ++KeyIndex)
		{
			if (Ticks.Contains(Scratch.KeyTimes[KeyIndex]))
			{
				Scratch.FirstTicks.Add(Scratch.KeyTimes[KeyIndex]);
				Scratch.HandlesToDelete.Add(Scratch.KeyHandles[KeyIndex]);
			}
		}
		if (Scratch.HandlesToDelete.IsEmpty())
		{
			return;
		}
		PoseChannel.Channel->DeleteKeys(Scratch.HandlesToDelete);
		AddSwitchEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, DropReason, PoseChannel.Id, Scratch.FirstTicks);
	}

	// Brings a stored pose in line with the keys that still flag it. The stored bones and the anchor are not touched.
	// Its key tick moves to a full body key, or to the first live key, when its own key is gone.
	void UpdateCarriedPose(FAnimGenOfflineTargetPoseKeyframe& Pose, TConstArrayView<FFrameNumber> LiveTicks,
		TConstArrayView<FSwitchPoseChannel> PoseChannels)
	{
		FFrameNumber FullBodyTick;
		bool bHasFullBodyTick = false;
		Pose.bIsFullBodyTarget = false;
		Pose.Effectors = EAnimGenOfflineEffector::None;
		for (const FFrameNumber& LiveTick : LiveTicks)
		{
			for (const FSwitchPoseChannel& PoseChannel : PoseChannels)
			{
				if (PoseChannel.Channel == nullptr || !PoseChannel.Channel->GetTimes().Contains(LiveTick))
				{
					continue;
				}
				Pose.Effectors |= PoseChannel.Effector;
				if (PoseChannel.bIsFullBody)
				{
					Pose.bIsFullBodyTarget = true;
					if (!bHasFullBodyTick)
					{
						FullBodyTick = LiveTick;
						bHasFullBodyTick = true;
					}
				}
			}
		}

		// Data from before effectors existed has no source ticks, which reads as the key tick alone. That form is kept.
		const bool bReadsAsKeyTick = Pose.SourceKeyTicks.IsEmpty() && LiveTicks.Num() == 1 && LiveTicks[0] == Pose.KeyTick;
		bool bSameTicks = Pose.SourceKeyTicks.Num() == LiveTicks.Num();
		for (int32 TickIndex = 0; bSameTicks && TickIndex < LiveTicks.Num(); ++TickIndex)
		{
			bSameTicks = Pose.SourceKeyTicks.Contains(LiveTicks[TickIndex]);
		}
		if (!LiveTicks.IsEmpty() && !LiveTicks.Contains(Pose.KeyTick))
		{
			Pose.KeyTick = bHasFullBodyTick ? FullBodyTick : LiveTicks[0];
		}
		if (!bReadsAsKeyTick && !bSameTicks)
		{
			Pose.SourceKeyTicks.Reset(LiveTicks.Num());
			Pose.SourceKeyTicks.Append(LiveTicks.GetData(), LiveTicks.Num());
		}
	}
}

void UAnimGenOfflineGeneratorSection::SwitchPoseGenerator(UAnimGenOfflinePoseGenerator* NewGenerator)
{
	PreEditChange(FindFProperty<FProperty>(StaticClass(), GetPoseGeneratorPropertyName()));
	const TGuardValue<bool> SwitchGuard(bSwitchingPoseGenerator, true);
	SetPoseGenerator(NewGenerator, true);
}

const FAnimGenOfflineGeneratorChangeReport& UAnimGenOfflineGeneratorSection::GetLastGeneratorChangeReport() const
{
	return LastGeneratorSwitchReport;
}

bool UAnimGenOfflineGeneratorSection::HasHeldAnimDescription() const
{
	return bHasHeldAnimDescription;
}

const FString& UAnimGenOfflineGeneratorSection::GetHeldAnimDescriptionText() const
{
	return HeldAnimDescriptionText;
}

int32 UAnimGenOfflineGeneratorSection::GetNumHeldAnimDescriptionKeys() const
{
	return HeldAnimDescriptionKeys.GetNumKeys();
}

bool UAnimGenOfflineGeneratorSection::GetActorTransformKeysFromGeneration() const
{
	return bActorTransformKeysFromGeneration;
}

void UAnimGenOfflineGeneratorSection::SetActorTransformKeysFromGeneration(bool bFromGeneration)
{
	if (bActorTransformKeysFromGeneration != bFromGeneration)
	{
		Modify();
		bActorTransformKeysFromGeneration = bFromGeneration;
	}
}

void UAnimGenOfflineGeneratorSection::ClearHeldAnimDescription()
{
	bHasHeldAnimDescription = false;
	HeldAnimDescriptionText.Reset();
	HeldAnimDescriptionKeys = FMovieSceneStringChannel();
	HeldAnimDescriptionStart = FFrameNumber(0);
}

void UAnimGenOfflineGeneratorSection::DropPoseTargets(EAnimGenOfflineGeneratorChangeDropReason Reason)
{
	using namespace UE::AnimGenOffline::GeneratorSwitch;

	Modify();

	// What the switch report listed as carried is dropped now, so those entries make way for the drops.
	LastGeneratorSwitchReport.Entries.RemoveAll([](const FAnimGenOfflineGeneratorChangeEntry& Entry)
		{
			return Entry.DropReason == EAnimGenOfflineGeneratorChangeDropReason::None
				&& (Entry.Item == EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys || Entry.Item == EAnimGenOfflineGeneratorChangeItem::TargetPoses);
		});

	if (PoseGenerator)
	{
		TArray<FAnimGenOfflinePoseTargetChannel> TargetChannels;
		PoseGenerator->GetPoseTargetChannels(TargetChannels);
		for (const FAnimGenOfflinePoseTargetChannel& TargetChannel : TargetChannels)
		{
			if (TargetChannel.Channel == nullptr || TargetChannel.Channel->GetNumKeys() == 0)
			{
				continue;
			}
			AddSwitchEntry(LastGeneratorSwitchReport, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, Reason, TargetChannel.Id,
				TargetChannel.Channel->GetTimes());
			TargetChannel.Channel->Reset();
		}
	}

	if (!TargetPoseData.PoseKeyframes.IsEmpty())
	{
		FAnimGenOfflineGeneratorChangeEntry& Entry = AddSwitchEntry(LastGeneratorSwitchReport, EAnimGenOfflineGeneratorChangeItem::TargetPoses, Reason, NAME_None,
			TConstArrayView<FFrameNumber>());
		Entry.NumItems = TargetPoseData.PoseKeyframes.Num();
		Entry.Ticks.Reserve(TargetPoseData.PoseKeyframes.Num());
		for (const FAnimGenOfflineTargetPoseKeyframe& PoseKeyframe : TargetPoseData.PoseKeyframes)
		{
			Entry.Ticks.Add(PoseKeyframe.KeyTick);
		}
	}
	TargetPoseData.PoseKeyframes.Reset();
	TargetPoseData.BoneNames.Reset();
	TargetPoseData.PendingRecaptureTicks.Reset();
	++TargetPoseDataSerial;
	ReconciledTargetChannelKeys.Reset();
}

void UAnimGenOfflineGeneratorSection::CarryOverFromPreviousPoseGenerator()
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::GeneratorSwitch;

	UAnimGenOfflinePoseGenerator* PreviousGenerator = PoseGeneratorBeforeChange.Get();
	UAnimGenOfflinePoseGenerator* NewGenerator = PoseGenerator.Get();
	const bool bReplacesGenerator = bHasPoseGeneratorBeforeChange && PreviousGenerator != NewGenerator;
	PoseGeneratorBeforeChange.Reset();
	bHasPoseGeneratorBeforeChange = false;

	// A change that replaces no generator leaves an empty report, so the report of an earlier switch is never read as its result.
	FAnimGenOfflineGeneratorChangeReport& Report = LastGeneratorSwitchReport;
	Report.Reset();
	if (!bReplacesGenerator)
	{
		return;
	}
	Report.PreviousClass = PreviousGenerator != nullptr ? PreviousGenerator->GetClass() : nullptr;
	Report.NewClass = NewGenerator != nullptr ? NewGenerator->GetClass() : nullptr;
	const EAnimGenOfflineGeneratorChangeDropReason MissingReason = NewGenerator != nullptr
		? EAnimGenOfflineGeneratorChangeDropReason::NotSupported
		: EAnimGenOfflineGeneratorChangeDropReason::NoGenerator;

	// The pose target channels of the new generator with what their keys constrain, by the channel ids of the framework.
	TArray<FSwitchPoseChannel> NewPoseChannels;
	FMovieSceneAudioTriggerChannel* NewTransformChannel = nullptr;
	if (NewGenerator != nullptr)
	{
		TArray<FAnimGenOfflinePoseTargetChannel> TargetChannels;
		NewGenerator->GetPoseTargetChannels(TargetChannels);
		NewPoseChannels.Reserve(TargetChannels.Num());
		const FName FullBodyId = GetFullBodyTargetChannelId();
		for (const FAnimGenOfflinePoseTargetChannel& TargetChannel : TargetChannels)
		{
			if (TargetChannel.Channel == nullptr)
			{
				continue;
			}
			FSwitchPoseChannel& NewPoseChannel = NewPoseChannels.AddDefaulted_GetRef();
			NewPoseChannel.Id = TargetChannel.Id;
			NewPoseChannel.Channel = TargetChannel.Channel;
			NewPoseChannel.bIsFullBody = TargetChannel.Id == FullBodyId;
			for (const EAnimGenOfflineEffector Effector : GetEffectorValues())
			{
				if (TargetChannel.Id == GetEffectorTargetChannelId(Effector))
				{
					NewPoseChannel.Effector = Effector;
				}
			}
		}
		NewTransformChannel = NewGenerator->GetTargetTransformChannel();
	}

	FLostTicks LostPoseTicks;
	FLostTicks LostTransformTicks;
	bool bCarriedTransformKeys = false;
	if (PreviousGenerator != nullptr && PreviousGenerator->GetSupportsAnimDescription())
	{
		const FString PreviousText = PreviousGenerator->GetAnimDescription();
		const FMovieSceneStringChannel* PreviousKeys = PreviousGenerator->GetSupportsAnimDescriptionKeys() ? PreviousGenerator->GetAnimDescriptionKeys() : nullptr;
		if (NewGenerator != nullptr)
		{
			CarryOverAnimDescription(PreviousText, PreviousKeys, NewGenerator, MissingReason, Report);
		}
		else if (!PreviousText.IsEmpty() || (PreviousKeys != nullptr && PreviousKeys->GetNumKeys() > 0))
		{
			// The section holds the description while it has no generator, so the next generator gets it. The report lists it as carried.
			bHasHeldAnimDescription = true;
			HeldAnimDescriptionText = PreviousText;
			HeldAnimDescriptionKeys = PreviousKeys != nullptr ? *PreviousKeys : FMovieSceneStringChannel();
			HeldAnimDescriptionStart = HasStartFrame() ? GetInclusiveStartFrame() : FFrameNumber(0);
			if (!PreviousText.IsEmpty())
			{
				AddSingleEntry(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionText, EAnimGenOfflineGeneratorChangeDropReason::None);
			}
			if (HeldAnimDescriptionKeys.GetNumKeys() > 0)
			{
				AddSwitchEntry(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionKeys, EAnimGenOfflineGeneratorChangeDropReason::None, NAME_None,
					HeldAnimDescriptionKeys.GetTimes());
			}
		}
	}
	else if (PreviousGenerator == nullptr && NewGenerator != nullptr && bHasHeldAnimDescription)
	{
		FMovieSceneStringChannel HeldKeys = HeldAnimDescriptionKeys;
		const FString HeldText = HeldAnimDescriptionText;
		const FFrameNumber StartOffset = (HasStartFrame() ? GetInclusiveStartFrame() : FFrameNumber(0)) - HeldAnimDescriptionStart;
		if (StartOffset != FFrameNumber(0))
		{
			HeldKeys.Offset(StartOffset);
		}
		CarryOverAnimDescription(HeldText, HeldKeys.GetNumKeys() > 0 ? &HeldKeys : nullptr, NewGenerator, MissingReason, Report);
	}

	// A hold ends with the next generator, which took what it supports.
	if (NewGenerator != nullptr)
	{
		ClearHeldAnimDescription();
	}

	if (PreviousGenerator != nullptr)
	{
		CarryOverPoseTargetKeys(*PreviousGenerator, NewPoseChannels, MissingReason, Report, LostPoseTicks);
		bCarriedTransformKeys = CarryOverTargetTransformKeys(*PreviousGenerator, NewTransformChannel, MissingReason, Report, LostTransformTicks);
	}

	// Another frame grid only moves the frame a key applies at. Keys that fall outside it or onto a taken frame go.
	const UMovieScene* MovieScene = GetMovieScene();
	const TRange<FFrameNumber> Range = GetRange();
	FSwitchGrid Grid;
	FKeyScratch Scratch;
	bool bGridChanged = false;
	if (PreviousGenerator != nullptr && NewGenerator != nullptr && MovieScene != nullptr
		&& Range.HasLowerBound() && Range.HasUpperBound() && !Range.IsEmpty()
		&& PreviousGenerator->GetModelFrameRate() != NewGenerator->GetModelFrameRate())
	{
		bGridChanged = true;
		Grid.TickResolution = MovieScene->GetTickResolution();
		Grid.FrameRate = NewGenerator->GetModelFrameRate();
		Grid.StartTick = Range.GetLowerBoundValue();
		Grid.NumFrames = FAnimGenOfflineHelpers::CalcNumFramesForRange(MovieScene, Range, Grid.FrameRate);
		for (const FSwitchPoseChannel& NewPoseChannel : NewPoseChannels)
		{
			if (NewPoseChannel.Channel != nullptr)
			{
				RemoveKeysOffGrid(*NewPoseChannel.Channel, Grid, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, NewPoseChannel.Id, Report,
					LostPoseTicks, Scratch);
			}
		}
		if (NewTransformChannel != nullptr)
		{
			RemoveKeysOffGrid(*NewTransformChannel, Grid, EAnimGenOfflineGeneratorChangeItem::TargetTransformKeys, NAME_None, Report,
				LostTransformTicks, Scratch);
		}
	}

	// A stored pose stays while a key on one of its ticks was carried. Its bones and its anchor are kept as they are.
	TArray<FAnimGenOfflineTargetPoseKeyframe> KeptPoses;
	TArray<FDroppedTarget> DroppedPoses;
	TArray<FFrameNumber> PoseTicks;
	TArray<FFrameNumber> LiveTicks;
	TArray<FFrameNumber> FrameTicks;
	TArray<int32> LiveFrameIndices;
	KeptPoses.Reserve(TargetPoseData.PoseKeyframes.Num());
	DroppedPoses.Reserve(TargetPoseData.PoseKeyframes.Num());
	for (FAnimGenOfflineTargetPoseKeyframe& StoredPose : TargetPoseData.PoseKeyframes)
	{
		PoseTicks.Reset();
		PoseTicks.Add(StoredPose.KeyTick);
		for (const FFrameNumber& SourceKeyTick : StoredPose.SourceKeyTicks)
		{
			PoseTicks.AddUnique(SourceKeyTick);
		}
		LiveTicks.Reset();
		for (const FFrameNumber& PoseTick : PoseTicks)
		{
			if (HasPoseKeyOnTick(NewPoseChannels, PoseTick))
			{
				LiveTicks.Add(PoseTick);
			}
		}
		if (LiveTicks.IsEmpty())
		{
			DroppedPoses.Add({StoredPose.KeyTick, FindLostReason(LostPoseTicks, PoseTicks, MissingReason)});
			continue;
		}
		if (!bGridChanged)
		{
			UpdateCarriedPose(StoredPose, LiveTicks, NewPoseChannels);
			KeptPoses.Add(MoveTemp(StoredPose));
			continue;
		}

		// One stored pose serves one grid frame. Keys of it that land on other frames of a finer grid get a copy of the pose.
		LiveFrameIndices.Reset();
		for (const FFrameNumber& LiveTick : LiveTicks)
		{
			LiveFrameIndices.Add(Grid.FindFrameIndex(LiveTick));
		}
		const int32 KeyTickIndex = FMath::Max(0, LiveTicks.IndexOfByKey(StoredPose.KeyTick));
		const int32 OwnFrameIndex = LiveFrameIndices[KeyTickIndex];
		for (int32 TickIndex = 0; TickIndex < LiveTicks.Num(); ++TickIndex)
		{
			const int32 OtherFrameIndex = LiveFrameIndices[TickIndex];
			if (OtherFrameIndex == OwnFrameIndex || LiveFrameIndices.IndexOfByKey(OtherFrameIndex) != TickIndex)
			{
				continue;
			}
			FrameTicks.Reset();
			for (int32 OtherTickIndex = TickIndex; OtherTickIndex < LiveTicks.Num(); ++OtherTickIndex)
			{
				if (LiveFrameIndices[OtherTickIndex] == OtherFrameIndex)
				{
					FrameTicks.Add(LiveTicks[OtherTickIndex]);
				}
			}
			FAnimGenOfflineTargetPoseKeyframe& PoseCopy = KeptPoses.Add_GetRef(StoredPose);
			UpdateCarriedPose(PoseCopy, FrameTicks, NewPoseChannels);
			PoseCopy.FrameIndex = FMath::Max(0, OtherFrameIndex);
		}
		FrameTicks.Reset();
		for (int32 TickIndex = 0; TickIndex < LiveTicks.Num(); ++TickIndex)
		{
			if (LiveFrameIndices[TickIndex] == OwnFrameIndex)
			{
				FrameTicks.Add(LiveTicks[TickIndex]);
			}
		}
		UpdateCarriedPose(StoredPose, FrameTicks, NewPoseChannels);
		StoredPose.FrameIndex = FMath::Max(0, OwnFrameIndex);
		KeptPoses.Add(MoveTemp(StoredPose));
	}

	// Two stored poses on one frame of the new grid cannot both stay. The full body one wins, otherwise the earlier one.
	if (bGridChanged && KeptPoses.Num() > 1)
	{
		KeptPoses.StableSort([](const FAnimGenOfflineTargetPoseKeyframe& First, const FAnimGenOfflineTargetPoseKeyframe& Second)
			{
				return First.FrameIndex < Second.FrameIndex;
			});
		TArray<bool> LoserFlags;
		LoserFlags.Init(false, KeptPoses.Num());
		TArray<FFrameNumber> LoserTicks;
		int32 WinnerIndex = 0;
		for (int32 PoseIndex = 1; PoseIndex < KeptPoses.Num(); ++PoseIndex)
		{
			if (KeptPoses[PoseIndex].FrameIndex != KeptPoses[WinnerIndex].FrameIndex)
			{
				WinnerIndex = PoseIndex;
				continue;
			}
			const bool bLaterWins = KeptPoses[PoseIndex].bIsFullBodyTarget && !KeptPoses[WinnerIndex].bIsFullBodyTarget;
			const int32 LoserIndex = bLaterWins ? WinnerIndex : PoseIndex;
			const FAnimGenOfflineTargetPoseKeyframe& LoserPose = KeptPoses[LoserIndex];
			LoserFlags[LoserIndex] = true;
			LoserTicks.AddUnique(LoserPose.KeyTick);
			for (const FFrameNumber& SourceKeyTick : LoserPose.SourceKeyTicks)
			{
				LoserTicks.AddUnique(SourceKeyTick);
			}
			DroppedPoses.Add({LoserPose.KeyTick, EAnimGenOfflineGeneratorChangeDropReason::SameFrame});
			if (bLaterWins)
			{
				WinnerIndex = PoseIndex;
			}
		}
		if (!LoserTicks.IsEmpty())
		{
			for (FSwitchPoseChannel& NewPoseChannel : NewPoseChannels)
			{
				RemoveKeysOnTicks(NewPoseChannel, LoserTicks, EAnimGenOfflineGeneratorChangeDropReason::SameFrame, Report, Scratch);
			}
			int32 NumKeptPoses = 0;
			for (int32 PoseIndex = 0; PoseIndex < KeptPoses.Num(); ++PoseIndex)
			{
				if (LoserFlags[PoseIndex])
				{
					continue;
				}
				if (NumKeptPoses != PoseIndex)
				{
					KeptPoses[NumKeptPoses] = MoveTemp(KeptPoses[PoseIndex]);
				}
				++NumKeptPoses;
			}
			KeptPoses.SetNum(NumKeptPoses);
		}
	}

	// A stored target transform stays while its key was carried.
	TArray<FAnimGenOfflineTargetTransformKeyframe> KeptTransforms;
	TArray<FDroppedTarget> DroppedTransforms;
	KeptTransforms.Reserve(TargetPoseData.TransformKeyframes.Num());
	DroppedTransforms.Reserve(TargetPoseData.TransformKeyframes.Num());
	for (const FAnimGenOfflineTargetTransformKeyframe& StoredTransform : TargetPoseData.TransformKeyframes)
	{
		if (NewTransformChannel == nullptr || !NewTransformChannel->GetTimes().Contains(StoredTransform.KeyTick))
		{
			DroppedTransforms.Add({StoredTransform.KeyTick,
				FindLostReason(LostTransformTicks, MakeArrayView(&StoredTransform.KeyTick, 1), MissingReason)});
			continue;
		}
		FAnimGenOfflineTargetTransformKeyframe& KeptTransform = KeptTransforms.Add_GetRef(StoredTransform);
		if (bGridChanged)
		{
			KeptTransform.FrameIndex = FMath::Max(0, Grid.FindFrameIndex(StoredTransform.KeyTick));
		}
	}

	// The report lists what arrived on the new generator, after the grid took its keys out.
	TArray<FFrameNumber> ReportTicks;
	for (const FSwitchPoseChannel& NewPoseChannel : NewPoseChannels)
	{
		if (NewPoseChannel.bWasCarried && NewPoseChannel.Channel != nullptr && NewPoseChannel.Channel->GetNumKeys() > 0)
		{
			AddSwitchEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, EAnimGenOfflineGeneratorChangeDropReason::None, NewPoseChannel.Id,
				NewPoseChannel.Channel->GetTimes());
		}
	}
	if (bCarriedTransformKeys && NewTransformChannel != nullptr && NewTransformChannel->GetNumKeys() > 0)
	{
		AddSwitchEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetTransformKeys, EAnimGenOfflineGeneratorChangeDropReason::None, NAME_None,
			NewTransformChannel->GetTimes());
	}
	if (!KeptPoses.IsEmpty())
	{
		ReportTicks.Reset(KeptPoses.Num());
		for (const FAnimGenOfflineTargetPoseKeyframe& KeptPose : KeptPoses)
		{
			ReportTicks.Add(KeptPose.KeyTick);
		}
		AddSwitchEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetPoses, EAnimGenOfflineGeneratorChangeDropReason::None, NAME_None, ReportTicks);
	}
	if (!KeptTransforms.IsEmpty())
	{
		ReportTicks.Reset(KeptTransforms.Num());
		for (const FAnimGenOfflineTargetTransformKeyframe& KeptTransform : KeptTransforms)
		{
			ReportTicks.Add(KeptTransform.KeyTick);
		}
		AddSwitchEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetTransforms, EAnimGenOfflineGeneratorChangeDropReason::None, NAME_None, ReportTicks);
	}
	AddDroppedTargetEntries(Report, EAnimGenOfflineGeneratorChangeItem::TargetPoses, DroppedPoses, ReportTicks);
	AddDroppedTargetEntries(Report, EAnimGenOfflineGeneratorChangeItem::TargetTransforms, DroppedTransforms, ReportTicks);

	TargetPoseData.PoseKeyframes = MoveTemp(KeptPoses);
	TargetPoseData.TransformKeyframes = MoveTemp(KeptTransforms);
	++TargetPoseDataSerial;
	if (TargetPoseData.PoseKeyframes.IsEmpty())
	{
		TargetPoseData.BoneNames.Reset();
	}
	TargetPoseData.PendingRecaptureTicks.RemoveAll([&NewPoseChannels](const FFrameNumber& PendingTick)
		{
			return !HasPoseKeyOnTick(NewPoseChannels, PendingTick);
		});

	// Without key memory the next reconcile flags no key as new, so every stored target is matched to its key by tick.
	ReconciledTargetChannelKeys.Reset();

	// The movement source comes last. Setting it notifies the listeners of the section, which then see the carried targets.
	if (PreviousGenerator != nullptr)
	{
		CarryOverMovementSource(*PreviousGenerator, NewGenerator, MissingReason, Report);
	}
}
#endif

FGuid UAnimGenOfflineGeneratorSection::GetBindingGuid() const
{
	const UMovieSceneTrack* Track = GetTypedOuter<UMovieSceneTrack>();
	if (!Track)
	{
		return FGuid();
	}

	FGuid Guid = Track->FindObjectBindingGuid();
	if (Guid.IsValid())
	{
		return Guid;
	}

	if (const UMovieScene* MovieScene = Track->GetTypedOuter<UMovieScene>())
	{
		if (!MovieScene->FindTrackBinding(*Track, Guid))
		{
			return FGuid();
		}
		return Guid;
	}

	return FGuid();
}

#if WITH_EDITORONLY_DATA
void UAnimGenOfflineGeneratorSection::SetFrameData(const FAnimGenOfflineFrameData& NewData)
{
	FrameData = NewData;
}

void UAnimGenOfflineGeneratorSection::SetFrameData(FAnimGenOfflineFrameData&& NewData)
{
	FrameData = MoveTemp(NewData);
}

void UAnimGenOfflineGeneratorSection::SetGeneratedVariations(TArray<FAnimGenOfflineGeneratedVariation> InVariations, int32 InActiveVariationIndex)
{
	Variations = MoveTemp(InVariations);
	ActiveVariationIndex = Variations.IsEmpty() ? 0 : FMath::Clamp(InActiveVariationIndex, 0, Variations.Num() - 1);
	if (!Variations.IsEmpty())
	{
		FrameData = Variations[ActiveVariationIndex].FrameData;
		FootContactDebugData = Variations[ActiveVariationIndex].FootContactDebugData;
	}

	// Callers commit a set only once the entry they mark active has been baked, so the animation matches
	// the new index rather than whichever one the previous set had active. Moot for an empty set.
	BakedVariationIndex = ActiveVariationIndex;
}

const TArray<FAnimGenOfflineGeneratedVariation>& UAnimGenOfflineGeneratorSection::GetGeneratedVariations() const
{
	return Variations;
}

int32 UAnimGenOfflineGeneratorSection::GetNumGeneratedVariations() const
{
	return Variations.Num();
}

int32 UAnimGenOfflineGeneratorSection::GetActiveVariationIndex() const
{
	return ActiveVariationIndex;
}

bool UAnimGenOfflineGeneratorSection::SetActiveVariationIndex(int32 InVariationIndex)
{
	if (!Variations.IsValidIndex(InVariationIndex))
	{
		return false;
	}

	ActiveVariationIndex = InVariationIndex;
	FrameData = Variations[InVariationIndex].FrameData;
	FootContactDebugData = Variations[InVariationIndex].FootContactDebugData;
	return true;
}

void UAnimGenOfflineGeneratorSection::SetBakedVariationIndex(int32 InVariationIndex)
{
	BakedVariationIndex = InVariationIndex;
}

int32 UAnimGenOfflineGeneratorSection::GetBakedVariationIndex() const
{
	return BakedVariationIndex;
}

void UAnimGenOfflineGeneratorSection::ClearGeneratedVariations()
{
	Variations.Reset();
	ActiveVariationIndex = 0;
	BakedVariationIndex = 0;
}
#endif

double FAnimGenOfflineGeneratorComponentData::MapTimeToSectionSeconds(FFrameTime InPosition, FFrameRate InFrameRate) const
{
	return InFrameRate.AsSeconds(InPosition - StartFrame);
}

void FAnimGenOfflineGeneratorEvalTask::Execute(UE::UAF::FEvaluationVM& VM) const
{
	using namespace UE::UAF;
	using namespace UE::MovieScene;
	using namespace UE::Anim;

	UAnimSequence* AnimSequence = ComponentData.AnimSequence;
	if (!AnimSequence)
	{
		constexpr bool bIsAdditive = false;
		FKeyframeState ReferenceKeyframe = VM.MakeReferenceKeyframe(bIsAdditive);
		VM.PushValue(KEYFRAME_STACK_NAME, MakeUnique<FKeyframeState>(MoveTemp(ReferenceKeyframe)));
		return;
	}

	FKeyframeState Keyframe = VM.MakeUninitializedKeyframe(false);

	const float AnimationTime = CurrentTime;
	const float PreviousAnimationTime = PreviousTime;

	FDeltaTimeRecord DeltaTime;
	DeltaTime.Set(PreviousAnimationTime, AnimationTime - PreviousAnimationTime);
	const FAnimExtractContext ExtractionContext(static_cast<double>(AnimationTime), false, DeltaTime, false);
	const bool bUseRawData = FDecompressionTools::ShouldUseRawData(AnimSequence, ExtractionContext);

	if (EnumHasAnyFlags(VM.GetFlags(), EEvaluationFlags::Bones))
	{
		FDecompressionTools::GetAnimationPose(AnimSequence, ExtractionContext, Keyframe.Pose, bUseRawData);

		if (ComponentData.bEvalInPlace)
		{
			const int32 RootIndex = Keyframe.Pose.GetRefPose().GetLODBoneIndexFromSkeletonBoneIndex(0);
			if (RootIndex != INDEX_NONE)
			{
				Keyframe.Pose.LocalTransformsView[RootIndex] = FTransform::Identity;
			}
		}
	}

	if (EnumHasAnyFlags(VM.GetFlags(), EEvaluationFlags::Curves))
	{
		FDecompressionTools::GetAnimationCurves(AnimSequence, ExtractionContext, Keyframe.Curves, bUseRawData);
	}

	if (EnumHasAnyFlags(VM.GetFlags(), EEvaluationFlags::Attributes))
	{
		FDecompressionTools::GetAnimationAttributes(AnimSequence, ExtractionContext, Keyframe.Pose.GetRefPose(), Keyframe.Attributes, bUseRawData);
	}

	VM.PushValue(KEYFRAME_STACK_NAME, MakeUnique<FKeyframeState>(MoveTemp(Keyframe)));
}

#undef LOCTEXT_NAMESPACE
