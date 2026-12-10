// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigMapperEditorSubsystem.h"

#include "Engine/SkeletalMesh.h"
#include "Animation/AnimSequence.h"
#include "Misc/FrameNumber.h"
#include "AssetScriptingUtils.h"
#include "AssetToolsModule.h"
#include "LevelSequence.h"
#include "SequencerUtilities.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Misc/TransactionCommon.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Constraints/ControlRigTransformableHandle.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Transform/TransformConstraint.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Tracks/MovieSceneSpawnTrack.h"
#include "Units/Execution/RigUnit_PrepareForExecution.h"
#include "Rigs/RigHierarchy.h"
#include "Interfaces//ITargetPlatformManagerModule.h"
#include "RigMapperAssetAccess.h"
#include "RigMapperEditorLog.h"
#include "RigMapperProcessor.h"
#include "ScopedTransaction.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/UObjectIterator.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigMapperEditorSubsystem)

#define LOCTEXT_NAMESPACE "RigMapperEditorSubsystem"

namespace UE::RigMapper::EditorSubsystem::Private
{
	/**
	 * Permissions apply to the asset an object belongs to, such as the level sequence that owns a section. An object that
	 * belongs to no asset is in memory only, so there is nothing to refuse.
	 */
	static bool CanReadOwningAsset(const UObject& InObject, FString& OutError)
	{
		const UObject* Asset = AssetScriptingUtils::GetOwningAsset(&InObject);
		return !Asset || AssetAccess::CanReadAsset(*Asset, OutError);
	}

	static bool CanEditOwningAsset(const UObject& InObject, FString& OutError)
	{
		const UObject* Asset = AssetScriptingUtils::GetOwningAsset(&InObject);
		return !Asset || AssetAccess::CanEditAsset(*Asset, OutError);
	}
}

UAnimSequence* CreateNewAnimSequence(const FString& BaseName, const FString& Path, USkeletalMesh* TargetMesh, bool& bOutCreatedSequence)
{
	bOutCreatedSequence = false;
	if (!TargetMesh)
	{
		return nullptr;
	}

	FString UniqueAssetName = BaseName;
	
	FString UniquePackageName;
	const FString BasePackageName = FString(Path / UniqueAssetName);

	const FAssetToolsModule& AssetToolsModule = FModuleManager::Get().LoadModuleChecked<FAssetToolsModule>("AssetTools");
	AssetToolsModule.Get().CreateUniqueAssetName(BasePackageName, "", /*out*/ UniquePackageName, /*out*/ UniqueAssetName);

	const bool bCreatePackage = !UniquePackageName.IsEmpty() && !UniqueAssetName.IsEmpty();
	FString PermissionError;
	if (bCreatePackage && !UE::RigMapper::AssetAccess::CanCreateAsset(UniquePackageName + TEXT(".") + UniqueAssetName,
		*UAnimSequence::StaticClass(), PermissionError))
	{
		UE_LOGF(LogRigMapperEditor, Error, "Cannot create anim sequence: %ls", *PermissionError)
		return nullptr;
	}
	UPackage* Package = bCreatePackage ? CreatePackage(*UniquePackageName) : GetTransientPackage();
	
	UAnimSequence* AnimSequence = FindObject<UAnimSequence>(Package, *UniqueAssetName);
	if (!AnimSequence)
	{
		AnimSequence = NewObject<UAnimSequence>(Package, *UniqueAssetName, bCreatePackage ? RF_Public | RF_Standalone : RF_NoFlags);
		bOutCreatedSequence = true;
	}

	AnimSequence->SetSkeleton(TargetMesh->GetSkeleton());
	AnimSequence->SetPreviewMesh(TargetMesh);

	FAssetRegistryModule::AssetCreated(AnimSequence);
	
	return AnimSequence;
}

FGuid CreateSequencerSpawnable(const UMovieScene* MovieScene, UObject* ObjectToSpawn)
{
	if (!MovieScene || !ObjectToSpawn)
	{
		return FGuid();
	}

	UE::Sequencer::FCreateBindingParams CreateBindingParams;
	CreateBindingParams.bAllowCustomBinding = true;
	CreateBindingParams.bSpawnable = true;
	return FSequencerUtilities::CreateOrReplaceBinding(nullptr, MovieScene->GetTypedOuter<UMovieSceneSequence>(), ObjectToSpawn, CreateBindingParams);
}

UMovieSceneControlRigParameterSection* CreateControlRigSequence(const FString& PackageName, const FString& AssetName, const FFrameRate& FrameRate, const FControlRigAssetStrongReference& ControlRigAssetReference, USkeletalMesh* SkeletalMesh, bool& bOutCreatedSequence)
{
	bOutCreatedSequence = false;
	if (!SkeletalMesh || !ControlRigAssetReference.IsValid())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Could not create level sequence and control rig track to record, invalid skeletal mesh or control rig provided")
		return nullptr;
	}

	FString UniquePackageName;
	FString UniqueAssetName = AssetName;
	const FString BasePackageName = FString(PackageName / UniqueAssetName);

	const FAssetToolsModule& AssetToolsModule = FModuleManager::Get().LoadModuleChecked<FAssetToolsModule>("AssetTools");
	AssetToolsModule.Get().CreateUniqueAssetName(BasePackageName, "", /*out*/ UniquePackageName, /*out*/ UniqueAssetName);
	
	const bool bCreatePackage = !UniquePackageName.IsEmpty() && !UniqueAssetName.IsEmpty();
	FString PermissionError;
	if (bCreatePackage && !UE::RigMapper::AssetAccess::CanCreateAsset(UniquePackageName + TEXT(".") + UniqueAssetName,
		*ULevelSequence::StaticClass(), PermissionError))
	{
		UE_LOGF(LogRigMapperEditor, Error, "Cannot create level sequence: %ls", *PermissionError)
		return nullptr;
	}
	UPackage* Package = bCreatePackage ? CreatePackage(*UniquePackageName) : GetTransientPackage();

	ULevelSequence* Sequence = FindObject<ULevelSequence>(Package, *UniqueAssetName);
	const bool bCreatedSequence = Sequence == nullptr;
	if (bCreatedSequence)
	{
		Sequence = NewObject<ULevelSequence>(Package, *UniqueAssetName, bCreatePackage ? RF_Public | RF_Standalone : RF_NoFlags);
		Sequence->Initialize();
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();
	check(MovieScene);

	MovieScene->Modify();

	MovieScene->SetDisplayRate(FrameRate);
	
	const FGuid NewGuid = Sequence->AllowsSpawnableObjects() ? CreateSequencerSpawnable(MovieScene, SkeletalMesh) : FGuid();
	if (!NewGuid.IsValid())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Failed to create sequencer spawnable from the given skeletal mesh asset")
		return nullptr;
	}
	
	UMovieSceneControlRigParameterTrack* Track = Cast<UMovieSceneControlRigParameterTrack>(
		MovieScene->AddTrack(UMovieSceneControlRigParameterTrack::StaticClass(), NewGuid));
	check(Track);

	FString TrackName = ControlRigAssetReference.GetName();
	TrackName.RemoveFromEnd(TEXT("_C"));

	Track->SetTrackName(*TrackName);
	Track->SetDisplayName(FText::FromString(TrackName));

	UControlRig* ControlRig = ControlRigAssetReference.CreateInstance(Track, *TrackName, RF_Transactional);
	if (!ControlRig)
	{
		UE_LOGF(LogRigMapperEditor, Error, "Failed to create a control rig instance from %ls", *ControlRigAssetReference.GetPathName())

		// Discard what this call added, so a failed instantiation does not leave a partial level sequence behind.
		MovieScene->RemoveTrack(*Track);
		if (bCreatedSequence)
		{
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Sequence->MarkAsGarbage();
			if (bCreatePackage)
			{
				Package->SetDirtyFlag(false);
			}
		}
		return nullptr;
	}

	ControlRig->Modify();
	ControlRig->Initialize();
	ControlRig->Evaluate_AnyThread();

	Track->Modify();
	
	UMovieSceneSection* NewSection = Track->CreateControlRigSection(0, ControlRig, true);
	check(NewSection);
	
	NewSection->Modify();
	NewSection->SetRange(TRange<FFrameNumber>());

	FAssetRegistryModule::AssetCreated(Sequence);
	Sequence->MarkPackageDirty();
	
	bOutCreatedSequence = bCreatedSequence;
	return Cast<UMovieSceneControlRigParameterSection>(NewSection);
}

// A conversion that fails after creating its destination must not leave a new, registered, dirty asset behind.
void DiscardCreatedAsset(UObject* Asset)
{
	if (!Asset)
	{
		return;
	}

	FAssetRegistryModule::AssetDeleted(Asset);
	Asset->ClearFlags(RF_Public | RF_Standalone);
	Asset->MarkAsGarbage();

	UPackage* Package = Asset->GetPackage();
	if (Package != GetTransientPackage())
	{
		Package->SetDirtyFlag(false);
	}
}

