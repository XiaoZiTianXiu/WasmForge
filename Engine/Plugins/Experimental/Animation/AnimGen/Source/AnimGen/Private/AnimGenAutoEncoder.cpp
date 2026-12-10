// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenAutoEncoder.h"

#include "AnimGenLog.h"

#include "AnimDatabaseMath.h"
#include "AnimDatabasePose.h"
#include "DrawDebugLibrary.h"

#include "LearningNeuralNetwork.h"
#include "LearningFrameRangeSet.h"
#include "LearningFrameSet.h"

#include "Engine/SkeletalMesh.h"
#include "Animation/Skeleton.h"
#include "UObject/Package.h"
#include "Misc/ScopedSlowTask.h"

#include "LearningNeuralNetwork.h"

#if WITH_EDITOR
#include "AnimDatabase.h"
#include "AnimDatabaseFrameAttribute.h"

#include "LearningArray.h"
#include "LearningRandom.h"

#include "Animation/AnimSequence.h"

#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"

#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include "Async/ParallelFor.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#include "NNERuntimeBasicCpuBuilder.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenAutoEncoder)

#define LOCTEXT_NAMESPACE "AnimDatabase"

#if WITH_EDITOR

void UAnimGenAutoEncoderDebugDraw::InitializeDrawDebug_Implementation(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& InFrameRanges, const UAnimGenAutoEncoder* InAutoEncoder) {}

void UAnimGenAutoEncoderDebugDraw::DrawDebug_Implementation(
	const FDebugDrawer& Drawer,
	const FDebugDrawer& CanvasDrawer,
	const FAnimDatabasePoseState& InOriginalPoseState,
	const FAnimDatabasePoseState& InReconstructedPoseState,
	const UAnimDatabase* InDatabase,
	const FAnimDatabaseFrameRanges& InFrameRanges,
	const FTransform& RangeViewportTransform,
	const UAnimGenAutoEncoder* InAutoEncoder,
	const int32 CharacterIdx,
	const int32 SequenceIdx,
	const float SequenceTime,
	const int32 RangeStart,
	const int32 RangeLength,
	const FLinearColor& IdentifierColor,
	const FLinearColor& OriginalColor,
	const FLinearColor& ReconstructedColor) {}

#endif

USkeleton* UAnimGenAutoEncoderTrainingSettings::GetSkeleton(bool& bInvalidSkeletonIsError, const IPropertyHandle* PropertyHandle)
{
#if WITH_EDITOR
	return !Database.IsLoaded() ? nullptr : Database->GetSkeleton();
#else
	return nullptr;
#endif
}

#if WITH_EDITOR

void UAnimGenAutoEncoderTrainingSettings::ForceRefresh()
{
	bForceRefresh = true;
}

void UAnimGenAutoEncoderTrainingSettings::LoadDatabaseAsync()
{
	Database.LoadAsync(FLoadSoftObjectPathAsyncDelegate::CreateLambda([this](const FSoftObjectPath&, UObject*) { ForceRefresh(); }));
}

void UAnimGenAutoEncoderTrainingSettings::PostEditChangeProperty(struct FPropertyChangedEvent& Event)
{
	if (Event.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UAnimGenAutoEncoderTrainingSettings, Database))
	{
		ForceRefresh();
		LoadDatabaseAsync();
	}
}

void UAnimGenAutoEncoderTrainingSettings::UpdateQueryEntries()
{
	if (const UAnimDatabase* DatabaseObject = Database.Get())
	{
		check(QueryRanges.IsValid());
		QueryEntries.SetNum(QueryRanges.FrameRangeSet->GetTotalRangeNum());
		int32 QueryEntryIdx = 0;

		const int32 EntryNum = QueryRanges.FrameRangeSet->GetEntryNum();

		for (int32 EntryIdx = 0; EntryIdx < EntryNum; EntryIdx++)
		{
			const int32 EntrySequenceIdx = QueryRanges.FrameRangeSet->GetEntrySequence(EntryIdx);
			const UAnimSequence* AnimSequence = DatabaseObject->GetAnimSequence(EntrySequenceIdx);
			const bool bIsMirrored = DatabaseObject->GetIsMirrored(EntrySequenceIdx);

			const int32 RangeNum = QueryRanges.FrameRangeSet->GetEntryRangeNum(EntryIdx);

			for (int32 EntryRangeIdx = 0; EntryRangeIdx < RangeNum; EntryRangeIdx++)
			{
				TSharedPtr<UE::AnimDatabase::Editor::FQueryEntry>& QueryEntry = QueryEntries[QueryEntryIdx];
				if (!QueryEntry.IsValid()) { QueryEntry = MakeShared<UE::AnimDatabase::Editor::FQueryEntry>(); }

				const int32 NewStartFrame = QueryRanges.FrameRangeSet->GetEntryRangeStart(EntryIdx, EntryRangeIdx);
				const int32 NewStopFrame = QueryRanges.FrameRangeSet->GetEntryRangeStop(EntryIdx, EntryRangeIdx) - 1;

				// If the entry has changed then reset selection

				if (QueryEntry->Sequence != AnimSequence ||
					QueryEntry->StartFrame != NewStartFrame ||
					QueryEntry->StopFrame != NewStopFrame ||
					QueryEntry->bIsMirrored != bIsMirrored)
				{
					QueryEntry->Sequence = AnimSequence;
					QueryEntry->StartFrame = NewStartFrame;
					QueryEntry->StopFrame = NewStopFrame;
					QueryEntry->bIsMirrored = bIsMirrored;
					QueryEntry->bIsSelected = false;
				}

				// Here we use a hash of the sequence, start, and stop frames to produce the color

				const uint32 HashData[5] =
				{
					(uint32)RangeIndentifierColorSeed,
					GetTypeHash(AnimSequence),
					(uint32)QueryEntry->StartFrame,
					(uint32)QueryEntry->StopFrame,
					(uint32)QueryEntry->bIsMirrored
				};

				const uint32 ColorHash = CityHash32((const char*)HashData, sizeof(HashData));
				const uint8 Hue = ColorHash & 0x000000FF;
				const uint8 Saturation = ((ColorHash & 0x0000FF00) >> 8) % 25 + 230;
				const uint8 Brightness = ((ColorHash & 0x00FF0000) >> 16) % 50 + 205;

				QueryEntry->Color = FLinearColor::MakeFromHSV8(Hue, Saturation, Brightness);

				QueryEntryIdx++;
			}
		}

		check(QueryEntryIdx == QueryEntries.Num());
	}
	else
	{
		QueryEntries.Reset();
	}
}

bool UAnimGenAutoEncoderTrainingSettings::Update()
{
	if (const UAnimDatabase* DatabaseObject = Database.Get())
	{
		// Otherwise check for changes to various things to detect update

		bool bQueryUpdateRequired = bForceRefresh;
		bForceRefresh = false;

		// Check if Database has been updated

		const uint32 CurrentContentHash = DatabaseObject->GetContentHash();
		if (CurrentContentHash != DatabaseContentHash)
		{
			DatabaseContentHash = CurrentContentHash;
			bQueryUpdateRequired = true;
		}

		// Check if ActiveFrameRanges is out-of-date

		if (bQueryUpdateRequired)
		{
			if (FrameRanges)
			{
				FScopedSlowTask SlowTask(0.0f, LOCTEXT("RebuildingTrainingRanges", "Rebuilding Training Frame Ranges"));
				SlowTask.MakeDialog();

				QueryRanges = UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromFunction(DatabaseObject, UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromDatabase(DatabaseObject), FrameRanges);
				if (!QueryRanges.IsValid()) { QueryRanges = UAnimDatabaseFrameRangesLibrary::MakeEmptyFrameRanges(); }
			}
			else
			{
				QueryRanges = UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromDatabase(DatabaseObject);
			}
			check(QueryRanges.IsValid());

			UpdateQueryEntries();
		}

		check(QueryRanges.IsValid());

		// Update Debug Drawer

		if (bQueryUpdateRequired && (DatabaseDebugDrawer || AutoEncoderDebugDrawer))
		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("ReinitializingDebugDrawData", "Reinitializing Debug Draw"));
			SlowTask.MakeDialog();

			if (DatabaseDebugDrawer)
			{
				DatabaseDebugDrawer->InitializeDrawDebug(DatabaseObject, QueryRanges);
			}

			if (AutoEncoderDebugDrawer)
			{
				AutoEncoderDebugDrawer->InitializeDrawDebug(DatabaseObject, QueryRanges, Cast<UAnimGenAutoEncoder>(GetOuter()));
			}
		}

		// Update Selection

		SelectedRanges.Reset();

		const int32 QueryRangeNum = QueryEntries.Num();

		for (int32 QueryRangeIdx = 0; QueryRangeIdx < QueryRangeNum; QueryRangeIdx++)
		{
			if (QueryEntries[QueryRangeIdx]->bIsSelected)
			{
				SelectedRanges.Add(QueryRangeIdx);
			}
		}

		// Return if query update required

		return bQueryUpdateRequired;
	}

	if (Database.IsNull() && (DatabaseContentHash != 0 || bForceRefresh))
	{
		bForceRefresh = false;
		DatabaseContentHash = 0;
		QueryRanges = UAnimDatabaseFrameRangesLibrary::MakeEmptyFrameRanges();
		UpdateQueryEntries();
		SelectedRanges.Reset();
		return true;
	}

	return false;
}

#endif

UAnimGenAutoEncoder::UAnimGenAutoEncoder(const FObjectInitializer& ObjectInitializer)
{
#if WITH_EDITOR
	ViewportSettings = ObjectInitializer.CreateEditorOnlyDefaultSubobject<UAnimGenAutoEncoderViewportSettings>(this, TEXT("ViewportSettings"));
	TrainingSettings = ObjectInitializer.CreateEditorOnlyDefaultSubobject<UAnimGenAutoEncoderTrainingSettings>(this, TEXT("TrainingSettings"));
	Trainer = ObjectInitializer.CreateEditorOnlyDefaultSubobject<UAnimGenAutoEncoderTrainer>(this, TEXT("Trainer"));
#endif
}

