// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenController.h"

#include "AnimGenLog.h"
#include "AnimGenControl.h"
#include "AnimGenAutoEncoder.h"
#include "AnimGenBehavior.h"

#include "AnimDatabaseFrameRanges.h"
#include "AnimDatabaseMath.h"

#include "UObject/Package.h"
#include "Misc/ScopedSlowTask.h"

#include "Animation/Skeleton.h"

#include "LearningNeuralNetwork.h"

#include "DrawDebugLibrary.h"

#if WITH_EDITOR
#include "AnimDatabase.h"
#include "AnimDatabaseFrameAttribute.h"
#include "AnimDatabasePose.h"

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

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenController)

#define LOCTEXT_NAMESPACE "AnimGenController"

#if WITH_EDITOR

void UAnimGenControllerTrainingSettings::ForceRefresh()
{
	bForceRefresh = true;
}

void UAnimGenControllerTrainingSettings::LoadDatabaseAsync()
{
	Database.LoadAsync(FLoadSoftObjectPathAsyncDelegate::CreateLambda([this](const FSoftObjectPath&, UObject*) { ForceRefresh(); }));
}

void UAnimGenControllerTrainingSettings::LoadAutoEncoderAsync()
{
	AutoEncoder.LoadAsync(FLoadSoftObjectPathAsyncDelegate::CreateLambda([this](const FSoftObjectPath&, UObject*) { ForceRefresh(); }));
}

void UAnimGenControllerTrainingSettings::PostEditChangeProperty(struct FPropertyChangedEvent& Event)
{
	if (Event.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UAnimGenControllerTrainingSettings, Database))
	{
		ForceRefresh();
		LoadDatabaseAsync();
	}
	else if (Event.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UAnimGenControllerTrainingSettings, AutoEncoder))
	{
		ForceRefresh();
		LoadAutoEncoderAsync();
	}
	else if (Event.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UAnimGenControllerTrainingSettings, Behavior))
	{
		ForceRefresh();
	}
}