void DiscardControlRigSequenceSection(UMovieSceneControlRigParameterSection* Section, const bool bCreatedSequence)
{
	ULevelSequence* Sequence = Section ? Section->GetTypedOuter<ULevelSequence>() : nullptr;
	if (!Sequence)
	{
		return;
	}

	if (bCreatedSequence)
	{
		DiscardCreatedAsset(Sequence);
		return;
	}

	// The sequence existed before the conversion, so only the track the conversion added is removed.
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	UMovieSceneTrack* Track = Section->GetTypedOuter<UMovieSceneTrack>();
	if (MovieScene && Track)
	{
		MovieScene->RemoveTrack(*Track);
	}
}

ULevelSequence* URigMapperEditorSubsystem::GetSequenceFromSection(const UMovieSceneControlRigParameterSection* Section)
{
	if (Section)
	{
		return Cast<ULevelSequence>(Section->GetTypedOuter(ULevelSequence::StaticClass()));
	}
	return nullptr;
}

TArray<UMovieSceneControlRigParameterSection*> URigMapperEditorSubsystem::GetSectionsFromSequence(ULevelSequence* Sequence)
{
	TArray<UMovieSceneControlRigParameterSection*> Sections;
	
	const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
	if (MovieScene)
	{
		for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
		{
			for (const UMovieSceneTrack* Track : Binding.GetTracks())
			{
				if (Track->IsA(UMovieSceneControlRigParameterTrack::StaticClass()))
				{
					for (UMovieSceneSection* Section : Track->GetAllSections())
					{
						Sections.Add(Cast<UMovieSceneControlRigParameterSection>(Section));
					}
				}
			}
		}
	}
	return Sections;
}

FFrameRate URigMapperEditorSubsystem::GetAnimSequenceRate(const UAnimSequence* AnimSequence)
{
	return AnimSequence ? AnimSequence->GetTargetSamplingFrameRate(GetTargetPlatformManager()->GetRunningTargetPlatform()) : FFrameRate();
}

void URigMapperEditorSubsystem::SetAnimSequenceRate(UAnimSequence* AnimSequence, FFrameRate FrameRate, bool bSetImportProperties)
{
	if (AnimSequence && FrameRate.IsValid())
	{
		FString PermissionError;
		if (!UE::RigMapper::EditorSubsystem::Private::CanEditOwningAsset(*AnimSequence, PermissionError))
		{
			UE_LOGF(LogRigMapperEditor, Error, "Cannot set the frame rate: %ls", *PermissionError)
			return;
		}

		if (bSetImportProperties)
		{
			AnimSequence->ImportFileFramerate = FrameRate.AsDecimal();
			AnimSequence->ImportResampleFramerate = FMath::RoundToInt32(FrameRate.AsDecimal());
		}
		
		IAnimationDataController& Controller = AnimSequence->GetController();
		Controller.OpenBracket(LOCTEXT("SetSequenceFrameRateOpenBracket", "Set Sequence FrameRate"));
		Controller.InitializeModel();
		Controller.SetFrameRate(FrameRate, false);
		Controller.NotifyPopulated();
		Controller.CloseBracket();
	
		AnimSequence->MarkPackageDirty();
	}
}

bool URigMapperEditorSubsystem::ConvertCurveValuesToCsv(TArray<FString>& CurveNames, const TArray<FFrameTime>& FrameTimes, FFrameValues& CurveValuesPerFrame, const FFilePath& OutputFile, const TArray<URigMapperDefinition*>& Definitions, bool bOutputIntermediateCsvFiles)
{
	FRigMapperProcessor RigMapperProcessor(Definitions);
	if (!RigMapperProcessor.IsValid())
	{
		return false;
	}

	// todo: bOutputIntermediateCsvFiles
	// const FString BaseFilePath = FPaths::GetBaseFilename(OutputFile.FilePath, false);;
	TArray<FName> CurveNamesConverted;
	CurveNamesConverted.Reserve(CurveNames.Num());
	for (const FString& Str : CurveNames)
	{
		CurveNamesConverted.Add(FName(*Str));
	}

	FFrameValues InputCurveValuesPerFrame = CurveValuesPerFrame; // take a copy as call to EvaluateFrames resets the output before evaluating the input
	RigMapperProcessor.EvaluateFrames(CurveNamesConverted, InputCurveValuesPerFrame, CurveNamesConverted, CurveValuesPerFrame);

	CurveNames.Empty();
	CurveNames.Reserve(CurveNamesConverted.Num()); 
	Algo::Transform(CurveNamesConverted, CurveNames, [](const FName& Name)
		{
			return Name.ToString();
		});

	return WriteCurveValuesToCsv(OutputFile, CurveNames, FrameTimes, CurveValuesPerFrame);
}

bool URigMapperEditorSubsystem::ConvertCsv(const FFilePath& InputFile, const FFilePath& OutputFile, const TArray<URigMapperDefinition*>& Definitions, bool bOutputIntermediateCsvFiles)
{
	TArray<FString> CurveNames;
	TArray<FFrameTime> FrameTimes;
		FFrameValues CurveValuesPerFrame;
	
	if (!LoadCurveValuesFromCsv(InputFile, CurveNames, FrameTimes, CurveValuesPerFrame))
	{
		return false;
	}

	return ConvertCurveValuesToCsv(CurveNames, FrameTimes, CurveValuesPerFrame, OutputFile, Definitions, bOutputIntermediateCsvFiles);
}

bool URigMapperEditorSubsystem::ConvertCurveValuesToAnimSequence(TArray<FString>& CurveNames, const TArray<FFrameTime>& FrameTimes, FFrameValues& CurveValuesPerFrame, UAnimSequence* Target, const TArray<URigMapperDefinition*>& Definitions)
{
	if (!Target)
	{
		UE_LOGF(LogRigMapperEditor, Error, "Cannot convert curves: the target anim sequence is invalid")
		return false;
	}
	FString PermissionError;
	if (!UE::RigMapper::EditorSubsystem::Private::CanEditOwningAsset(*Target, PermissionError))
	{
		UE_LOGF(LogRigMapperEditor, Error, "Cannot convert curves: %ls", *PermissionError)
		return false;
	}

	TArray<FName> CurveNamesConverted;
	CurveNamesConverted.Reserve(CurveNames.Num());
	for (const FString& Str : CurveNames)
	{
		CurveNamesConverted.Add(FName(*Str));
	}


	FRigMapperProcessor RigMapperProcessor(Definitions);
	if (!RigMapperProcessor.IsValid())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Rig Mapper Processor is invalid")
		return false;
	}
	FFrameValues ConvertedCurveValuesPerFrame;
	if (!RigMapperProcessor.EvaluateFrames(CurveNamesConverted, CurveValuesPerFrame, CurveNamesConverted, ConvertedCurveValuesPerFrame))
	{
		UE_LOGF(LogRigMapperEditor, Error, "Rig Mapper Processor failed to evaluate frames")
		return false;
	}

	CurveNames.Empty();
	CurveNames.Reserve(CurveNamesConverted.Num());
	Algo::Transform(CurveNamesConverted, CurveNames, [](const FName& Name)
		{
			return Name.ToString();
		});


	return AddCurveValuesToAnimSequence(Target, CurveNames, FrameTimes, ConvertedCurveValuesPerFrame);
}

bool URigMapperEditorSubsystem::AddCurveValuesToAnimSequence(UAnimSequence* Target, const TArray<FString>& CurveNames, const TArray<FFrameTime>& FrameTimes, const FFrameValues& CurveValuesPerFrame)
{	
	if (CurveNames.IsEmpty())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Failed to add empty curves list")
		return false;
	}
	if (FrameTimes.IsEmpty())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Failed to add curves with no frame times")
		return false;
	}
	if (CurveValuesPerFrame.Num() != FrameTimes.Num())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Failed to add curves: number of frames does not match expected number (%d vs %d)", CurveValuesPerFrame.Num(), FrameTimes.Num())
		return false;
	}
	
	const FFrameRate FrameRate = GetAnimSequenceRate(Target);
	if (!FrameRate.IsValid())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Invalid rate %f", FrameRate.AsDecimal())
		return false;
	}
	
	IAnimationDataController& Controller = Target->GetController();
	Controller.OpenBracket(LOCTEXT("PopulateNewAnimationOpenBracket", "Populate New Anim"));
	Controller.InitializeModel();
	Controller.RemoveAllAttributes(false);
	Controller.RemoveAllBoneTracks(false);
	Controller.RemoveAllCurvesOfType(ERawCurveTrackTypes::RCT_Float, false);
	Controller.RemoveAllCurvesOfType(ERawCurveTrackTypes::RCT_Transform, false);
	Controller.RemoveAllCurvesOfType(ERawCurveTrackTypes::RCT_Vector, false);
	Controller.SetNumberOfFrames(FrameTimes.Last().CeilToFrame().Value - FrameTimes[0].FloorToFrame().Value + 1, false);

	// AnimSequence should start on frame 0
	const float TimeOffset = FrameRate.AsSeconds(FrameTimes[0]);
	
	for (int32 CurveIndex = 0; CurveIndex < CurveNames.Num(); CurveIndex++)
	{
		FAnimationCurveIdentifier CurveId = UAnimationCurveIdentifierExtensions::GetCurveIdentifier(Target->GetSkeleton(), *CurveNames[CurveIndex], ERawCurveTrackTypes::RCT_Float);
		// todo: remap curve name from outputs

		if (CurveId.IsValid())
		{
			Controller.AddCurve(CurveId, 4, false);

			for (int32 FrameIndex = 0; FrameIndex < FrameTimes.Num(); FrameIndex++)
			{
				const float Time = FrameRate.AsSeconds(FrameTimes[FrameIndex]) - TimeOffset;
				const TOptional<float> Value = CurveValuesPerFrame[FrameIndex][CurveIndex];

				if (Value.IsSet())
				{
					Controller.SetCurveKey(CurveId, FRichCurveKey(Time, Value.GetValue()), false);
				}
			}
		}
	}
	
	Controller.NotifyPopulated();
	Controller.CloseBracket();	
	
	Target->MarkPackageDirty();

	return true;
}