#if WITH_EDITOR

void UAnimGenAutoEncoder::PostEditUndo()
{
	if (Trainer) { Trainer->StopTraining(); }

	Super::PostEditUndo();
}

UAnimGenAutoEncoderTrainingSettings* UAnimGenAutoEncoder::GetTrainingSettings() const
{
	return TrainingSettings;
}

UAnimGenAutoEncoderTrainer* UAnimGenAutoEncoder::GetTrainer() const
{
	return Trainer;
}

#endif

bool UAnimGenAutoEncoder::IsValid() const
{
	return 
		!BoneNames.IsEmpty() && 
		EncoderNetwork && EncoderNetwork->GetUpdateNumber() > 0 &&
		DecoderNetwork && DecoderNetwork->GetUpdateNumber() > 0;
}

void UAnimGenAutoEncoder::Invalidate()
{
#if WITH_EDITOR
	// Training writes into this asset, so it must be stopped before the asset is reset
	if (Trainer) { Trainer->StopTraining(); }
#endif

	EncoderNetwork = nullptr;
	DecoderNetwork = nullptr;
	BoneNames.Empty();
	BoneParents.Empty();
	DefaultBoneLocations.Empty();
	DefaultBoneRotations.Empty();
	DefaultBoneScales.Empty();
	AutoEncodedBoneLocationIndices.Empty();
	AutoEncodedBoneRotationIndices.Empty();
	AutoEncodedBoneScaleIndices.Empty();
	AttributeNames.Empty();
	AttributeTypes.Empty();
}

int32 UAnimGenAutoEncoder::GetEncodingSize() const
{
	return EncoderNetwork ? EncoderNetwork->GetOutputSize() : 0;
}

int32 UAnimGenAutoEncoder::GetPoseVectorSize() const
{
	return UE::AnimDatabase::PoseData::PoseVectorSize(
		AutoEncodedBoneLocationIndices.Num(),
		AutoEncodedBoneRotationIndices.Num(),
		AutoEncodedBoneScaleIndices.Num(),
		AttributeTypes);
}

int32 UAnimGenAutoEncoder::GetBoneNum() const
{
	return BoneNames.Num();
}

FName UAnimGenAutoEncoder::GetBoneName(const int32 BoneIdx) const
{
	return BoneNames.IsValidIndex(BoneIdx) ? BoneNames[BoneIdx] : NAME_None;
}

const TArray<FName>& UAnimGenAutoEncoder::GetBoneNames() const
{
	return BoneNames;
}

int32 UAnimGenAutoEncoder::FindBoneIndex(const FName BoneName) const
{
	return BoneNames.Find(BoneName);
}

void UAnimGenAutoEncoder::FindBoneIndices(TArray<int32>& OutBoneIndices, const TArray<FName>& InBoneNames) const
{
	OutBoneIndices.SetNumUninitialized(InBoneNames.Num());
	FindBoneIndicesFromArrayViews(OutBoneIndices, InBoneNames);
}

void UAnimGenAutoEncoder::FindBoneIndicesFromArrayViews(TArrayView<int32> OutBoneIndices, const TArrayView<const FName> InBoneNames) const
{
	check(OutBoneIndices.Num() == InBoneNames.Num());
	const int32 BoneNum = InBoneNames.Num();
	for (int32 BoneIdx = 0; BoneIdx < BoneNum; BoneIdx++)
	{
		OutBoneIndices[BoneIdx] = FindBoneIndex(InBoneNames[BoneIdx]);
	}
}

int32 UAnimGenAutoEncoder::GetAttributeNum() const
{
	return AttributeNames.Num();
}

FName UAnimGenAutoEncoder::GetAttributeName(const int32 FrameAttributeIdx) const
{
	if (FrameAttributeIdx < 0 || FrameAttributeIdx >= AttributeNames.Num()) { return NAME_None; }
	return AttributeNames[FrameAttributeIdx];
}

EAnimDatabaseAttributeType UAnimGenAutoEncoder::GetAttributeType(const int32 FrameAttributeIdx) const
{
	if (FrameAttributeIdx < 0 || FrameAttributeIdx >= AttributeTypes.Num()) { return EAnimDatabaseAttributeType::Null; }
	return AttributeTypes[FrameAttributeIdx];
}

int32 UAnimGenAutoEncoder::FindAttributeIndex(const FName FrameAttributeName) const
{
	return AttributeNames.Find(FrameAttributeName);
}

const TArray<FName>& UAnimGenAutoEncoder::GetAttributeNames() const
{
	return AttributeNames;
}

const TArray<EAnimDatabaseAttributeType>& UAnimGenAutoEncoder::GetAttributeTypes() const
{
	return AttributeTypes;
}

int32 UAnimGenAutoEncoder::GetContentHash() const
{
	if (EncoderNetwork && DecoderNetwork)
	{
		return EncoderNetwork->GetContentHash() ^ DecoderNetwork->GetContentHash();
	}
	else
	{
		return 0;
	}
}

const TArray<int32>& UAnimGenAutoEncoder::GetBoneParents() const
{
	return BoneParents;
}

int32 UAnimGenAutoEncoder::GetBoneParent(const int32 BoneIdx) const
{
	return BoneParents.IsValidIndex(BoneIdx) ? BoneParents[BoneIdx] : INDEX_NONE;
}

void UAnimGenAutoEncoder::GetRequiredBoneIndicesAndParents(TArray<int32>& OutRequiredBoneIndices, TArray<int32>& OutRequiredParentIndices) const
{
	const int32 RequiredBoneNum = AutoEncodedRequiredBoneIndices.Num();

	OutRequiredBoneIndices.SetNumUninitialized(RequiredBoneNum);
	OutRequiredParentIndices.SetNumUninitialized(RequiredBoneNum);

	for (int32 RequiredBoneIdx = 0; RequiredBoneIdx < RequiredBoneNum; RequiredBoneIdx++)
	{
		OutRequiredBoneIndices[RequiredBoneIdx] = RequiredBoneIdx;

		// Walk up the hierarchy until a bone which is part of the required set is found, since the bone's immediate parent may not be in it

		int32 ParentBoneIdx = GetBoneParent(AutoEncodedRequiredBoneIndices[RequiredBoneIdx]);
		int32 ParentRequiredBoneIdx = INDEX_NONE;

		while (ParentBoneIdx != INDEX_NONE)
		{
			ParentRequiredBoneIdx = AutoEncodedRequiredBoneIndices.Find(ParentBoneIdx);
			if (ParentRequiredBoneIdx != INDEX_NONE) { break; }

			ParentBoneIdx = GetBoneParent(ParentBoneIdx);
		}

		OutRequiredParentIndices[RequiredBoneIdx] = ParentRequiredBoneIdx;
	}
}

void UAnimGenAutoEncoder::ToPoseVectors(
	const TLearningArrayView<2, float> OutPoseVectors,
	const UE::AnimDatabase::FPoseDataConstView& InPoseData) const
{
	ToPoseVectors(OutPoseVectors, InPoseData, UE::Learning::FIndexSet(0, GetBoneNum()));
}

void UAnimGenAutoEncoder::FromPoseVectors(
	const UE::AnimDatabase::FPoseDataView& OutPoseData,
	const TLearningArrayView<2, const float> InPoseVectors,
	const TLearningArrayView<1, const FVector> InRootLocations,
	const TLearningArrayView<1, const FQuat4f> InRootRotations) const
{
	FromPoseVectors(OutPoseData, InPoseVectors, InRootLocations, InRootRotations, UE::Learning::FIndexSet(0, GetBoneNum()));
}

void UAnimGenAutoEncoder::SetDefaultPoseData(const UE::AnimDatabase::FPoseDataView& OutPoseData) const
{
	SetDefaultPoseData(OutPoseData, UE::Learning::FIndexSet(0, GetBoneNum()));
}

void UAnimGenAutoEncoder::ToPoseVectors(
	const TLearningArrayView<2, float> OutPoseVectors,
	const UE::AnimDatabase::FPoseDataConstView& InPoseData,
	const UE::Learning::FIndexSet BoneIndices) const
{
	UE::AnimDatabase::PoseData::ToPoseVectors(
		OutPoseVectors,
		InPoseData,
		AutoEncodedBoneLocationIndices,
		AutoEncodedBoneRotationIndices,
		AutoEncodedBoneScaleIndices,
		DefaultBoneLocations,
		DefaultBoneRotations,
		DefaultBoneScales,
		BoneIndices);
}

void UAnimGenAutoEncoder::FromPoseVectors(
	const UE::AnimDatabase::FPoseDataView& OutPoseData,
	const TLearningArrayView<2, const float> InPoseVectors,
	const TLearningArrayView<1, const FVector> InRootLocations,
	const TLearningArrayView<1, const FQuat4f> InRootRotations,
	const UE::Learning::FIndexSet BoneIndices) const
{
	UE::AnimDatabase::PoseData::FromPoseVectors(
		OutPoseData,
		InPoseVectors,
		InRootLocations,
		InRootRotations,
		AutoEncodedBoneLocationIndices,
		AutoEncodedBoneRotationIndices,
		AutoEncodedBoneScaleIndices,
		DefaultBoneLocations,
		DefaultBoneRotations,
		DefaultBoneScales,
		BoneIndices);
}