void UAnimGenControllerTrainingSettings::UpdateQueryEntries()
{
	if (Database.IsLoaded() && AutoEncoder.IsLoaded())
	{
		const int32 ControlSetNum = ControlSets.Num();

		int32 TotalRangeNum = 0;
		for (int32 ControlSetIdx = 0; ControlSetIdx < ControlSetNum; ControlSetIdx++)
		{
			check(ControlSets[ControlSetIdx].IsValid());
			TotalRangeNum += ControlSets[ControlSetIdx].Data->FrameRangeSet.GetTotalRangeNum();
		}

		QueryEntries.SetNum(TotalRangeNum);
		int32 QueryEntryIdx = 0;

		for (int32 ControlSetIdx = 0; ControlSetIdx < ControlSetNum; ControlSetIdx++)
		{
			const UE::Learning::FFrameRangeSet& FrameRangeSet = ControlSets[ControlSetIdx].Data->FrameRangeSet;

			const int32 EntryNum = FrameRangeSet.GetEntryNum();

			for (int32 EntryIdx = 0; EntryIdx < EntryNum; EntryIdx++)
			{
				const int32 EntrySequenceIdx = FrameRangeSet.GetEntrySequence(EntryIdx);
				const UAnimSequence* AnimSequence = Database->GetAnimSequence(EntrySequenceIdx);
				const bool bIsMirrored = Database->GetIsMirrored(EntrySequenceIdx);

				const int32 RangeNum = FrameRangeSet.GetEntryRangeNum(EntryIdx);

				for (int32 EntryRangeIdx = 0; EntryRangeIdx < RangeNum; EntryRangeIdx++)
				{
					TSharedPtr<UE::AnimDatabase::Editor::FQueryEntry>& QueryEntry = QueryEntries[QueryEntryIdx];
					if (!QueryEntry.IsValid()) { QueryEntry = MakeShared<UE::AnimDatabase::Editor::FQueryEntry>(); }

					const int32 NewStartFrame = FrameRangeSet.GetEntryRangeStart(EntryIdx, EntryRangeIdx);
					const int32 NewStopFrame = FrameRangeSet.GetEntryRangeStop(EntryIdx, EntryRangeIdx) - 1;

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

					const uint32 HashData[6] =
					{
						(uint32)RangeIndentifierColorSeed,
						(uint32)ControlSetIdx,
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
		}

		check(QueryEntryIdx == QueryEntries.Num());
	}
	else
	{
		QueryEntries.Reset();
	}
}

bool UAnimGenControllerTrainingSettings::Update()
{
	if (const UAnimDatabase* DatabaseObject = Database.Get())
	{
		bool bControlSetsUpdateRequired = bForceRefresh;
		bForceRefresh = false;

		// Check if Database has been updated

		const uint32 CurrentContentHash = DatabaseObject->GetContentHash();
		if (CurrentContentHash != DatabaseContentHash)
		{
			DatabaseContentHash = CurrentContentHash;
			bControlSetsUpdateRequired = true;
		}

		// Check if FrameRanges Class is out-of-date and the class has been regenerated

		if (bControlSetsUpdateRequired)
		{
			// Rebuild Frame Ranges

			if (!FrameRanges)
			{
				QueryRanges = UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromDatabase(DatabaseObject);
			}
			else
			{
				FScopedSlowTask SlowTaskRanges(0.0f, LOCTEXT("RebuildingTrainingRanges", "Rebuilding Training Frame Ranges"));
				SlowTaskRanges.MakeDialog();

				QueryRanges = UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromFunction(DatabaseObject, UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromDatabase(DatabaseObject), FrameRanges);
				if (!QueryRanges.IsValid()) { QueryRanges = UAnimDatabaseFrameRangesLibrary::MakeEmptyFrameRanges(); }
			}

			// Rebuild Control Sets

			if (Behavior)
			{
				FScopedSlowTask SlowTaskControls(0.0f, LOCTEXT("RebuildingControlSets", "Rebuilding Control Sets"));
				SlowTaskControls.MakeDialog();

				ControlSchema = UAnimGenControls::MakeControlSchema();
				ControlSchemaElement = FAnimGenControlSchemaElement();
				ControlSets.Empty();
				ControlSchemaElement = Behavior->SpecifyControl(ControlSchema);
				if (ControlSchema.ObservationSchema->Schema.IsValid(ControlSchemaElement.SchemaElement))
				{
					Behavior->MakeControlSets(ControlSets, DatabaseObject, QueryRanges);
					const int32 ControlSetNum = ControlSets.Num();
					for (int32 ControlSetIdx = 0; ControlSetIdx < ControlSetNum; ControlSetIdx++)
					{
						if (!ControlSets[ControlSetIdx].IsValid())
						{
							ControlSets.Empty();
							break;
						}
					}
				}
				else
				{
					ControlSets.Empty();
				}

				// Update Debug Drawer

				if (DebugDrawer)
				{
					FScopedSlowTask SlowTaskDebugDraw(0.0f, LOCTEXT("ReinitializingDebugDrawData", "Reinitializing Debug Draw"));
					SlowTaskDebugDraw.MakeDialog();

					DebugDrawer->InitializeDrawDebug(DatabaseObject, QueryRanges);
				}
			}
			else
			{
				ControlSets.Empty();
			}

			UpdateQueryEntries();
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

		return bControlSetsUpdateRequired;
	}

	if (Database.IsNull() && (DatabaseContentHash != 0 || bForceRefresh))
	{
		bForceRefresh = false;
		DatabaseContentHash = 0;
		QueryRanges = UAnimDatabaseFrameRangesLibrary::MakeEmptyFrameRanges();
		ControlSets.Reset();
		UpdateQueryEntries();
		SelectedRanges.Reset();
		return true;
	}

	return false;
}

#endif

UAnimGenController::UAnimGenController(const FObjectInitializer& ObjectInitializer)
{
#if WITH_EDITOR
	TrainingSettings = ObjectInitializer.CreateEditorOnlyDefaultSubobject<UAnimGenControllerTrainingSettings>(this, TEXT("TrainingSettings"));
	ViewportSettings = ObjectInitializer.CreateEditorOnlyDefaultSubobject<UAnimGenControllerViewportSettings>(this, TEXT("ViewportSettings"));
	Trainer = ObjectInitializer.CreateEditorOnlyDefaultSubobject<UAnimGenControllerTrainer>(this, TEXT("Trainer"));
#endif
}

#if WITH_EDITOR

void UAnimGenController::PostEditUndo()
{
	if (Trainer) { Trainer->StopTraining(); }

	Super::PostEditUndo();
}

UAnimGenControllerTrainingSettings* UAnimGenController::GetTrainingSettings() const
{
	return TrainingSettings;
}

UAnimGenControllerTrainer* UAnimGenController::GetTrainer() const
{
	return Trainer;
}

#endif

bool UAnimGenController::IsValid() const
{
	return 
		AutoEncoder &&
		AutoEncoder->IsValid() &&
		AutoEncoder->GetEncodingSize() == EncodedPoseMeans.Num() && 
		ControlSchema.IsValid() &&
		ControlSchema.IsElementValid(ControlSchemaElement) &&
		ControlEncoderNetwork && ControlEncoderNetwork->GetUpdateNumber() > 0 &&
		LOD0Network && LOD0Network->GetUpdateNumber() > 0 &&
		LOD1Network && LOD1Network->GetUpdateNumber() > 0 &&
		LOD2Network && LOD2Network->GetUpdateNumber() > 0;
}

void UAnimGenController::Invalidate()
{
#if WITH_EDITOR
	// Training writes into this asset, so it must be stopped before the asset is reset
	if (Trainer) { Trainer->StopTraining(); }
#endif

	AutoEncoder = nullptr;
	ControlEncoderNetwork = nullptr;
	LOD0Network = nullptr;
	LOD1Network = nullptr;
	LOD2Network = nullptr;
	FrameRate = FFrameRate(60, 1);
	ControlVectorSize = 0;
	EncodedControlVectorSize = 0;
	ControlDistributionVectorSize = 0;

#if WITH_EDITOR
	TrainedFrameRangesContentHash = 0;
	TrainedAutoEncoderContentHash = 0;
	TrainedSchemaCompatibilityHash = 0;
	ControlEncoderSize = 0;
	DenoiserSize = 0;
#endif
}


void UAnimGenController::NormalizeEncodedPoseVectors(
	const TLearningArrayView<2, float> OutNormalizedEncodedPoseVectors,
	const TLearningArrayView<2, const float> InUnnormalizedEncodedPoseVectors) const
{
	const int32 FrameNum = OutNormalizedEncodedPoseVectors.Num<0>();
	const int32 DimNum = OutNormalizedEncodedPoseVectors.Num<1>();
	check(FrameNum == InUnnormalizedEncodedPoseVectors.Num<0>());
	check(DimNum == InUnnormalizedEncodedPoseVectors.Num<1>());
	check(DimNum == EncodedPoseMeans.Num());

	UE::Learning::Array::Copy(OutNormalizedEncodedPoseVectors, InUnnormalizedEncodedPoseVectors);
	UE::AnimDatabase::Math::NormalizeInplace(OutNormalizedEncodedPoseVectors, EncodedPoseMeans, EncodedPoseNormalizationScale);
}

void UAnimGenController::NormalizeEncodedPoseVectorsInplace(const TLearningArrayView<2, float> InOutEncodedPoseVectors) const
{
	const int32 FrameNum = InOutEncodedPoseVectors.Num<0>();
	const int32 DimNum = InOutEncodedPoseVectors.Num<1>();
	check(DimNum == EncodedPoseMeans.Num());

	UE::AnimDatabase::Math::NormalizeInplace(InOutEncodedPoseVectors, EncodedPoseMeans, EncodedPoseNormalizationScale);
}

void UAnimGenController::DenormalizeEncodedPoseVectors(
	const TLearningArrayView<2, float> OutUnnormalizedEncodedPoseVectors,
	const TLearningArrayView<2, const float> InNormalizedEncodedPoseVectors) const
{
	const int32 FrameNum = OutUnnormalizedEncodedPoseVectors.Num<0>();
	const int32 DimNum = OutUnnormalizedEncodedPoseVectors.Num<1>();
	check(FrameNum == InNormalizedEncodedPoseVectors.Num<0>());
	check(DimNum == InNormalizedEncodedPoseVectors.Num<1>());
	check(DimNum == EncodedPoseMeans.Num());

	UE::Learning::Array::Copy(OutUnnormalizedEncodedPoseVectors, InNormalizedEncodedPoseVectors);
	UE::AnimDatabase::Math::DenormalizeInplace(OutUnnormalizedEncodedPoseVectors, EncodedPoseMeans, EncodedPoseNormalizationScale);
}

void UAnimGenController::ClampNormalizedPoseVectorsInplace(
	const TLearningArrayView<2, float> InOutNormalizedEncodedPoseVectors) const
{
	const int32 DimNum = InOutNormalizedEncodedPoseVectors.Num<1>();
	check(DimNum == EncodedPoseMeans.Num());
	check(DimNum == EncodedPoseMins.Num());
	check(DimNum == EncodedPoseMaxs.Num());

	UE::AnimDatabase::Math::ClampNormalizedInplace(InOutNormalizedEncodedPoseVectors, EncodedPoseMeans, EncodedPoseNormalizationScale, EncodedPoseMins, EncodedPoseMaxs);
}

void UAnimGenController::ScaleSamplingNoiseInplace(const TLearningArrayView<2, float> InOutSamplingNoise) const
{
	const int32 DimNum = InOutSamplingNoise.Num<1>();
	check(DimNum == NormalizedPoseStds.Num());

	UE::AnimDatabase::Math::ScaleInplace(InOutSamplingNoise, NormalizedPoseStds);
}

#if WITH_EDITOR

void UAnimGenControllerTrainer::StartTraining()
{
	if (IsTraining()) { return; }

	// The overall structure of this function is as follows:
	//
	// 1. First we need to extract all the data from our animation database and use the AutoEncoder to encode it so that we have a single vector per
	//    frame of animation in the database. We will also extract the sequence starts and stops so that we know where sequences begin and end in
	//    the database
	//
	// 2. Next we will compute the controls for each frame in the database. To do this we need to create the control schema using the blueprint 
	//    function we implemented. Then we can call the blueprint function MakeControlAtFrame for each frame in the database and convert the result
	//    to a flat vector we can store in a big array.
	//
	// 3. Then we need to build the neural network we are going to use. In this case I am building a recurrent neural network which takes as input
	//    the current control vector, the previous frame encoded pose vector, and the previous frame memory state, and outputs the current frame 
	//    encoded pose vector and the current frame memory state.
	//
	// 4. I also build another small neural network which takes as input an encoded pose vector, and outputs some initial memory state for the 
	//    recurrent network.
	// 
	// 5. Finally I write all the training configuration to a JSON file and launch the Python training subprocess.

	if (UAnimGenController* Controller = GetTypedOuter<UAnimGenController>())
	{
		// Clear Error Message

		ErrorMessage = FText();

		UAnimDatabase* TrainingDatabase = Controller->TrainingSettings->Database.LoadSynchronous();

		if (!TrainingDatabase)
		{
			ErrorMessage = LOCTEXT("DatabaseNotProvidedError", "Error: Database not Provided");
			return;
		}

		USkeleton* TrainingSkeleton = TrainingDatabase->GetSkeleton();

		if (!TrainingSkeleton)
		{
			ErrorMessage = LOCTEXT("SkeletonNotProvidedError", "Error: Database contains no Skeleton");
			return;
		}

		UAnimGenAutoEncoder* TrainingAutoEncoder = Controller->TrainingSettings->AutoEncoder.LoadSynchronous();

		if (!TrainingAutoEncoder)
		{
			ErrorMessage = LOCTEXT("AutoEncoderNotProvidedError", "Error: AutoEncoder not Provided");
			return;
		}

		if (TrainingAutoEncoder->GetTrainer() && TrainingAutoEncoder->GetTrainer()->IsTraining())
		{
			ErrorMessage = LOCTEXT("AutoEncoderTrainingError", "Error: AutoEncoder is currently being trained");
			return;
		}

		if (!TrainingAutoEncoder->IsValid())
		{
			ErrorMessage = LOCTEXT("AutoEncoderNotTrainedError", "Error: AutoEncoder not Trained");
			return;
		}

		const UAnimGenBehavior* Behavior = Controller->TrainingSettings->Behavior;

		if (!Behavior)
		{
			ErrorMessage = LOCTEXT("BehaviorNotProvidedError", "Error: Behavior not Provided");
			return;
		}

		// Compute Training Frame Ranges

		const FAnimDatabaseFrameRanges TrainingFrameRanges = Controller->TrainingSettings->FrameRanges ?
			UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromFunction(TrainingDatabase, UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromDatabase(TrainingDatabase), Controller->TrainingSettings->FrameRanges) :
			UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromDatabase(TrainingDatabase);

		if (!TrainingFrameRanges.IsValid())
		{
			ErrorMessage = LOCTEXT("TrainingFrameInvalidError", "Error: Training Frame Ranges are invalid");
			return;
		}

		const int32 TrainingRangesTotalRangeNum = TrainingFrameRanges.FrameRangeSet->GetTotalRangeNum();

		if (TrainingRangesTotalRangeNum == 0)
		{
			ErrorMessage = LOCTEXT("TrainingFrameEmptyError", "Error: Training Frame Ranges are empty");
			return;
		}

		// Checking Empty and Additives

		TArray<int32> TrainingRangeSequenceIndices;
		TrainingRangeSequenceIndices.SetNumUninitialized(TrainingRangesTotalRangeNum);
		UE::Learning::FrameRangeSet::AllRangeSequences(TrainingRangeSequenceIndices, *TrainingFrameRanges.FrameRangeSet);

		for (int32 RangeIdx = 0; RangeIdx < TrainingRangesTotalRangeNum; RangeIdx++)
		{
			const UAnimSequence* AnimSequence = TrainingDatabase->GetAnimSequence(TrainingRangeSequenceIndices[RangeIdx]);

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

		// Make Schema and compute compatibility hash

		FAnimGenControlSchema ControllerSchema = UAnimGenControls::MakeControlSchema();
		const FAnimGenControlSchemaElement SchemaElement = Behavior->SpecifyControl(ControllerSchema);

		if (!ControllerSchema.ObservationSchema->Schema.IsValid(SchemaElement.SchemaElement))
		{
			ErrorMessage = LOCTEXT("InvalidSchemaError", "Error: Invalid Schema Element returned");
			return;
		}

		// Compute Control Sets

		TArray<FAnimGenControlSet> ControlSets;
		
		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("MakingControlSets", "Making Control Sets"));
			SlowTask.MakeDialog();

			Behavior->MakeControlSets(ControlSets, TrainingDatabase, TrainingFrameRanges);
		}

		const int32 ControlSetNum = ControlSets.Num();

		if (ControlSets.IsEmpty())
		{
			ErrorMessage = LOCTEXT("NoControlSetsError", "Error: No Control Sets Provided for Training");
			return;
		}

		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("ValidatingControlSets", "Validating Control Sets"));
			SlowTask.MakeDialog();

			for (int32 ControlSetIdx = 0; ControlSetIdx < ControlSetNum; ControlSetIdx++)
			{
				if (!ControlSets[ControlSetIdx].IsValid())
				{
					ErrorMessage = LOCTEXT("InvalidControlSetsError", "Error: Invalid Control Sets Provided for Training");
					return;
				}

				const int32 ControlSetObjectNum = ControlSets[ControlSetIdx].GetControlElements().Num();

				for (int32 ControlSetObjectIdx = 0; ControlSetObjectIdx < ControlSetObjectNum; ControlSetObjectIdx++)
				{
					if (!UAnimGenControls::ValidateControlObjectMatchesSchema(
						ControllerSchema,
						SchemaElement,
						ControlSets[ControlSetIdx].GetControlObjects()[ControlSetObjectIdx],
						ControlSets[ControlSetIdx].GetControlElements()[ControlSetObjectIdx]))
					{
						ErrorMessage = LOCTEXT("InvalidControlSetObject", "Error: Control Set does not match format given by SpecifyControls (see log)");
						return;
					}
				}
			}
		}

		// Allocate and add frame ranges required by all control sets

		FAnimDatabaseFrameRanges DatabaseFrameRanges = UAnimGenControls::ControlSetFrameRanges(ControlSets[0]);
		for (int32 ControlSetIdx = 1; ControlSetIdx < ControlSetNum; ControlSetIdx++)
		{
			DatabaseFrameRanges = UAnimDatabaseFrameRangesLibrary::FrameRangesUnion(DatabaseFrameRanges, UAnimGenControls::ControlSetFrameRanges(ControlSets[ControlSetIdx]));
		}

		const int32 DatabaseTotalRangeNum = DatabaseFrameRanges.FrameRangeSet->GetTotalRangeNum();

		if (DatabaseTotalRangeNum == 0)
		{
			ErrorMessage = LOCTEXT("ControlSetsNoRangesError", "Error: Control Sets contain no ranges.");
			return;
		}

		const int32 DatabaseTotalFrameNum = DatabaseFrameRanges.FrameRangeSet->GetTotalFrameNum();

		if (DatabaseTotalFrameNum == 0)
		{
			ErrorMessage = LOCTEXT("ControlSetsNoFramesError", "Error: Control Sets contain no frames.");
			return;
		}

		// Compute Frame Attributes

		const int32 AttributeNum = TrainingAutoEncoder->TrainedFrameAttributes.Num();

		TArray<FAnimDatabaseFrameAttribute> TrainingDatabaseFrameAttributes;
		TrainingDatabaseFrameAttributes.SetNum(AttributeNum);
		for (int32 AttributeIdx = 0; AttributeIdx < AttributeNum; AttributeIdx++)
		{
			TrainingDatabaseFrameAttributes[AttributeIdx] = UAnimDatabaseFrameAttributeLibrary::MakeFrameAttributeFromFunction(
				TrainingDatabase, 
				TrainingFrameRanges,
				TrainingAutoEncoder->TrainedFrameAttributes[AttributeIdx].FrameAttribute);

			if (!TrainingDatabaseFrameAttributes[AttributeIdx].IsValid() ||
				TrainingAutoEncoder->AttributeTypes[AttributeIdx] != TrainingDatabaseFrameAttributes[AttributeIdx].Type)
			{
				ErrorMessage = LOCTEXT("AttributesTypesNotMatchingError", "Error: Attribute Types don't match previous used for training AutoEncoder.");
				return;
			}
		}

		// Get and check required bones

		const int32 RequiredBoneNum = TrainingAutoEncoder->AutoEncodedRequiredBoneIndices.Num();

		TArray<int32> DatabaseRequiredBones;
		DatabaseRequiredBones.SetNumUninitialized(RequiredBoneNum);
		for (int32 BoneIdx = 0; BoneIdx < RequiredBoneNum; BoneIdx++)
		{
			const FName BoneName = TrainingAutoEncoder->GetBoneName(TrainingAutoEncoder->AutoEncodedRequiredBoneIndices[BoneIdx]);
			DatabaseRequiredBones[BoneIdx] = TrainingDatabase->FindBoneIndex(BoneName);
			if (DatabaseRequiredBones[BoneIdx] == INDEX_NONE)
			{
				ErrorMessage = FText::Format(
					LOCTEXT("MissingBoneError", "Error: Bone {0} from AutoEncoder no longer found in database."),
					FText::FromName(BoneName));
				return;
			}
		}

		if (!UE::AnimDatabase::Math::BoneIndicesAreSortedAndUnique(DatabaseRequiredBones))
		{
			ErrorMessage = LOCTEXT("BoneOrderError", "Error: Bones from AutoEncoder are ordered differently in the database skeleton.");
			return;
		}

		// Done Checking for Errors

		Controller->AutoEncoder = TrainingAutoEncoder;
		Controller->ControlSchema = ControllerSchema;
		Controller->ControlSchemaElement = SchemaElement;
		Controller->FrameRate = Controller->TrainingSettings->Database->GetFrameRate();

		Controller->TrainedFrameRangesContentHash = UAnimDatabaseFrameRangesLibrary::FrameRangesContentHash(TrainingDatabase, TrainingFrameRanges);
		Controller->TrainedAutoEncoderContentHash = Controller->AutoEncoder->GetContentHash();
		Controller->TrainedSchemaCompatibilityHash = UE::Learning::Observation::GetSchemaObjectsCompatibilityHash(
			ControllerSchema.ObservationSchema->Schema, SchemaElement.SchemaElement);

		// Evaluate Controls

		// We allocate one large array for the control vectors on each frame of the database.

		const int32 ControlSchemaVectorSize = ControllerSchema.ObservationSchema->Schema.GetObservationVectorSize(SchemaElement.SchemaElement);
		const int32 ControlSchemaEncodedVectorSize = ControllerSchema.ObservationSchema->Schema.GetEncodedVectorSize(SchemaElement.SchemaElement);
		const int32 ControlSchemaDistributionVectorSize = ControllerSchema.ObservationSchema->Schema.GetObservationDistributionVectorSize(SchemaElement.SchemaElement);

		Controller->ControlVectorSize = ControlSchemaVectorSize;
		Controller->EncodedControlVectorSize = ControlSchemaEncodedVectorSize;
		Controller->ControlDistributionVectorSize = ControlSchemaDistributionVectorSize;

		// Each control set owns the control objects for the frames it covers, so here we just total up the number of frames and ranges in all of them.

		int32 ControlTotalFrameNum = 0;
		int32 TotalRangeNum = 0;

		for (int32 ControlSetIdx = 0; ControlSetIdx < ControlSetNum; ControlSetIdx++)
		{
			check(ControlSets[ControlSetIdx].GetControlElements().Num() == ControlSets[ControlSetIdx].Data->FrameRangeSet.GetTotalFrameNum());
			ControlTotalFrameNum += ControlSets[ControlSetIdx].GetControlElements().Num();
			TotalRangeNum += ControlSets[ControlSetIdx].Data->FrameRangeSet.GetTotalRangeNum();
		}

		TArray<int32, TInlineAllocator<32>> RangeSequenceIndices;
		RangeSequenceIndices.SetNumUninitialized(TotalRangeNum);

		RangeControlStarts = UE::Learning::SharedMemory::Allocate<1, int32>({ TotalRangeNum });
		RangeEncodedStarts = UE::Learning::SharedMemory::Allocate<1, int32>({ TotalRangeNum });
		RangeLengths = UE::Learning::SharedMemory::Allocate<1, int32>({ TotalRangeNum });
		ControlVectors = UE::Learning::SharedMemory::Allocate<2, float>({ ControlTotalFrameNum, Controller->ControlVectorSize });

		Controller->ControlVectorDistributionMins.SetNumZeroed(ControlSchemaDistributionVectorSize);
		Controller->ControlVectorDistributionMaxs.SetNumZeroed(ControlSchemaDistributionVectorSize);

		UE::Learning::Observation::InitObservationDistributionMinMax(
			Controller->ControlVectorDistributionMins,
			Controller->ControlVectorDistributionMaxs);

		int32 RangeOffset = 0;
		int32 ControlVectorOffset = 0;

		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("ComputingControlVectors", "Computing Control Vectors"));
			SlowTask.MakeDialog();

			for (int32 ControlSetIdx = 0; ControlSetIdx < ControlSetNum; ControlSetIdx++)
			{
				const UE::Learning::FFrameRangeSet& ControlSetTag = ControlSets[ControlSetIdx].Data->FrameRangeSet;

				int32 ControlObjectOffset = 0;

				const int32 EntryNum = ControlSetTag.GetEntryNum();

				for (int32 EntryIdx = 0; EntryIdx < EntryNum; EntryIdx++)
				{
					const int32 SequenceIdx = ControlSetTag.GetEntrySequence(EntryIdx);
					const int32 RangeNum = ControlSetTag.GetEntryRangeNum(EntryIdx);

					for (int32 RangeIdx = 0; RangeIdx < RangeNum; RangeIdx++)
					{
						// Find this range in the database range set

						const int32 TagRangeStartFrame = ControlSetTag.GetEntryRangeStart(EntryIdx, RangeIdx);
						const int32 TagRangeFrameNum = ControlSetTag.GetEntryRangeLength(EntryIdx, RangeIdx);

						int32 DatabaseRangeEntryIdxStart = INDEX_NONE;
						int32 DatabaseRangeRangeIdxStart = INDEX_NONE;
						int32 DatabaseRangeRangeFrameStart = INDEX_NONE;
						int32 DatabaseRangeEntryIdxEnd = INDEX_NONE;
						int32 DatabaseRangeRangeIdxEnd = INDEX_NONE;
						int32 DatabaseRangeRangeFrameEnd = INDEX_NONE;
						const bool bFoundStart = DatabaseFrameRanges.FrameRangeSet->Find(DatabaseRangeEntryIdxStart, DatabaseRangeRangeIdxStart, DatabaseRangeRangeFrameStart, SequenceIdx, TagRangeStartFrame);
						const bool bFoundEnd = DatabaseFrameRanges.FrameRangeSet->Find(DatabaseRangeEntryIdxEnd, DatabaseRangeRangeIdxEnd, DatabaseRangeRangeFrameEnd, SequenceIdx, TagRangeStartFrame + TagRangeFrameNum - 1);

						check(bFoundStart && bFoundEnd && DatabaseRangeEntryIdxStart == DatabaseRangeEntryIdxEnd && DatabaseRangeRangeIdxStart == DatabaseRangeRangeIdxEnd);

						const int32 FrameOffset = DatabaseFrameRanges.FrameRangeSet->GetEntryRangeOffset(DatabaseRangeEntryIdxStart, DatabaseRangeRangeIdxStart);

						RangeSequenceIndices[RangeOffset] = SequenceIdx;
						RangeEncodedStarts.View[RangeOffset] = FrameOffset + DatabaseRangeRangeFrameStart;
						RangeControlStarts.View[RangeOffset] = ControlVectorOffset;
						RangeLengths.View[RangeOffset] = TagRangeFrameNum;

						// Copy Control Vectors

						UE::Learning::SlicedParallelFor(TagRangeFrameNum, 512,
							[this, ControlVectorOffset, ControlObjectOffset, &ControllerSchema, &SchemaElement, &ControlSets, ControlSetIdx](int32 SliceStart, int32 SliceLength)
							{
								for (int32 ControlFrameIdx = SliceStart; ControlFrameIdx < SliceStart + SliceLength; ControlFrameIdx++)
								{
									UE::Learning::Observation::SetVectorFromObject(
										ControlVectors.View[ControlVectorOffset + ControlFrameIdx],
										ControllerSchema.ObservationSchema->Schema,
										SchemaElement.SchemaElement,
										ControlSets[ControlSetIdx].GetControlObjects()[ControlObjectOffset + ControlFrameIdx].ObservationObject->Object,
										ControlSets[ControlSetIdx].GetControlElements()[ControlObjectOffset + ControlFrameIdx].ObjectElement);
								}

							});

						// Find Mins and Maxs

						for (int32 ControlFrameIdx = 0; ControlFrameIdx < TagRangeFrameNum; ControlFrameIdx++)
						{
							UE::Learning::Observation::FitObservationDistributionMinMax(
								Controller->ControlVectorDistributionMins,
								Controller->ControlVectorDistributionMaxs,
								ControlVectors.View[ControlVectorOffset + ControlFrameIdx],
								ControllerSchema.ObservationSchema->Schema,
								SchemaElement.SchemaElement);
						}

						// Update Offsets

						ControlObjectOffset += TagRangeFrameNum;
						ControlVectorOffset += TagRangeFrameNum;
						RangeOffset++;
					}
				}

				check(ControlObjectOffset == ControlSets[ControlSetIdx].Data->FrameRangeSet.GetTotalFrameNum());
			}
		}

		check(RangeOffset == TotalRangeNum);
		check(ControlVectorOffset == ControlTotalFrameNum);

		// The control vectors are all we need from here on, so free the control sets and the control objects they own

		ControlSets.Empty();

		// Next we allocate a `UE::AnimGen::FPoseData` object. This will contain all of the information for an array of poses including all the bone
		// transforms, root transforms, tags and events. Here we allocate for `DatabaseTotalFrameNum` frames, and then we are going to take slices of this
		// object for each sequence based on what we previous computed in SequenceStarts and SequenceLengths

		UE::AnimDatabase::FPoseData PoseData;
		PoseData.Resize(DatabaseTotalFrameNum, RequiredBoneNum, TrainingAutoEncoder->GetAttributeTypes(), TrainingAutoEncoder->GetAttributeNames());

		// In parallel we are going to sample each animation sequence in the database and write it into slices of the PoseData object.

		TLearningArray<1, int32> DatabaseRangeSequenceIndices;
		DatabaseRangeSequenceIndices.SetNumUninitialized({ DatabaseTotalRangeNum });
		UE::Learning::FrameRangeSet::AllRangeSequences(DatabaseRangeSequenceIndices, *DatabaseFrameRanges.FrameRangeSet);

		// Make sure everything is loaded before looping in parallel

		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("LoadingAnimationData", "Loading Animation Data"));
			SlowTask.MakeDialog();

			TrainingDatabase->WaitForCompressionOnAnimSequencesFromArrayView(DatabaseRangeSequenceIndices);
		}

		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("SamplingAnimationData", "Sampling Animation Data"));
			SlowTask.MakeDialog();

			ParallelFor(DatabaseTotalRangeNum, [
				this,
				TrainingDatabase,
				&DatabaseRangeSequenceIndices,
				&PoseData,
				&DatabaseFrameRanges,
				&TrainingDatabaseFrameAttributes,
				TrainingAutoEncoder,
				&DatabaseRequiredBones](int32 RangeIdx)
				{
					TrainingDatabase->GetPoseSubsetData(
						PoseData.Slice(
							DatabaseFrameRanges.FrameRangeSet->GetAllRangeOffsets()[RangeIdx],
							DatabaseFrameRanges.FrameRangeSet->GetAllRangeLengths()[RangeIdx]),
						DatabaseRangeSequenceIndices[RangeIdx],
						DatabaseFrameRanges.FrameRangeSet->GetAllRangeStarts()[RangeIdx],
						DatabaseRequiredBones,
						TrainingDatabaseFrameAttributes);
				});
		}

		// Extract Pose Vectors

		// Now that we have our pose data, we need to convert it into flat vectors which can go into the auto-encoder and be encoded. So first we allocate
		// a large 2D array PoseVectors of size (DatabaseTotalFrameNum, PoseVectorSize) to fit all of this data, and then in parallel we are going to use 
		// TrainingAutoEncoder->ToPoseVectors to convert from our PoseData into our PoseVectors.

		const int32 PoseVectorSize = TrainingAutoEncoder->GetPoseVectorSize();

		TLearningArray<2, float> PoseVectors;
		PoseVectors.SetNumUninitialized({ DatabaseTotalFrameNum, PoseVectorSize });

		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("ComputingPoseVectors", "Computing Pose Vectors"));
			SlowTask.MakeDialog();

			UE::Learning::SlicedParallelFor(DatabaseTotalFrameNum, 512, [TrainingAutoEncoder, &PoseVectors, &PoseData](int32 SliceStart, int32 SliceLength)
				{
					TrainingAutoEncoder->ToPoseVectors(
						PoseVectors.Slice(SliceStart, SliceLength),
						PoseData.ConstSlice(SliceStart, SliceLength),
						TrainingAutoEncoder->AutoEncodedRequiredBoneIndices);

					TrainingAutoEncoder->NormalizePoseVectors(PoseVectors.Slice(SliceStart, SliceLength));
				});
		}

		PoseData.Empty();

		// Encode Pose Vectors

		// Now that we have our pose vectors we can encode them using our auto-encoder. First we allocate an output array EncodedVectors of
		// size (DatabaseTotalFrameNum, PoseEncodingSize), then we allocate an Inference object from our auto-encoder network (and specify the batch size 
		// of DatabaseTotalFrameNum). We then evaluate this inference object to encode all of our pose vectors.

		const int32 PoseEncodingSize = TrainingAutoEncoder->GetEncodingSize();

		EncodedVectors = UE::Learning::SharedMemory::Allocate<2, float>({ DatabaseTotalFrameNum, PoseEncodingSize });

		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("EncodingPoseVectors", "Encoding Pose Vectors"));
			SlowTask.MakeDialog();

			TSharedPtr<UE::Learning::FNeuralNetworkInference> BatchInference = TrainingAutoEncoder->EncoderNetwork->GetNetwork()->CreateInferenceObject(DatabaseTotalFrameNum);
			BatchInference->Evaluate(EncodedVectors.View, PoseVectors);
			BatchInference.Reset();
		}

		PoseVectors.Empty();

		// Compute and set distribution of the training dataset

		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("NormalizeEncodedPoseVectors", "Normalizing Encoded Pose Vectors"));
			SlowTask.MakeDialog();

			Controller->EncodedPoseMeans.SetNumZeroed(PoseEncodingSize);
			Controller->EncodedPoseStds.SetNumZeroed(PoseEncodingSize);
			Controller->EncodedPoseMins.SetNumZeroed(PoseEncodingSize);
			Controller->EncodedPoseMaxs.SetNumZeroed(PoseEncodingSize);

			UE::AnimDatabase::Math::ComputeMeanStd(
				TLearningArrayView<1, float>(Controller->EncodedPoseMeans.GetData(), PoseEncodingSize),
				TLearningArrayView<1, float>(Controller->EncodedPoseStds.GetData(), PoseEncodingSize),
				EncodedVectors.View);

			UE::AnimDatabase::Math::ComputeMinMax(
				TLearningArrayView<1, float>(Controller->EncodedPoseMins.GetData(), PoseEncodingSize),
				TLearningArrayView<1, float>(Controller->EncodedPoseMaxs.GetData(), PoseEncodingSize),
				EncodedVectors.View);

			float EncodedPoseStdStd = 0.0f;
			UE::AnimDatabase::Math::ComputeMeanStd(Controller->EncodedPoseNormalizationScale, EncodedPoseStdStd, Controller->EncodedPoseStds);

			Controller->NormalizeEncodedPoseVectorsInplace(EncodedVectors.View);
		}

		{
			FScopedSlowTask SlowTask(0.0f, LOCTEXT("RecomputePoseVectorsStd", "Recomputing Encoding Pose Vectors Stds"));
			SlowTask.MakeDialog();

			TLearningArray<1, float> NormalizedPoseMeans;
			NormalizedPoseMeans.SetNumZeroed({ PoseEncodingSize });
			Controller->NormalizedPoseStds.SetNumZeroed(PoseEncodingSize);

			UE::AnimDatabase::Math::ComputeMeanStd(
				NormalizedPoseMeans,
				TLearningArrayView<1, float>(Controller->NormalizedPoseStds.GetData(), PoseEncodingSize),
				EncodedVectors.View);

			NormalizedPoseMeans.Empty();
		}

		TLearningArray<2, float> BlockNormalizePoseStds;
		BlockNormalizePoseStds.SetNumUninitialized({ 4, PoseEncodingSize });
		UE::Learning::Array::Copy(BlockNormalizePoseStds[0], TLearningArrayView<1, float>(Controller->NormalizedPoseStds));
		UE::Learning::Array::Copy(BlockNormalizePoseStds[1], TLearningArrayView<1, float>(Controller->NormalizedPoseStds));
		UE::Learning::Array::Copy(BlockNormalizePoseStds[2], TLearningArrayView<1, float>(Controller->NormalizedPoseStds));
		UE::Learning::Array::Copy(BlockNormalizePoseStds[3], TLearningArrayView<1, float>(Controller->NormalizedPoseStds));

		// Make Controller Network

		UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction BuilderActivationFunction = UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction::ReLU;
		switch (Controller->TrainingSettings->ActivationFunction)
		{
		case EAnimGenActivationFunction::ReLU: BuilderActivationFunction = UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction::ReLU; break;
		case EAnimGenActivationFunction::ELU: BuilderActivationFunction = UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction::ELU; break;
		case EAnimGenActivationFunction::TanH: BuilderActivationFunction = UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction::TanH; break;
		case EAnimGenActivationFunction::GELU: BuilderActivationFunction = UE::NNE::RuntimeBasic::FModelBuilder::EActivationFunction::GELU; break;
		default: checkNoEntry();
		}

		UE::Learning::Observation::FNetworkSettings ControlNetworkSettings;
		ControlNetworkSettings.bUseCompressedLinearLayers = Controller->TrainingSettings->bUseCompressedLinearLayers;
		switch (Controller->TrainingSettings->WeightInit)
		{
		case EAnimGenWeightInit::Gaussian: ControlNetworkSettings.WeightInitialization = UE::Learning::Observation::EWeightInitialization::KaimingGaussian; break;
		case EAnimGenWeightInit::Uniform: ControlNetworkSettings.WeightInitialization = UE::Learning::Observation::EWeightInitialization::KaimingUniform; break;
		default: checkNoEntry();
		}

		UE::NNE::RuntimeBasic::FModelBuilder::FLinearLayerSettings LODLinearLayerSettings;
		LODLinearLayerSettings.Type = Controller->TrainingSettings->bUseCompressedLinearLayers ? 
			UE::NNE::RuntimeBasic::FModelBuilder::ELinearLayerType::Compressed :
			UE::NNE::RuntimeBasic::FModelBuilder::ELinearLayerType::Normal;
		switch (Controller->TrainingSettings->WeightInit)
		{
		case EAnimGenWeightInit::Gaussian: LODLinearLayerSettings.WeightInitializationSettings.Type = UE::NNE::RuntimeBasic::FModelBuilder::EWeightInitializationType::KaimingGaussian; break;
		case EAnimGenWeightInit::Uniform: LODLinearLayerSettings.WeightInitializationSettings.Type = UE::NNE::RuntimeBasic::FModelBuilder::EWeightInitializationType::KaimingUniform; break;
		default: checkNoEntry();
		}

		UE::NNE::RuntimeBasic::FModelBuilder ControllerBuilder(UE::Learning::Random::Int(Controller->TrainingSettings->RandomSeed ^ 0x5846ab8d));

		// Here we use the model builder to create the encoder network associated with our schema. This get stored in ControllerEncoderElement so we can
		// embed it into a larger network structure 
		UE::NNE::RuntimeBasic::FModelBuilderElement ControllerEncoderElement;
		UE::Learning::Observation::MakeEncoderNetworkModelBuilderElementFromSchema(
			ControllerEncoderElement,
			ControllerBuilder,
			ControllerSchema.ObservationSchema->Schema,
			SchemaElement.SchemaElement,
			ControlNetworkSettings);

		// Build the rest of the network structure with the Control Encoder embedded
		int32 ControllerCompatibilityHash = 0; // TODO
		TArray<uint8> ControllerFileData;
		uint32 ControllerInputSize, ControllerOutputSize;
		ControllerBuilder.WriteFileDataAndReset(
			ControllerFileData, ControllerInputSize, ControllerOutputSize,
			ControllerEncoderElement);
		Controller->ControlEncoderNetwork = NewObject<ULearningNeuralNetworkData>(Controller);
		Controller->ControlEncoderNetwork->Init(ControllerInputSize, ControllerOutputSize, ControllerCompatibilityHash, ControllerFileData);
		ControllerFileData.Empty();

		ControlEncoderNetworkData = UE::Learning::SharedMemory::Allocate<1, uint8>({ Controller->ControlEncoderNetwork->GetSnapshotByteNum() });
		Controller->ControlEncoderNetwork->SaveToSnapshot(MakeArrayView<uint8>(ControlEncoderNetworkData.View.GetData(), ControlEncoderNetworkData.View.Num()));

		{
			int32 LOD0CompatibilityHash = 0;
			TArray<uint8> LOD0FileData;
			uint32 LOD0InputSize, LOD0OutputSize;
			UE::NNE::RuntimeBasic::FModelBuilder LOD0Builder(UE::Learning::Random::Int(Controller->TrainingSettings->RandomSeed ^ 0x5846ab8c));

			LOD0Builder.WriteFileDataAndReset(
				LOD0FileData, LOD0InputSize, LOD0OutputSize,
				LOD0Builder.MakeSequence({
					LOD0Builder.MakeResidualMLPWithLayerNorm(
						// [ Prev, Noise, Control ]
						PoseEncodingSize * 5 + Controller->EncodedControlVectorSize,
						PoseEncodingSize * 4,
						Controller->TrainingSettings->LOD0HiddenUnitNum,
						Controller->TrainingSettings->LOD0LayerNum,
						BuilderActivationFunction,
						false,
						LODLinearLayerSettings),
					LOD0Builder.MakeDenormalize(PoseEncodingSize * 4,
						LOD0Builder.MakeValuesZero(PoseEncodingSize * 4),
						BlockNormalizePoseStds.Flatten())
					}));

			Controller->LOD0Network = NewObject<ULearningNeuralNetworkData>(Controller);
			Controller->LOD0Network->Init(LOD0InputSize, LOD0OutputSize, LOD0CompatibilityHash, LOD0FileData);
			LOD0FileData.Empty();

			LOD0NetworkData = UE::Learning::SharedMemory::Allocate<1, uint8>({ Controller->LOD0Network->GetSnapshotByteNum() });
			Controller->LOD0Network->SaveToSnapshot(MakeArrayView<uint8>(LOD0NetworkData.View.GetData(), LOD0NetworkData.View.Num()));
		}

		{
			int32 LOD1CompatibilityHash = 0;
			TArray<uint8> LOD1FileData;
			uint32 LOD1InputSize, LOD1OutputSize;
			UE::NNE::RuntimeBasic::FModelBuilder LOD1Builder(UE::Learning::Random::Int(Controller->TrainingSettings->RandomSeed ^ 0x5846ab8c));

			LOD1Builder.WriteFileDataAndReset(
				LOD1FileData, LOD1InputSize, LOD1OutputSize,
				LOD1Builder.MakeSequence({
					LOD1Builder.MakeResidualMLPWithLayerNorm(
						// [ Prev, Noise, Control ]
						PoseEncodingSize * 5 + Controller->EncodedControlVectorSize,
						PoseEncodingSize * 4,
						Controller->TrainingSettings->LOD1HiddenUnitNum,
						Controller->TrainingSettings->LOD1LayerNum,
						BuilderActivationFunction,
						false,
						LODLinearLayerSettings),
					LOD1Builder.MakeDenormalize(PoseEncodingSize * 4,
						LOD1Builder.MakeValuesZero(PoseEncodingSize * 4),
						BlockNormalizePoseStds.Flatten())
					}));

			Controller->LOD1Network = NewObject<ULearningNeuralNetworkData>(Controller);
			Controller->LOD1Network->Init(LOD1InputSize, LOD1OutputSize, LOD1CompatibilityHash, LOD1FileData);
			LOD1FileData.Empty();

			LOD1NetworkData = UE::Learning::SharedMemory::Allocate<1, uint8>({ Controller->LOD1Network->GetSnapshotByteNum() });
			Controller->LOD1Network->SaveToSnapshot(MakeArrayView<uint8>(LOD1NetworkData.View.GetData(), LOD1NetworkData.View.Num()));
		}

		{
			int32 LOD2CompatibilityHash = 0;
			TArray<uint8> LOD2FileData;
			uint32 LOD2InputSize, LOD2OutputSize;
			UE::NNE::RuntimeBasic::FModelBuilder LOD2Builder(UE::Learning::Random::Int(Controller->TrainingSettings->RandomSeed ^ 0x5846ab8c));

			LOD2Builder.WriteFileDataAndReset(
				LOD2FileData, LOD2InputSize, LOD2OutputSize,
				LOD2Builder.MakeSequence({
					LOD2Builder.MakeResidualMLPWithLayerNorm(
						// [ Prev, Noise, Control ]
						PoseEncodingSize * 5 + Controller->EncodedControlVectorSize,
						PoseEncodingSize * 4,
						Controller->TrainingSettings->LOD2HiddenUnitNum,
						Controller->TrainingSettings->LOD2LayerNum,
						BuilderActivationFunction,
						false,
						LODLinearLayerSettings),
					LOD2Builder.MakeDenormalize(PoseEncodingSize * 4,
						LOD2Builder.MakeValuesZero(PoseEncodingSize * 4),
						BlockNormalizePoseStds.Flatten())
					}));

			Controller->LOD2Network = NewObject<ULearningNeuralNetworkData>(Controller);
			Controller->LOD2Network->Init(LOD2InputSize, LOD2OutputSize, LOD2CompatibilityHash, LOD2FileData);
			LOD2FileData.Empty();

			LOD2NetworkData = UE::Learning::SharedMemory::Allocate<1, uint8>({ Controller->LOD2Network->GetSnapshotByteNum() });
			Controller->LOD2Network->SaveToSnapshot(MakeArrayView<uint8>(LOD2NetworkData.View.GetData(), LOD2NetworkData.View.Num()));
		}

		// Set Network Sizes

		Controller->ControlEncoderSize = Controller->ControlEncoderNetwork->GetSnapshotByteNum() / 1000;
		Controller->DenoiserSize = (
			Controller->LOD0Network->GetSnapshotByteNum() +
			Controller->LOD1Network->GetSnapshotByteNum() + 
			Controller->LOD2Network->GetSnapshotByteNum()) / 1000;

		// Update UI

		Controller->TrainingSettings->ForceRefresh();
		OnTrainingStarted.Broadcast();

		// Allocate Control Data

		// We allocate another array of "controls" which we use to synchronize various events between the python training process and the C++ side.

		TrainProcessControls = UE::Learning::SharedMemory::Allocate<1, volatile int32>({ TrainControlNum });
		UE::Learning::Array::Zero(TrainProcessControls.View);

		// Write Config File

		// We pass all of the parameters we need to give to the python process by writing a JSON config file it can load as soon as it starts

		const FString EnginePath = FPaths::EngineDir();
		const FString SitePackagesPath = UE::Learning::Trainer::GetSitePackagesPath(EnginePath);
		const FString IntermediatePath = FPaths::ProjectIntermediateDir() / TEXT("AnimGen");
		const FString TaskName = Controller->GetName();

		IFileManager& FileManager = IFileManager::Get();
		const FString TimeStamp = FDateTime::Now().ToFormattedString(TEXT("%Y-%m-%d_%H-%M-%S"));
		const FString ConfigPath = IntermediatePath / TEXT("Configs") / FString::Printf(TEXT("%s_%s.json"), *TaskName, *TimeStamp);

		TSharedRef<FJsonObject> ConfigObject = MakeShared<FJsonObject>();

		ConfigObject->SetStringField(TEXT("TaskName"), *TaskName);
		ConfigObject->SetStringField(TEXT("TimeStamp"), *TimeStamp);

		ConfigObject->SetStringField(TEXT("EnginePath"), *FileManager.ConvertToAbsolutePathForExternalAppForRead(*EnginePath));
		ConfigObject->SetStringField(TEXT("SitePackagesPath"), *FileManager.ConvertToAbsolutePathForExternalAppForRead(*SitePackagesPath));
		ConfigObject->SetStringField(TEXT("IntermediatePath"), *FileManager.ConvertToAbsolutePathForExternalAppForRead(*IntermediatePath));
		ConfigObject->SetNumberField(TEXT("EditorProcessId"), FPlatformProcess::GetCurrentProcessId());

		ConfigObject->SetNumberField(TEXT("RangeNum"), TotalRangeNum);
		ConfigObject->SetNumberField(TEXT("DatabaseTotalFrameNum"), DatabaseTotalFrameNum);
		ConfigObject->SetNumberField(TEXT("ControlTotalFrameNum"), ControlTotalFrameNum);

		ConfigObject->SetNumberField(TEXT("ControllerByteNum"), Controller->ControlEncoderNetwork->GetSnapshotByteNum());
		ConfigObject->SetNumberField(TEXT("LOD0ByteNum"), Controller->LOD0Network->GetSnapshotByteNum());
		ConfigObject->SetNumberField(TEXT("LOD1ByteNum"), Controller->LOD1Network->GetSnapshotByteNum());
		ConfigObject->SetNumberField(TEXT("LOD2ByteNum"), Controller->LOD2Network->GetSnapshotByteNum());

		ConfigObject->SetNumberField(TEXT("DeltaTime"), 1.0f / Controller->FrameRate.AsDecimal());
		ConfigObject->SetNumberField(TEXT("ControlVectorSize"), Controller->ControlVectorSize);
		ConfigObject->SetNumberField(TEXT("EncodedControlVectorSize"), Controller->EncodedControlVectorSize);
		ConfigObject->SetNumberField(TEXT("PoseEncodingSize"), PoseEncodingSize);
		ConfigObject->SetNumberField(TEXT("DenoiserSteps"), Controller->TrainingSettings->DenoiserSteps);
		ConfigObject->SetNumberField(TEXT("DenoiserLayerNum"), Controller->TrainingSettings->DenoiserLayerNum);
		ConfigObject->SetNumberField(TEXT("DenoiserHiddenUnitNum"), Controller->TrainingSettings->DenoiserHiddenUnitNum);

		ConfigObject->SetNumberField(TEXT("IterationNum"), Controller->TrainingSettings->NumberOfTrainingIterations);
		ConfigObject->SetNumberField(TEXT("IterationDistillNum"), Controller->TrainingSettings->NumberOfDistillationIterations);
		ConfigObject->SetNumberField(TEXT("WarmupIterations"), Controller->TrainingSettings->WarmupIterations);
		ConfigObject->SetNumberField(TEXT("LearningRate"), Controller->TrainingSettings->LearningRate);
		ConfigObject->SetNumberField(TEXT("BatchSize"), Controller->TrainingSettings->BatchSize);
		ConfigObject->SetNumberField(TEXT("Seed"), Controller->TrainingSettings->RandomSeed);
		ConfigObject->SetStringField(TEXT("Device"), Controller->TrainingSettings->Device == EAnimGenTrainingDevice::GPU ? TEXT("GPU") : TEXT("CPU"));

		ConfigObject->SetNumberField(TEXT("MaxPoseNoiseScale"), Controller->TrainingSettings->MaxPoseNoiseScale);
		ConfigObject->SetNumberField(TEXT("MinPoseNoiseScale"), Controller->TrainingSettings->MinPoseNoiseScale);
		ConfigObject->SetNumberField(TEXT("ControlNoiseScale"), Controller->TrainingSettings->ControlNoiseScale);
		ConfigObject->SetNumberField(TEXT("RandomPoseSampleRate"), Controller->TrainingSettings->RandomPoseSampleRate);

		TArray<TSharedPtr<FJsonValue>> JSONRangeSequenceNames;
		JSONRangeSequenceNames.Reserve(TotalRangeNum);
		for (int32 RangeIdx = 0; RangeIdx < TotalRangeNum; RangeIdx++)
		{
			if (const UAnimSequence* AnimSequence = TrainingDatabase->GetAnimSequence(RangeSequenceIndices[RangeIdx]))
			{
				JSONRangeSequenceNames.Emplace(MakeShared<FJsonValueString>(AnimSequence->GetName()));
			}
			else
			{
				JSONRangeSequenceNames.Emplace(MakeShared<FJsonValueString>(TEXT("nullptr")));

			}
		}
		ConfigObject->SetArrayField(TEXT("RangeSequenceNames"), JSONRangeSequenceNames);

		TArray<TSharedPtr<FJsonValue>> JSONNormalizedPoseStds;
		JSONNormalizedPoseStds.Reserve(PoseEncodingSize);
		for (int32 EncIdx = 0; EncIdx < PoseEncodingSize; EncIdx++)
		{
			JSONNormalizedPoseStds.Emplace(MakeShared<FJsonValueNumber>(Controller->NormalizedPoseStds[EncIdx]));
		}
		ConfigObject->SetArrayField(TEXT("NormalizedPoseStds"), JSONNormalizedPoseStds);

		ConfigObject->SetObjectField(TEXT("ControlSchema"), UE::Learning::Trainer::ConvertObservationSchemaToJSON(ControllerSchema.ObservationSchema->Schema, SchemaElement.SchemaElement));

		// To let the Python use the arrays we created we pass it the Guids of the shared memory.

		ConfigObject->SetStringField(TEXT("ControlGuid"), *TrainProcessControls.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("ControllerGuid"), *ControlEncoderNetworkData.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("LOD0Guid"), *LOD0NetworkData.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("LOD1Guid"), *LOD1NetworkData.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("LOD2Guid"), *LOD2NetworkData.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("RangeControlStartsGuid"), *RangeControlStarts.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("RangeEncodedStartsGuid"), *RangeEncodedStarts.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("RangeLengthsGuid"), *RangeLengths.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("ControlVectorsGuid"), *ControlVectors.GetPlatformGuidString());
		ConfigObject->SetStringField(TEXT("EncodedVectorsGuid"), *EncodedVectors.GetPlatformGuidString());

		FString JsonString;
		TSharedRef<TJsonWriter<>> JsonWriter = TJsonWriterFactory<>::Create(&JsonString, 0);
		FJsonSerializer::Serialize(ConfigObject, JsonWriter, true);

		FFileHelper::SaveStringToFile(JsonString, *ConfigPath);

		// Reset Iterations

		MaxTrainingIterations = Controller->TrainingSettings->NumberOfTrainingIterations;
		MaxDistillIterations = Controller->TrainingSettings->NumberOfDistillationIterations;
		TrainingIteration = 0;
		DistillIteration = 0;
		StartTrainingTimeIteration = -1;
		StartDistillTimeIteration = -1;

		// Launch Training Process

		const FString PythonScriptPath = FPaths::EngineDir() / TEXT("Plugins/Experimental/Animation/AnimGen/Content/Python/train_controller.py");
		const FString PythonExecutablePath = UE::Learning::Trainer::GetPythonExecutablePath(FPaths::ProjectIntermediateDir());

		const FString CommandLineArguments = FString::Printf(TEXT("\"%s\" \"%s\""),
			*FileManager.ConvertToAbsolutePathForExternalAppForRead(*PythonScriptPath),
			*FileManager.ConvertToAbsolutePathForExternalAppForRead(*ConfigPath));

		UE::Learning::ESubprocessFlags SubprocessFlags = UE::Learning::ESubprocessFlags::None;
		if (!Controller->TrainingSettings->bEnableLogging) { SubprocessFlags |= UE::Learning::ESubprocessFlags::NoRedirectOutput; }

		check(!TrainProcess.IsRunning());
		TrainProcess.Launch(
			FileManager.ConvertToAbsolutePathForExternalAppForRead(*PythonExecutablePath),
			CommandLineArguments,
			SubprocessFlags);

		TrainingProgressNotification = FSlateNotificationManager::Get().StartProgressNotification(
			FText::Format(LOCTEXT("ControllerProgressTrainingMessage", "Training {0}"), FText::FromString(Controller->GetName())),
			MaxTrainingIterations);

		DistillProgressNotification = FSlateNotificationManager::Get().StartProgressNotification(
			FText::Format(LOCTEXT("ControllerProgressDistillingMessage", "Distilling {0}"), FText::FromString(Controller->GetName())),
			MaxDistillIterations);

		bTrainingRunning = true;

		TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float DeltaTime)
			{
				UpdateTraining();
				return true;
			}));
	}
}