bool URigMapperEditorSubsystem::LoadCurveValuesFromAnimSequence(const UAnimSequence* InSource, const USkeleton* InSourceSkeleton, TArray<FName>& OutCurveNames, TArray<FFrameTime>& OutFrameTimes, FFrameValues& OutCurveValuesPerFrame,
	TArray<int32>& OutCurveFlags, TArray<FLinearColor>& OutCurveColors)
{
	TArray<FString> CurveNames;
	if (LoadCurveValuesFromAnimSequence(InSource, CurveNames, OutFrameTimes, OutCurveValuesPerFrame))
	{
		OutCurveNames.Reserve(CurveNames.Num());
		OutCurveFlags.Reserve(CurveNames.Num());
		OutCurveColors.Reserve(CurveNames.Num());

		const IAnimationDataModel* SourceDataModel = InSource->GetDataModel();

		for (const FString& CurveName : CurveNames)
		{
			const FName CurCurveName(*CurveName);
			const FAnimationCurveIdentifier CurCurveId = UAnimationCurveIdentifierExtensions::FindCurveIdentifier(InSourceSkeleton, CurCurveName, ERawCurveTrackTypes::RCT_Float);

			const FFloatCurve* SourceCurve = SourceDataModel->FindFloatCurve(CurCurveId);
			if (SourceCurve)
			{
				OutCurveFlags.Add(SourceCurve->GetCurveTypeFlags());
				OutCurveColors.Add(SourceCurve->Color);
			}
			else
			{
				return false;
			}

			OutCurveNames.Add(CurCurveName);
		}
	}
	else
	{
		return false;
	}

	return true;
}


bool URigMapperEditorSubsystem::LoadCurveValuesFromAnimSequence(const UAnimSequence* Source, TArray<FString>& CurveNames, TArray<FFrameTime>& FrameTimes, FFrameValues& CurveValuesPerFrame)
{
	if (!Source)
	{
		UE_LOGF(LogRigMapperEditor, Error, "Cannot load curves: the source anim sequence is invalid")
		return false;
	}
	FString PermissionError;
	if (!UE::RigMapper::EditorSubsystem::Private::CanReadOwningAsset(*Source, PermissionError))
	{
		UE_LOGF(LogRigMapperEditor, Error, "Cannot load curves: %ls", *PermissionError)
		return false;
	}

	FFramePoses Poses;
	
	const TArray<FFloatCurve>& FloatCurves = Source->GetDataModel()->GetFloatCurves();

	if (!FloatCurves.IsEmpty())
	{
		FrameTimes.Reserve(FloatCurves[0].FloatCurve.GetNumKeys());

		for (const FFloatCurve& Curve : FloatCurves)
		{
			const FString CurveName = Curve.GetName().ToString();
			// todo: remap name from inputs

			if (!Curve.FloatCurve.Keys.IsEmpty())
			{
				CurveNames.AddUnique(CurveName);
				
				for (const FRichCurveKey& Key : Curve.FloatCurve.Keys)
				{
					const FFrameTime FrameNumber = GetAnimSequenceRate(Source).AsFrameTime(Key.Time);
					int32 PoseIndex = FrameTimes.Find(FrameNumber);

					if (PoseIndex == INDEX_NONE)
					{
						PoseIndex = FrameTimes.Add(FrameNumber);
						Poses.AddDefaulted_GetRef().Reserve(FloatCurves.Num());
					}

					Poses[PoseIndex].Add(CurveName, Key.Value);
				}
			}
		}
	}

	return BakeSparseKeys(Poses, CurveNames, FrameTimes, CurveValuesPerFrame);
}

bool URigMapperEditorSubsystem::ConvertAnimSequence(const UAnimSequence* Source, UAnimSequence* Target, const TArray<URigMapperDefinition*>& Definitions)
{
	TArray<FString> CurveNames;
	TArray<FFrameTime> FrameTimes;
	FFrameValues CurveValuesPerFrame;

	UE_LOGF(LogRigMapperEditor, Log, "Loading curves from anim sequence")
	if (!LoadCurveValuesFromAnimSequence(Source, CurveNames, FrameTimes, CurveValuesPerFrame))
	{
		return false;
	}
	UE_LOGF(LogRigMapperEditor, Log, "Converting curves to anim sequence: %d named curves, %d frame times, %d frame curves", CurveNames.Num(), FrameTimes.Num(), CurveValuesPerFrame.Num())
	
	return ConvertCurveValuesToAnimSequence(CurveNames, FrameTimes, CurveValuesPerFrame, Target, Definitions);
}

UAnimSequence* URigMapperEditorSubsystem::ConvertAnimSequenceNew(const UAnimSequence* Source, USkeletalMesh* TargetMesh, const TArray<URigMapperDefinition*>& Definitions, const FDirectoryPath& NewAssetPath, const FName NewAssetName)
{
	if (!Source)
	{
		UE_LOGF(LogRigMapperEditor, Error, "Cannot convert anim sequence: the source anim sequence is invalid")
		return nullptr;
	}

	bool bCreatedSequence = false;
	UAnimSequence* NewSequence = CreateNewAnimSequence(NewAssetName.ToString(), NewAssetPath.Path, TargetMesh, bCreatedSequence);

	if (NewSequence)
	{
		NewSequence->ImportFileFramerate = Source->ImportFileFramerate;
		NewSequence->ImportResampleFramerate = Source->ImportResampleFramerate;
		SetAnimSequenceRate(NewSequence, GetAnimSequenceRate(Source), false);

		if (!ConvertAnimSequence(Source, NewSequence, Definitions))
		{
			UE_LOGF(LogRigMapperEditor, Error, "Failed to convert anim sequence using selected RigMapper Definitions");
			if (bCreatedSequence)
			{
				DiscardCreatedAsset(NewSequence);
			}
			return nullptr;
		}

		NewSequence->PostLoad();
	}
	else
	{
		UE_LOGF(LogRigMapperEditor, Error, "Failed to create anim sequence %ls in folder %ls", *NewAssetName.ToString(), *NewAssetPath.Path);
	}
	return NewSequence;
}

bool URigMapperEditorSubsystem::ConvertCsvToAnimSequence(const FFilePath& InputFile, UAnimSequence* Target, const TArray<URigMapperDefinition*>& Definitions)
{
	TArray<FString> CurveNames;
	TArray<FFrameTime> FrameTimes;
	FFrameValues CurveValuesPerFrame;
	
	if (!LoadCurveValuesFromCsv(InputFile, CurveNames, FrameTimes, CurveValuesPerFrame))
	{
		return false;
	}

	return ConvertCurveValuesToAnimSequence(CurveNames, FrameTimes, CurveValuesPerFrame, Target, Definitions);
}

UAnimSequence* URigMapperEditorSubsystem::ConvertCsvToAnimSequenceNew(const FFilePath& InputFile, USkeletalMesh* TargetMesh, const TArray<URigMapperDefinition*>& Definitions, const FFrameRate& FrameRate, const FDirectoryPath& NewAssetPath, const FName NewAssetName)
{
	// Load before creating the destination so a file that cannot be read does not leave a new, dirty asset behind.
	TArray<FString> CurveNames;
	TArray<FFrameTime> FrameTimes;
	FFrameValues CurveValuesPerFrame;

	if (!LoadCurveValuesFromCsv(InputFile, CurveNames, FrameTimes, CurveValuesPerFrame))
	{
		return nullptr;
	}

	bool bCreatedSequence = false;
	UAnimSequence* NewSequence = CreateNewAnimSequence(NewAssetName.ToString(), NewAssetPath.Path, TargetMesh, bCreatedSequence);
	if (!NewSequence)
	{
		return nullptr;
	}

	SetAnimSequenceRate(NewSequence, FrameRate, true);

	if (!ConvertCurveValuesToAnimSequence(CurveNames, FrameTimes, CurveValuesPerFrame, NewSequence, Definitions))
	{
		if (bCreatedSequence)
		{
			DiscardCreatedAsset(NewSequence);
		}
		return nullptr;
	}
	NewSequence->PostLoad();
	return NewSequence;
}