void UAnimGenAutoEncoder::SetDefaultPoseData(
	const UE::AnimDatabase::FPoseDataView& OutPoseData,
	const UE::Learning::FIndexSet BoneIndices) const
{
	UE::AnimDatabase::PoseData::SetDefaultPoseData(
		OutPoseData,
		DefaultBoneLocations,
		DefaultBoneRotations,
		DefaultBoneScales,
		BoneIndices);
}

void UAnimGenAutoEncoder::NormalizePoseVectors(TLearningArrayView<2, float> InOutPoseVectors) const
{
	check(InOutPoseVectors.Num<1>() == PoseVectorOffset.Num());
	check(InOutPoseVectors.Num<1>() == PoseVectorScale.Num());

	UE::AnimDatabase::Math::NormalizeInplace(InOutPoseVectors, PoseVectorOffset, PoseVectorScale);
}

void UAnimGenAutoEncoder::DenormalizePoseVectors(TLearningArrayView<2, float> InOutPoseVectors) const
{
	check(InOutPoseVectors.Num<1>() == PoseVectorOffset.Num());
	check(InOutPoseVectors.Num<1>() == PoseVectorScale.Num());

	UE::AnimDatabase::Math::DenormalizeInplace(InOutPoseVectors, PoseVectorOffset, PoseVectorScale);
}

void UAnimGenAutoEncoder::ClampPoseVectors(TLearningArrayView<2, float> InOutPoseVectors) const
{
	check(InOutPoseVectors.Num<1>() == PoseVectorMin.Num());
	check(InOutPoseVectors.Num<1>() == PoseVectorMax.Num());

	UE::AnimDatabase::Math::ClampInplace(InOutPoseVectors, PoseVectorMin, PoseVectorMax);
}

void UAnimGenAutoEncoderLibrary::MakeEncodedPoses(
	TArray<FAnimGenEncodedPose>& OutEncodedPoses,
	const UAnimDatabase* Database,
	const UAnimGenAutoEncoder* AutoEncoder,
	const FAnimDatabaseFrames& Frames)
{
	OutEncodedPoses.Reset();
	OutEncodedPoses.SetNum(Frames.IsValid() ? Frames.FrameSet->GetTotalFrameNum() : 0);

	MakeEncodedPosesFromArrayView(OutEncodedPoses, Database, AutoEncoder, Frames);
}

void UAnimGenAutoEncoderLibrary::MakeEncodedPosesFromArrayView(
	TArrayView<FAnimGenEncodedPose> OutEncodedPoses,
	const UAnimDatabase* Database,
	const UAnimGenAutoEncoder* AutoEncoder,
	const FAnimDatabaseFrames& Frames)
{
	const int32 TotalFrameNum = Frames.IsValid() ? Frames.FrameSet->GetTotalFrameNum() : 0;

	checkf(OutEncodedPoses.Num() == TotalFrameNum,
		TEXT("MakeEncodedPoses: Output array view has %d entries but the given Frames contain %d frames."),
		OutEncodedPoses.Num(), TotalFrameNum);

	// Empty the output encodings so that a failure part-way through this function doesn't leave stale data behind

	for (FAnimGenEncodedPose& EncodedPose : OutEncodedPoses)
	{
		EncodedPose.Encoding.Reset();
	}

	// Check for Errors

	if (!Database)
	{
		UE_LOGFMT(LogAnimGen, Warning, "MakeEncodedPoses: Database is invalid.");
		return;
	}

	if (!AutoEncoder || !AutoEncoder->IsValid())
	{
		UE_LOGFMT(LogAnimGen, Warning, "MakeEncodedPoses: AutoEncoder is invalid or has not been trained.");
		return;
	}

	if (!Frames.IsValid())
	{
		UE_LOGFMT(LogAnimGen, Warning, "MakeEncodedPoses: Frames are invalid.");
		return;
	}

	if (TotalFrameNum == 0)
	{
		return;
	}

	// Compute Frame Attributes

	const int32 AttributeNum = AutoEncoder->GetAttributeNum();

	TArray<FAnimDatabaseFrameAttribute> FrameAttributeObjects;

	if (AttributeNum > 0)
	{
#if WITH_EDITORONLY_DATA

		if (AutoEncoder->TrainedFrameAttributes.Num() != AttributeNum)
		{
			UE_LOGFMT(LogAnimGen, Warning, "MakeEncodedPoses: AutoEncoder '{AutoEncoder}' has no record of the Frame Attribute functions it was "
				"trained with. Is the asset out-of-date?", *AutoEncoder->GetName());
			return;
		}

		const FAnimDatabaseFrameRanges DatabaseFrameRanges = UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromDatabase(Database);

		FrameAttributeObjects.SetNum(AttributeNum);
		for (int32 AttributeIdx = 0; AttributeIdx < AttributeNum; AttributeIdx++)
		{
			FrameAttributeObjects[AttributeIdx] = UAnimDatabaseFrameAttributeLibrary::MakeFrameAttributeFromFunction(
				Database, DatabaseFrameRanges, AutoEncoder->TrainedFrameAttributes[AttributeIdx].FrameAttribute);

			if (!FrameAttributeObjects[AttributeIdx].IsValid())
			{
				FrameAttributeObjects[AttributeIdx] = UAnimDatabaseFrameAttributeLibrary::MakeNullFrameAttribute(DatabaseFrameRanges);
			}

			if (FrameAttributeObjects[AttributeIdx].Type != AutoEncoder->GetAttributeType(AttributeIdx))
			{
				UE_LOGFMT(LogAnimGen, Warning, "MakeEncodedPoses: Type of Frame Attribute '{Attribute}' does not match the one used to train "
					"AutoEncoder '{AutoEncoder}'.", *AutoEncoder->GetAttributeName(AttributeIdx).ToString(), *AutoEncoder->GetName());
				return;
			}
		}

#else

		UE_LOGFMT(LogAnimGen, Warning, "MakeEncodedPoses: AutoEncoder '{AutoEncoder}' was trained with Frame Attributes, which can only be "
			"re-evaluated on a database in the editor.", *AutoEncoder->GetName());
		return;

#endif
	}

	// Get and check required bones

	const int32 RequiredBoneNum = AutoEncoder->AutoEncodedRequiredBoneIndices.Num();

	TArray<int32> DatabaseRequiredBones;
	DatabaseRequiredBones.SetNumUninitialized(RequiredBoneNum);
	for (int32 BoneIdx = 0; BoneIdx < RequiredBoneNum; BoneIdx++)
	{
		const FName BoneName = AutoEncoder->GetBoneName(AutoEncoder->AutoEncodedRequiredBoneIndices[BoneIdx]);
		DatabaseRequiredBones[BoneIdx] = Database->FindBoneIndex(BoneName);

		if (DatabaseRequiredBones[BoneIdx] == INDEX_NONE)
		{
			UE_LOGFMT(LogAnimGen, Warning, "MakeEncodedPoses: Bone '{Bone}' from AutoEncoder '{AutoEncoder}' not found in Database '{Database}'.",
				*BoneName.ToString(), *AutoEncoder->GetName(), *Database->GetName());
			return;
		}
	}

	if (!UE::AnimDatabase::Math::BoneIndicesAreSortedAndUnique(DatabaseRequiredBones))
	{
		UE_LOGFMT(LogAnimGen, Warning, "MakeEncodedPoses: Bones from AutoEncoder '{AutoEncoder}' are ordered differently in the skeleton of Database '{Database}'.",
			*AutoEncoder->GetName(), *Database->GetName());
		return;
	}

	// Find the sequence, and the time in that sequence, associated with each frame in the set

	TLearningArray<1, int32> FrameSequences;
	TLearningArray<1, float> FrameTimes;
	FrameSequences.SetNumUninitialized({ TotalFrameNum });
	FrameTimes.SetNumUninitialized({ TotalFrameNum });

	UE::Learning::FrameSet::AllFrameSequences(FrameSequences, *Frames.FrameSet);
	UE::Learning::FrameSet::AllFrameTimes(FrameTimes, *Frames.FrameSet, 1.0f / FMath::Max(Database->GetFrameRate().AsDecimal(), UE_SMALL_NUMBER));

	// Make sure everything is loaded before sampling

	Database->WaitForCompressionOnAnimSequencesFromArrayView(FrameSequences);

	// Sample the pose data for each of the frames

	UE::AnimDatabase::FPoseData PoseData;
	PoseData.Resize(TotalFrameNum, RequiredBoneNum, AutoEncoder->GetAttributeTypes(), AutoEncoder->GetAttributeNames());

	Database->SamplePoseSubsetData(PoseData.View(), FrameSequences, FrameTimes, DatabaseRequiredBones, FrameAttributeObjects);

	// Extract Pose Vectors

	const int32 PoseVectorSize = AutoEncoder->GetPoseVectorSize();

	TLearningArray<2, float> PoseVectors;
	PoseVectors.SetNumUninitialized({ TotalFrameNum, PoseVectorSize });

	UE::Learning::SlicedParallelFor(TotalFrameNum, 512, [AutoEncoder, &PoseVectors, &PoseData](int32 SliceStart, int32 SliceLength)
		{
			AutoEncoder->ToPoseVectors(
				PoseVectors.Slice(SliceStart, SliceLength),
				PoseData.ConstSlice(SliceStart, SliceLength),
				AutoEncoder->AutoEncodedRequiredBoneIndices);

			AutoEncoder->ClampPoseVectors(PoseVectors.Slice(SliceStart, SliceLength));
			AutoEncoder->NormalizePoseVectors(PoseVectors.Slice(SliceStart, SliceLength));
		});

	PoseData.Empty();

	// Encode Pose Vectors

	const int32 PoseEncodingSize = AutoEncoder->GetEncodingSize();

	// The network can have been updated without a model if the runtime failed to create one
	if (AutoEncoder->EncoderNetwork->IsEmpty())
	{
		UE_LOGFMT(LogAnimGen, Warning, "MakeEncodedPoses: Encoder network of AutoEncoder '{AutoEncoder}' has no model.", *AutoEncoder->GetName());
		return;
	}

	TSharedPtr<UE::Learning::FNeuralNetworkInference> BatchInference = AutoEncoder->EncoderNetwork->GetNetwork()->CreateInferenceObject(TotalFrameNum);

	if (BatchInference->GetInputSize() != PoseVectorSize ||
		BatchInference->GetOutputSize() != PoseEncodingSize)
	{
		UE_LOGFMT(LogAnimGen, Warning, "MakeEncodedPoses: Encoder network sizes of AutoEncoder '{AutoEncoder}' don't match its pose vector and "
			"encoding sizes. Is the asset out-of-date?", *AutoEncoder->GetName());
		return;
	}

	TLearningArray<2, float> EncodedVectors;
	EncodedVectors.SetNumUninitialized({ TotalFrameNum, PoseEncodingSize });

	BatchInference->Evaluate(EncodedVectors, PoseVectors);
	BatchInference.Reset();
	PoseVectors.Empty();

	// Write out the encoding for each frame

	for (int32 FrameIdx = 0; FrameIdx < TotalFrameNum; FrameIdx++)
	{
		OutEncodedPoses[FrameIdx].Encoding.SetNumUninitialized(PoseEncodingSize);
		UE::Learning::Array::Copy(TLearningArrayView<1, float>(OutEncodedPoses[FrameIdx].Encoding), EncodedVectors[FrameIdx]);
	}
}