void UAnimGenControllerTrainer::StopTraining()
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

void UAnimGenControllerTrainer::DoneTraining()
{
	bTrainingRunning = false;
	FTSTicker::RemoveTicker(TickerHandle);
	TickerHandle.Reset();
	TrainProcess.Terminate();
	if (TrainingProgressNotification.IsValid() && FSlateApplication::IsInitialized()) { FSlateNotificationManager::Get().CancelProgressNotification(TrainingProgressNotification); }
	if (DistillProgressNotification.IsValid() && FSlateApplication::IsInitialized()) { FSlateNotificationManager::Get().CancelProgressNotification(DistillProgressNotification); }
	TrainingProgressNotification.Reset();
	DistillProgressNotification.Reset();
	MaxTrainingIterations = 0;
	MaxDistillIterations = 0;
	TrainingIteration = 0;
	DistillIteration = 0;

	UE::Learning::SharedMemory::Deallocate(TrainProcessControls);

	UE::Learning::SharedMemory::Deallocate(ControlEncoderNetworkData);
	UE::Learning::SharedMemory::Deallocate(LOD0NetworkData);
	UE::Learning::SharedMemory::Deallocate(LOD1NetworkData);
	UE::Learning::SharedMemory::Deallocate(LOD2NetworkData);

	UE::Learning::SharedMemory::Deallocate(RangeControlStarts);
	UE::Learning::SharedMemory::Deallocate(RangeEncodedStarts);
	UE::Learning::SharedMemory::Deallocate(RangeLengths);

	UE::Learning::SharedMemory::Deallocate(ControlVectors);
	UE::Learning::SharedMemory::Deallocate(EncodedVectors);
}