bool URigMapperEditorSubsystem::ConvertAnimSequenceToCsv(const UAnimSequence* Source, const FFilePath& OutputFile, const TArray<URigMapperDefinition*>& Definitions, bool bOutputIntermediateCsvFiles)
{
	TArray<FString> CurveNames;
	TArray<FFrameTime> FrameTimes;
	FFrameValues CurveValuesPerFrame;
	
	if (!LoadCurveValuesFromAnimSequence(Source, CurveNames, FrameTimes, CurveValuesPerFrame))
	{
		return false;
	}

	return ConvertCurveValuesToCsv(CurveNames, FrameTimes, CurveValuesPerFrame, OutputFile, Definitions, bOutputIntermediateCsvFiles);
}

// The write into an existing section as one undo step. The New conversions skip this: their section belongs to
// an asset the call just created, so there is nothing to undo into.
bool URigMapperEditorSubsystem::ConvertCurveValuesToExistingControlRigSection(
	TArray<FString>& CurveNames,
	const TArray<FFrameTime>& FrameTimes,
	FFrameValues& CurveValuesPerFrame,
	UMovieSceneControlRigParameterSection* Target,
	const TArray<URigMapperDefinition*>& Definitions)
{
	const FScopedTransaction Transaction(LOCTEXT("ConvertToControlRigSection", "Convert to Control Rig Section"));
	return ConvertCurveValuesToControlRigSection(CurveNames, FrameTimes, CurveValuesPerFrame, Target, Definitions);
}

bool URigMapperEditorSubsystem::ConvertAnimSequenceToControlRigSection(const UAnimSequence* Source, UMovieSceneControlRigParameterSection* Target, const TArray<URigMapperDefinition*>& Definitions)
{
	TArray<FString> CurveNames;
	TArray<FFrameTime> FrameTimes;
	FFrameValues CurveValuesPerFrame;
	
	if (!LoadCurveValuesFromAnimSequence(Source, CurveNames, FrameTimes, CurveValuesPerFrame))
	{
		return false;
	}

	return ConvertCurveValuesToExistingControlRigSection(CurveNames, FrameTimes, CurveValuesPerFrame, Target, Definitions);
}

UMovieSceneControlRigParameterSection* URigMapperEditorSubsystem::ConvertAnimSequenceToControlRigSectionNew(const UAnimSequence* Source, USkeletalMesh* TargetMesh, const TArray<URigMapperDefinition*>& Definitions, const TSubclassOf<UControlRig>& ControlRigClass, const FDirectoryPath& NewAssetPath, const FName NewAssetName)
{
	return ConvertAnimSequenceToControlRigSectionNewFromReference(Source, TargetMesh, Definitions, FControlRigAssetStrongReference(ControlRigClass), NewAssetPath, NewAssetName);
}

UMovieSceneControlRigParameterSection* URigMapperEditorSubsystem::ConvertAnimSequenceToControlRigSectionNewFromReference(const UAnimSequence* Source, USkeletalMesh* TargetMesh, const TArray<URigMapperDefinition*>& Definitions, const FControlRigAssetStrongReference& ControlRigAssetReference, const FDirectoryPath& NewAssetPath, const FName NewAssetName)
{
	// Load before creating the destination so a source that cannot be read does not leave a new, dirty asset behind.
	TArray<FString> CurveNames;
	TArray<FFrameTime> FrameTimes;
	FFrameValues CurveValuesPerFrame;
	
	if (!LoadCurveValuesFromAnimSequence(Source, CurveNames, FrameTimes, CurveValuesPerFrame))
	{
		return nullptr;
	}

	// An anim sequence is not inside a movie scene, so the destination takes the sequence's own frame rate.
	bool bCreatedSequence = false;
	UMovieSceneControlRigParameterSection* NewSection = CreateControlRigSequence(NewAssetPath.Path, NewAssetName.ToString(), GetAnimSequenceRate(Source), ControlRigAssetReference, TargetMesh, bCreatedSequence);
	if (!NewSection)
	{
		return nullptr;
	}
	
	if (ConvertCurveValuesToControlRigSection(CurveNames, FrameTimes, CurveValuesPerFrame, NewSection, Definitions))
	{
		return NewSection;
	}
	DiscardControlRigSequenceSection(NewSection, bCreatedSequence);
	return nullptr;
}

bool URigMapperEditorSubsystem::ConvertCurveValuesToControlRigSection(TArray<FString>& CurveNames, const TArray<FFrameTime>& FrameTimes, FFrameValues& CurveValuesPerFrame, UMovieSceneControlRigParameterSection* Target, const TArray<URigMapperDefinition*>& Definitions)
{
	if (!Target || !Target->GetTypedOuter<UMovieScene>() || !Target->GetControlRig())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Cannot convert curves: the target control rig section is invalid")
		return false;
	}

	TArray<FName> CurveNamesConverted;
	CurveNamesConverted.Reserve(CurveNames.Num());
	for (const FString& Str : CurveNames)
	{
		CurveNamesConverted.Add(FName(*Str));
	}

	FRigMapperProcessor RigMapperProcessor(Definitions);
	if (!RigMapperProcessor.IsValid())
	{
		return false;
	}

	FFrameValues InputCurveValuesPerFrame = CurveValuesPerFrame; // take a copy as call to EvaluateFrames resets the output before evaluating the input
	RigMapperProcessor.EvaluateFrames(CurveNamesConverted, InputCurveValuesPerFrame, CurveNamesConverted, CurveValuesPerFrame);


	CurveNames.Empty();
	CurveNames.Reserve(CurveNamesConverted.Num());
	Algo::Transform(CurveNamesConverted, CurveNames, [](const FName& Name)
		{
			return Name.ToString();
		});

	return AddCurveValuesToControlRigSection(Target, CurveNames, FrameTimes, CurveValuesPerFrame);
}

struct FRigMapperControlHandleState
{
	FName ControlName;
	FSoftObjectPath ControlRigPath;
};

struct FRigMapperConstructionSnapshots
{
	TMap<TWeakObjectPtr<UMovieSceneSignedObject>, TArray<uint8>> SequenceObjects;
	TMap<TWeakObjectPtr<UTransformableControlHandle>, FRigMapperControlHandleState> Handles;
};

template<typename ArchiveType>
class TRigMapperSnapshotWriter : public ArchiveType
{
public:
	template<typename StorageType>
	explicit TRigMapperSnapshotWriter(StorageType& InStorage)
		: ArchiveType(InStorage)
	{
	}

	using ArchiveType::operator<<;

	virtual FArchive& operator<<(FSoftObjectPath& Value) override
	{
		// Inspect literal paths without save-time redirects mutating live objects before Modify().
		FSoftObjectPath Path = Value;
		FSoftObjectPath SavedPath = Value;
		if (SavedPath.PreSavePath() && !SavedPath.ToString().Equals(Path.ToString(), ESearchCase::CaseSensitive))
		{
			bHasSaveRedirects = true;
		}
		Path.SerializePathWithoutFixup(*this);
		return *this;
	}

	virtual FArchive& operator<<(FText& Value) override
	{
		// Persistent archives without a linker assign a fresh key to keyless text on every pass, so compare stable content.
		FString Namespace = FTextInspector::GetNamespace(Value).Get(FString());
		FString Key = FTextInspector::GetKey(Value).Get(FString());
		FString SourceString = FTextInspector::GetSourceStringRef(Value);
		FString DisplayString = Value.ToString();
		uint32 Flags = FTextInspector::GetFlags(Value);
		*this << Namespace << Key << SourceString << DisplayString << Flags;
		return *this;
	}

	/** True when native transaction serialization would rewrite at least one visited soft path. */
	bool bHasSaveRedirects = false;
};

static TArray<uint8> CapturePersistentSequenceState(UMovieSceneSignedObject& Object)
{
	TArray<uint8> State;
	TRigMapperSnapshotWriter<FObjectWriter> Writer(State);
	Writer.SetIsPersistent(true);
	Writer.ArNoDelta = true;
	Object.Serialize(Writer);
	return State;
}

static bool IsPlayInEditorObject(const UObject& Object)
{
	return Object.GetOutermost()->HasAnyPackageFlags(PKG_PlayInEditor);
}

struct FRigMapperTransactionInspection
{
	bool bHasPlayInEditorReferences = false;
	bool bHasSaveRedirects = false;
};

static FRigMapperTransactionInspection InspectTransactionObject(UObject& Object)
{
	FRigMapperTransactionInspection Inspection;
	Inspection.bHasPlayInEditorReferences = IsPlayInEditorObject(Object);

	// A PIE reference also makes the whole transaction transient, even when its owner is an editor object.
	UE::Transaction::FSerializedObject SerializedObject;
	TRigMapperSnapshotWriter<UE::Transaction::FSerializedObjectDataWriter> Writer(SerializedObject);
	Writer.SetIsTransacting(true);
	Object.Serialize(Writer);
	// Native transaction capture applies save-time redirects to live soft paths, and undo cannot restore the literal path.
	Inspection.bHasSaveRedirects = Writer.bHasSaveRedirects;
	for (const UE::Transaction::FPersistentObjectRef& Reference : SerializedObject.ReferencedObjects)
	{
		const UObject* ReferencedObject = Reference.Get();
		if (ReferencedObject && IsPlayInEditorObject(*ReferencedObject))
		{
			Inspection.bHasPlayInEditorReferences = true;
			break;
		}
	}
	return Inspection;
}