void UAnimGenAutoEncoderLibrary::DrawDebugEncodedPose(
	const FDebugDrawer& Drawer,
	const UAnimGenAutoEncoder* AutoEncoder,
	const FAnimGenEncodedPose& EncodedPose,
	const FTransform& Transform,
	const FDrawDebugSkeletonSettings& Settings,
	const FLinearColor Color,
	const bool bDepthTest,
	const bool bDrawRequiredBonesOnly)
{
	// Check for Errors

	if (!AutoEncoder || !AutoEncoder->IsValid())
	{
		UE_LOGFMT(LogAnimGen, Warning, "DrawDebugEncodedPose: AutoEncoder is invalid or has not been trained.");
		return;
	}

	const int32 BoneNum = AutoEncoder->GetBoneNum();
	const int32 PoseVectorSize = AutoEncoder->GetPoseVectorSize();
	const int32 PoseEncodingSize = AutoEncoder->GetEncodingSize();

	if (EncodedPose.Encoding.Num() != PoseEncodingSize)
	{
		UE_LOGFMT(LogAnimGen, Warning, "DrawDebugEncodedPose: Encoded pose has {Num} entries but AutoEncoder '{AutoEncoder}' has an encoding "
			"size of {Size}.", EncodedPose.Encoding.Num(), *AutoEncoder->GetName(), PoseEncodingSize);
		return;
	}

	// The network can have been updated without a model if the runtime failed to create one
	if (AutoEncoder->DecoderNetwork->IsEmpty())
	{
		UE_LOGFMT(LogAnimGen, Warning, "DrawDebugEncodedPose: Decoder network of AutoEncoder '{AutoEncoder}' has no model.", *AutoEncoder->GetName());
		return;
	}

	TSharedPtr<UE::Learning::FNeuralNetworkInference> Inference = AutoEncoder->DecoderNetwork->GetNetwork()->CreateInferenceObject(1);

	if (Inference->GetInputSize() != PoseEncodingSize ||
		Inference->GetOutputSize() != PoseVectorSize)
	{
		UE_LOGFMT(LogAnimGen, Warning, "DrawDebugEncodedPose: Decoder network sizes of AutoEncoder '{AutoEncoder}' don't match its encoding and "
			"pose vector sizes. Is the asset out-of-date?", *AutoEncoder->GetName());
		return;
	}

	// Decode the encoding back into a pose vector

	TLearningArray<2, float> EncodedVectors;
	EncodedVectors.SetNumUninitialized({ 1, PoseEncodingSize });
	UE::Learning::Array::Copy(EncodedVectors[0], TLearningArrayView<1, const float>(EncodedPose.Encoding));

	TLearningArray<2, float> PoseVectors;
	PoseVectors.SetNumUninitialized({ 1, PoseVectorSize });

	Inference->Evaluate(PoseVectors, EncodedVectors);
	Inference.Reset();

	AutoEncoder->DenormalizePoseVectors(PoseVectors);
	AutoEncoder->ClampPoseVectors(PoseVectors);

	// Convert the pose vector into pose data, using the given Transform as the root

	TLearningArray<1, FVector> RootLocations;
	TLearningArray<1, FQuat4f> RootRotations;
	RootLocations.SetNumUninitialized({ 1 });
	RootRotations.SetNumUninitialized({ 1 });
	RootLocations[0] = Transform.GetLocation();
	RootRotations[0] = ((FQuat4f)Transform.GetRotation()).GetNormalized();

	UE::AnimDatabase::FPoseData PoseData;
	PoseData.Resize(1, BoneNum, AutoEncoder->GetAttributeTypes(), AutoEncoder->GetAttributeNames());

	AutoEncoder->FromPoseVectors(PoseData.View(), PoseVectors, RootLocations, RootRotations);

	// Compute the global bone transforms

	UE::AnimDatabase::FPoseGlobalBoneData GlobalBoneData;
	GlobalBoneData.Resize(1, BoneNum);

	UE::AnimDatabase::PoseData::ForwardKinematics(
		GlobalBoneData.View(),
		PoseData.LocalBoneData.ConstView(),
		PoseData.RootData.ConstView(),
		AutoEncoder->GetBoneParents());

	// Find which bones to draw

	TArray<int32> AllBoneIndices;

	if (!bDrawRequiredBonesOnly)
	{
		AllBoneIndices.SetNumUninitialized(BoneNum);
		for (int32 BoneIdx = 0; BoneIdx < BoneNum; BoneIdx++)
		{
			AllBoneIndices[BoneIdx] = BoneIdx;
		}
	}

	// Draw the skeleton

	UDrawDebugLibrary::DrawDebugSkeletonArrayView(
		Drawer,
		PoseData.RootData.RootLocations[0],
		PoseData.RootData.RootRotations[0],
		GlobalBoneData.BoneLocations[0],
		GlobalBoneData.BoneRotations[0],
		bDrawRequiredBonesOnly ? AutoEncoder->AutoEncodedRequiredBoneIndices : AllBoneIndices,
		AutoEncoder->GetBoneParents(),
		Color,
		bDepthTest,
		Settings);
}

#if WITH_EDITOR

void UAnimGenAutoEncoderDebugDraw_ContactTimings::DrawDebug_Implementation(
	const FDebugDrawer& Drawer,
	const FDebugDrawer& CanvasDrawer,
	const FAnimDatabasePoseState& InOriginalPoseState,
	const FAnimDatabasePoseState& InReconstructedPoseState,
	const UAnimDatabase* InDatabase,
	const FAnimDatabaseFrameRanges& InFrameRanges,
	const FTransform& RangeViewportTransform,
	const UAnimGenAutoEncoder* InAutoEncoder,
	const int32 CharacterIdx,
	const int32 SequenceIdx,
	const float SequenceTime,
	const int32 RangeStart,
	const int32 RangeLength,
	const FLinearColor& IdentifierColor,
	const FLinearColor& OriginalColor,
	const FLinearColor& ReconstructedColor)
{
	const int32 LeftToeBoneIndex = InAutoEncoder->FindBoneIndex(LeftToeBoneName);
	const int32 LeftToeContactAttributeIndex = InAutoEncoder->FindAttributeIndex(LeftContactCurveAttribute);

	if (LeftToeBoneIndex != INDEX_NONE && LeftToeContactAttributeIndex != INDEX_NONE)
	{
		UDrawDebugLibrary::DrawDebugCircle(
			Drawer,
			UAnimDatabasePoseStateLibrary::PoseStateBoneWorldLocation(InOriginalPoseState, LeftToeBoneIndex),
			FRotator::ZeroRotator,
			UDrawDebugLibrary::MakeDrawDebugLineStyleFromColor(OriginalColor),
			true,
			ContactCircleRadius * UAnimDatabasePoseStateLibrary::PoseStateFloatAttribute(InOriginalPoseState, LeftToeContactAttributeIndex));

		UDrawDebugLibrary::DrawDebugCircle(
			Drawer,
			UAnimDatabasePoseStateLibrary::PoseStateBoneWorldLocation(InReconstructedPoseState, LeftToeBoneIndex),
			FRotator::ZeroRotator,
			UDrawDebugLibrary::MakeDrawDebugLineStyleFromColor(ReconstructedColor),
			true,
			ContactCircleRadius * UAnimDatabasePoseStateLibrary::PoseStateFloatAttribute(InReconstructedPoseState, LeftToeContactAttributeIndex));
	}

	const int32 RightToeBoneIndex = InAutoEncoder->FindBoneIndex(RightToeBoneName);
	const int32 RightToeContactAttributeIndex = InAutoEncoder->FindAttributeIndex(RightContactCurveAttribute);

	if (RightToeBoneIndex != INDEX_NONE && RightToeContactAttributeIndex != INDEX_NONE)
	{
		UDrawDebugLibrary::DrawDebugCircle(
			Drawer,
			UAnimDatabasePoseStateLibrary::PoseStateBoneWorldLocation(InOriginalPoseState, RightToeBoneIndex),
			FRotator::ZeroRotator,
			UDrawDebugLibrary::MakeDrawDebugLineStyleFromColor(OriginalColor),
			true,
			ContactCircleRadius * UAnimDatabasePoseStateLibrary::PoseStateFloatAttribute(InOriginalPoseState, RightToeContactAttributeIndex));

		UDrawDebugLibrary::DrawDebugCircle(
			Drawer,
			UAnimDatabasePoseStateLibrary::PoseStateBoneWorldLocation(InReconstructedPoseState, RightToeBoneIndex),
			FRotator::ZeroRotator,
			UDrawDebugLibrary::MakeDrawDebugLineStyleFromColor(ReconstructedColor),
			true,
			ContactCircleRadius * UAnimDatabasePoseStateLibrary::PoseStateFloatAttribute(InReconstructedPoseState, RightToeContactAttributeIndex));
	}
}