bool UAnimGenControllerTrainer::IsTraining() const
{
	return bTrainingRunning;
}

int32 UAnimGenControllerTrainer::GetTrainingProcessNum() const
{
	return 2;
}

FText UAnimGenControllerTrainer::GetTrainingProcessName(const int32 ProcessIdx) const
{
	return ProcessIdx == 0 ? LOCTEXT("TrainingProcess", "Training") : LOCTEXT("DistillingProcess", "Distilling");
}

EAnimGenTrainingStatus UAnimGenControllerTrainer::GetTrainingStatus(const int32 ProcessIdx) const
{
	const UAnimGenController* Controller = GetTypedOuter<UAnimGenController>();
	const int32 CurrentIteration = GetIteration(ProcessIdx);
	const int32 MaxIteration = GetMaxIterations(ProcessIdx);

	if ((!IsTraining() && Controller && Controller->IsValid()) ||
		(IsTraining() && CurrentIteration == MaxIteration - 1))
	{
		return EAnimGenTrainingStatus::Done;
	}
	else if (IsTraining() && CurrentIteration == 0)
	{
		return EAnimGenTrainingStatus::Preparing;
	}
	else if (IsTraining() && CurrentIteration > 0)
	{
		return EAnimGenTrainingStatus::Training;
	}
	else
	{
		return EAnimGenTrainingStatus::NotStarted;
	}
}