static bool ModifySectionsBeforeControlRigConstruction(
	UMovieSceneControlRigParameterSection& Target, UControlRig& ControlRig, FRigMapperConstructionSnapshots& OutSnapshots)
{
	URigHierarchy* Hierarchy = ControlRig.GetHierarchy();
	TSet<UObject*> TransactionObjects = { &Target, &ControlRig };
	if (Hierarchy)
	{
		TransactionObjects.Add(Hierarchy);
	}
	const auto SharesHierarchy = [&ControlRig, Hierarchy](const UControlRig* OtherRig)
	{
		return OtherRig && (OtherRig == &ControlRig || (Hierarchy && OtherRig->GetHierarchy() == Hierarchy));
	};
	TSet<UMovieSceneSignedObject*> SequenceObjects;
	TSet<UObject*> PieObjects;
	TSet<UMovieSceneControlRigParameterSection*> Sections = { &Target };
	// Module instances can share a hierarchy, and several tracks can retain the same rig instance.
	for (TObjectIterator<UMovieSceneControlRigParameterTrack> It; It; ++It)
	{
		UMovieSceneControlRigParameterTrack* Track = *It;
		if (SharesHierarchy(Track->GetControlRig()))
		{
			// ReconstructControlRig calls CheckForNameChanges, which remaps the track's rotation-order maps.
			if (IsPlayInEditorObject(*Track))
			{
				PieObjects.Add(Track);
			}
			else
			{
				SequenceObjects.Add(Track);
				TransactionObjects.Add(Track);
			}
			for (UMovieSceneSection* BaseSection : Track->GetAllSections())
			{
				if (UMovieSceneControlRigParameterSection* Section = Cast<UMovieSceneControlRigParameterSection>(BaseSection))
				{
					Sections.Add(Section);
				}
			}
		}
	}
	// A section can bind the rig without a matching track; SetControlRig still broadcasts override changes to it.
	// Sections already marked for collection are skipped: a lingering PIE section would otherwise veto the conversion.
	for (TObjectIterator<UMovieSceneControlRigParameterSection> It(RF_ClassDefaultObject, EInternalObjectFlags::Garbage); It; ++It)
	{
		if (SharesHierarchy(It->GetControlRig()))
		{
			Sections.Add(*It);
		}
	}

	TSet<UTransformableControlHandle*> Handles;
	const auto CollectHandle = [&Handles, &PieObjects](UTransformableControlHandle* Handle)
	{
		if (Handle)
		{
			if (IsPlayInEditorObject(*Handle))
			{
				PieObjects.Add(Handle);
			}
			else
			{
				Handles.Add(Handle);
			}
		}
	};
	for (UMovieSceneControlRigParameterSection* Section : Sections)
	{
		if (IsPlayInEditorObject(*Section))
		{
			PieObjects.Add(Section);
		}
		else
		{
			SequenceObjects.Add(Section);
			TransactionObjects.Add(Section);
		}
		for (const FConstraintAndActiveChannel& ConstraintChannel : Section->GetConstraintsChannels())
		{
			UTickableTransformConstraint* Constraint = Cast<UTickableTransformConstraint>(ConstraintChannel.GetConstraint());
			if (!Constraint)
			{
				continue;
			}
			if (IsPlayInEditorObject(*Constraint))
			{
				PieObjects.Add(Constraint);
			}

			for (UTransformableHandle* BaseHandle : { Constraint->ChildTRSHandle.Get(), Constraint->ParentTRSHandle.Get() })
			{
				CollectHandle(Cast<UTransformableControlHandle>(BaseHandle));
			}
		}
	}

	// Constraints outside these sections can also listen to this hierarchy's rename notifications.
	for (TObjectIterator<UTransformableControlHandle> It; It; ++It)
	{
		if (SharesHierarchy(It->ControlRig.Get()))
		{
			CollectHandle(*It);
		}
	}
	for (UTransformableControlHandle* Handle : Handles)
	{
		TransactionObjects.Add(Handle);
	}
	// Reject unsafe state before recording anything or running construction callbacks.
	TArray<FString> RedirectedObjects;
	for (UObject* Object : TransactionObjects)
	{
		const FRigMapperTransactionInspection Inspection = InspectTransactionObject(*Object);
		if (Inspection.bHasPlayInEditorReferences)
		{
			UE_LOGF(LogRigMapperEditor, Error,
				"Cannot write curves: Play-in-Editor objects cannot participate in the conversion transaction.");
			return false;
		}
		// Construction can change every participant, and the packages of those that change are dirtied, so all must be editable.
		FString PermissionError;
		if (!UE::RigMapper::EditorSubsystem::Private::CanEditOwningAsset(*Object, PermissionError))
		{
			UE_LOGF(LogRigMapperEditor, Error, "Cannot write curves: %ls", *PermissionError);
			return false;
		}
		if (Inspection.bHasSaveRedirects)
		{
			RedirectedObjects.Add(Object->GetPathName());
		}
	}
	// Construction callbacks would mutate PIE participants outside the editor transaction, so undo could not restore them.
	if (!PieObjects.IsEmpty())
	{
		UE_LOGF(LogRigMapperEditor, Error,
			"Cannot write curves: Play-in-Editor objects use the target Control Rig hierarchy. Stop Play-in-Editor and retry.");
		return false;
	}
	if (!RedirectedObjects.IsEmpty())
	{
		UE_LOGF(LogRigMapperEditor, Error,
			"Cannot write curves: soft object paths in %ls have pending redirects that undo cannot preserve. Fix up redirectors and retry.",
			*FString::Join(RedirectedObjects, TEXT(", ")));
		return false;
	}
	for (UMovieSceneSignedObject* Object : SequenceObjects)
	{
		OutSnapshots.SequenceObjects.Add(Object, CapturePersistentSequenceState(*Object));
		Object->Modify(false);
	}
	for (UTransformableControlHandle* Handle : Handles)
	{
		OutSnapshots.Handles.Add(Handle, { Handle->ControlName, Handle->ControlRig.ToSoftObjectPath() });
		Handle->Modify(false);
	}
	return true;
}

int32 GetChannelIndexFromCurveName(
	const FString& CurveName,
	const UMovieSceneControlRigParameterSection& Section,
	const TArrayView<FMovieSceneChannel* const> Channels,
	const TArrayView<const FMovieSceneChannelMetaData> MetaData)
{
	TArray<FString> Parts;
	CurveName.ParseIntoArray(Parts, TEXT("."));
	if (Parts.IsEmpty())
	{
		return INDEX_NONE;
	}
	
	const FString ControlName = Parts[0];

	// todo: better mapping for custom attrs
	// .tx/ry/sz -> .Location.X/Rotation.Y/Scale.Z
	const FString ChannelTmName = ControlName + Parts.Last().ToUpper().Replace(
		TEXT("T"), TEXT(".Location.")).Replace(
			TEXT("R"), TEXT(".Rotation.")).Replace(
				TEXT("S"), TEXT(".Scale."));
	const FString Channel2dName = ChannelTmName.Replace(TEXT(".Location"), TEXT(""));

	for (int32 ChannelIndex = 0; ChannelIndex < MetaData.Num(); ChannelIndex++)
	{
		if (!Channels.IsValidIndex(ChannelIndex) || !Channels[ChannelIndex]
			|| !Section.GetChannelMetaData(Channels[ChannelIndex]))
		{
			// The section's own Weight channel has float metadata but is not a Control Rig parameter channel.
			continue;
		}

		const FString ChannelName = MetaData[ChannelIndex].Name.ToString();
		if (ChannelName == ControlName || ChannelName == ChannelTmName || ChannelName == Channel2dName)
		{
			return ChannelIndex;
		}
	}
	
	return INDEX_NONE;
}