void UAnimGenAutoEncoderDebugDraw_Attributes::DrawDebug_Implementation(
	const FDebugDrawer& Drawer,
	const FDebugDrawer& CanvasDrawer,
	const FAnimDatabasePoseState& InOriginalPoseState,
	const FAnimDatabasePoseState& InReconstructedPoseState,
	const UAnimDatabase* InDatabase,
	const FAnimDatabaseFrameRanges& InFrameRanges,
	const FTransform& RangeViewportTransform,
	const UAnimGenAutoEncoder* InAutoEncoder,
	const int32 CharacterIdx,
	const int32 SequenceIdx,
	const float SequenceTime,
	const int32 RangeStart,
	const int32 RangeLength,
	const FLinearColor& IdentifierColor,
	const FLinearColor& OriginalColor,
	const FLinearColor& ReconstructedColor)
{
	const int32 AttributeNum = UAnimDatabasePoseStateLibrary::PoseStateAttributeNum(InOriginalPoseState);

	const float Offset = VerticalSpacing + CharacterIdx * 2 * AttributeNum * VerticalSpacing;

	FDrawDebugCanvasTextSettings Settings;
	Settings.bShadow = true;

	for (int32 AttributeIdx = 0; AttributeIdx < AttributeNum; AttributeIdx++)
	{
		UDrawDebugLibrary::DrawDebugCanvasStringView(
			CanvasDrawer,
			FVector2D(VerticalSpacing, Offset + AttributeIdx * 2 * VerticalSpacing),
			FString::Printf(TEXT("%s (%s)"),
				*UAnimDatabasePoseStateLibrary::PoseStateAttributeName(InOriginalPoseState, AttributeIdx).ToString(),
				UAnimDatabaseFrameAttributeLibrary::AttributeTypeNameInternal(UAnimDatabasePoseStateLibrary::PoseStateAttributeType(InOriginalPoseState, AttributeIdx))),
			IdentifierColor,
			Settings);
	}

	for (int32 AttributeIdx = 0; AttributeIdx < AttributeNum; AttributeIdx++)
	{
		UDrawDebugLibrary::DrawDebugCanvasStringView(
			CanvasDrawer,
			FVector2D(VerticalSpacing + PropertyHorizontalOffset, Offset + AttributeIdx * 2 * VerticalSpacing),
			UAnimDatabasePoseStateLibrary::PoseStateIsAttributeActive(InOriginalPoseState, AttributeIdx) ?
			*UAnimDatabasePoseStateLibrary::PoseStateAttributeString(InOriginalPoseState, AttributeIdx) : TEXT("Inactive"),
			OriginalColor,
			Settings);
	}

	for (int32 AttributeIdx = 0; AttributeIdx < AttributeNum; AttributeIdx++)
	{
		UDrawDebugLibrary::DrawDebugCanvasStringView(
			CanvasDrawer,
			FVector2D(VerticalSpacing + PropertyHorizontalOffset, Offset + AttributeIdx * 2 * VerticalSpacing + VerticalSpacing),
			UAnimDatabasePoseStateLibrary::PoseStateIsAttributeActive(InReconstructedPoseState, AttributeIdx) ?
			*UAnimDatabasePoseStateLibrary::PoseStateAttributeString(InReconstructedPoseState, AttributeIdx) : TEXT("Inactive"),
			ReconstructedColor,
			Settings);
	}
}

#endif

#if WITH_EDITOR