FText UAnimGenControllerTrainer::GetErrorMessage() const
{
	return ErrorMessage;
}

int32 UAnimGenControllerTrainer::GetIteration(const int32 ProcessIdx) const
{
	return ProcessIdx == 0 ? TrainingIteration : DistillIteration;
}

int32 UAnimGenControllerTrainer::GetMaxIterations(const int32 ProcessIdx) const
{
	return ProcessIdx == 0 ? MaxTrainingIterations : MaxDistillIterations;
}

float UAnimGenControllerTrainer::GetTrainingLoss(const int32 ProcessIdx) const
{
	const int32 ControlIdx = ProcessIdx == 0 ? TrainControlTrainingLoss : TrainControlDistillLoss;
	return IsTraining() ? ((float)TrainProcessControls.View[ControlIdx]) / 100000.0f : 0.0f;
}

bool UAnimGenControllerTrainer::GetEstimatedTimeRemaining(FTimespan& OutTimeRemaining, const int32 ProcessIdx) const
{
	const FDateTime StartTime = ProcessIdx == 0 ? StartTrainingTime : StartDistillTime;
	const int32 StartTimeIteration = ProcessIdx == 0 ? StartTrainingTimeIteration : StartDistillTimeIteration;
	const int32 CurrentIteration = GetIteration(ProcessIdx);
	const int32 MaxIterations = GetMaxIterations(ProcessIdx);

	if (StartTimeIteration != -1 && CurrentIteration > StartTimeIteration + 250)
	{
		const FTimespan ElapsedTime = FDateTime::Now() - StartTime;
		const int32 ElapsedIteration = CurrentIteration - StartTimeIteration;
		const int32 RemainingIteration = MaxIterations - CurrentIteration;
		const float IterationRatio = (float)RemainingIteration / (float)ElapsedIteration;
		OutTimeRemaining = IterationRatio * ElapsedTime;
		return true;
	}

	OutTimeRemaining = FTimespan::Zero();
	return false;
}