bool URigMapperEditorSubsystem::AddCurveValuesToControlRigSection(
	UMovieSceneControlRigParameterSection* Target,
	const TArray<FString>& CurveNames,
	const TArray<FFrameTime>& FrameTimes,
	const FFrameValues& CurveValuesPerFrame)
{
	const UMovieScene* MovieScene = Target ? Target->GetTypedOuter<UMovieScene>() : nullptr;
	if (!MovieScene || !Target->GetControlRig())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Cannot write curves: the target control rig section is invalid");
		return false;
	}

	if (CurveNames.IsEmpty() || FrameTimes.IsEmpty() || CurveValuesPerFrame.Num() != FrameTimes.Num())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Cannot write curves: curve names and frame values are empty or inconsistent");
		return false;
	}
	for (const FRigMapperProcessor::FPoseValues& FrameValues : CurveValuesPerFrame)
	{
		if (FrameValues.Num() != CurveNames.Num())
		{
			UE_LOGF(LogRigMapperEditor, Error, "Cannot write curves: curve and value counts do not match");
			return false;
		}
	}

	// Initialization and channel recreation can populate the section's parameter channels. Do this before
	// resolving the output names so a freshly assigned Control Rig is treated like an initialized section.
	UControlRig* ControlRig = Target->GetControlRig();
	// Initialization can synchronously reconstruct other tracks and handles sharing this hierarchy.
	FRigMapperConstructionSnapshots Snapshots;
	if (!ModifySectionsBeforeControlRigConstruction(*Target, *ControlRig, Snapshots))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		// Recording shared objects for undo must not dirty unrelated packages unless their persistent state changed.
		for (const TPair<TWeakObjectPtr<UMovieSceneSignedObject>, TArray<uint8>>& Snapshot : Snapshots.SequenceObjects)
		{
			if (UMovieSceneSignedObject* Object = Snapshot.Key.Get())
			{
				if (CapturePersistentSequenceState(*Object) != Snapshot.Value)
				{
					Object->MarkPackageDirty();
					Object->MarkAsChanged();
				}
			}
		}
		for (const TPair<TWeakObjectPtr<UTransformableControlHandle>, FRigMapperControlHandleState>& Snapshot : Snapshots.Handles)
		{
			if (UTransformableControlHandle* Handle = Snapshot.Key.Get())
			{
				if (!Handle->ControlName.IsEqual(Snapshot.Value.ControlName, ENameCase::CaseSensitive)
					|| !Handle->ControlRig.ToSoftObjectPath().ToString().Equals(
						Snapshot.Value.ControlRigPath.ToString(), ESearchCase::CaseSensitive))
				{
					Handle->MarkPackageDirty();
				}
			}
		}
	};
	ControlRig->Modify();
	// The live hierarchy is a separate transient, transactional UObject; ControlRig::Modify does not snapshot its pose.
	if (URigHierarchy* Hierarchy = ControlRig->GetHierarchy())
	{
		Hierarchy->Modify();
	}
	ControlRig->Initialize();
	ControlRig->RequestInit();
	ControlRig->Execute(FRigUnit_PrepareForExecution::EventName);
	Target->RecreateWithThisControlRig(ControlRig, true);

	const FMovieSceneChannelEntry* Entry = Target->GetChannelProxy().FindEntry(FMovieSceneFloatChannel::StaticStruct()->GetFName());
	if (!Entry || Entry->GetChannels().IsEmpty())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Rig Mapper conversion failed: initialized target section has no float channels");
		UKismetSystemLibrary::RaiseScriptError(TEXT("Cannot write curves: the initialized target section has no float channels."));
		return false;
	}

	const TArrayView<FMovieSceneChannel* const> Channels = Entry->GetChannels();
	const TArrayView<const FMovieSceneChannelMetaData> MetaData = Entry->GetMetaData();
	// A matched curve with only unset values still intentionally clears its previous keys.
	bool bMatchedAnyCurve = false;
	for (int32 CurveIndex = 0; CurveIndex < CurveNames.Num(); CurveIndex++)
	{
		const int32 ChannelIndex = GetChannelIndexFromCurveName(CurveNames[CurveIndex], *Target, Channels, MetaData);
		if (!Channels.IsValidIndex(ChannelIndex) || !Channels[ChannelIndex])
		{
			continue;
		}

		bMatchedAnyCurve = true;
		FMovieSceneFloatChannel* Channel = static_cast<FMovieSceneFloatChannel*>(Channels[ChannelIndex]);
		// DeleteKeysFrom inserts a boundary key; reset key data to replace all keys while retaining the channel default.
		Channel->GetData().Reset();

		for (int32 FrameIndex = 0; FrameIndex < FrameTimes.Num(); FrameIndex++)
		{
			const TOptional<float>& CurveValue = CurveValuesPerFrame[FrameIndex][CurveIndex];
			if (CurveValue.IsSet())
			{
				const FFrameNumber FrameNumber = MovieScene->GetTickResolution().AsFrameNumber(
					MovieScene->GetDisplayRate().AsSeconds(FrameTimes[FrameIndex]));
				Channel->AddCubicKey(FrameNumber, CurveValue.GetValue());
			}
		}
	}

	if (!bMatchedAnyCurve)
	{
		UE_LOGF(LogRigMapperEditor, Error, "Rig Mapper conversion failed: no output curves match a float channel in the initialized target section");
		UKismetSystemLibrary::RaiseScriptError(
			TEXT("Cannot write curves: none of the output curves match a float channel in the initialized target section."));
	}
	return bMatchedAnyCurve;
}

FString ChannelNameToCurveName(const FString& ChannelName, const TArray<FString>& CurveNames)
{
	if (CurveNames.Contains(ChannelName))
	{
		return ChannelName;
	}
	
	TArray<FString> Parts;
	ChannelName.ParseIntoArray(Parts, TEXT("."));
	if (Parts.IsEmpty())
	{
		return FString();
	}
	
	const FString ControlName = Parts[0];
	FString ChannelToCurve;

	if (Parts.Last() == ControlName)
	{
		// todo: default
		ChannelToCurve = ControlName + ".ty";
	}
	else
	{
		if (Parts.Num() > 1)
		{
			ChannelToCurve = ControlName + Parts[1].Replace(
				TEXT("Location"), TEXT(".t")).Replace(
					TEXT("Rotation"), TEXT(".r")).Replace(
						TEXT("Scale"), TEXT(".s")).Replace(
							TEXT("X"), TEXT(".t")).Replace(
								TEXT("Y"), TEXT(".t"));
			ChannelToCurve += Parts.Last().ToLower();
		}
		// todo: any other remapping here?
	}
	
	if (CurveNames.Contains(ChannelToCurve))
	{
		return ChannelToCurve;
	}

	return ""; // todo: warn
}

bool URigMapperEditorSubsystem::LoadCurveValuesFromControlRigSection(const UMovieSceneControlRigParameterSection* Source, TArray<FString>& CurveNames, TArray<FFrameTime>& FrameTimes, FFrameValues& CurveValuesPerFrame, const TArray<FString>& InputNames)
{
	FFramePoses Poses;
	
	const UMovieScene* MovieScene = Source ? Source->GetTypedOuter<UMovieScene>() : nullptr;
	if (!MovieScene)
	{
		UE_LOGF(LogRigMapperEditor, Error, "Cannot load curves: the source control rig section is invalid")
		return false;
	}
	FString PermissionError;
	if (!UE::RigMapper::EditorSubsystem::Private::CanReadOwningAsset(*Source, PermissionError))
	{
		UE_LOGF(LogRigMapperEditor, Error, "Cannot load curves: %ls", *PermissionError)
		return false;
	}
	
	// todo: non float channels
	if (const FMovieSceneChannelEntry* Entry = Source->GetChannelProxy().FindEntry(FMovieSceneFloatChannel::StaticStruct()->GetFName()))
	{
		const TArrayView<FMovieSceneChannel* const> Channels = Entry->GetChannels();
		if (!Channels.IsEmpty())
		{
			const TArrayView<const FMovieSceneChannelMetaData> MetaData = Entry->GetMetaData();
			Poses.Reserve(Channels[0]->GetNumKeys());
		
			for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ChannelIndex++)
			{
				const FString ChannelName = MetaData[ChannelIndex].Name.ToString();
				const FString CurveName = ChannelNameToCurveName(ChannelName, InputNames);
				// todo: remap name from inputs

				if (!CurveName.IsEmpty())
				{
					CurveNames.AddUnique(CurveName);
				
					const FMovieSceneFloatChannel* Channel = static_cast<FMovieSceneFloatChannel*>(Channels[ChannelIndex]);
					TArrayView<const FFrameNumber> KeyTimes = Channel->GetTimes();
					TArrayView<const FMovieSceneFloatValue> KeyValues = Channel->GetValues();

					for (int32 KeyIndex = 0; KeyIndex < KeyTimes.Num() && KeyIndex < KeyValues.Num(); KeyIndex++)
					{
						const FFrameTime FrameNumber = MovieScene->GetDisplayRate().AsFrameTime(MovieScene->GetTickResolution().AsSeconds(KeyTimes[KeyIndex]));
						int32 PoseIndex = FrameTimes.Find(FrameNumber);
				
						if (PoseIndex == INDEX_NONE)
						{
							PoseIndex = FrameTimes.Add(FrameNumber);
							Poses.AddDefaulted_GetRef().Reserve(Channels.Num());
						}
				
						Poses[PoseIndex].Add(CurveName, KeyValues[KeyIndex].Value);	
					}
				}
			}
		}
	}
	
	return BakeSparseKeys(Poses, CurveNames, FrameTimes, CurveValuesPerFrame);
}

bool URigMapperEditorSubsystem::ConvertControlRigSection(const UMovieSceneControlRigParameterSection* Source, UMovieSceneControlRigParameterSection* Target, const TArray<URigMapperDefinition*>& Definitions)
{
	TArray<FString> CurveNames;
	TArray<FFrameTime> FrameTimes;
	FFrameValues CurveValuesPerFrame;

	if (Definitions.IsEmpty() || !Definitions[0])
	{
		return false;
	}
	if (!LoadCurveValuesFromControlRigSection(Source, CurveNames, FrameTimes, CurveValuesPerFrame, Definitions[0]->Inputs))
	{
		return false;
	}
	
	return ConvertCurveValuesToExistingControlRigSection(CurveNames, FrameTimes, CurveValuesPerFrame, Target, Definitions);
}