void UAnimGenAutoEncoderTrainer::StartTraining()
{
	if (IsTraining()) { return; }

	if (UAnimGenAutoEncoder* AutoEncoder = GetTypedOuter<UAnimGenAutoEncoder>())
	{
		// Clear Error Message

		ErrorMessage = FText();

		// Find Training Database and validate that it is correct

		const UAnimDatabase* TrainingDatabase = AutoEncoder->TrainingSettings->Database.LoadSynchronous();
		if (!TrainingDatabase)
		{
			ErrorMessage = LOCTEXT("DatabaseNotProvidedError", "Error: Database not Provided");
			return;
		}

		const USkeleton* TrainingSkeleton = TrainingDatabase->GetSkeleton();
		if (!TrainingSkeleton)
		{
			ErrorMessage = LOCTEXT("SkeletonNotProvidedError", "Error: Database contains no Skeleton");
			return;
		}

		const int32 BoneNum = TrainingDatabase->GetBoneNum();
		if (BoneNum == 0)
		{
			ErrorMessage = LOCTEXT("NoBonesError", "Error: Skeleton contains no bones");
			return;
		}

		// Compute Training Frame Ranges

		const FAnimDatabaseFrameRanges TrainingFrameRanges = AutoEncoder->TrainingSettings->FrameRanges ?
			UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromFunction(TrainingDatabase, UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromDatabase(TrainingDatabase), AutoEncoder->TrainingSettings->FrameRanges) :
			UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromDatabase(TrainingDatabase);

		if (!TrainingFrameRanges.IsValid())
		{
			ErrorMessage = LOCTEXT("TrainingFrameInvalidError", "Error: Training Frame Ranges are invalid");
			return;
		}

		const int32 TotalRangeNum = TrainingFrameRanges.FrameRangeSet->GetTotalRangeNum();

		if (TotalRangeNum == 0)
		{
			ErrorMessage = LOCTEXT("TrainingFrameEmptyError", "Error: Training Frame Ranges are empty");
			return;
		}

		// Checking Empty and Additives

		TArray<int32> RangeSequenceIndices;
		RangeSequenceIndices.SetNumUninitialized(TotalRangeNum);
		UE::Learning::FrameRangeSet::AllRangeSequences(RangeSequenceIndices, *TrainingFrameRanges.FrameRangeSet);

		for (int32 RangeIdx = 0; RangeIdx < TotalRangeNum; RangeIdx++)
		{
			const UAnimSequence* AnimSequence = TrainingDatabase->GetAnimSequence(RangeSequenceIndices[RangeIdx]);

			if (!AnimSequence)
			{
				ErrorMessage = LOCTEXT("NullAnimationError", "Error: Training data contains null animations.");
				return;
			}

			if (AnimSequence->IsValidAdditive())
			{
				ErrorMessage = FText::Format(LOCTEXT("AdditiveAnimationError", "Error: Training data contains additive animations: {0}."), FText::FromString(AnimSequence->GetName()));
				return;
			}
		}

		// Allocate and Fill Range Data

		RangeStarts = UE::Learning::SharedMemory::Allocate<1, int32>({ TotalRangeNum });
		RangeLengths = UE::Learning::SharedMemory::Allocate<1, int32>({ TotalRangeNum });

		int32 TotalFrameNum = 0;
		for (int32 RangeIdx = 0; RangeIdx < TotalRangeNum; RangeIdx++)
		{
			RangeStarts.View[RangeIdx] = TotalFrameNum;
			RangeLengths.View[RangeIdx] = TrainingFrameRanges.FrameRangeSet->GetAllRangeLengths()[RangeIdx];
			TotalFrameNum += TrainingFrameRanges.FrameRangeSet->GetAllRangeLengths()[RangeIdx];
		}

		// Create Attributes or Check Attributes Match

		USkeleton* Skeleton = TrainingDatabase->GetSkeleton();
		AutoEncoder->TrainedSkeleton = Skeleton;

		TArray<FAnimDatabaseFrameAttribute> TrainingDatabaseFrameAttributes;
		int32 AttributeNum = AutoEncoder->TrainingSettings->FrameAttributes.Num();

		TrainingDatabaseFrameAttributes.SetNum(AttributeNum);
		AutoEncoder->AttributeNames.SetNumUninitialized(AttributeNum);
		AutoEncoder->AttributeTypes.SetNumUninitialized(AttributeNum);
		AutoEncoder->TrainedFrameAttributes.SetNum(AttributeNum);
		for (int32 AttributeIdx = 0; AttributeIdx < AttributeNum; AttributeIdx++)
		{
			AutoEncoder->TrainedFrameAttributes[AttributeIdx].Name = AutoEncoder->TrainingSettings->FrameAttributes[AttributeIdx].Name;
			AutoEncoder->TrainedFrameAttributes[AttributeIdx].FrameAttribute = DuplicateObject(AutoEncoder->TrainingSettings->FrameAttributes[AttributeIdx].FrameAttribute, AutoEncoder);

			TrainingDatabaseFrameAttributes[AttributeIdx] = UAnimDatabaseFrameAttributeLibrary::MakeFrameAttributeFromFunction(
				TrainingDatabase,
				TrainingFrameRanges,
				AutoEncoder->TrainedFrameAttributes[AttributeIdx].FrameAttribute);

			if (!TrainingDatabaseFrameAttributes[AttributeIdx].IsValid())
			{
				ErrorMessage = FText::Format(LOCTEXT("InvalidFrameAttribute", "Error: Frame Attribute for {0} is invalid."), FText::FromName(AutoEncoder->TrainedFrameAttributes[AttributeIdx].Name));
				AutoEncoder->AttributeNames.Empty();
				AutoEncoder->AttributeTypes.Empty();
				AutoEncoder->TrainedFrameAttributes.Empty();
				return;
			}

			AutoEncoder->AttributeNames[AttributeIdx] = AutoEncoder->TrainingSettings->FrameAttributes[AttributeIdx].Name;
			AutoEncoder->AttributeTypes[AttributeIdx] = TrainingDatabaseFrameAttributes[AttributeIdx].Type;
		}

		AutoEncoder->TrainedContentHash = UAnimDatabaseFrameRangesLibrary::FrameRangesContentHash(TrainingDatabase, TrainingFrameRanges);

		// Extract Animation Data

		TrainingDatabase->WaitForCompressionOnAnimSequencesFromArrayView(RangeSequenceIndices);

		UE::AnimDatabase::FPoseData PoseData;
		PoseData.Resize(TotalFrameNum, BoneNum, AutoEncoder->GetAttributeTypes(), AutoEncoder->GetAttributeNames());

		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("SamplingAnimationData", "Sampling Animation Data"));
			SlowTask.MakeDialog();

			ParallelFor(TotalRangeNum, [this, TrainingDatabase, &TrainingFrameRanges, &TrainingDatabaseFrameAttributes, &RangeSequenceIndices, &PoseData](int32 RangeIdx)
				{
					TrainingDatabase->GetPoseData(
						PoseData.Slice(RangeStarts.View[RangeIdx], RangeLengths.View[RangeIdx]),
						RangeSequenceIndices[RangeIdx],
						TrainingFrameRanges.FrameRangeSet->GetAllRangeStarts()[RangeIdx],
						TrainingDatabaseFrameAttributes);
				});
		}

		const int32 TotalAttributeSize = PoseData.AttributeData.AttributeData.Num<1>();

		// Computing Averages

		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("ComputingAverages", "Computing Bone Averages"));
			SlowTask.MakeDialog();

			// Compute Excluded Bones

			const int32 ExcludedBoneNum = AutoEncoder->TrainingSettings->ExcludedBones.Num();
			TArray<int32, TInlineAllocator<64>> ExcludedBones;
			ExcludedBones.Reserve(ExcludedBoneNum);
			for (int32 ExcludedBoneIdx = 0; ExcludedBoneIdx < ExcludedBoneNum; ExcludedBoneIdx++)
			{
				const int32 BoneIndex = TrainingDatabase->FindBoneIndex(AutoEncoder->TrainingSettings->ExcludedBones[ExcludedBoneIdx].BoneName);
				if (BoneIndex != INDEX_NONE)
				{
					ExcludedBones.Add(BoneIndex);
				}
			}

			// Exclude Virtual Bones

			if (AutoEncoder->TrainingSettings->bExcludeVirtualBones)
			{
				for (const FBoneIndexType VirtualBone : Skeleton->GetReferenceSkeleton().GetRequiredVirtualBones())
				{
					ExcludedBones.Add((int32)VirtualBone);
				}
			}

			AutoEncoder->BoneNames.SetNumUninitialized(BoneNum);
			AutoEncoder->BoneParents.SetNumUninitialized(BoneNum);
			AutoEncoder->DefaultBoneLocations.SetNumUninitialized(BoneNum);
			AutoEncoder->DefaultBoneRotations.SetNumUninitialized(BoneNum);
			AutoEncoder->DefaultBoneScales.SetNumUninitialized(BoneNum);

			for (int32 BoneIdx = 0; BoneIdx < BoneNum; BoneIdx++)
			{
				AutoEncoder->BoneNames[BoneIdx] = Skeleton->GetReferenceSkeleton().GetBoneName(BoneIdx);
				AutoEncoder->BoneParents[BoneIdx] = Skeleton->GetReferenceSkeleton().GetParentIndex(BoneIdx);
			}

			UE::AnimDatabase::PoseData::ComputeDefaultBoneValuesAndIndices(
				AutoEncoder->DefaultBoneLocations,
				AutoEncoder->DefaultBoneRotations,
				AutoEncoder->DefaultBoneScales,
				AutoEncoder->AutoEncodedBoneLocationIndices,
				AutoEncoder->AutoEncodedBoneRotationIndices,
				AutoEncoder->AutoEncodedBoneScaleIndices,
				PoseData.LocalBoneData.ConstView(),
				TrainingDatabase->GetSkeleton()->GetReferenceSkeleton().GetRefBonePose(),
				ExcludedBones);

			UE::AnimDatabase::PoseData::ComputeRequiredBoneIndices(
				AutoEncoder->AutoEncodedRequiredBoneIndices,
				AutoEncoder->AutoEncodedBoneLocationIndices,
				AutoEncoder->AutoEncodedBoneRotationIndices,
				AutoEncoder->AutoEncodedBoneScaleIndices);
		}

		// Update Trained Bone Names

		const int32 BoneLocationNum = AutoEncoder->AutoEncodedBoneLocationIndices.Num();
		const int32 BoneRotationNum = AutoEncoder->AutoEncodedBoneRotationIndices.Num();
		const int32 BoneScaleNum = AutoEncoder->AutoEncodedBoneScaleIndices.Num();

		AutoEncoder->TrainedBoneLocations.SetNumUninitialized(BoneLocationNum);
		AutoEncoder->TrainedBoneRotations.SetNumUninitialized(BoneRotationNum);
		AutoEncoder->TrainedBoneScales.SetNumUninitialized(BoneScaleNum);

		for (int32 BoneIdx = 0; BoneIdx < BoneLocationNum; BoneIdx++)
		{
			AutoEncoder->TrainedBoneLocations[BoneIdx] = TrainingSkeleton->GetReferenceSkeleton().GetBoneName(AutoEncoder->AutoEncodedBoneLocationIndices[BoneIdx]);
		}

		for (int32 BoneIdx = 0; BoneIdx < BoneRotationNum; BoneIdx++)
		{
			AutoEncoder->TrainedBoneRotations[BoneIdx] = TrainingSkeleton->GetReferenceSkeleton().GetBoneName(AutoEncoder->AutoEncodedBoneRotationIndices[BoneIdx]);
		}

		for (int32 BoneIdx = 0; BoneIdx < BoneScaleNum; BoneIdx++)
		{
			AutoEncoder->TrainedBoneScales[BoneIdx] = TrainingSkeleton->GetReferenceSkeleton().GetBoneName(AutoEncoder->AutoEncodedBoneScaleIndices[BoneIdx]);
		}

		// Compute Pose Vectors

		const int32 PoseVectorSize = AutoEncoder->GetPoseVectorSize();

		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("ComputingPoseVectors", "Computing Pose Vectors"));
			SlowTask.MakeDialog();

			PoseVectors = UE::Learning::SharedMemory::Allocate<2, float>({ TotalFrameNum, PoseVectorSize });

			UE::Learning::SlicedParallelFor(TotalFrameNum, 512, [this, AutoEncoder, &PoseData](const int32 Start, const int32 Length)
			{
				AutoEncoder->ToPoseVectors(PoseVectors.View.Slice(Start, Length), PoseData.ConstSlice(Start, Length));
			});
		}
		
		// Compute Pose Vector Normalization

		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("ComputingNormalization", "Computing Normalization"));
			SlowTask.MakeDialog();

			AutoEncoder->PoseVectorOffset.SetNumUninitialized(PoseVectorSize);
			AutoEncoder->PoseVectorScale.SetNumUninitialized(PoseVectorSize);

			UE::AnimDatabase::PoseData::FitPoseVectorNormalization(
				AutoEncoder->PoseVectorOffset,
				AutoEncoder->PoseVectorScale,
				PoseVectors.View,
				BoneLocationNum,
				BoneRotationNum,
				BoneScaleNum,
				AutoEncoder->AttributeTypes);

			AutoEncoder->PoseVectorMin.SetNumUninitialized(PoseVectorSize);
			AutoEncoder->PoseVectorMax.SetNumUninitialized(PoseVectorSize);

			UE::Learning::SlicedParallelFor(PoseVectorSize, 64, [this, AutoEncoder](const int32 Start, const int32 Length)
				{
					UE::AnimDatabase::Math::ComputeMinMax(
						AutoEncoder->PoseVectorMin,
						AutoEncoder->PoseVectorMax,
						PoseVectors.View,
						Start,
						Length);
				});
		}

		// Normalize Pose Vectors

		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("NormalizingPoseVectors", "Normalizing Pose Vectors"));
			SlowTask.MakeDialog();

			UE::Learning::SlicedParallelFor(TotalFrameNum, 512, [this, AutoEncoder](const int32 Start, const int32 Length)
				{
					AutoEncoder->NormalizePoseVectors(PoseVectors.View.Slice(Start, Length));
				});
		}

		// Compute Normalized Mean and Std

		TLearningArray<1, float> PoseVectorNormalizedMean, PoseVectorNormalizedStd;
		PoseVectorNormalizedMean.SetNumUninitialized({ PoseVectorSize });
		PoseVectorNormalizedStd.SetNumUninitialized({ PoseVectorSize });

		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("ComputingNormalizedMeanStd", "Computing Normalized Mean and Std"));
			SlowTask.MakeDialog();

			UE::Learning::SlicedParallelFor(PoseVectorSize, 64, [this, &PoseVectorNormalizedMean, &PoseVectorNormalizedStd](const int32 Start, const int32 Length)
				{
					UE::AnimDatabase::Math::ComputeMeanStd(
						PoseVectorNormalizedMean,
						PoseVectorNormalizedStd,
						PoseVectors.View,
						Start,
						Length);

					for (int32 DimIdx = 0; DimIdx < Length; DimIdx++)
					{
						PoseVectorNormalizedStd[Start + DimIdx] = 
							PoseVectorNormalizedStd[Start + DimIdx] > UE_SMALL_NUMBER ? 
							FMath::Max(PoseVectorNormalizedStd[Start + DimIdx], UE_KINDA_SMALL_NUMBER) : 0.0f;
					}
				});
		}

		// Compute Pose Vector Weights

		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("ComputingWeights", "Computing Pose Vector Weights"));
			SlowTask.MakeDialog();

			PoseVectorWeights = UE::Learning::SharedMemory::Allocate<1, float>({ PoseVectorSize });

			UE::AnimDatabase::PoseData::ComputePoseVectorWeightsCylinderApprox(
				PoseVectorWeights.View,
				TrainingDatabase->GetSkeleton()->GetReferenceSkeleton().GetRefBonePose(),
				AutoEncoder->GetBoneParents(),
				AutoEncoder->AutoEncodedRequiredBoneIndices,
				AutoEncoder->AutoEncodedBoneLocationIndices,
				AutoEncoder->AutoEncodedBoneRotationIndices,
				AutoEncoder->AutoEncodedBoneScaleIndices,
				AutoEncoder->TrainingSettings->RootWeightMultiplier,
				AutoEncoder->TrainingSettings->BaseWeightMultiplier,
				AutoEncoder->TrainingSettings->AttributeWeightMultiplier);
		}

		// Controls

		TrainProcessControls = UE::Learning::SharedMemory::Allocate<1, volatile int32>({ TrainControlNum });
		UE::Learning::Array::Zero(TrainProcessControls.View);

		// Create Networks

		const int32 EncodingSize = AutoEncoder->TrainingSettings->EncodingSize;

		UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction BuilderActivationFunction = UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction::ReLU;
		switch (AutoEncoder->TrainingSettings->ActivationFunction)
		{
		case EAnimGenActivationFunction::ReLU: BuilderActivationFunction = UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction::ReLU; break;
		case EAnimGenActivationFunction::ELU: BuilderActivationFunction = UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction::ELU; break;
		case EAnimGenActivationFunction::TanH: BuilderActivationFunction = UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction::TanH; break;
		case EAnimGenActivationFunction::GELU: BuilderActivationFunction = UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction::GELU; break;
		default: checkNoEntry();
		}

		UE::NNE::RuntimeBasic::FModelBuilder::FLinearLayerSettings LinearLayerSettings;
		LinearLayerSettings.Type = AutoEncoder->TrainingSettings->bUseCompressedLinearLayers ?
			UE::NNE::RuntimeBasic::FModelBuilder::ELinearLayerType::Compressed :
			UE::NNE::RuntimeBasic::FModelBuilder::ELinearLayerType::Normal;

		switch (AutoEncoder->TrainingSettings->WeightInit)
		{
		case EAnimGenWeightInit::Gaussian: LinearLayerSettings.WeightInitializationSettings.Type = UE::NNE::RuntimeBasic::FModelBuilder::EWeightInitializationType::KaimingGaussian; break;
		case EAnimGenWeightInit::Uniform: LinearLayerSettings.WeightInitializationSettings.Type = UE::NNE::RuntimeBasic::FModelBuilder::EWeightInitializationType::KaimingUniform; break;
		default: checkNoEntry();
		}

		// Make Encoder

		UE::NNE::RuntimeBasic::FModelBuilder EncoderBuilder(UE::Learning::Random::Int(AutoEncoder->TrainingSettings->RandomSeed ^ 0x133247e3));

		int32 EncoderCompatibilityHash = 0; // TODO
		TArray<uint8> EncoderFileData;
		uint32 EncoderInputSize, EncoderOutputSize;

		EncoderBuilder.WriteFileDataAndReset(
			EncoderFileData, EncoderInputSize, EncoderOutputSize,
			EncoderBuilder.MakeSequence({
				EncoderBuilder.MakeMLP(
					PoseVectorSize,
					EncodingSize,
					AutoEncoder->TrainingSettings->HiddenUnitNum,
					AutoEncoder->TrainingSettings->LayerNum,
					BuilderActivationFunction,
					false,
					LinearLayerSettings),
				EncoderBuilder.MakeTanH(EncodingSize)
			}));

		const FName EncoderName = MakeUniqueObjectName(AutoEncoder, ULearningNeuralNetworkData::StaticClass(), TEXT("Encoder"));
		AutoEncoder->EncoderNetwork = NewObject<ULearningNeuralNetworkData>(AutoEncoder, EncoderName);
		AutoEncoder->EncoderNetwork->Init(EncoderInputSize, EncoderOutputSize, EncoderCompatibilityHash, EncoderFileData);
		EncoderFileData.Empty();

		// Make Decoder

		UE::NNE::RuntimeBasic::FModelBuilder DecoderBuilder(UE::Learning::Random::Int(AutoEncoder->TrainingSettings->RandomSeed ^ 0x26e9bbbc));

		int32 DecoderCompatibilityHash = 0; // TODO
		TArray<uint8> DecoderFileData;
		uint32 DecoderInputSize, DecoderOutputSize;

		DecoderBuilder.WriteFileDataAndReset(
			DecoderFileData, DecoderInputSize, DecoderOutputSize,
			DecoderBuilder.MakeSequence({
				DecoderBuilder.MakeMLP(
					EncodingSize,
					PoseVectorSize,
					AutoEncoder->TrainingSettings->HiddenUnitNum,
					AutoEncoder->TrainingSettings->LayerNum,
					BuilderActivationFunction,
					false,
					LinearLayerSettings),
				DecoderBuilder.MakeDenormalize(
					PoseVectorSize,
					PoseVectorNormalizedMean,
					PoseVectorNormalizedStd)
			}));

		const FName DecoderName = MakeUniqueObjectName(AutoEncoder, ULearningNeuralNetworkData::StaticClass(), TEXT("Decoder"));
		AutoEncoder->DecoderNetwork = NewObject<ULearningNeuralNetworkData>(AutoEncoder, DecoderName);
		AutoEncoder->DecoderNetwork->Init(DecoderInputSize, DecoderOutputSize, DecoderCompatibilityHash, DecoderFileData);
		DecoderFileData.Empty();

		// Write Networks

		const int32 EncoderByteNum = AutoEncoder->EncoderNetwork->GetSnapshotByteNum();
		EncoderNetworkData = UE::Learning::SharedMemory::Allocate<1, uint8>({ EncoderByteNum });
		AutoEncoder->EncoderNetwork->SaveToSnapshot(MakeArrayView<uint8>(EncoderNetworkData.View.GetData(), EncoderNetworkData.View.Num()));
		AutoEncoder->EncoderSize = AutoEncoder->EncoderNetwork->GetSnapshotByteNum() / 1000;

		const int32 DecoderByteNum = AutoEncoder->DecoderNetwork->GetSnapshotByteNum();
		DecoderNetworkData = UE::Learning::SharedMemory::Allocate<1, uint8>({ DecoderByteNum });
		AutoEncoder->DecoderNetwork->SaveToSnapshot(MakeArrayView<uint8>(DecoderNetworkData.View.GetData(), DecoderNetworkData.View.Num()));
		AutoEncoder->DecoderSize = AutoEncoder->DecoderNetwork->GetSnapshotByteNum() / 1000;

		// Refresh UI

		AutoEncoder->TrainingSettings->ForceRefresh();
		OnTrainingStarted.Broadcast();

		// Write Config File

		const FString EnginePath = FPaths::EngineDir();
		const FString SitePackagesPath = UE::Learning::Trainer::GetSitePackagesPath(EnginePath);
		const FString IntermediatePath = FPaths::ProjectIntermediateDir() / TEXT("AnimGen");
		const FString TaskName = AutoEncoder->GetName();
		const FString TrainerType = TEXT("AutoEncoder");

		IFileManager& FileManager = IFileManager::Get();
		const FString TimeStamp = FDateTime::Now().ToFormattedString(TEXT("%Y-%m-%d_%H-%M-%S"));
		const FString ConfigPath = IntermediatePath / TEXT("Configs") / FString::Printf(TEXT("%s_%s_%s.json"), *TaskName, *TrainerType, *TimeStamp);

		TSharedRef<FJsonObject> ConfigObject = MakeShared<FJsonObject>();
		ConfigObject->SetStringField(TEXT("TaskName"), *TaskName);
		ConfigObject->SetStringField(TEXT("TrainerType"), TrainerType);
		ConfigObject->SetStringField(TEXT("TimeStamp"), *TimeStamp);

		ConfigObject->SetStringField(TEXT("EnginePath"), *FileManager.ConvertToAbsolutePathForExternalAppForRead(*EnginePath));
		ConfigObject->SetStringField(TEXT("SitePackagesPath"), *FileManager.ConvertToAbsolutePathForExternalAppForRead(*SitePackagesPath));
		ConfigObject->SetStringField(TEXT("IntermediatePath"), *FileManager.ConvertToAbsolutePathForExternalAppForRead(*IntermediatePath));
		ConfigObject->SetNumberField(TEXT("EditorProcessId"), FPlatformProcess::GetCurrentProcessId());

		ConfigObject->SetNumberField(TEXT("RangeNum"), TotalRangeNum);
		ConfigObject->SetNumberField(TEXT("TotalFrameNum"), TotalFrameNum);
		ConfigObject->SetNumberField(TEXT("PoseVectorSize"), PoseVectorSize);
		ConfigObject->SetNumberField(TEXT("EncoderByteNum"), EncoderByteNum);
		ConfigObject->SetNumberField(TEXT("DecoderByteNum"), DecoderByteNum);
		ConfigObject->SetNumberField(TEXT("DeltaTime"), 1.0f / TrainingDatabase->GetFrameRate().AsDecimal());
		ConfigObject->SetNumberField(TEXT("EncodingSize"), EncodingSize);

		ConfigObject->SetNumberField(TEXT("IterationNum"), AutoEncoder->TrainingSettings->NumberOfIterations);
		ConfigObject->SetNumberField(TEXT("LearningRate"), AutoEncoder->TrainingSettings->LearningRate);
		ConfigObject->SetNumberField(TEXT("WarmupIterations"), AutoEncoder->TrainingSettings->WarmupIterations);
		ConfigObject->SetNumberField(TEXT("BatchSize"), AutoEncoder->TrainingSettings->BatchSize);
		ConfigObject->SetNumberField(TEXT("Seed"), AutoEncoder->TrainingSettings->RandomSeed);
		ConfigObject->SetStringField(TEXT("Device"), AutoEncoder->TrainingSettings->Device == EAnimGenTrainingDevice::GPU ? TEXT("GPU") : TEXT("CPU"));
		ConfigObject->SetBoolField(TEXT("EnableTensorboard"), AutoEncoder->TrainingSettings->bEnableTensorboard);

		ConfigObject->SetStringField(TEXT("ControlGuid"), *TrainProcessControls.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("EncoderGuid"), *EncoderNetworkData.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("DecoderGuid"), *DecoderNetworkData.GetPlatformGuidString());

		ConfigObject->SetStringField(TEXT("RangeStartsGuid"), *RangeStarts.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("RangeLengthsGuid"), *RangeLengths.GetPlatformGuidString());

		ConfigObject->SetStringField(TEXT("PoseVectorsGuid"), *PoseVectors.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("PoseVectorWeightsGuid"), *PoseVectorWeights.GetPlatformGuidString());

		FString JsonString;
		TSharedRef<TJsonWriter<>> JsonWriter = TJsonWriterFactory<>::Create(&JsonString, 0);
		FJsonSerializer::Serialize(ConfigObject, JsonWriter, true);

		FFileHelper::SaveStringToFile(JsonString, *ConfigPath);

		// Reset Iterations

		MaxIterations = AutoEncoder->TrainingSettings->NumberOfIterations;
		Iteration = 0;
		StartTrainingTimeIteration = -1;

		// Launch Training Process

		const FString PythonScriptPath = FPaths::EngineDir() / TEXT("Plugins/Experimental/Animation/AnimGen/Content/Python/train_autoencoder.py");
		const FString PythonExecutablePath = UE::Learning::Trainer::GetPythonExecutablePath(FPaths::ProjectIntermediateDir());

		const FString CommandLineArguments = FString::Printf(TEXT("\"%s\" \"%s\""),
			*FileManager.ConvertToAbsolutePathForExternalAppForRead(*PythonScriptPath),
			*FileManager.ConvertToAbsolutePathForExternalAppForRead(*ConfigPath));

		UE::Learning::ESubprocessFlags SubprocessFlags = UE::Learning::ESubprocessFlags::None;
		if (!AutoEncoder->TrainingSettings->bEnableLogging) { SubprocessFlags |= UE::Learning::ESubprocessFlags::NoRedirectOutput; }

		check(!TrainProcess.IsRunning());
		TrainProcess.Launch(
			FileManager.ConvertToAbsolutePathForExternalAppForRead(*PythonExecutablePath),
			CommandLineArguments,
			SubprocessFlags);

		ProgressNotification = FSlateNotificationManager::Get().StartProgressNotification(
			FText::Format(LOCTEXT("AutoEncoderProgressTrainingMessage", "Training {0}"), FText::FromString(AutoEncoder->GetName())),
			MaxIterations);

		bTrainingRunning = true;

		TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float DeltaTime)
			{
				UpdateTraining();
				return true;
			}));
	}
}