void UAnimGenControllerTrainer::UpdateNetworks(UAnimGenController* Owner)
{
	// Updates are acknowledged even when they cannot be loaded, as the training process waits for this before writing its next snapshot
	if (TrainProcessControls.View[TrainControlControlEncoderNetworkUpdate])
	{
		if (Owner && Owner->ControlEncoderNetwork && ControlEncoderNetworkData.View.GetData())
		{
			Owner->Modify();
			Owner->ControlEncoderNetwork->LoadFromSnapshot(ControlEncoderNetworkData.View);
		}

		TrainProcessControls.View[TrainControlControlEncoderNetworkUpdate] = 0;
	}

	if (TrainProcessControls.View[TrainControlLODNetworkUpdate])
	{
		if (Owner && Owner->LOD0Network && Owner->LOD1Network && Owner->LOD2Network &&
			LOD0NetworkData.View.GetData() && LOD1NetworkData.View.GetData() && LOD2NetworkData.View.GetData())
		{
			Owner->Modify();
			Owner->LOD0Network->LoadFromSnapshot(LOD0NetworkData.View);
			Owner->LOD1Network->LoadFromSnapshot(LOD1NetworkData.View);
			Owner->LOD2Network->LoadFromSnapshot(LOD2NetworkData.View);
		}

		TrainProcessControls.View[TrainControlLODNetworkUpdate] = 0;
	}
}