UMovieSceneControlRigParameterSection* URigMapperEditorSubsystem::ConvertControlRigSectionNew(const UMovieSceneControlRigParameterSection* Source, USkeletalMesh* TargetMesh, const TArray<URigMapperDefinition*>& Definitions, const TSubclassOf<UControlRig>& ControlRigClass, const FDirectoryPath& NewAssetPath, const FName NewAssetName)
{
	return ConvertControlRigSectionNewFromReference(Source, TargetMesh, Definitions, FControlRigAssetStrongReference(ControlRigClass), NewAssetPath, NewAssetName);
}

UMovieSceneControlRigParameterSection* URigMapperEditorSubsystem::ConvertControlRigSectionNewFromReference(const UMovieSceneControlRigParameterSection* Source, USkeletalMesh* TargetMesh, const TArray<URigMapperDefinition*>& Definitions, const FControlRigAssetStrongReference& ControlRigAssetReference, const FDirectoryPath& NewAssetPath, const FName NewAssetName)
{
	const UMovieScene* SourceMovieScene = Source ? Source->GetTypedOuter<UMovieScene>() : nullptr;
	if (!SourceMovieScene)
	{
		UE_LOGF(LogRigMapperEditor, Error, "Cannot convert control rig section: the source control rig section is invalid")
		return nullptr;
	}

	// Load before creating the destination so a source that cannot be read does not leave a new, dirty asset behind.
	TArray<FString> CurveNames;
	TArray<FFrameTime> FrameTimes;
	FFrameValues CurveValuesPerFrame;

	if (Definitions.IsEmpty() || !Definitions[0])
	{
		return nullptr;
	}
	if (!LoadCurveValuesFromControlRigSection(Source, CurveNames, FrameTimes, CurveValuesPerFrame, Definitions[0]->Inputs))
	{
		return nullptr;
	}

	bool bCreatedSequence = false;
	UMovieSceneControlRigParameterSection* NewSection = CreateControlRigSequence(NewAssetPath.Path, NewAssetName.ToString(), SourceMovieScene->GetDisplayRate(), ControlRigAssetReference, TargetMesh, bCreatedSequence);
	if (!NewSection)
	{
		return nullptr;
	}
	
	if (ConvertCurveValuesToControlRigSection(CurveNames, FrameTimes, CurveValuesPerFrame, NewSection, Definitions))
	{
		return NewSection;
	}
	DiscardControlRigSequenceSection(NewSection, bCreatedSequence);
	return nullptr;
}

bool URigMapperEditorSubsystem::ConvertCsvToControlRigSection(const FFilePath& InputFile, UMovieSceneControlRigParameterSection* Target, const TArray<URigMapperDefinition*>& Definitions)
{
	TArray<FString> CurveNames;
	TArray<FFrameTime> FrameTimes;
	FFrameValues CurveValuesPerFrame;
	
	if (!LoadCurveValuesFromCsv(InputFile, CurveNames, FrameTimes, CurveValuesPerFrame))
	{
		return false;
	}

	return ConvertCurveValuesToExistingControlRigSection(CurveNames, FrameTimes, CurveValuesPerFrame, Target, Definitions);
}

UMovieSceneControlRigParameterSection* URigMapperEditorSubsystem::ConvertCsvToControlRigSectionNew(const FFilePath& InputFile, USkeletalMesh* TargetMesh, const TArray<URigMapperDefinition*>& Definitions, const FFrameRate& FrameRate, const TSubclassOf<UControlRig>& ControlRigClass, const FDirectoryPath& NewAssetPath, const FName NewAssetName)
{
	return ConvertCsvToControlRigSectionNewFromReference(InputFile, TargetMesh, Definitions, FrameRate, FControlRigAssetStrongReference(ControlRigClass), NewAssetPath, NewAssetName);
}

UMovieSceneControlRigParameterSection* URigMapperEditorSubsystem::ConvertCsvToControlRigSectionNewFromReference(const FFilePath& InputFile, USkeletalMesh* TargetMesh, const TArray<URigMapperDefinition*>& Definitions, const FFrameRate& FrameRate, const FControlRigAssetStrongReference& ControlRigAssetReference, const FDirectoryPath& NewAssetPath, const FName NewAssetName)
{
	// Load before creating the destination so a file that cannot be read does not leave a new, dirty asset behind.
	TArray<FString> CurveNames;
	TArray<FFrameTime> FrameTimes;
	FFrameValues CurveValuesPerFrame;

	if (!LoadCurveValuesFromCsv(InputFile, CurveNames, FrameTimes, CurveValuesPerFrame))
	{
		return nullptr;
	}

	bool bCreatedSequence = false;
	UMovieSceneControlRigParameterSection* NewSection = CreateControlRigSequence(NewAssetPath.Path, NewAssetName.ToString(), FrameRate, ControlRigAssetReference, TargetMesh, bCreatedSequence);
	if (!NewSection)
	{
		return nullptr;
	}

	if (ConvertCurveValuesToControlRigSection(CurveNames, FrameTimes, CurveValuesPerFrame, NewSection, Definitions))
	{
		return NewSection;
	}
	DiscardControlRigSequenceSection(NewSection, bCreatedSequence);
	return nullptr;
}

bool URigMapperEditorSubsystem::ConvertControlRigSectionToCsv(const UMovieSceneControlRigParameterSection* Source, const FFilePath& OutputFile, const TArray<URigMapperDefinition*>& Definitions, bool bOutputIntermediateCsvFiles)
{
	TArray<FString> CurveNames;
	TArray<FFrameTime> FrameTimes;
	FFrameValues CurveValuesPerFrame;

	if (Definitions.IsEmpty() || !Definitions[0])
	{
		return false;
	}
	if (!LoadCurveValuesFromControlRigSection(Source, CurveNames, FrameTimes, CurveValuesPerFrame, Definitions[0]->Inputs))
	{
		return false;
	}
	
	return ConvertCurveValuesToCsv(CurveNames, FrameTimes, CurveValuesPerFrame, OutputFile, Definitions, bOutputIntermediateCsvFiles);
}

bool URigMapperEditorSubsystem::ConvertControlRigSectionToAnimSequence(const UMovieSceneControlRigParameterSection* Source, UAnimSequence* Target, const TArray<URigMapperDefinition*>& Definitions)
{
	TArray<FString> CurveNames;
	TArray<FFrameTime> FrameTimes;
	FFrameValues CurveValuesPerFrame;

	if (Definitions.IsEmpty() || !Definitions[0])
	{
		return false;
	}
	if (!LoadCurveValuesFromControlRigSection(Source, CurveNames, FrameTimes, CurveValuesPerFrame, Definitions[0]->Inputs))
	{
		return false;
	}

	return ConvertCurveValuesToAnimSequence(CurveNames, FrameTimes, CurveValuesPerFrame, Target, Definitions);
}

UAnimSequence* URigMapperEditorSubsystem::ConvertControlRigSectionToAnimSequenceNew(const UMovieSceneControlRigParameterSection* Source, USkeletalMesh* TargetMesh, const TArray<URigMapperDefinition*>& Definitions, const FDirectoryPath& NewAssetPath, const FName NewAssetName)
{
	ULevelSequence* Sequence = GetSequenceFromSection(Source);
	if (!Sequence || !Sequence->GetMovieScene())
	{
		return nullptr;
	}
	
	// Load before creating the destination so a source that cannot be read does not leave a new, dirty asset behind.
	TArray<FString> CurveNames;
	TArray<FFrameTime> FrameTimes;
	FFrameValues CurveValuesPerFrame;

	if (Definitions.IsEmpty() || !Definitions[0])
	{
		return nullptr;
	}
	if (!LoadCurveValuesFromControlRigSection(Source, CurveNames, FrameTimes, CurveValuesPerFrame, Definitions[0]->Inputs))
	{
		return nullptr;
	}

	bool bCreatedSequence = false;
	UAnimSequence* NewSequence = CreateNewAnimSequence(NewAssetName.ToString(), NewAssetPath.Path, TargetMesh, bCreatedSequence);
	if (!NewSequence)
	{
		return nullptr;
	}
	SetAnimSequenceRate(NewSequence, Sequence->GetMovieScene()->GetDisplayRate(), true);

	if (!ConvertCurveValuesToAnimSequence(CurveNames, FrameTimes, CurveValuesPerFrame, NewSequence, Definitions))
	{
		if (bCreatedSequence)
		{
			DiscardCreatedAsset(NewSequence);
		}
		return nullptr;
	}
	NewSequence->PostLoad();
	return NewSequence;
}