void UAnimGenAutoEncoderTrainer::StopTraining()
{
	if (!IsTraining()) { return; }

	TrainProcessControls.View[TrainControlExit] = 1;

	float Timer = 0.0f;
	const float SleepDuration = 0.01f;
	const float Timeout = 5.0f;

	while (TrainProcess.Update())
	{
		// The training process waits for any pending network update to be acknowledged before it exits. These are not loaded, as stopping can
		// be in response to the asset being undone or reset and loading them would overwrite that.
		UpdateNetworks(nullptr);

		if (Timer > Timeout)
		{
			TrainProcess.Terminate();
			break;
		}

		Timer += SleepDuration;
		FPlatformProcess::Sleep(SleepDuration);
	}

	DoneTraining();
}

void UAnimGenAutoEncoderTrainer::DoneTraining()
{
	bTrainingRunning = false;
	FTSTicker::RemoveTicker(TickerHandle);
	TickerHandle.Reset();
	TrainProcess.Terminate();
	if (ProgressNotification.IsValid() && FSlateApplication::IsInitialized()) { FSlateNotificationManager::Get().CancelProgressNotification(ProgressNotification); }
	ProgressNotification.Reset();
	MaxIterations = 0;
	Iteration = 0;
	StartTrainingTimeIteration = -1;

	UE::Learning::SharedMemory::Deallocate(TrainProcessControls);

	UE::Learning::SharedMemory::Deallocate(EncoderNetworkData);
	UE::Learning::SharedMemory::Deallocate(DecoderNetworkData);

	UE::Learning::SharedMemory::Deallocate(RangeStarts);
	UE::Learning::SharedMemory::Deallocate(RangeLengths);

	UE::Learning::SharedMemory::Deallocate(PoseVectors);
	UE::Learning::SharedMemory::Deallocate(PoseVectorWeights);
}