void UAnimGenControllerTrainer::UpdateTraining()
{
	// Stop training as soon as the asset is deleted rather than waiting for it to be garbage collected
	if (IsOwnerDeleted())
	{
		StopTraining();
		return;
	}

	if (UAnimGenController* Controller = GetTypedOuter<UAnimGenController>())
	{
		if (!bTrainingRunning) { return; }

		const bool bProcessRunning = TrainProcess.Update();

		if (bProcessRunning)
		{
			TrainingIteration = TrainProcessControls.View[TrainControlTrainingIteration];
			DistillIteration = TrainProcessControls.View[TrainControlDistillIteration];

			// Update Estimated Time

			if (TrainingIteration > 250 && StartTrainingTimeIteration == -1)
			{
				StartTrainingTimeIteration = TrainingIteration;
				StartTrainingTime = FDateTime::Now();
			}

			if (DistillIteration > 250 && StartDistillTimeIteration == -1)
			{
				StartDistillTimeIteration = DistillIteration;
				StartDistillTime = FDateTime::Now();
			}

			// Update Progress Notification

			if (TrainingProgressNotification.IsValid())
			{
				FSlateNotificationManager::Get().UpdateProgressNotification(TrainingProgressNotification, TrainingIteration + 1);
			}

			if (DistillProgressNotification.IsValid())
			{
				FSlateNotificationManager::Get().UpdateProgressNotification(DistillProgressNotification, DistillIteration + 1);
			}
		}

		// The training process writes its final snapshots just before it exits, so these must still be loaded once it has stopped running
		UpdateNetworks(Controller);

		if (!bProcessRunning)
		{
			DoneTraining();
		}
	}
}

#endif

#undef LOCTEXT_NAMESPACE