bool URigMapperEditorSubsystem::LoadCurveValuesFromCsv(const FFilePath& InputFile, TArray<FString>& CurveNames, TArray<FFrameTime>& FrameTimes, FFrameValues& CurveValuesPerFrame)
{
	FFramePoses Poses;
	
	TArray<FString> CsvLines;
	
	if (!FFileHelper::LoadFileToStringArray(CsvLines, *InputFile.FilePath))
	{
		return false;
	}

	CsvLines.RemoveAt(0);
	
	int32 PoseIndex = INDEX_NONE;
	FFrameTime LastFrameNumber(0);
	FString LastCurveName;

	int32 NumberCurves = 1;

	// todo: mem
	for (const FString& Line : CsvLines)
	{
		TArray<FString> Parts;

		// todo: namespace
		if (Line.Replace(TEXT(" "), TEXT("")).ParseIntoArray(Parts, TEXT(",")) != 3)
		{
			// todo: warn
			continue;
		}
		const FString& CurveName = Parts[0];
		const FFrameNumber FrameNumber = FCString::Atoi(*Parts[1]);
		const float CurveValue = FCString::Atof(*Parts[2]);

		if (CurveName != LastCurveName)
		{
			CurveNames.AddUnique(CurveName);
			LastCurveName = CurveName;
		}

		if (FrameNumber != LastFrameNumber || PoseIndex == INDEX_NONE)
		{
			PoseIndex = FrameTimes.Find(FFrameTime(FrameNumber));
			LastFrameNumber = FrameNumber;
		}

		if (PoseIndex == INDEX_NONE)
		{
			PoseIndex = FrameTimes.Add(FrameNumber);
			Poses.AddDefaulted_GetRef().Reserve(NumberCurves);
		}
		
		Poses[PoseIndex].Add(CurveName, CurveValue);
		
		if (Poses[PoseIndex].Num() > NumberCurves)
		{
			NumberCurves = Poses[PoseIndex].Num();
		}
	}
	
	return BakeSparseKeys(Poses, CurveNames, FrameTimes, CurveValuesPerFrame);
}

bool URigMapperEditorSubsystem::WriteCurveValuesToCsv(const FFilePath& OutputFile, const TArray<FString>& CurveNames, const TArray<FFrameTime>& FrameTimes, const FFrameValues& CurveValuesPerFrame)
{
	TArray<FString> CsvLines;
	CsvLines.Add(TEXT("curve_name, frame_number, value"));
	
	for (int32 FrameIndex = 0; FrameIndex < FrameTimes.Num(); FrameIndex++)
	{
		for (int32 CurveIndex = 0; CurveIndex < CurveNames.Num(); CurveIndex++)
		{
			if (CurveValuesPerFrame[FrameIndex][CurveIndex].IsSet())
			{
				CsvLines.Add(FString::Printf(TEXT("%s, %d, %f"), *CurveNames[CurveIndex], FrameTimes[FrameIndex].RoundToFrame().Value, CurveValuesPerFrame[FrameIndex][CurveIndex].GetValue()));
			}
		}
	}
	
	return FFileHelper::SaveStringArrayToFile(CsvLines, *OutputFile.FilePath);
}

bool URigMapperEditorSubsystem::BakeSparseKeys(const FFramePoses& Poses, const TArray<FString>& CurveNames, TArray<FFrameTime>& FrameTimes, FFrameValues& CurveValuesPerFrame)
{
	if (Poses.IsEmpty())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Failed to bake sparse keys: not enough poses")
		return false;
	}
	if (CurveNames.IsEmpty())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Failed to bake sparse keys: not enough curves")
		return false;
	}
	if (Poses.Num() != FrameTimes.Num())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Number of poses does not match number of frame times (%d vs %d)", Poses.Num(), FrameTimes.Num())
		return false;
	}
	
	// This extra work is needed to make sure frame times and thus resulting curve values are in order
	TArray<FFrameTime> FrameTimesInOrder = FrameTimes;
	FrameTimesInOrder.Sort();
	
	CurveValuesPerFrame.Reset(FrameTimesInOrder.Num());
	for (int32 FrameIndex = 0; FrameIndex < FrameTimes.Num(); FrameIndex += 1)
	{
		CurveValuesPerFrame.AddDefaulted_GetRef().AddZeroed(CurveNames.Num());
	}

	TArray<FString> BakedCurves;
	BakedCurves.Reserve(CurveNames.Num());

	// If all curves are present on frame 0, we won't go further than one loop
	for (int32 FrameIndex = 0; FrameIndex < FrameTimes.Num() && BakedCurves.Num() < CurveNames.Num(); FrameIndex += 1)
	{
		const int32 ActualFrameIndex = FrameTimes.Find(FrameTimesInOrder[FrameIndex]); // Lookup for non ordered frames
		
		for (const TPair<FString, float>& Keyframe : Poses[ActualFrameIndex])
		{
			const FString& CurveName = Keyframe.Key;
			
			if (BakedCurves.Contains(CurveName))
			{
				continue;	
			}
			BakedCurves.Add(CurveName);

			const float CurveValue = Keyframe.Value;
			const int32 CurveIndex = CurveNames.Find(CurveName);

			SparseBakeCurve(CurveName, CurveIndex, CurveValue, CurveValuesPerFrame, FrameTimesInOrder, FrameIndex, Poses, FrameTimes, ActualFrameIndex);
			
			if (BakedCurves.Num() == CurveNames.Num())
			{
				break;
			}
		}
	}

	FrameTimes = FrameTimesInOrder;
	
	if (CurveValuesPerFrame.Num() != FrameTimes.Num())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Number of baked frames does not match number of frame times (%d vs %d)", CurveValuesPerFrame.Num(), FrameTimes.Num())
		return false;
	}
	if (CurveValuesPerFrame[0].Num() != CurveNames.Num())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Number of curves in first frame does not match expected number of curves (%d vs %d)", CurveValuesPerFrame[0].Num(), CurveNames.Num())
		return false;
	}
	if (CurveValuesPerFrame.Last().Num() != CurveNames.Num())
	{
		UE_LOGF(LogRigMapperEditor, Error, "Number of curves in last frame does not match expected number of curves (%d vs %d)", CurveValuesPerFrame.Last().Num(), CurveNames.Num())
		return false;
	}
	return true;
}

void URigMapperEditorSubsystem::SparseBakeCurve(const FString& CurveName, int32 CurveIndex, float CurveValue,
	FFrameValues& CurveValuesPerFrame, const TArray<FFrameTime>& FrameTimesInOrder, int32 FrameIndex,
	const FFramePoses& Poses, const TArray<FFrameTime>& FrameTimes, const int32 ActualFrameIndex)
{
	// We haven't seen this control so far. So keep it const on all previous frames as well as the current one
	for (int32 BakeFrameIndex = 0; BakeFrameIndex <= FrameIndex; BakeFrameIndex += 1)
	{
		CurveValuesPerFrame[BakeFrameIndex][CurveIndex] = CurveValue;
	}
	
	float LastKeyedValue = CurveValue;
	int32 LastKeyedFrameIndex = FrameIndex;
	int32 ActualLastKeyedFrameIndex = ActualFrameIndex; // Lookup for non ordered frames

	// For following frames, add a key a lerp all previously missed keys if need be
	for (int32 BakeFrameIndex = FrameIndex + 1; BakeFrameIndex < FrameTimes.Num(); BakeFrameIndex += 1)
	{
		const int32 ActualBakeFrameIndex = FrameTimes.Find(FrameTimesInOrder[BakeFrameIndex]); // Lookup for non ordered frames

		// If the current frame has a key for the control, set it, and try to lerp all the keys we might have missed since last time we saw the control
		if (Poses[ActualBakeFrameIndex].Contains(CurveName))
		{
			// Key this frame
			CurveValuesPerFrame[BakeFrameIndex][CurveIndex] = Poses[ActualBakeFrameIndex][CurveName];
			LastKeyedValue = CurveValuesPerFrame[BakeFrameIndex][CurveIndex].Get(0);
			
			// If we have not seen this control on the previous frame, lerp all keys with missed
			if (BakeFrameIndex > LastKeyedFrameIndex + 1)
			{
				// Lerp from the last key we found for this control to the current key, adding a lerp key for each frame
				for (int32 LerpFrameIndex = LastKeyedFrameIndex + 1; LerpFrameIndex < BakeFrameIndex; LerpFrameIndex += 1)
				{
					const double LerpAlpha = (FrameTimesInOrder[LerpFrameIndex].AsDecimal() - FrameTimesInOrder[LastKeyedFrameIndex].AsDecimal()) / (FrameTimesInOrder[BakeFrameIndex].AsDecimal() - FrameTimesInOrder[LastKeyedFrameIndex].AsDecimal());
					const double LerpValue = FMath::Lerp(Poses[ActualLastKeyedFrameIndex][CurveName], Poses[ActualBakeFrameIndex][CurveName], LerpAlpha);

					CurveValuesPerFrame[LerpFrameIndex][CurveIndex] = LerpValue;
				}	
			}
			LastKeyedFrameIndex = BakeFrameIndex;
			ActualLastKeyedFrameIndex = ActualBakeFrameIndex; // Lookup for non ordered frames
		}
		else
		{
			// Per default, add a const key to all next frames (in case there isn't any key next).
			// If it happens that there is one later, LastKeyedFrameIndex has not changed, and the above will lerp and override all const keys 
			CurveValuesPerFrame[BakeFrameIndex][CurveIndex] = LastKeyedValue;
		}
	}
}

#undef LOCTEXT_NAMESPACE