bool UAnimGenAutoEncoderTrainer::IsTraining() const
{
	return bTrainingRunning;
}

int32 UAnimGenAutoEncoderTrainer::GetTrainingProcessNum() const
{
	return 1;
}

EAnimGenTrainingStatus UAnimGenAutoEncoderTrainer::GetTrainingStatus(const int32 ProcessIdx) const
{
	const UAnimGenAutoEncoder* AutoEncoder = GetTypedOuter<UAnimGenAutoEncoder>();

	if (IsTraining() && Iteration == 0)
	{
		return EAnimGenTrainingStatus::Preparing;
	}
	else if (IsTraining() && Iteration > 0)
	{
		return EAnimGenTrainingStatus::Training;
	}
	else if (!IsTraining() && AutoEncoder && AutoEncoder->IsValid())
	{
		return EAnimGenTrainingStatus::Done;
	}
	else
	{
		return EAnimGenTrainingStatus::NotStarted;
	}
}

FText UAnimGenAutoEncoderTrainer::GetErrorMessage() const
{
	return ErrorMessage;
}

int32 UAnimGenAutoEncoderTrainer::GetIteration(const int32 ProcessIdx) const
{
	return Iteration;
}

int32 UAnimGenAutoEncoderTrainer::GetMaxIterations(const int32 ProcessIdx) const
{
	return MaxIterations;
}

float UAnimGenAutoEncoderTrainer::GetTrainingLoss(const int32 ProcessIdx) const
{
	return IsTraining() ? ((float)TrainProcessControls.View[TrainControlLoss]) / 100000.0f : 0.0f;
}

bool UAnimGenAutoEncoderTrainer::GetEstimatedTimeRemaining(FTimespan& OutTimeRemaining, const int32 ProcessIdx) const
{
	if (StartTrainingTimeIteration != -1 && Iteration > StartTrainingTimeIteration + 250)
	{
		const FTimespan ElapsedTime = FDateTime::Now() - StartTrainingTime;
		const int32 ElapsedIteration = Iteration - StartTrainingTimeIteration;
		const int32 RemainingIteration = MaxIterations - Iteration;
		const float IterationRatio = (float)RemainingIteration / (float)ElapsedIteration;
		OutTimeRemaining = IterationRatio * ElapsedTime;
		return true;
	}

	OutTimeRemaining = FTimespan::Zero();
	return false;
}

void UAnimGenAutoEncoderTrainer::UpdateNetworks(UAnimGenAutoEncoder* Owner)
{
	// Updates are acknowledged even when they cannot be loaded, as the training process waits for this before writing its next snapshot
	if (TrainProcessControls.View[TrainControlEncoderNetworkUpdate])
	{
		if (Owner && Owner->EncoderNetwork && EncoderNetworkData.View.GetData())
		{
			Owner->EncoderNetwork->LoadFromSnapshot(EncoderNetworkData.View);
			Owner->Modify();
		}

		TrainProcessControls.View[TrainControlEncoderNetworkUpdate] = 0;
	}

	if (TrainProcessControls.View[TrainControlDecoderNetworkUpdate])
	{
		if (Owner && Owner->DecoderNetwork && DecoderNetworkData.View.GetData())
		{
			Owner->DecoderNetwork->LoadFromSnapshot(DecoderNetworkData.View);
			Owner->Modify();
		}

		TrainProcessControls.View[TrainControlDecoderNetworkUpdate] = 0;
	}
}

void UAnimGenAutoEncoderTrainer::UpdateTraining()
{
	// Stop training as soon as the asset is deleted rather than waiting for it to be garbage collected
	if (IsOwnerDeleted())
	{
		StopTraining();
		return;
	}

	if (UAnimGenAutoEncoder* AutoEncoder = GetTypedOuter<UAnimGenAutoEncoder>())
	{
		if (!bTrainingRunning) { return; }

		const bool bProcessRunning = TrainProcess.Update();

		if (bProcessRunning)
		{
			Iteration = TrainProcessControls.View[TrainControlIteration];

			// Update Estimated Time

			if (Iteration > 250 && StartTrainingTimeIteration == -1)
			{
				StartTrainingTimeIteration = Iteration;
				StartTrainingTime = FDateTime::Now();
			}

			// Update Progress Notification

			if (ProgressNotification.IsValid())
			{
				FSlateNotificationManager::Get().UpdateProgressNotification(ProgressNotification, Iteration + 1);
			}
		}

		// The training process writes its final snapshots just before it exits, so these must still be loaded once it has stopped running
		UpdateNetworks(AutoEncoder);

		if (!bProcessRunning)
		{
			DoneTraining();
		}
	}
}

#endif

#undef LOCTEXT_NAMESPACE
