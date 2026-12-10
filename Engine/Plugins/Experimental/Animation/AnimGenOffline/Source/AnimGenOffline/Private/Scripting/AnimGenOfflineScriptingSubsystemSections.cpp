// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineScriptingSubsystem.h"

#include "Algo/StableSort.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineDrawSplineTool.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineAnimDescription.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorChangeReport.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineGeneratorTrackEditor.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineRegistry.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineTrajectoryGenerator.h"
#include "AnimGenOfflineWaypointTrajectoryGenerator.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Channels/MovieSceneChannelEditorData.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Channels/MovieSceneStringChannel.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "CoreGlobals.h"
#include "Curves/KeyHandle.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FrameRate.h"
#include "Misc/Guid.h"
#include "Misc/ITransaction.h"
#include "Misc/PackageName.h"
#include "Misc/PackagePath.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneBinding.h"
#include "MovieScenePossessable.h"
#include "MovieSceneSpawnable.h"
#include "Retargeter/IKRetargeter.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "ScopedTransaction.h"
#include "Scripting/AnimGenOfflineScriptingSectionHelpers.h"
#include "Scripting/AnimGenOfflineScriptingUtils.h"
#include "Sections/MovieScene3DConstraintSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Templates/UnrealTemplate.h"
#include "Tracks/MovieScene3DAttachTrack.h"
#include "Tracks/MovieScene3DConstraintTrack.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineScriptingSubsystem"

namespace UE::AnimGenOffline::Scripting::SectionHelpers
{
	// A path readback adds a sample at the section end when the last model frame lies further than this before it, in seconds.
	constexpr double PathEndSampleMinSeconds = 1.0e-4;

	// A character slower than this in cm/s stands, and one faster moves along its path, for the quality warnings of a path.
	constexpr double PathStandingSpeed = 1.0;
	constexpr double PathMovingSpeed = 5.0;

	// A turn on the spot beyond this many degrees gets a quality warning. Full turns were measured to end up to 35 degrees off.
	constexpr double PathTurnOnSpotWarningDegrees = 270.0;

	// A moving stretch turning the facing by more than the warning angle at this rate or faster, in degrees per second, gets a warning.
	// Facing lead was measured at 40 to 57 degrees per second: 7 degrees after 90, up to 88 after 360.
	constexpr double PathCurveMinYawRate = 25.0;
	constexpr double PathCurveWarningDegrees = 120.0;

	// A moving stretch of at least this many seconds whose facing is further than this many degrees from its travel gets a warning,
	// since the pose generator then walks sideways or backward.
	constexpr double PathFacingOffTravelDegrees = 45.0;
	constexpr double PathFacingOffTravelMinSeconds = 0.5;

	// Facing further than this many degrees from the travel direction reads as walking backward rather than to one side.
	constexpr double PathFacingBackwardDegrees = 135.0;

	FString JoinNames(TConstArrayView<FName> Names)
	{
		TStringBuilder<1024> Builder;
		const int32 NumListed = FMath::Min(Names.Num(), MaxNumListedNames);
		for (int32 NameIndex = 0; NameIndex < NumListed; ++NameIndex)
		{
			if (NameIndex > 0)
			{
				Builder << TEXT(", ");
			}
			Builder << Names[NameIndex];
		}
		if (Names.Num() > NumListed)
		{
			Builder << TEXT(", ... (") << Names.Num() << TEXT(" in total)");
		}
		return FString(Builder);
	}

	double GetYawDegrees(const FVector& Direction)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, Direction.X));
	}

	bool IsUsableLocation(const FVector& Location)
	{
		return !Location.ContainsNaN() && Location.GetAbsMax() <= MaxWorldCoordinate;
	}

	bool IsUsableTransform(const FTransform& Transform)
	{
		return !Transform.ContainsNaN() && IsUsableLocation(Transform.GetLocation());
	}

	bool OpenSection(const UAnimGenOfflineGeneratorSection* Section, bool bForEdit, FSectionContext& OutContext, FString& OutError,
		bool bRequireClosedRange)
	{
		OutContext.Sequencer = OpenSequencerForSection(Section, OutError);
		if (!OutContext.Sequencer.IsValid() || !Section)
		{
			return false;
		}
		if (bRequireClosedRange && (!Section->HasStartFrame() || !Section->HasEndFrame()))
		{
			OutError = TEXT("the section has no closed range. Give it a start and an end frame with SetSectionRange first");
			return false;
		}
		OutContext.MovieScene = FindMovieScene(Section);
		if (!OutContext.MovieScene)
		{
			OutError = TEXT("the section is not inside a movie scene");
			return false;
		}
		if (bForEdit && (OutContext.MovieScene->IsReadOnly() || !OutContext.Sequencer->IsAllowedToChange()))
		{
			OutError = TEXT("the level sequence of the section is read only");
			return false;
		}
		return true;
	}

	FString MakeNoGeneratorError()
	{
		return TEXT("the section has no pose generator. Call SetPoseGenerator with a class from ListPoseGeneratorClasses first");
	}

	bool FScriptingTransaction::RollBack()
	{
		UTransactor* Transactor = GEditor ? GEditor->Trans.Get() : nullptr;
		if (bJoinedTransaction || !Transaction.IsSet() || !Transactor || !GUndo)
		{
			return false;
		}
		const FGuid TransactionId = GUndo->GetContext().TransactionId;
		Transaction.Reset();

		// Something else can still hold the transaction open, and then nothing can be undone now. The edits stay as one undo step.
		if (!GEditor || GEditor->IsTransactionActive())
		{
			return false;
		}

		// A transaction that recorded nothing leaves no record. The newest record is then an earlier edit, which must stay.
		if (Transactor->GetUndoCount() != 0 || Transactor->GetUndoContext(false).TransactionId != TransactionId)
		{
			return true;
		}
		if (!Transactor->CanUndo())
		{
			return false;
		}

		// The undo must not count as an edit of the section, which would outdate an animation the call never changed.
		const FScopedAutoGenerateSuppression AutoGenerateSuppression;
		return GEditor->UndoTransaction(false);
	}

	FString MakeRolledBackError(FScriptingTransaction& Transaction, const FString& Error, ISequencer* Sequencer)
	{
		FString Reason = Error.TrimStartAndEnd();
		Reason.RemoveFromEnd(TEXT("."));
		const bool bRolledBack = Transaction.RollBack();

		// Sequencer attaches a character outside of the undo buffer, so the undo of a call that made a spline actor removes
		// that actor and leaves the character attached to it. The character is freed here, with the transform it had before.
		if (bRolledBack && Sequencer)
		{
			FAnimGenOfflineEditorHelpers::ReleaseStaleCharacterAttachments(*Sequencer);
		}
		return FString::Printf(TEXT("%s. %s"), *Reason, bRolledBack
			? TEXT("The call was undone, so nothing changed")
			: TEXT("What the call changed before it failed could not be undone here and stays in the undo history, inside the transaction that is open. Undo that transaction to take it back"));
	}

	void NotifySectionEdited(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, bool bStructureChanged)
	{
		Section.SetNeedsRegenerate(true);
		Section.MarkAsChanged();
		Sequencer.NotifyMovieSceneDataChanged(bStructureChanged
			? EMovieSceneDataChangeType::MovieSceneStructureItemsChanged
			: EMovieSceneDataChangeType::TrackValueChanged);
	}

	bool BuildTargetGrid(const UAnimGenOfflineGeneratorSection& Section, const UMovieScene& MovieScene, const UAnimGenOfflinePoseGenerator& Generator,
		FTargetGrid& OutGrid, FString& OutError)
	{
		const TRange<FFrameNumber> SectionRange = Section.GetRange();
		if (SectionRange.IsDegenerate() || SectionRange.IsEmpty() || !SectionRange.HasLowerBound() || !SectionRange.HasUpperBound())
		{
			OutError = TEXT("the section has no closed range. Give it a start and an end frame first");
			return false;
		}
		OutGrid.TickResolution = MovieScene.GetTickResolution();
		OutGrid.ModelFrameRate = Generator.GetModelFrameRate();
		FAnimGenOfflineHelpers::GenerateFrameNumbers(SectionRange, OutGrid.ModelFrameRate, OutGrid.TickResolution, OutGrid.FrameNumbers);
		if (OutGrid.FrameNumbers.IsEmpty())
		{
			OutError = TEXT("the section is too short to hold a frame of the generator");
			return false;
		}
		return true;
	}

	void BuildTargetGridForRange(const UMovieScene& MovieScene, const UAnimGenOfflinePoseGenerator& Generator, const TRange<FFrameNumber>& Range,
		FTargetGrid& OutGrid)
	{
		OutGrid.TickResolution = MovieScene.GetTickResolution();
		OutGrid.ModelFrameRate = Generator.GetModelFrameRate();
		OutGrid.FrameNumbers.Reset();
		if (!Range.IsDegenerate() && !Range.IsEmpty() && Range.HasLowerBound() && Range.HasUpperBound())
		{
			FAnimGenOfflineHelpers::GenerateFrameNumbers(Range, OutGrid.ModelFrameRate, OutGrid.TickResolution, OutGrid.FrameNumbers);
		}
	}

	// Whether a key lands on a frame of the grid once it moved by TickOffset. A move that leaves the tick range lands nowhere.
	bool IsMovedKeyOnGrid(const FTargetGrid& Grid, FFrameNumber KeyTime, FFrameNumber TickOffset)
	{
		const int64 MovedTick = static_cast<int64>(KeyTime.Value) + static_cast<int64>(TickOffset.Value);
		return MovedTick >= MIN_int32 && MovedTick <= MAX_int32 && Grid.FindFrameIndex(FFrameNumber(static_cast<int32>(MovedTick))) != INDEX_NONE;
	}

	void FindTargetKeysOutsideGrid(UAnimGenOfflinePoseGenerator& Generator, const UMovieScene& MovieScene, const FTargetGrid& Grid,
		FFrameNumber TickOffset, TArray<int32>& OutPoseFrames, TArray<int32>& OutTransformFrames)
	{
		OutPoseFrames.Reset();
		OutTransformFrames.Reset();
		TArray<FMovieSceneAudioTriggerChannel*> PoseChannels;
		GatherPoseTargetChannels(Generator, PoseChannels);
		for (const FMovieSceneAudioTriggerChannel* PoseChannel : PoseChannels)
		{
			if (!PoseChannel)
			{
				continue;
			}
			for (const FFrameNumber& KeyTime : PoseChannel->GetTimes())
			{
				if (!IsMovedKeyOnGrid(Grid, KeyTime, TickOffset))
				{
					OutPoseFrames.AddUnique(TickToDisplayFrame(&MovieScene, KeyTime));
				}
			}
		}
		if (const FMovieSceneAudioTriggerChannel* TransformChannel = Generator.GetTargetTransformChannel())
		{
			for (const FFrameNumber& KeyTime : TransformChannel->GetTimes())
			{
				if (!IsMovedKeyOnGrid(Grid, KeyTime, TickOffset))
				{
					OutTransformFrames.AddUnique(TickToDisplayFrame(&MovieScene, KeyTime));
				}
			}
		}
		OutPoseFrames.Sort();
		OutTransformFrames.Sort();
	}

	int32 RemoveTargetKeysOutsideGrid(UAnimGenOfflinePoseGenerator& Generator, const UMovieScene& MovieScene, const FTargetGrid& Grid,
		TArray<int32>& OutPoseFrames, TArray<int32>& OutTransformFrames)
	{
		FindTargetKeysOutsideGrid(Generator, MovieScene, Grid, FFrameNumber(0), OutPoseFrames, OutTransformFrames);
		if (OutPoseFrames.IsEmpty() && OutTransformFrames.IsEmpty())
		{
			return 0;
		}
		TArray<FMovieSceneAudioTriggerChannel*> TargetChannels;
		GatherPoseTargetChannels(Generator, TargetChannels);
		if (FMovieSceneAudioTriggerChannel* TransformChannel = Generator.GetTargetTransformChannel())
		{
			TargetChannels.Add(TransformChannel);
		}
		int32 NumRemovedKeys = 0;
		TArray<FFrameNumber> KeyTimes;
		TArray<FKeyHandle> KeyHandles;
		TArray<FKeyHandle> HandlesToDelete;
		for (FMovieSceneAudioTriggerChannel* TargetChannel : TargetChannels)
		{
			if (!TargetChannel)
			{
				continue;
			}
			KeyTimes.Reset();
			KeyHandles.Reset();
			HandlesToDelete.Reset();
			TargetChannel->GetKeys(TRange<FFrameNumber>::All(), &KeyTimes, &KeyHandles);
			for (int32 KeyIndex = 0; KeyIndex < KeyTimes.Num() && KeyIndex < KeyHandles.Num(); ++KeyIndex)
			{
				if (Grid.FindFrameIndex(KeyTimes[KeyIndex]) == INDEX_NONE)
				{
					HandlesToDelete.Add(KeyHandles[KeyIndex]);
				}
			}
			if (!HandlesToDelete.IsEmpty())
			{
				TargetChannel->DeleteKeys(HandlesToDelete);
				NumRemovedKeys += HandlesToDelete.Num();
			}
		}
		return NumRemovedKeys;
	}

	void GatherPoseTargetChannels(UAnimGenOfflinePoseGenerator& Generator, TArray<FMovieSceneAudioTriggerChannel*>& OutChannels)
	{
		OutChannels.Reset();
		if (!Generator.GetSupportsTargetPoses())
		{
			return;
		}
		if (FMovieSceneAudioTriggerChannel* PoseChannel = Generator.GetTargetPoseChannel())
		{
			OutChannels.Add(PoseChannel);
		}
		if (Generator.GetSupportsEndEffectorTargets())
		{
			for (const EAnimGenOfflineEffector Effector : GetEffectorValues())
			{
				if (FMovieSceneAudioTriggerChannel* EffectorChannel = Generator.GetEffectorTargetChannel(Effector))
				{
					OutChannels.Add(EffectorChannel);
				}
			}
		}
	}

	const TCHAR* GetMovementSourceName(const UAnimGenOfflinePoseGenerator* Generator)
	{
		if (!Generator || !Generator->GetSupportsMovementSource())
		{
			return TEXT("None");
		}
		return Generator->GetMovementSource() == EAnimGenOfflineMovementSource::GeneratedAnimation ? TEXT("GeneratedAnimation") : TEXT("Sequencer");
	}

	TSharedRef<FJsonObject> MakeExportJson(const UAnimGenOfflineGeneratorSection& Section)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		const FSoftObjectPath& OutputAsset = Section.GetExportOutputAssetPath();
		Json->SetBoolField(TEXT("include_in_batch_export"), Section.GetIncludeInBatchExport());
		Json->SetBoolField(TEXT("start_at_origin"), Section.GetExportStartAtOrigin());
		Json->SetStringField(TEXT("output_asset"), OutputAsset.IsNull() ? FString() : OutputAsset.ToString());
		Json->SetStringField(TEXT("output_asset_path"), OutputAsset.GetLongPackageName());
		Json->SetStringField(TEXT("output_asset_name"), OutputAsset.GetAssetName());
		Json->SetBoolField(TEXT("can_export"), Section.CheckIfCanExportAnimSequence());
		return Json;
	}

	// The retargeter settings of a section and whether its character needs retargeting at all.
	TSharedRef<FJsonObject> MakeRetargetersJson(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		const FSoftObjectPath ForwardRetargeter = Section.GetRetargeter().ToSoftObjectPath();
		const FSoftObjectPath ReverseRetargeter = Section.GetReverseRetargeter().ToSoftObjectPath();
		Json->SetStringField(TEXT("forward"), ForwardRetargeter.IsNull() ? FString() : ForwardRetargeter.ToString());
		Json->SetStringField(TEXT("reverse"), ReverseRetargeter.IsNull() ? FString() : ReverseRetargeter.ToString());
		Json->SetBoolField(TEXT("forward_is_automatic"), ForwardRetargeter.IsNull());
		Json->SetBoolField(TEXT("reverse_is_automatic"), ReverseRetargeter.IsNull());

		// Null without an error means the character plays the generated animation directly.
		FText RetargetError;
		const UIKRetargeter* ResolvedRetargeter = Section.GetPoseGenerator() ? ResolveForwardRetargeter(Section, Sequencer, RetargetError) : nullptr;
		Json->SetBoolField(TEXT("needs_retargeting"), ResolvedRetargeter != nullptr || !RetargetError.IsEmpty());
		Json->SetStringField(TEXT("error"), RetargetError.ToString());
		return Json;
	}

	FString GetClassDisplayName(const UClass& Class)
	{
		const FString DisplayName = Class.GetMetaData(TEXT("DisplayName"));
		return DisplayName.IsEmpty() ? Class.GetName() : DisplayName;
	}

	// {"class", "class_path", "display_name", "properties"} of a generator object, plus "info" when asked for. Class and class_path hold the same path.
	TSharedRef<FJsonObject> MakeGeneratorObjectJson(const UObject& GeneratorObject, bool bIncludeInfo)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("class"), GeneratorObject.GetClass()->GetPathName());
		Json->SetStringField(TEXT("class_path"), GeneratorObject.GetClass()->GetPathName());
		Json->SetStringField(TEXT("display_name"), GetClassDisplayName(*GeneratorObject.GetClass()));
		Json->SetObjectField(TEXT("properties"), ExportPropertiesToJson(&GeneratorObject));
		if (bIncludeInfo)
		{
			Json->SetObjectField(TEXT("info"), DescribePropertiesToJson(&GeneratorObject));
		}
		return Json;
	}

	void GatherTrajectoryGeneratorClasses(TArray<UClass*>& OutClasses)
	{
		OutClasses.Reset();
		GetDerivedClasses(UAnimGenOfflineTrajectoryGenerator::StaticClass(), OutClasses, true);
		OutClasses.RemoveAll([](const UClass* Class)
			{
				return !Class || Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Hidden | CLASS_Deprecated | CLASS_NewerVersionExists);
			});
		OutClasses.Sort([](const UClass& First, const UClass& Second)
			{
				return First.GetName() < Second.GetName();
			});
	}

	FString JoinClassPaths(TConstArrayView<UClass*> Classes)
	{
		return FString::JoinBy(Classes, TEXT(", "), [](const UClass* Class)
			{
				return Class ? Class->GetPathName() : FString();
			});
	}

	bool ValidateTrajectoryGeneratorClass(const UClass* Class, FString& OutError)
	{
		if (Class && (!Class->IsChildOf(UAnimGenOfflineTrajectoryGenerator::StaticClass())
			|| Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)))
		{
			TArray<UClass*> Classes;
			GatherTrajectoryGeneratorClasses(Classes);
			OutError = FString::Printf(TEXT("%s is not a trajectory generator class that can be instanced. Available classes: %s"),
				*Class->GetPathName(), *JoinClassPaths(Classes));
			return false;
		}
		return true;
	}

	// Parses the JSON a script passed for generator properties and checks it against the generator object without changing it.
	// Returns null with OutError set when it cannot be imported. OutClampedValues gets the numbers an import clamps.
	TSharedPtr<FJsonObject> ParseGeneratorProperties(const UObject& GeneratorObject, const FString& PropertiesJson, FString& OutError,
		TArray<FClampedPropertyValue>* OutClampedValues = nullptr)
	{
		const TSharedPtr<FJsonObject> Values = ParseJsonObject(PropertiesJson, OutError);
		if (!Values.IsValid())
		{
			OutError = FString::Printf(TEXT("PropertiesJson is not a JSON object of {\"PropertyName\": value}. %s"), *OutError);
			return nullptr;
		}
		return ValidatePropertiesJson(&GeneratorObject, *Values, OutError, CPF_Edit, nullptr, OutClampedValues) ? Values : nullptr;
	}

	// Imports checked properties onto a generator object. Joins the transaction of the caller.
	bool ImportGeneratorProperties(UObject& GeneratorObject, const FJsonObject& Values, TArray<FName>& OutChanged, FString& OutError)
	{
		return ImportPropertiesFromJson(&GeneratorObject, Values, FText::GetEmpty(), OutError, CPF_Edit, &OutChanged);
	}

	// The declared names of the properties that Values names after it was checked, and the value each one has on the generator object now.
	void GetNamedPropertyValues(const UObject& GeneratorObject, const FJsonObject& Values, TArray<FName>& OutNames, FJsonObject& OutCurrentValues)
	{
		OutNames.Reset(Values.Values.Num());
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Values.Values)
		{
			const FProperty* Property = GeneratorObject.GetClass()->FindPropertyByName(FName(*Pair.Key, FNAME_Find));
			if (!Property)
			{
				continue;
			}
			OutNames.AddUnique(Property->GetFName());
			OutCurrentValues.SetField(Property->GetName(), ExportPropertyToJson(Property, &GeneratorObject));
		}
	}

	// Switches a generator that can choose its movement source. Joins the transaction of the caller.
	bool ApplyMovementSource(UAnimGenOfflinePoseGenerator& Generator, EAnimGenOfflineMovementSource MovementSource, FString& OutError)
	{
		if (Generator.GetMovementSource() == MovementSource)
		{
			return true;
		}
		const UEnum* MovementSourceEnum = StaticEnum<EAnimGenOfflineMovementSource>();
		FJsonObject Values;
		Values.SetStringField(UAnimGenOfflinePoseGenerator::GetMovementSourcePropertyName().ToString(),
			MovementSourceEnum->GetNameStringByValue(static_cast<int64>(MovementSource)));
		return ImportPropertiesFromJson(&Generator, Values, FText::GetEmpty(), OutError);
	}

	// Whether the next generation follows the Sequencer transform of the character. A generator without a movement source choice
	// follows it, unless it drives the character with the movement it generates.
	bool FollowsSequencerMovement(const UAnimGenOfflinePoseGenerator& Generator)
	{
		if (Generator.GetSupportsMovementSource())
		{
			return Generator.GetMovementSource() == EAnimGenOfflineMovementSource::Sequencer;
		}
		return !Generator.GetSupportsTrajectoryDrivenActor();
	}

	// Quality warnings from the geometry of a path: a turn on the spot near a full turn, and a long tight curve of the facing while moving.
	// The steps run over the NumFrames model frames, whose display frames FrameNumbers gives.
	TArray<TSharedPtr<FJsonValue>> MakePathQualityWarningsJson(const UMovieScene& MovieScene, TConstArrayView<FFrameNumber> FrameNumbers,
		TConstArrayView<double> Distances, TConstArrayView<double> FacingYaws, int32 NumFrames, double FramesPerSecond)
	{
		TArray<TSharedPtr<FJsonValue>> WarningValues;
		const int32 NumModelFrames = FMath::Min3(NumFrames, Distances.Num(), FacingYaws.Num());
		if (NumModelFrames < 2 || !(FramesPerSecond > 0.0))
		{
			return WarningValues;
		}
		const auto GetDisplayFrame = [&MovieScene, &FrameNumbers](int32 FrameIndex)
		{
			return FrameNumbers.IsValidIndex(FrameIndex) ? TickToDisplayFrame(&MovieScene, FrameNumbers[FrameIndex]) : 0;
		};
		const auto AddWarning = [&WarningValues, &GetDisplayFrame](const TCHAR* Code, int32 FirstIndex, int32 LastIndex, double Degrees, double Radius)
		{
			const int32 FirstFrame = GetDisplayFrame(FirstIndex);
			const int32 LastFrame = GetDisplayFrame(LastIndex);
			const bool bIsCurve = Radius > 0.0;
			const TSharedRef<FJsonObject> WarningJson = MakeShared<FJsonObject>();
			WarningJson->SetStringField(TEXT("code"), Code);
			WarningJson->SetStringField(TEXT("message"), bIsCurve
				? FString::Printf(TEXT("The facing turns by %.0f degrees between frames %d and %d while moving, on a curve of about %.0f cm radius. The generated facing was measured within about 7 degrees of the path on a 9 second lap of 200 cm radius, and up to 130 degrees ahead of it where one stretch of motion ran longer than the segment limit of the pose generator. Check the result with GetPathErrors, or keep the curve within one segment of the pose generator, use a lower speed or a shorter arc."),
					Degrees, FirstFrame, LastFrame, Radius)
				: FString::Printf(TEXT("The path turns on the spot by %.0f degrees between frames %d and %d. Turns on the spot near a full turn were measured to end up to 35 degrees off in the generated motion. Check the result with GetPathErrors, or turn by 180 degrees or less."),
					Degrees, FirstFrame, LastFrame));
			WarningJson->SetBoolField(TEXT("blocks_generation"), false);
			WarningJson->SetNumberField(TEXT("start_frame"), FirstFrame);
			WarningJson->SetNumberField(TEXT("end_frame"), LastFrame);
			WarningJson->SetNumberField(TEXT("degrees"), Degrees);
			if (bIsCurve)
			{
				WarningJson->SetNumberField(TEXT("radius"), Radius);
			}
			else
			{
				WarningJson->SetField(TEXT("radius"), MakeShared<FJsonValueNull>());
			}
			WarningValues.Add(MakeShared<FJsonValueObject>(WarningJson));
		};

		// One pass over the steps tracks the current turn on the spot and the current curve. The step after the last frame closes both.
		double TurnDegrees = 0.0;
		int32 TurnStartIndex = INDEX_NONE;
		double CurveDegrees = 0.0;
		double CurveDistance = 0.0;
		int32 CurveStartIndex = INDEX_NONE;
		for (int32 FrameIndex = 1; FrameIndex <= NumModelFrames; ++FrameIndex)
		{
			const bool bHasStep = FrameIndex < NumModelFrames;
			const double StepDistance = bHasStep ? Distances[FrameIndex] - Distances[FrameIndex - 1] : 0.0;
			const double StepYaw = bHasStep ? FMath::FindDeltaAngleDegrees(FacingYaws[FrameIndex - 1], FacingYaws[FrameIndex]) : 0.0;
			const double StepSpeed = StepDistance * FramesPerSecond;
			const bool bStanding = bHasStep && StepSpeed < PathStandingSpeed;
			const bool bTurnsAlongPath = bHasStep && StepSpeed >= PathMovingSpeed && FMath::Abs(StepYaw) * FramesPerSecond >= PathCurveMinYawRate;
			const bool bContinuesCurve = bTurnsAlongPath && (CurveStartIndex == INDEX_NONE || FMath::Sign(StepYaw) == FMath::Sign(CurveDegrees));

			if (bStanding)
			{
				TurnStartIndex = TurnStartIndex == INDEX_NONE ? FrameIndex - 1 : TurnStartIndex;
				TurnDegrees += StepYaw;
			}
			else if (TurnStartIndex != INDEX_NONE)
			{
				if (FMath::Abs(TurnDegrees) > PathTurnOnSpotWarningDegrees)
				{
					AddWarning(TEXT("AnimGenOffline.PathTurnOnSpotQuality"), TurnStartIndex, FrameIndex - 1, TurnDegrees, 0.0);
				}
				TurnStartIndex = INDEX_NONE;
				TurnDegrees = 0.0;
			}

			if (!bContinuesCurve && CurveStartIndex != INDEX_NONE)
			{
				const double CurveRadians = FMath::DegreesToRadians(FMath::Abs(CurveDegrees));
				if (FMath::Abs(CurveDegrees) > PathCurveWarningDegrees && CurveRadians > 0.0)
				{
					AddWarning(TEXT("AnimGenOffline.PathCurveQuality"), CurveStartIndex, FrameIndex - 1, CurveDegrees, FMath::Max(CurveDistance / CurveRadians, 1.0));
				}
				CurveStartIndex = INDEX_NONE;
				CurveDegrees = 0.0;
				CurveDistance = 0.0;
			}

			// A step that turns the other way ends the curve before it and starts the next one.
			if (bTurnsAlongPath)
			{
				CurveStartIndex = CurveStartIndex == INDEX_NONE ? FrameIndex - 1 : CurveStartIndex;
				CurveDegrees += StepYaw;
				CurveDistance += StepDistance;
			}
		}
		return WarningValues;
	}

	// Adds a warning for every moving stretch where the character faces away from its travel, such as a path that travels along Y
	// while the character faces X. The first NumFrames entries of Transforms and FacingYaws are the model frames.
	void AddPathFacingWarningsJson(const UMovieScene& MovieScene, TConstArrayView<FFrameNumber> FrameNumbers, TConstArrayView<FTransform> Transforms,
		TConstArrayView<double> FacingYaws, int32 NumFrames, double FramesPerSecond, TArray<TSharedPtr<FJsonValue>>& InOutWarningValues)
	{
		const int32 NumModelFrames = FMath::Min3(NumFrames, Transforms.Num(), FacingYaws.Num());
		if (NumModelFrames < 2 || !(FramesPerSecond > 0.0))
		{
			return;
		}
		const int32 MinNumSteps = FMath::Max(FMath::CeilToInt32(PathFacingOffTravelMinSeconds * FramesPerSecond), 1);
		int32 StretchStartIndex = INDEX_NONE;
		int32 NumStretchSteps = 0;

		// The angles of a backward walk flip between plus and minus 180, so they are averaged as directions.
		double SumSine = 0.0;
		double SumCosine = 0.0;
		for (int32 FrameIndex = 1; FrameIndex <= NumModelFrames; ++FrameIndex)
		{
			// The step after the last frame closes a stretch that is still open.
			bool bFacesAway = false;
			double SignedDegrees = 0.0;
			if (FrameIndex < NumModelFrames)
			{
				const FVector Step = Transforms[FrameIndex].GetLocation() - Transforms[FrameIndex - 1].GetLocation();
				if (Step.Size2D() * FramesPerSecond >= PathMovingSpeed)
				{
					SignedDegrees = FMath::FindDeltaAngleDegrees(GetYawDegrees(Step), FacingYaws[FrameIndex]);
					bFacesAway = FMath::Abs(SignedDegrees) > PathFacingOffTravelDegrees;
				}
			}
			if (bFacesAway)
			{
				StretchStartIndex = StretchStartIndex == INDEX_NONE ? FrameIndex - 1 : StretchStartIndex;
				++NumStretchSteps;
				SumSine += FMath::Sin(FMath::DegreesToRadians(SignedDegrees));
				SumCosine += FMath::Cos(FMath::DegreesToRadians(SignedDegrees));
				continue;
			}
			if (StretchStartIndex != INDEX_NONE && NumStretchSteps >= MinNumSteps)
			{
				const int32 FirstFrame = FrameNumbers.IsValidIndex(StretchStartIndex) ? TickToDisplayFrame(&MovieScene, FrameNumbers[StretchStartIndex]) : 0;
				const int32 LastFrame = FrameNumbers.IsValidIndex(FrameIndex - 1) ? TickToDisplayFrame(&MovieScene, FrameNumbers[FrameIndex - 1]) : 0;
				const double MeanDegrees = FMath::RadiansToDegrees(FMath::Atan2(SumSine, SumCosine));

				// Facing to the right of the travel moves the character toward its own left, and the other way round.
				const bool bBackward = FMath::Abs(MeanDegrees) > PathFacingBackwardDegrees;
				const TCHAR* TravelDirection = bBackward ? TEXT("backward") : (MeanDegrees > 0.0 ? TEXT("left") : TEXT("right"));
				const FString FacingText = bBackward ? FString::Printf(TEXT("%.0f degrees away from"), FMath::Abs(MeanDegrees))
					: FString::Printf(TEXT("%.0f degrees to the %s of"), FMath::Abs(MeanDegrees), MeanDegrees > 0.0 ? TEXT("right") : TEXT("left"));
				const TSharedRef<FJsonObject> WarningJson = MakeShared<FJsonObject>();
				WarningJson->SetStringField(TEXT("code"), TEXT("AnimGenOffline.PathFacingOffTravel"));
				WarningJson->SetStringField(TEXT("message"), FString::Printf(
					TEXT("Between frames %d and %d the character faces %s the direction it travels, so it moves %s as seen from the character. That is right for a strafe or a backward walk. For a forward walk let the path face its travel: Facing AlongPath with FacingAngle 0 on a trajectory generator, or bFaceAlongPath with FacingYawOffset 0 on SetCharacterPath."),
					FirstFrame, LastFrame, *FacingText, TravelDirection));
				WarningJson->SetBoolField(TEXT("blocks_generation"), false);
				WarningJson->SetNumberField(TEXT("start_frame"), FirstFrame);
				WarningJson->SetNumberField(TEXT("end_frame"), LastFrame);
				WarningJson->SetNumberField(TEXT("degrees"), MeanDegrees);
				WarningJson->SetStringField(TEXT("travel_direction"), TravelDirection);
				InOutWarningValues.Add(MakeShared<FJsonValueObject>(WarningJson));
			}
			StretchStartIndex = INDEX_NONE;
			NumStretchSteps = 0;
			SumSine = 0.0;
			SumCosine = 0.0;
		}
	}

	// Samples the character path over the section and describes it. Returns null with OutError set when sampling fails.
	TSharedPtr<FJsonObject> MakeCharacterPathJson(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, const UMovieScene& MovieScene,
		int32 SampleEveryFrames, FString& OutError)
	{
		const UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		const FFrameRate FrameRate = Generator ? Generator->GetModelFrameRate() : FFrameRate(30, 1);
		const FVector FacingAxis = Generator ? Generator->GetModelFacingAxis() : FVector::YAxisVector;

		TArray<FTransform> Transforms;
		{
			FScopedLogCapture LogCapture;
			if (!FAnimGenOfflineEditorHelpers::SampleTrajectory(Sequencer, Section, Transforms, FrameRate) || Transforms.IsEmpty())
			{
				OutError = FString::Printf(TEXT("the character transform could not be sampled over the section. %s Check that the character is bound and spawned in Sequencer"),
					*LogCapture.GetSummary());
				return nullptr;
			}
		}
		TArray<FFrameNumber> FrameNumbers;
		FAnimGenOfflineHelpers::GenerateFrameNumbers(Section.GetRange(), FrameRate, MovieScene.GetTickResolution(), FrameNumbers);
		const int32 NumFrames = Transforms.Num();
		const double FramesPerSecond = FrameRate.AsDecimal();
		const double SectionSeconds = FAnimGenOfflineHelpers::GetSectionDurationSeconds(&MovieScene, Section);

		// The model frames stop up to one frame before the section ends, so one more sample just inside the end covers the rest of the path.
		const double LastFrameSeconds = static_cast<double>(NumFrames - 1) / FramesPerSecond;
		double EndSampleSeconds = LastFrameSeconds;
		if (SectionSeconds - LastFrameSeconds > PathEndSampleMinSeconds && Section.HasStartFrame() && Section.HasEndFrame())
		{
			TArray<FFrameNumber> EndTicks;
			EndTicks.Add(Section.GetExclusiveEndFrame() - 1);
			TArray<FTransform> EndTransforms;
			FText EndError;
			FScopedLogCapture LogCapture;
			if (FAnimGenOfflineEditorHelpers::SampleCharacterTransforms(Section, Sequencer, FrameRate, EndTicks, EndTransforms, EndError) && EndTransforms.Num() == 1)
			{
				Transforms.Add(EndTransforms[0]);
				EndSampleSeconds = MovieScene.GetTickResolution().AsSeconds(FFrameTime(EndTicks[0] - Section.GetInclusiveStartFrame()));
			}
		}
		const int32 NumSamples = Transforms.Num();
		const bool bHasEndSample = NumSamples > NumFrames;

		TArray<double> Distances;
		TArray<double> FacingYaws;
		Distances.SetNumZeroed(NumSamples);
		FacingYaws.SetNumZeroed(NumSamples);
		double NetHeadingChange = 0.0;
		double PeakSpeed = 0.0;
		for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
		{
			FacingYaws[SampleIndex] = GetYawDegrees(Transforms[SampleIndex].GetRotation().RotateVector(FacingAxis));
			if (SampleIndex == 0)
			{
				continue;
			}
			const double StepDistance = FVector::Dist(Transforms[SampleIndex - 1].GetLocation(), Transforms[SampleIndex].GetLocation());
			Distances[SampleIndex] = Distances[SampleIndex - 1] + StepDistance;
			NetHeadingChange += FMath::FindDeltaAngleDegrees(FacingYaws[SampleIndex - 1], FacingYaws[SampleIndex]);
			const double StepSeconds = SampleIndex < NumFrames ? 1.0 / FramesPerSecond : EndSampleSeconds - LastFrameSeconds;
			if (StepSeconds > PathEndSampleMinSeconds)
			{
				PeakSpeed = FMath::Max(PeakSpeed, StepDistance / StepSeconds);
			}
		}

		const auto MakeJsonPathPoint = [&Transforms, &FacingYaws](int32 SampleIndex)
		{
			const TSharedRef<FJsonObject> PointJson = MakeJsonTransform(Transforms[SampleIndex]);
			PointJson->SetNumberField(TEXT("facing_yaw"), FacingYaws[SampleIndex]);
			return PointJson;
		};

		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		const double PathLength = Distances.Last();
		const double TravelSeconds = bHasEndSample ? EndSampleSeconds : LastFrameSeconds;
		int32 StartFrame = 0;
		int32 EndFrame = 0;
		FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(&MovieScene, Section, StartFrame, EndFrame);
		Json->SetStringField(TEXT("section"), Section.GetPathName());
		Json->SetStringField(TEXT("movement_source"), GetMovementSourceName(Generator));
		Json->SetBoolField(TEXT("is_path_used"), !Generator || FollowsSequencerMovement(*Generator));
		Json->SetBoolField(TEXT("has_spline"),
			FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DAttachTrack>(&MovieScene, Section.GetBindingGuid()) != nullptr);
		SetJsonFrameRange(*Json, StartFrame, EndFrame - 1, EndFrame, true);
		Json->SetNumberField(TEXT("duration_seconds"), SectionSeconds);

		// The range above counts display frames. The path is sampled once per model frame, which the next four fields count and rate.
		Json->SetNumberField(TEXT("num_frames"), NumFrames);
		Json->SetNumberField(TEXT("num_model_frames"), NumFrames);
		Json->SetNumberField(TEXT("frame_rate"), FramesPerSecond);
		Json->SetStringField(TEXT("frame_rate_is"), TEXT("model"));
		Json->SetNumberField(TEXT("model_frame_rate"), FramesPerSecond);
		Json->SetNumberField(TEXT("display_rate"), MovieScene.GetDisplayRate().AsDecimal());

		// Length, end and heading run to the end of the section, past the last model frame. The peak is the fastest single step.
		Json->SetNumberField(TEXT("path_length"), PathLength);
		Json->SetNumberField(TEXT("travel_seconds"), TravelSeconds);
		Json->SetNumberField(TEXT("net_distance"), FVector::Dist(Transforms[0].GetLocation(), Transforms.Last().GetLocation()));
		Json->SetNumberField(TEXT("average_speed"), TravelSeconds > 0.0 ? PathLength / TravelSeconds : 0.0);
		Json->SetNumberField(TEXT("peak_speed"), PeakSpeed);
		Json->SetStringField(TEXT("peak_speed_is"), TEXT("per_frame"));
		Json->SetObjectField(TEXT("start"), MakeJsonPathPoint(0));
		Json->SetObjectField(TEXT("end"), MakeJsonPathPoint(NumSamples - 1));

		// The signed sum of the facing turns from sample to sample, positive to the right. Two quarter turns read 180 and a full spin 360.
		Json->SetNumberField(TEXT("net_heading_change"), NetHeadingChange);
		TArray<TSharedPtr<FJsonValue>> PathWarnings = MakePathQualityWarningsJson(MovieScene, FrameNumbers, Distances, FacingYaws, NumFrames, FramesPerSecond);
		AddPathFacingWarningsJson(MovieScene, FrameNumbers, Transforms, FacingYaws, NumFrames, FramesPerSecond, PathWarnings);
		Json->SetArrayField(TEXT("path_warnings"), PathWarnings);

		if (SampleEveryFrames > 0)
		{
			TArray<TSharedPtr<FJsonValue>> SampleValues;
			SampleValues.Reserve(NumFrames / SampleEveryFrames + 1);
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; FrameIndex += SampleEveryFrames)
			{
				const int32 NextIndex = FMath::Min(FrameIndex + 1, NumFrames - 1);
				const int32 PreviousIndex = NextIndex > FrameIndex ? FrameIndex : FMath::Max(FrameIndex - 1, 0);
				const TSharedRef<FJsonObject> SampleJson = MakeShared<FJsonObject>();
				SampleJson->SetNumberField(TEXT("frame"), FrameNumbers.IsValidIndex(FrameIndex) ? TickToDisplayFrame(&MovieScene, FrameNumbers[FrameIndex]) : StartFrame);
				SampleJson->SetObjectField(TEXT("location"), MakeJsonVector(Transforms[FrameIndex].GetLocation()));
				SampleJson->SetNumberField(TEXT("facing_yaw"), FacingYaws[FrameIndex]);
				SampleJson->SetNumberField(TEXT("speed"), (Distances[NextIndex] - Distances[PreviousIndex]) * FramesPerSecond);
				SampleValues.Add(MakeShared<FJsonValueObject>(SampleJson));
			}
			Json->SetArrayField(TEXT("samples"), SampleValues);
		}
		return Json;
	}

	// After the path changed the range of a section: deletes the target keys the range left outside, so no key is left that the
	// functions cannot reach, and moves the stored targets along with the character. Reports both in the path JSON.
	void UpdateTargetsAfterPathChange(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, const UMovieScene& MovieScene, FJsonObject& PathJson)
	{
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		FTargetGrid Grid;
		FString GridError;
		if (!Generator || !BuildTargetGrid(Section, MovieScene, *Generator, Grid, GridError))
		{
			return;
		}
		TArray<int32> RemovedPoseFrames;
		TArray<int32> RemovedTransformFrames;
		const int32 NumRemovedKeys = RemoveTargetKeysOutsideGrid(*Generator, MovieScene, Grid, RemovedPoseFrames, RemovedTransformFrames);
		PathJson.SetNumberField(TEXT("num_removed_target_keys"), NumRemovedKeys);
		PathJson.SetArrayField(TEXT("removed_pose_target_frames"), MakeJsonIntArray(RemovedPoseFrames));
		PathJson.SetArrayField(TEXT("removed_transform_target_frames"), MakeJsonIntArray(RemovedTransformFrames));
		PathJson.SetNumberField(TEXT("num_removed_control_rig_keys"), 0);
		if (NumRemovedKeys > 0)
		{
			// The path was announced before these keys went, so Sequencer is told once more.
			Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		}

		FString ReconcileError;
		const bool bHasTargets = !Section.GetTargetPoseData().PoseKeyframes.IsEmpty() || !Section.GetTargetPoseData().TransformKeyframes.IsEmpty();
		if ((bHasTargets || NumRemovedKeys > 0) && !ReconcileStoredTargets(Sequencer, Section, *Generator, true, true, false, ReconcileError))
		{
			PathJson.SetStringField(TEXT("warning"), FString::Printf(TEXT("the stored targets could not be moved along with the new path yet. %s"), *ReconcileError));
		}
	}

	// Rebuilds the path of the character with a trajectory generator and switches the generator to follow it.
	bool RunTrajectoryGenerator(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, UAnimGenOfflineTrajectoryGenerator* GeneratorOverride,
		FString& OutError)
	{
		FScopedLogCapture LogCapture;
		FText ErrorText;
		bool bGenerated = false;
		{
			const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
			bGenerated = FAnimGenOfflineEditorHelpers::GenerateTrajectory(Sequencer, Section, GeneratorOverride, ErrorText);
		}
		if (!bGenerated)
		{
			OutError = FString::Printf(TEXT("%s %s"), *ErrorText.ToString().Replace(TEXT("\n"), TEXT(" ")), *LogCapture.GetSummary());
			return false;
		}

		UAnimGenOfflinePoseGenerator* PoseGenerator = Section.GetPoseGenerator();
		const bool bSwitchMovementSource = PoseGenerator && PoseGenerator->GetSupportsMovementSource() && PoseGenerator->CanSelectMovementSource();
		const bool bFollowsPath = !bSwitchMovementSource || ApplyMovementSource(*PoseGenerator, EAnimGenOfflineMovementSource::Sequencer, OutError);
		NotifySectionEdited(Sequencer, Section, true);
		return bFollowsPath;
	}

	// One text channel of a section with the names a script can use for it.
	struct FTextChannel
	{
		FMovieSceneStringChannel* Channel = nullptr;
		FName Name;
		FString DisplayName;
	};

	bool FindTextChannel(const UAnimGenOfflineGeneratorSection& Section, FName ChannelName, FTextChannel& OutChannel, FString& OutError)
	{
		const FMovieSceneChannelProxy& Proxy = Section.GetChannelProxy();
		const TArrayView<FMovieSceneStringChannel*> Channels = Proxy.GetChannels<FMovieSceneStringChannel>();
		const TArrayView<const FMovieSceneChannelMetaData> MetaData = Proxy.GetMetaData<FMovieSceneStringChannel>();
		TArray<FName> AvailableNames;
		AvailableNames.Reserve(Channels.Num());
		int32 FoundIndex = INDEX_NONE;
		for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num() && ChannelIndex < MetaData.Num(); ++ChannelIndex)
		{
			AvailableNames.Add(MetaData[ChannelIndex].Name);
			if (FoundIndex == INDEX_NONE && !ChannelName.IsNone()
				&& (MetaData[ChannelIndex].Name == ChannelName || MetaData[ChannelIndex].DisplayText.ToString().Equals(ChannelName.ToString(), ESearchCase::IgnoreCase)))
			{
				FoundIndex = ChannelIndex;
			}
		}
		if (ChannelName.IsNone() && AvailableNames.Num() == 1)
		{
			FoundIndex = 0;
		}
		if (!Channels.IsValidIndex(FoundIndex) || !Channels[FoundIndex])
		{
			if (AvailableNames.IsEmpty())
			{
				OutError = TEXT("the section has no text channel. Its pose generator does not use keyed text");
			}
			else if (ChannelName.IsNone())
			{
				OutError = FString::Printf(TEXT("the section has several text channels, name one of: %s"), *JoinNames(AvailableNames));
			}
			else
			{
				OutError = FString::Printf(TEXT("the section has no text channel named %s. Text channels: %s"), *ChannelName.ToString(), *JoinNames(AvailableNames));
			}
			return false;
		}
		OutChannel.Channel = Channels[FoundIndex];
		OutChannel.Name = MetaData[FoundIndex].Name;
		OutChannel.DisplayName = MetaData[FoundIndex].DisplayText.ToString();
		return true;
	}

	TSharedRef<FJsonObject> MakeTextChannelJson(const UMovieScene& MovieScene, const FTextChannel& TextChannel)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("channel"), TextChannel.Name.ToString());
		Json->SetStringField(TEXT("display_name"), TextChannel.DisplayName);
		TArray<TSharedPtr<FJsonValue>> KeyValues;
		if (TextChannel.Channel)
		{
			const TMovieSceneChannelData<const FString> ChannelData = static_cast<const FMovieSceneStringChannel*>(TextChannel.Channel)->GetData();
			const TArrayView<const FFrameNumber> KeyTimes = ChannelData.GetTimes();
			const TArrayView<const FString> KeyTexts = ChannelData.GetValues();
			KeyValues.Reserve(KeyTimes.Num());
			for (int32 KeyIndex = 0; KeyIndex < KeyTimes.Num() && KeyIndex < KeyTexts.Num(); ++KeyIndex)
			{
				const TSharedRef<FJsonObject> KeyJson = MakeShared<FJsonObject>();
				KeyJson->SetNumberField(TEXT("frame"), TickToDisplayFrame(&MovieScene, KeyTimes[KeyIndex]));
				KeyJson->SetStringField(TEXT("text"), KeyTexts[KeyIndex]);
				KeyValues.Add(MakeShared<FJsonValueObject>(KeyJson));
			}
		}
		Json->SetArrayField(TEXT("keys"), KeyValues);
		return Json;
	}

	// Converts the display frames of text keys to ticks and checks that each lies inside the section and is listed once.
	bool FindTextKeyTicks(const UAnimGenOfflineGeneratorSection& Section, const UMovieScene& MovieScene, TConstArrayView<int32> Frames,
		TArray<FFrameNumber>& OutKeyTicks, FString& OutError)
	{
		if (!DisplayFramesToTicks(&MovieScene, Frames, OutKeyTicks, OutError))
		{
			return false;
		}
		const TRange<FFrameNumber> SectionRange = Section.GetRange();
		for (int32 KeyIndex = 0; KeyIndex < OutKeyTicks.Num() && KeyIndex < Frames.Num(); ++KeyIndex)
		{
			if (!SectionRange.Contains(OutKeyTicks[KeyIndex]))
			{
				int32 StartFrame = 0;
				int32 EndFrame = 0;
				FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(&MovieScene, Section, StartFrame, EndFrame);
				OutError = FString::Printf(TEXT("frame %d is outside the section, which covers frames %d up to but without %d"),
					Frames[KeyIndex], StartFrame, EndFrame);
				return false;
			}
			if (OutKeyTicks.Find(OutKeyTicks[KeyIndex]) != KeyIndex)
			{
				OutError = FString::Printf(TEXT("frame %d is listed more than once"), Frames[KeyIndex]);
				return false;
			}
		}
		return true;
	}

	// Replaces every key of a text channel. KeyTicks and Texts are parallel. Joins the transaction of the caller.
	void ReplaceTextKeys(FMovieSceneStringChannel& Channel, TConstArrayView<FFrameNumber> KeyTicks, TConstArrayView<FString> Texts)
	{
		TArray<FKeyHandle> ExistingHandles;
		Channel.GetKeys(TRange<FFrameNumber>::All(), nullptr, &ExistingHandles);
		Channel.DeleteKeys(ExistingHandles);
		TMovieSceneChannelData<FString> ChannelData = Channel.GetData();
		for (int32 KeyIndex = 0; KeyIndex < KeyTicks.Num() && KeyIndex < Texts.Num(); ++KeyIndex)
		{
			ChannelData.AddKey(KeyTicks[KeyIndex], Texts[KeyIndex]);
		}
	}

	// Whether the channel holds exactly these keys, so that ReplaceTextKeys with them would change nothing.
	bool HasTextKeys(const FMovieSceneStringChannel& Channel, TConstArrayView<FFrameNumber> KeyTicks, TConstArrayView<FString> Texts)
	{
		const TMovieSceneChannelData<const FString> ChannelData = Channel.GetData();
		const TArrayView<const FFrameNumber> Times = ChannelData.GetTimes();
		const TArrayView<const FString> Values = ChannelData.GetValues();
		if (KeyTicks.Num() != Texts.Num() || Times.Num() != KeyTicks.Num() || Values.Num() != Texts.Num())
		{
			return false;
		}

		// The channel keeps its keys in time order, and keys on one tick in the order they were added.
		TArray<int32> KeyOrder;
		KeyOrder.Reserve(KeyTicks.Num());
		for (int32 KeyIndex = 0; KeyIndex < KeyTicks.Num(); ++KeyIndex)
		{
			KeyOrder.Add(KeyIndex);
		}
		Algo::StableSort(KeyOrder, [&KeyTicks](int32 FirstIndex, int32 SecondIndex)
			{
				return KeyTicks[FirstIndex] < KeyTicks[SecondIndex];
			});
		for (int32 SortedIndex = 0; SortedIndex < KeyOrder.Num(); ++SortedIndex)
		{
			const int32 KeyIndex = KeyOrder[SortedIndex];
			if (Times[SortedIndex] != KeyTicks[KeyIndex] || !Values[SortedIndex].Equals(Texts[KeyIndex], ESearchCase::CaseSensitive))
			{
				return false;
			}
		}
		return true;
	}

	// The channels of a section with their key frames and the key texts of string channels.
	TArray<TSharedPtr<FJsonValue>> MakeChannelsJson(const UAnimGenOfflineGeneratorSection& Section, const UMovieScene& MovieScene)
	{
		const FName StringChannelType = FMovieSceneStringChannel::StaticStruct()->GetFName();
		const FName TriggerChannelType = FMovieSceneAudioTriggerChannel::StaticStruct()->GetFName();
		const FName FloatChannelType = FMovieSceneFloatChannel::StaticStruct()->GetFName();

		TArray<TSharedPtr<FJsonValue>> ChannelValues;
		TArray<FFrameNumber> KeyTimes;
		for (const FMovieSceneChannelEntry& Entry : Section.GetChannelProxy().GetAllEntries())
		{
			const FName ChannelType = Entry.GetChannelTypeName();
			const TArrayView<FMovieSceneChannel* const> Channels = Entry.GetChannels();
			const TArrayView<const FMovieSceneChannelMetaData> MetaData = Entry.GetMetaData();
			for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ++ChannelIndex)
			{
				FMovieSceneChannel* Channel = Channels[ChannelIndex];
				if (!Channel)
				{
					continue;
				}
				const TSharedRef<FJsonObject> ChannelJson = MakeShared<FJsonObject>();
				if (MetaData.IsValidIndex(ChannelIndex))
				{
					ChannelJson->SetStringField(TEXT("name"), MetaData[ChannelIndex].Name.ToString());
					ChannelJson->SetStringField(TEXT("display_name"), MetaData[ChannelIndex].DisplayText.ToString());
					ChannelJson->SetBoolField(TEXT("enabled"), MetaData[ChannelIndex].bEnabled);
				}
				ChannelJson->SetStringField(TEXT("type"), ChannelType == StringChannelType ? TEXT("string")
					: ChannelType == TriggerChannelType ? TEXT("trigger")
					: ChannelType == FloatChannelType ? TEXT("float")
					: *ChannelType.ToString());

				KeyTimes.Reset();
				Channel->GetKeys(TRange<FFrameNumber>::All(), &KeyTimes, nullptr);
				ChannelJson->SetNumberField(TEXT("num_keys"), KeyTimes.Num());
				ChannelJson->SetArrayField(TEXT("key_frames"), MakeJsonFrameArray(&MovieScene, KeyTimes));
				if (ChannelType == StringChannelType)
				{
					const FMovieSceneStringChannel* StringChannel = static_cast<const FMovieSceneStringChannel*>(Channel);
					ChannelJson->SetArrayField(TEXT("values"), MakeJsonStringArray(StringChannel->GetData().GetValues()));
				}
				ChannelValues.Add(MakeShared<FJsonValueObject>(ChannelJson));
			}
		}
		return ChannelValues;
	}

	// Whether a keyed number channel takes another value somewhere in the range than at its start. Keys outside the range count
	// too, since the value between two keys changes on every frame.
	template <typename ChannelType, typename ValueType>
	bool HasChangingValue(const ChannelType& Channel, const TRange<FFrameNumber>& Range)
	{
		constexpr int32 NumSamples = 9;
		if (Channel.GetNumKeys() < 2 || !Range.HasLowerBound() || !Range.HasUpperBound())
		{
			return false;
		}
		const FFrameNumber StartTick = Range.GetLowerBoundValue();
		const FFrameNumber LastTick = FMath::Max(StartTick, Range.GetUpperBoundValue() - 1);
		ValueType StartValue = ValueType(0);
		if (!Channel.Evaluate(FFrameTime(StartTick), StartValue))
		{
			return false;
		}
		for (int32 SampleIndex = 1; SampleIndex < NumSamples; ++SampleIndex)
		{
			const double Alpha = static_cast<double>(SampleIndex) / static_cast<double>(NumSamples - 1);
			const FFrameNumber SampleTick = StartTick + FFrameNumber(FMath::RoundToInt32(Alpha * static_cast<double>((LastTick - StartTick).Value)));
			ValueType SampleValue = StartValue;
			if (Channel.Evaluate(FFrameTime(SampleTick), SampleValue) && !FMath::IsNearlyEqual(SampleValue, StartValue, ValueType(1.0e-4)))
			{
				return true;
			}
		}
		return false;
	}

	// Whether a section moves what it drives over the range: two keys inside it on one channel, or a number channel whose value changes.
	bool HasChangingKeys(const UMovieSceneSection& TrackSection, const TRange<FFrameNumber>& Range, TArray<FFrameNumber>& KeyTimesScratch)
	{
		const FMovieSceneChannelProxy& Proxy = TrackSection.GetChannelProxy();
		for (const FMovieSceneChannelEntry& Entry : Proxy.GetAllEntries())
		{
			for (FMovieSceneChannel* Channel : Entry.GetChannels())
			{
				if (!Channel || Channel->GetNumKeys() < 2)
				{
					continue;
				}
				KeyTimesScratch.Reset();
				Channel->GetKeys(Range, &KeyTimesScratch, nullptr);
				if (KeyTimesScratch.Num() >= 2)
				{
					return true;
				}
			}
		}
		for (const FMovieSceneFloatChannel* FloatChannel : Proxy.GetChannels<FMovieSceneFloatChannel>())
		{
			if (FloatChannel && HasChangingValue<FMovieSceneFloatChannel, float>(*FloatChannel, Range))
			{
				return true;
			}
		}
		for (const FMovieSceneDoubleChannel* DoubleChannel : Proxy.GetChannels<FMovieSceneDoubleChannel>())
		{
			if (DoubleChannel && HasChangingValue<FMovieSceneDoubleChannel, double>(*DoubleChannel, Range))
			{
				return true;
			}
		}
		return false;
	}

	bool HasSequencerPath(const UAnimGenOfflineGeneratorSection& Section, const UMovieScene& MovieScene, bool bOnlyAuthoredPath)
	{
		const FMovieSceneBinding* Binding = MovieScene.FindBinding(Section.GetBindingGuid());
		if (!Binding || !Section.HasStartFrame() || !Section.HasEndFrame())
		{
			return true;
		}
		const TRange<FFrameNumber> SectionRange = Section.GetRange();
		const UAnimGenOfflineGeneratorTrack* GeneratorTrack = Section.GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
		const UMovieSceneTrack* GeneratedTransformTrack = GeneratorTrack ? GeneratorTrack->GeneratedTransformTrack.Get() : nullptr;

		// Without a separate generated track on the binding, a generation that moves the actor keys its root motion onto the first
		// transform track, and the section remembers that it did.
		const bool bHasGeneratedTrack = GeneratedTransformTrack && Binding->GetTracks().Contains(GeneratedTransformTrack);
		const UMovieSceneTrack* GenerationKeyedTrack = bOnlyAuthoredPath && !bHasGeneratedTrack && Section.GetActorTransformKeysFromGeneration()
			? FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DTransformTrack>(&MovieScene, Section.GetBindingGuid())
			: nullptr;
		const FName RailPositionPropertyName(TEXT("CurrentPositionOnRail"));
		TArray<FFrameNumber> KeyTimes;
		for (const UMovieSceneTrack* Track : Binding->GetTracks())
		{
			if (!Track || Track == GeneratedTransformTrack || Track == GenerationKeyedTrack)
			{
				continue;
			}
			const bool bIsConstraintTrack = Track->IsA<UMovieScene3DConstraintTrack>();
			if (!bIsConstraintTrack && !Track->IsA<UMovieScene3DTransformTrack>())
			{
				continue;
			}
			for (const UMovieSceneSection* TrackSection : Track->GetAllSections())
			{
				if (!TrackSection || !TrackSection->IsActive() || !TrackSection->GetRange().Overlaps(SectionRange))
				{
					continue;
				}
				if (!bIsConstraintTrack)
				{
					if (HasChangingKeys(*TrackSection, SectionRange, KeyTimes))
					{
						return true;
					}
					continue;
				}

				// A rail that holds one position keeps the character where it is. Anything else it is attached to may move it.
				const UMovieScene3DConstraintSection* ConstraintSection = Cast<UMovieScene3DConstraintSection>(TrackSection);
				const UMovieSceneFloatTrack* RailTrack = ConstraintSection
					? FAnimGenOfflineHelpers::FindFloatTrack(&MovieScene, ConstraintSection->GetConstraintBindingID().GetGuid(), RailPositionPropertyName)
					: nullptr;
				if (!RailTrack)
				{
					return true;
				}
				for (const UMovieSceneSection* RailSection : RailTrack->GetAllSections())
				{
					if (RailSection && RailSection->IsActive() && RailSection->GetRange().Overlaps(SectionRange)
						&& HasChangingKeys(*RailSection, SectionRange, KeyTimes))
					{
						return true;
					}
				}

				// A rail that turns the character on the spot gives it a path as well, though the rail holds one position.
				const UMovieSceneFloatTrack* FacingOffsetTrack = ConstraintSection
					? FAnimGenOfflineHelpers::FindFloatTrack(&MovieScene, ConstraintSection->GetConstraintBindingID().GetGuid(), FName(TEXT("FacingYawOffset")))
					: nullptr;
				if (!FacingOffsetTrack)
				{
					continue;
				}
				for (const UMovieSceneSection* FacingOffsetSection : FacingOffsetTrack->GetAllSections())
				{
					if (FacingOffsetSection && FacingOffsetSection->IsActive() && FacingOffsetSection->GetRange().Overlaps(SectionRange)
						&& HasChangingKeys(*FacingOffsetSection, SectionRange, KeyTimes))
					{
						return true;
					}
				}
			}
		}
		return false;
	}

	// Whether a key of the channel holds text. A generator skips keys without text.
	static bool HasKeyWithText(const FMovieSceneStringChannel& Channel)
	{
		for (const FString& KeyText : Channel.GetData().GetValues())
		{
			if (!KeyText.IsEmpty())
			{
				return true;
			}
		}
		return false;
	}

	// The number of keys in the channel of the section that has the given meta data name, or INDEX_NONE when there is none.
	static int32 FindNumChannelKeys(const UAnimGenOfflineGeneratorSection& Section, FName ChannelName)
	{
		for (const FMovieSceneChannelEntry& Entry : Section.GetChannelProxy().GetAllEntries())
		{
			const TArrayView<const FMovieSceneChannelMetaData> MetaData = Entry.GetMetaData();
			const TArrayView<FMovieSceneChannel* const> Channels = Entry.GetChannels();
			for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num() && ChannelIndex < MetaData.Num(); ++ChannelIndex)
			{
				const FMovieSceneChannel* Channel = Channels[ChannelIndex];
				if (Channel && MetaData[ChannelIndex].Name == ChannelName)
				{
					return Channel->GetNumKeys();
				}
			}
		}
		return INDEX_NONE;
	}

	void GatherStatusWarnings(UAnimGenOfflineGeneratorSection& Section, TArray<FStatusWarning>& OutWarnings)
	{
		OutWarnings.Reset();
		Section.UpdateGenerationWarnings();
		const TConstArrayView<FAnimGenOfflineGenerationWarning> GeneratorWarnings = Section.GetGenerationWarnings();
		OutWarnings.Reserve(GeneratorWarnings.Num() + 4);
		for (const FAnimGenOfflineGenerationWarning& GeneratorWarning : GeneratorWarnings)
		{
			FStatusWarning& Warning = OutWarnings.AddDefaulted_GetRef();
			Warning.Code = GeneratorWarning.Code.IsNone() ? FString(TEXT("AnimGenOffline.GeneratorWarning")) : GeneratorWarning.Code.ToString();
			Warning.Message = GeneratorWarning.Message.ToString();
			Warning.bBlocksGeneration = GeneratorWarning.bBlocksGeneration;
			if (!GeneratorWarning.ChannelName.IsNone())
			{
				Warning.ChannelName = GeneratorWarning.ChannelName.ToString();
				Warning.NumChannelKeys = GeneratorWarning.NumChannelKeys != INDEX_NONE
					? GeneratorWarning.NumChannelKeys : FindNumChannelKeys(Section, GeneratorWarning.ChannelName);
			}
		}

		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		if (!Generator)
		{
			FStatusWarning& Warning = OutWarnings.AddDefaulted_GetRef();
			Warning.Code = TEXT("AnimGenOffline.NoPoseGenerator");
			Warning.Message = TEXT("The section has no pose generator, so it cannot generate. Call SetPoseGenerator with a class from ListPoseGeneratorClasses.");
			Warning.bBlocksGeneration = true;
			return;
		}

		// The advice below never blocks. It names inputs that exist and that the next generation will not use.
		const bool bCanSelectSource = Generator->GetSupportsMovementSource();
		const bool bFollowsSequencer = FollowsSequencerMovement(*Generator);
		const UMovieScene* MovieScene = FindMovieScene(&Section);
		if (bFollowsSequencer && MovieScene && !HasSequencerPath(Section, *MovieScene))
		{
			FStatusWarning& Warning = OutWarnings.AddDefaulted_GetRef();
			Warning.Code = TEXT("AnimGenOffline.NoPathInSequencerMode");
			Warning.Message = bCanSelectSource
				? TEXT("The movement source is Sequencer and the character has no path over the section, so the generated animation stays in place. Call SetCharacterPath to move it, or SetMovementSource with GeneratedAnimation to let the generator move it.")
				: TEXT("The character follows its Sequencer transform and has no path over the section, so the generated animation stays in place. Call SetCharacterPath to move it.");
		}
		else if (bCanSelectSource && !bFollowsSequencer && MovieScene && MovieScene->FindBinding(Section.GetBindingGuid()) && Section.HasStartFrame()
			&& Section.HasEndFrame() && HasSequencerPath(Section, *MovieScene, true))
		{
			FStatusWarning& Warning = OutWarnings.AddDefaulted_GetRef();
			Warning.Code = TEXT("AnimGenOffline.PathIgnoredInGeneratedMode");
			Warning.Message = TEXT("The movement source is GeneratedAnimation, so the generator moves the character and ignores its Sequencer path over the section, a spline or transform keys. Call SetMovementSource with Sequencer to follow the path, or remove the path.");
		}

		const FMovieSceneAudioTriggerChannel* TransformChannel = Generator->GetTargetTransformChannel();
		const int32 NumTransformKeys = TransformChannel ? TransformChannel->GetNumKeys() : 0;
		if (NumTransformKeys > 0 && !Generator->GetUsesTargetTransforms())
		{
			FStatusWarning& Warning = OutWarnings.AddDefaulted_GetRef();
			Warning.Code = TEXT("AnimGenOffline.TargetTransformsIgnored");
			Warning.Message = FString::Printf(
				TEXT("The section has %d target transform keys, which the generator ignores in its current movement mode. Call SetMovementSource with GeneratedAnimation to use them, or remove them with RemoveTargetKeys."),
				NumTransformKeys);
		}

		// The description text wins over its keys, so keys with text under a text that is set are an input the generator ignores.
		const FMovieSceneStringChannel* DescriptionKeys = Generator->GetSupportsAnimDescriptionKeys() ? Generator->GetAnimDescriptionKeys() : nullptr;
		if (DescriptionKeys != nullptr && !Generator->GetAnimDescription().IsEmpty() && HasKeyWithText(*DescriptionKeys))
		{
			FStatusWarning& Warning = OutWarnings.AddDefaulted_GetRef();
			Warning.Code = TEXT("AnimGenOffline.AnimDescriptionKeysIgnored");
			Warning.Message = FString::Printf(
				TEXT("The anim description has %d keys, which the generator ignores while its description text is set. Call SetAnimDescription with an empty text to use the keys, or SetAnimDescriptionKeys, which clears the text."),
				DescriptionKeys->GetNumKeys());
			Warning.ChannelName = UAnimGenOfflinePoseGenerator::GetAnimDescriptionChannelName().ToString();
			Warning.NumChannelKeys = DescriptionKeys->GetNumKeys();
		}
	}

	TArray<TSharedPtr<FJsonValue>> MakeStatusWarningsJson(TConstArrayView<FStatusWarning> Warnings)
	{
		TArray<TSharedPtr<FJsonValue>> WarningValues;
		WarningValues.Reserve(Warnings.Num());
		for (const FStatusWarning& Warning : Warnings)
		{
			const TSharedRef<FJsonObject> WarningJson = MakeShared<FJsonObject>();
			WarningJson->SetStringField(TEXT("code"), Warning.Code);
			WarningJson->SetStringField(TEXT("message"), Warning.Message);
			WarningJson->SetBoolField(TEXT("blocks_generation"), Warning.bBlocksGeneration);

			// A warning about one channel names it and says how many keys it holds. Both are null for a warning about the section.
			if (Warning.ChannelName.IsEmpty() || Warning.NumChannelKeys == INDEX_NONE)
			{
				WarningJson->SetField(TEXT("channel"), MakeShared<FJsonValueNull>());
				WarningJson->SetField(TEXT("num_keys"), MakeShared<FJsonValueNull>());
			}
			else
			{
				WarningJson->SetStringField(TEXT("channel"), Warning.ChannelName);
				WarningJson->SetNumberField(TEXT("num_keys"), Warning.NumChannelKeys);
			}
			WarningValues.Add(MakeShared<FJsonValueObject>(WarningJson));
		}
		return WarningValues;
	}

	void SetStatusWarningsField(FJsonObject& Json, UAnimGenOfflineGeneratorSection& Section)
	{
		TArray<FStatusWarning> Warnings;
		GatherStatusWarnings(Section, Warnings);
		Json.SetArrayField(TEXT("warnings"), MakeStatusWarningsJson(Warnings));
	}

	// The string property of the generator that stores its description text, or null when the storage is not a property.
	static FStrProperty* FindAnimDescriptionProperty(UAnimGenOfflinePoseGenerator& Generator)
	{
		const FString* Text = Generator.GetAnimDescriptionText();
		if (Text == nullptr)
		{
			return nullptr;
		}
		for (TFieldIterator<FStrProperty> PropertyIt(Generator.GetClass()); PropertyIt; ++PropertyIt)
		{
			FStrProperty* Property = *PropertyIt;
			if (Property != nullptr && Property->ArrayDim == 1 && Property->ContainerPtrToValuePtr<FString>(&Generator) == Text)
			{
				return Property;
			}
		}
		return nullptr;
	}

	// The name a script result uses for where the next generation takes its description from.
	static const TCHAR* GetAnimDescriptionSourceName(EAnimGenOfflineAnimDescriptionSource Source)
	{
		switch (Source)
		{
		case EAnimGenOfflineAnimDescriptionSource::Text:
			return TEXT("text");
		case EAnimGenOfflineAnimDescriptionSource::Keys:
			return TEXT("keys");
		case EAnimGenOfflineAnimDescriptionSource::Default:
			return TEXT("default");
		default:
			return TEXT("none");
		}
	}

	// The anim description of a section for scripts: the stored text and keys, where the next generation takes its description
	// from, and the segments the generator gets with their borders in display frames. The section needs a closed range.
	TSharedRef<FJsonObject> MakeAnimDescriptionJson(const UAnimGenOfflineGeneratorSection& Section, const UMovieScene& MovieScene,
		UAnimGenOfflinePoseGenerator& Generator)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		const bool bSupported = Generator.GetSupportsAnimDescription();
		const FMovieSceneStringChannel* Keys = Generator.GetSupportsAnimDescriptionKeys() ? Generator.GetAnimDescriptionKeys() : nullptr;
		const FString& Text = Generator.GetAnimDescription();
		const FStrProperty* TextProperty = FindAnimDescriptionProperty(Generator);

		TArray<FString> Descriptions;
		TArray<int32> SegmentNumFrames;
		TArray<FAnimGenOfflineAnimDescriptionSegmentSource> SegmentSources;
		const EAnimGenOfflineAnimDescriptionSource Source = Generator.GetAnimDescriptionSegments(Section, Descriptions, SegmentNumFrames, &SegmentSources);

		Json->SetBoolField(TEXT("supported"), bSupported);
		Json->SetBoolField(TEXT("supports_keys"), Keys != nullptr);
		Json->SetStringField(TEXT("source"), GetAnimDescriptionSourceName(Source));
		Json->SetStringField(TEXT("text"), Text);
		Json->SetStringField(TEXT("text_property"), TextProperty != nullptr ? TextProperty->GetName() : FString());
		Json->SetStringField(TEXT("default_text"), bSupported ? FString(Generator.GetDefaultAnimDescription()) : FString());
		Json->SetStringField(TEXT("keys_channel"), Keys != nullptr ? UAnimGenOfflinePoseGenerator::GetAnimDescriptionChannelName().ToString() : FString());

		// Every key is listed, also the keys a text hides.
		TArray<TSharedPtr<FJsonValue>> KeyValues;
		bool bHasKeyWithText = false;
		if (Keys != nullptr)
		{
			const TMovieSceneChannelData<const FString> ChannelData = Keys->GetData();
			const TArrayView<const FFrameNumber> KeyTimes = ChannelData.GetTimes();
			const TArrayView<const FString> KeyTexts = ChannelData.GetValues();
			KeyValues.Reserve(KeyTimes.Num());
			for (int32 KeyIndex = 0; KeyIndex < KeyTimes.Num() && KeyIndex < KeyTexts.Num(); ++KeyIndex)
			{
				const TSharedRef<FJsonObject> KeyJson = MakeShared<FJsonObject>();
				KeyJson->SetNumberField(TEXT("frame"), TickToDisplayFrame(&MovieScene, KeyTimes[KeyIndex]));
				KeyJson->SetStringField(TEXT("text"), KeyTexts[KeyIndex]);
				KeyValues.Add(MakeShared<FJsonValueObject>(KeyJson));
				bHasKeyWithText |= !KeyTexts[KeyIndex].IsEmpty();
			}
		}
		Json->SetArrayField(TEXT("keys"), KeyValues);
		Json->SetBoolField(TEXT("keys_ignored"), Keys != nullptr && !Text.IsEmpty() && bHasKeyWithText);

		// The borders of the segments are the running sum of their model frames, converted back to display frames.
		const FFrameRate ModelFrameRate = Generator.GetModelFrameRate();
		const FFrameRate TickResolution = MovieScene.GetTickResolution();
		const TRange<FFrameNumber> Range = Section.GetRange();
		const bool bHasRange = Range.HasLowerBound() && Range.HasUpperBound() && !Range.IsEmpty();
		const FFrameNumber StartTick = bHasRange ? Range.GetLowerBoundValue() : FFrameNumber(0);
		const FFrameNumber EndTick = bHasRange ? Range.GetUpperBoundValue() : FFrameNumber(0);
		const double ModelFramesPerSecond = ModelFrameRate.AsDecimal();
		TArray<TSharedPtr<FJsonValue>> SegmentValues;
		SegmentValues.Reserve(Descriptions.Num());
		int32 SegmentStartModelFrame = 0;
		for (int32 SegmentIndex = 0; bHasRange && SegmentIndex < Descriptions.Num() && SegmentIndex < SegmentNumFrames.Num(); ++SegmentIndex)
		{
			const int32 SegmentEndModelFrame = SegmentStartModelFrame + SegmentNumFrames[SegmentIndex];
			const bool bIsLastSegment = SegmentIndex == Descriptions.Num() - 1;
			const FFrameNumber SegmentStartTick = StartTick
				+ FFrameRate::TransformTime(FFrameTime(FFrameNumber(SegmentStartModelFrame)), ModelFrameRate, TickResolution).RoundToFrame();
			const FFrameNumber SegmentEndTick = bIsLastSegment ? EndTick : StartTick
				+ FFrameRate::TransformTime(FFrameTime(FFrameNumber(SegmentEndModelFrame)), ModelFrameRate, TickResolution).RoundToFrame();
			const int32 SegmentStartFrame = TickToDisplayFrame(&MovieScene, SegmentStartTick);
			const int32 SegmentEndFrame = TickToDisplayFrame(&MovieScene, SegmentEndTick);

			const TSharedRef<FJsonObject> SegmentJson = MakeShared<FJsonObject>();
			SetJsonFrameRange(*SegmentJson, SegmentStartFrame, SegmentEndFrame - 1, SegmentEndFrame, true);
			SegmentJson->SetStringField(TEXT("text"), Descriptions[SegmentIndex]);
			SegmentJson->SetNumberField(TEXT("num_model_frames"), SegmentNumFrames[SegmentIndex]);
			SegmentJson->SetNumberField(TEXT("seconds"), ModelFramesPerSecond > 0.0 ? SegmentNumFrames[SegmentIndex] / ModelFramesPerSecond : 0.0);

			// A part of a segment that was longer than the generator takes, split without a change to the keys.
			const FAnimGenOfflineAnimDescriptionSegmentSource SegmentSource = SegmentSources.IsValidIndex(SegmentIndex)
				? SegmentSources[SegmentIndex] : FAnimGenOfflineAnimDescriptionSegmentSource();
			SegmentJson->SetBoolField(TEXT("auto_split"), SegmentSource.bAutoSplit);
			SegmentJson->SetNumberField(TEXT("source_segment"), SegmentSource.SourceSegmentIndex);
			if (SegmentSource.SourceKeyIndex != INDEX_NONE)
			{
				SegmentJson->SetNumberField(TEXT("source_key_index"), SegmentSource.SourceKeyIndex);
			}
			else
			{
				SegmentJson->SetField(TEXT("source_key_index"), MakeShared<FJsonValueNull>());
			}
			SegmentValues.Add(MakeShared<FJsonValueObject>(SegmentJson));
			SegmentStartModelFrame = SegmentEndModelFrame;
		}
		Json->SetArrayField(TEXT("segments"), SegmentValues);

		int32 StartFrame = 0;
		int32 EndFrame = 0;
		FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(&MovieScene, Section, StartFrame, EndFrame);
		SetJsonFrameRange(*Json, StartFrame, EndFrame - 1, EndFrame, true);
		Json->SetNumberField(TEXT("num_model_frames"), bHasRange ? FAnimGenOfflineHelpers::CalcNumFramesForRange(&MovieScene, Range, ModelFrameRate) : 0);
		Json->SetNumberField(TEXT("model_frame_rate"), ModelFrameRate.AsDecimal());
		return Json;
	}

	// What the three anim description functions return: the anim description with the section and its status warnings.
	FString MakeAnimDescriptionResult(UAnimGenOfflineGeneratorSection& Section, const UMovieScene& MovieScene, UAnimGenOfflinePoseGenerator& Generator)
	{
		const TSharedRef<FJsonObject> Json = MakeAnimDescriptionJson(Section, MovieScene, Generator);
		Json->SetStringField(TEXT("section"), Section.GetPathName());
		SetStatusWarningsField(*Json, Section);
		return JsonToString(Json);
	}

	// The error for a generator that does not support anim descriptions, final so an agent can stop there. It names the class and
	// points at a text input the generator may have of its own.
	FString MakeNoAnimDescriptionError(const UAnimGenOfflinePoseGenerator& Generator)
	{
		return FString::Printf(
			TEXT("the pose generator %s (%s) does not support anim descriptions, so there is no anim description to set on this section. Do not retry. A text input of its own, if the generator has one, is set with SetPoseGeneratorProperties and SetTextChannelKeys"),
			*Generator.GetClass()->GetName(), *Generator.GetClass()->GetPathName());
	}

	// Writes the description text as a property edit of the generator, so the generator and its listeners are notified.
	// Joins the transaction of the caller.
	void WriteAnimDescriptionText(UAnimGenOfflinePoseGenerator& Generator, const FString& Text)
	{
		FStrProperty* TextProperty = FindAnimDescriptionProperty(Generator);
		Generator.PreEditChange(TextProperty);
		Generator.SetAnimDescription(Text);
		FPropertyChangedEvent PropertyChangedEvent(TextProperty, EPropertyChangeType::ValueSet);
		Generator.PostEditChangeProperty(PropertyChangedEvent);
	}

	// The pose target channels of the generator with whether the track keys them automatically. Empty without a generator track.
	TArray<TSharedPtr<FJsonValue>> MakeAutoKeyChannelsJson(const UAnimGenOfflineGeneratorSection& Section)
	{
		TArray<TSharedPtr<FJsonValue>> ChannelValues;
		const UAnimGenOfflineGeneratorTrack* Track = Section.GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		if (!Track || !Generator)
		{
			return ChannelValues;
		}
		TArray<FAnimGenOfflinePoseTargetChannel> TargetChannels;
		Generator->GetPoseTargetChannels(TargetChannels);
		const FMovieSceneChannelProxy& Proxy = Section.GetChannelProxy();
		const TArrayView<FMovieSceneAudioTriggerChannel*> TriggerChannels = Proxy.GetChannels<FMovieSceneAudioTriggerChannel>();
		const TArrayView<const FMovieSceneChannelMetaData> TriggerMetaData = Proxy.GetMetaData<FMovieSceneAudioTriggerChannel>();
		ChannelValues.Reserve(TargetChannels.Num());
		for (const FAnimGenOfflinePoseTargetChannel& TargetChannel : TargetChannels)
		{
			if (TargetChannel.Id.IsNone())
			{
				continue;
			}
			const int32 ChannelIndex = TriggerChannels.IndexOfByKey(TargetChannel.Channel);
			const TSharedRef<FJsonObject> ChannelJson = MakeShared<FJsonObject>();
			ChannelJson->SetStringField(TEXT("id"), TargetChannel.Id.ToString());
			ChannelJson->SetStringField(TEXT("display_name"), TriggerMetaData.IsValidIndex(ChannelIndex)
				? TriggerMetaData[ChannelIndex].DisplayText.ToString()
				: TargetChannel.Id.ToString());
			ChannelJson->SetBoolField(TEXT("enabled"), Track->ShouldAutoKeyChannel(TargetChannel.Id));
			ChannelValues.Add(MakeShared<FJsonValueObject>(ChannelJson));
		}
		return ChannelValues;
	}

	// The names of the two Animation Mixer properties of a section, which the options functions read and write by reflection.
	const FName MixedAnimationPriorityPropertyName(TEXT("MixedAnimationPriority"));
	const FName MixedAnimationTargetPropertyName(TEXT("MixedAnimationTarget"));

	// The options of a section that are no generation input, as SetSectionOptions takes them.
	TSharedRef<FJsonObject> MakeOptionsJson(const UAnimGenOfflineGeneratorSection& Section)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetBoolField(TEXT("auto_generate_on_change"), Section.GetAutoGenerateOnChange());
		Json->SetBoolField(TEXT("show_foot_contacts"), Section.ShouldShowFootContacts());
		Json->SetBoolField(TEXT("show_retarget_debug"), Section.ShouldShowRetargetDebug());
		const FProperty* PriorityProperty = Section.GetClass()->FindPropertyByName(MixedAnimationPriorityPropertyName);
		const FProperty* TargetProperty = Section.GetClass()->FindPropertyByName(MixedAnimationTargetPropertyName);
		TSharedPtr<FJsonValue> PriorityValue = PriorityProperty ? ExportPropertyToJson(PriorityProperty, &Section) : TSharedPtr<FJsonValue>();
		TSharedPtr<FJsonValue> TargetValue = TargetProperty ? ExportPropertyToJson(TargetProperty, &Section) : TSharedPtr<FJsonValue>();
		if (!PriorityValue.IsValid())
		{
			PriorityValue = MakeShared<FJsonValueNull>();
		}
		if (!TargetValue.IsValid())
		{
			TargetValue = MakeShared<FJsonValueNull>();
		}
		Json->SetField(TEXT("mixed_animation_priority"), PriorityValue);
		Json->SetField(TEXT("mixed_animation_target"), TargetValue);
		return Json;
	}

	FString FindAgentGuideFile(const FString& GuidePath, TConstArrayView<FString> PluginDirectories)
	{
		if (GuidePath.IsEmpty() || !FPaths::IsRelative(GuidePath) || GuidePath.Contains(TEXT("..")))
		{
			return FString();
		}
		FString GuideFile;
		for (const FString& PluginDirectory : PluginDirectories)
		{
			GuideFile = FPaths::Combine(PluginDirectory, GuidePath);
			if (FPaths::FileExists(GuideFile))
			{
				return FPaths::ConvertRelativePathToFull(GuideFile);
			}
		}
		return FString();
	}

	void SetAgentInfoFields(FJsonObject& Json, const UClass& GeneratorClass)
	{
		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		const FAnimGenOfflinePoseGeneratorScriptingInfo* ScriptingInfo = Module ? Module->GetRegistry().FindPoseGeneratorScriptingInfo(&GeneratorClass) : nullptr;
		const FString SkillPath = ScriptingInfo ? ScriptingInfo->AgentSkillPath : FString();
		const FString GuidePath = ScriptingInfo ? ScriptingInfo->AgentGuidePath : FString();

		// The skill is a class. It exists when it is loaded or its package is on disk, which is asked without loading anything.
		bool bSkillExists = false;
		if (!SkillPath.IsEmpty() && SkillPath.Len() < NAME_SIZE && FPackageName::IsValidObjectPath(SkillPath))
		{
			const FString SkillPackageName = FPackageName::ObjectPathToPackageName(SkillPath);
			FPackagePath SkillPackagePath;
			bSkillExists = FindObject<UObject>(nullptr, *SkillPath) != nullptr
				|| (FPackagePath::TryFromPackageName(FStringView(SkillPackageName), SkillPackagePath) && FPackageName::DoesPackageExist(SkillPackagePath));
		}

		// A generator plugin lives with the engine or with the project, in a plugins directory of either or of one of their restricted folders.
		static const TArray<FString> PluginDirectories = []()
			{
				constexpr FPaths::EGetExtensionDirsFlags Flags = FPaths::EGetExtensionDirsFlags::WithBase | FPaths::EGetExtensionDirsFlags::WithRestricted;
				TArray<FString> Directories = FPaths::GetExtensionDirs(FPaths::EngineDir(), TEXT("Plugins"), Flags);
				Directories.Append(FPaths::GetExtensionDirs(FPaths::ProjectDir(), TEXT("Plugins"), Flags));
				return Directories;
			}();
		const FString GuideFile = FindAgentGuideFile(GuidePath, PluginDirectories);

		Json.SetStringField(TEXT("agent_skill"), SkillPath);
		Json.SetBoolField(TEXT("agent_skill_exists"), bSkillExists);
		Json.SetStringField(TEXT("agent_guide"), GuidePath);
		Json.SetBoolField(TEXT("agent_guide_exists"), !GuideFile.IsEmpty());
		Json.SetStringField(TEXT("agent_guide_file"), GuideFile);
	}

	void SetVariationCountFields(FJsonObject& Json, const UAnimGenOfflinePoseGenerator& Generator)
	{
		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		const FAnimGenOfflinePoseGeneratorScriptingInfo* ScriptingInfo = Module
			? Module->GetRegistry().FindPoseGeneratorScriptingInfo(Generator.GetClass())
			: nullptr;
		const FName PropertyName = ScriptingInfo ? ScriptingInfo->VariationCountPropertyName : FName();
		const FNumericProperty* CountProperty = PropertyName.IsNone()
			? nullptr
			: CastField<FNumericProperty>(Generator.GetClass()->FindPropertyByName(PropertyName));

		// Only a whole number property can hold a count. Anything else is reported as a generator that makes one animation.
		int64 VariationCount = 1;
		const bool bHoldsCount = CountProperty && CountProperty->IsInteger() && CountProperty->ArrayDim == 1;
		if (bHoldsCount && CountProperty)
		{
			VariationCount = FMath::Max<int64>(CountProperty->GetSignedIntPropertyValue(CountProperty->ContainerPtrToValuePtr<void>(&Generator)), 1);
		}
		Json.SetStringField(TEXT("variation_count_property"), bHoldsCount ? PropertyName.ToString() : FString());
		Json.SetNumberField(TEXT("variation_count"), static_cast<double>(VariationCount));
	}

	void SetSeedFields(FJsonObject& Json, const UAnimGenOfflinePoseGenerator& Generator)
	{
		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		const FAnimGenOfflinePoseGeneratorScriptingInfo* ScriptingInfo = Module
			? Module->GetRegistry().FindPoseGeneratorScriptingInfo(Generator.GetClass())
			: nullptr;
		const FName PropertyName = ScriptingInfo ? ScriptingInfo->SeedPropertyName : FName();
		const FNumericProperty* SeedProperty = PropertyName.IsNone()
			? nullptr
			: CastField<FNumericProperty>(Generator.GetClass()->FindPropertyByName(PropertyName));

		// Only a whole number property can hold a seed. Anything else is reported as a generator without a seed.
		const bool bHoldsSeed = SeedProperty && SeedProperty->IsInteger() && SeedProperty->ArrayDim == 1;
		Json.SetStringField(TEXT("seed_property"), bHoldsSeed ? PropertyName.ToString() : FString());
		if (bHoldsSeed && SeedProperty)
		{
			Json.SetNumberField(TEXT("seed"), static_cast<double>(SeedProperty->GetSignedIntPropertyValue(SeedProperty->ContainerPtrToValuePtr<void>(&Generator))));
		}
		else
		{
			Json.SetField(TEXT("seed"), MakeShared<FJsonValueNull>());
		}
	}

	void SetGeneratorChoiceFields(FJsonObject& Json, const UClass& GeneratorClass)
	{
		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		const FAnimGenOfflinePoseGeneratorScriptingInfo* ScriptingInfo = Module ? Module->GetRegistry().FindPoseGeneratorScriptingInfo(&GeneratorClass) : nullptr;
		const auto SetOptionalBoolField = [&Json](const TCHAR* FieldName, const TOptional<bool>& Value)
			{
				if (Value.IsSet())
				{
					Json.SetBoolField(FieldName, Value.GetValue());
				}
				else
				{
					Json.SetField(FieldName, MakeShared<FJsonValueNull>());
				}
			};
		Json.SetStringField(TEXT("strengths"), ScriptingInfo ? ScriptingInfo->StrengthsSummary : FString());
		if (ScriptingInfo && ScriptingInfo->RecommendedMaxDurationSeconds > 0.0)
		{
			Json.SetNumberField(TEXT("recommended_max_duration_seconds"), ScriptingInfo->RecommendedMaxDurationSeconds);
		}
		else
		{
			Json.SetField(TEXT("recommended_max_duration_seconds"), MakeShared<FJsonValueNull>());
		}
		SetOptionalBoolField(TEXT("follows_path"), ScriptingInfo ? ScriptingInfo->bFollowsPath : TOptional<bool>());
		SetOptionalBoolField(TEXT("can_strafe"), ScriptingInfo ? ScriptingInfo->bCanStrafe : TOptional<bool>());
	}

	TSharedRef<FJsonValue> MakeHeldAnimDescriptionJson(const UAnimGenOfflineGeneratorSection& Section)
	{
		if (!Section.HasHeldAnimDescription())
		{
			return MakeShared<FJsonValueNull>();
		}
		const TSharedRef<FJsonObject> HeldJson = MakeShared<FJsonObject>();
		HeldJson->SetStringField(TEXT("text"), Section.GetHeldAnimDescriptionText());
		HeldJson->SetNumberField(TEXT("num_keys"), Section.GetNumHeldAnimDescriptionKeys());
		return MakeShared<FJsonValueObject>(HeldJson);
	}

	FSectionIdentity MakeSectionIdentity(const UAnimGenOfflineGeneratorSection& Section)
	{
		FSectionIdentity Identity;
		const UMovieScene* MovieScene = FindMovieScene(&Section);
		const UMovieSceneTrack* Track = Section.GetTypedOuter<UMovieSceneTrack>();
		const FGuid BindingGuid = Section.GetBindingGuid();
		Identity.Character = MovieScene && BindingGuid.IsValid() ? MovieScene->GetObjectDisplayName(BindingGuid).ToString() : FString();
		Identity.BindingGuid = BindingGuid.ToString(EGuidFormats::DigitsWithHyphens);
		Identity.Track = Track ? Track->GetName() : FString();
		return Identity;
	}

	void SetSectionIdentityFields(FJsonObject& Json, const FSectionIdentity& Identity)
	{
		Json.SetStringField(TEXT("character"), Identity.Character);
		Json.SetStringField(TEXT("binding_guid"), Identity.BindingGuid);
		Json.SetStringField(TEXT("track"), Identity.Track);
	}

	FString JoinPickerClassPaths(const TArray<TSharedPtr<FAnimGenOfflineGeneratorPickerItem>>& Items)
	{
		return FString::JoinBy(Items, TEXT(", "), [](const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& Item)
			{
				const UClass* ItemClass = Item.IsValid() ? Item->GeneratorClass.Get() : nullptr;
				return ItemClass ? ItemClass->GetPathName() : FString();
			});
	}

	// Checks that a class is a registered pose generator class that can be instanced. None passes and means no generator.
	bool ValidatePoseGeneratorClass(const UClass* GeneratorClass, FString& OutError)
	{
		if (!GeneratorClass)
		{
			return true;
		}
		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		if (!Module || GeneratorClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)
			|| !Module->GetRegistry().HasPoseGeneratorFactory(GeneratorClass))
		{
			TArray<TSharedPtr<FAnimGenOfflineGeneratorPickerItem>> Items;
			GatherPoseGeneratorPickerItems(Items);
			OutError = FString::Printf(TEXT("%s is not a registered pose generator class. Available classes: %s"),
				*GeneratorClass->GetPathName(), *JoinPickerClassPaths(Items));
			return false;
		}
		return true;
	}

	UClass* FindDefaultPoseGeneratorClass()
	{
		TArray<TSharedPtr<FAnimGenOfflineGeneratorPickerItem>> Items;
		GatherPoseGeneratorPickerItems(Items);
		const FAnimGenOfflineGeneratorPickerItem* BestItem = nullptr;
		for (const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& Item : Items)
		{
			if (Item.IsValid() && Item->GeneratorClass.IsValid() && (!BestItem || Item->Priority > BestItem->Priority))
			{
				BestItem = Item.Get();
			}
		}
		return BestItem ? BestItem->GeneratorClass.Get() : nullptr;
	}

	// Gives a section a new pose generator of the class, or none, as the class picker of the details panel does. Joins the
	// transaction of the caller. The anim description and target keys the new generator supports carry over, the animation goes.
	UAnimGenOfflinePoseGenerator* ReplacePoseGenerator(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, const UClass* GeneratorClass,
		bool bUpdateCharacterMesh, const TCHAR* FunctionName, bool* bOutCharacterMeshUpdated = nullptr)
	{
		Section.Modify();
		UAnimGenOfflinePoseGenerator* NewGenerator = GeneratorClass
			? NewObject<UAnimGenOfflinePoseGenerator>(&Section, GeneratorClass, NAME_None, RF_Transactional)
			: nullptr;
		{
			// Sequencer answers this change with a question in a message box when the new generator needs another character mesh.
			// A script never opens one. bUpdateCharacterMesh below is the answer to that question.
			const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
			Section.SwitchPoseGenerator(NewGenerator);

			// The animation was made by the generator that was replaced. Sequencer only clears it while it shows the section.
			FAnimGenOfflineEditorHelpers::ClearAnimation(Section);
		}
		if (NewGenerator)
		{
			FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(NewGenerator);
		}

		bool bCharacterMeshUpdated = false;
		USkeletalMesh* PendingMesh = NewGenerator ? FAnimGenOfflineEditorHelpers::GetPendingCharacterMeshForGenerator(Sequencer, Section) : nullptr;
		if (PendingMesh && bUpdateCharacterMesh)
		{
			bCharacterMeshUpdated = FAnimGenOfflineEditorHelpers::UpdateCharacterMesh(Sequencer, Section, PendingMesh);
		}
		else if (PendingMesh)
		{
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"{Function}: the pose generator {Generator} works on the skeleton of {Mesh}, which the character mesh cannot play. Call SetPoseGenerator with bUpdateCharacterMesh to give the character that mesh, or set retargeters.",
				FString(FunctionName), GeneratorClass ? GeneratorClass->GetName() : FString(), PendingMesh->GetPathName());
		}
		if (bOutCharacterMeshUpdated != nullptr)
		{
			*bOutCharacterMeshUpdated = bCharacterMeshUpdated;
		}
		NotifySectionEdited(Sequencer, Section, true);

		// The report is complete once the character mesh is handled, since a mesh swap drops pose targets.
		FAnimGenOfflineEditorHelpers::ReportGeneratorSwitch(Section, Section.GetLastGeneratorChangeReport(), false);
		return NewGenerator;
	}

	// What SetPoseGenerator returns: the generator of the section and what the switch carried over and dropped, as the
	// switch report of the section holds it. Frames are display frames of the keys an entry covers.
	TSharedRef<FJsonObject> MakeGeneratorSwitchJson(const UAnimGenOfflineGeneratorSection& Section, const UMovieScene* MovieScene,
		const USkeletalMesh* PendingMesh, bool bCharacterMeshUpdated)
	{
		const FAnimGenOfflineGeneratorChangeReport& Report = Section.GetLastGeneratorChangeReport();
		const UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();

		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("section"), Section.GetPathName());
		if (Generator != nullptr)
		{
			const TSharedRef<FJsonObject> GeneratorJson = MakeShared<FJsonObject>();
			GeneratorJson->SetStringField(TEXT("class"), Generator->GetClass()->GetPathName());
			GeneratorJson->SetStringField(TEXT("class_path"), Generator->GetClass()->GetPathName());
			GeneratorJson->SetStringField(TEXT("display_name"), GetClassDisplayName(*Generator->GetClass()));
			Json->SetObjectField(TEXT("pose_generator"), GeneratorJson);
		}
		else
		{
			Json->SetField(TEXT("pose_generator"), MakeShared<FJsonValueNull>());
		}
		Json->SetField(TEXT("previous_pose_generator"), MakeJsonObjectPath(Report.PreviousClass.Get()));

		bool bCarriedText = false;
		bool bCarriedMovementSource = false;
		int32 NumCarriedDescriptionKeys = 0;
		int32 NumCarriedTransformKeys = 0;
		int32 NumCarriedPoses = 0;
		int32 NumCarriedTransforms = 0;
		const TSharedRef<FJsonObject> CarriedPoseKeysJson = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> DroppedValues;
		DroppedValues.Reserve(Report.Entries.Num());
		for (const FAnimGenOfflineGeneratorChangeEntry& Entry : Report.Entries)
		{
			if (Entry.DropReason != EAnimGenOfflineGeneratorChangeDropReason::None)
			{
				const TSharedRef<FJsonObject> DroppedJson = MakeShared<FJsonObject>();
				DroppedJson->SetStringField(TEXT("item"), LexToString(Entry.Item));
				if (Entry.ChannelId.IsNone())
				{
					DroppedJson->SetField(TEXT("channel"), MakeShared<FJsonValueNull>());
				}
				else
				{
					DroppedJson->SetStringField(TEXT("channel"), Entry.ChannelId.ToString());
				}
				DroppedJson->SetNumberField(TEXT("num"), Entry.NumItems);
				DroppedJson->SetArrayField(TEXT("frames"), MakeJsonFrameArray(MovieScene, Entry.Ticks));
				DroppedJson->SetStringField(TEXT("reason"), LexToString(Entry.DropReason));
				DroppedValues.Add(MakeShared<FJsonValueObject>(DroppedJson));
				continue;
			}
			switch (Entry.Item)
			{
			case EAnimGenOfflineGeneratorChangeItem::AnimDescriptionText:
				bCarriedText = true;
				break;
			case EAnimGenOfflineGeneratorChangeItem::AnimDescriptionKeys:
				NumCarriedDescriptionKeys += Entry.NumItems;
				break;
			case EAnimGenOfflineGeneratorChangeItem::MovementSource:
				bCarriedMovementSource = true;
				break;
			case EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys:
				CarriedPoseKeysJson->SetNumberField(Entry.ChannelId.ToString(), Entry.NumItems);
				break;
			case EAnimGenOfflineGeneratorChangeItem::TargetTransformKeys:
				NumCarriedTransformKeys += Entry.NumItems;
				break;
			case EAnimGenOfflineGeneratorChangeItem::TargetPoses:
				NumCarriedPoses += Entry.NumItems;
				break;
			case EAnimGenOfflineGeneratorChangeItem::TargetTransforms:
				NumCarriedTransforms += Entry.NumItems;
				break;
			default:
				break;
			}
		}

		const TSharedRef<FJsonObject> CarriedJson = MakeShared<FJsonObject>();
		CarriedJson->SetBoolField(TEXT("anim_description_text"), bCarriedText);
		CarriedJson->SetNumberField(TEXT("anim_description_keys"), NumCarriedDescriptionKeys);
		if (bCarriedMovementSource)
		{
			CarriedJson->SetStringField(TEXT("movement_source"), GetMovementSourceName(Generator));
		}
		else
		{
			CarriedJson->SetField(TEXT("movement_source"), MakeShared<FJsonValueNull>());
		}
		CarriedJson->SetObjectField(TEXT("pose_target_keys"), CarriedPoseKeysJson);
		CarriedJson->SetNumberField(TEXT("target_transform_keys"), NumCarriedTransformKeys);
		CarriedJson->SetNumberField(TEXT("target_poses"), NumCarriedPoses);
		CarriedJson->SetNumberField(TEXT("target_transforms"), NumCarriedTransforms);
		Json->SetObjectField(TEXT("carried"), CarriedJson);
		Json->SetArrayField(TEXT("dropped"), DroppedValues);
		Json->SetNumberField(TEXT("num_dropped"), DroppedValues.Num());

		// A switch to no generator carries the anim description into the section, which hands it to the next generator.
		Json->SetField(TEXT("held_anim_description"), MakeHeldAnimDescriptionJson(Section));

		// The authoring rig belongs to the character, so a switch never touches its keys.
		Json->SetStringField(TEXT("control_rig_keys"), TEXT("kept"));
		Json->SetField(TEXT("pending_character_mesh"), MakeJsonObjectPath(PendingMesh));
		Json->SetBoolField(TEXT("character_mesh_updated"), bCharacterMeshUpdated);
		Json->SetBoolField(TEXT("needs_regenerate"), Section.GetNeedsRegenerate());
		return Json;
	}

	// Finds the object binding a script names by its guid or by its display name, which must then match exactly one binding.
	bool ResolveBinding(const UMovieScene& MovieScene, const FString& BindingText, FGuid& OutBindingGuid, FString& OutError)
	{
		constexpr int32 MaxBindingTextLength = 256;
		const FString Trimmed = BindingText.TrimStartAndEnd();
		if (Trimmed.IsEmpty() || Trimmed.Len() > MaxBindingTextLength)
		{
			OutError = FString::Printf(TEXT("Binding must be the guid or the display name of an object binding of the sequence, in 1 to %d characters"),
				MaxBindingTextLength);
			return false;
		}
		FGuid ParsedGuid;
		if (FGuid::Parse(Trimmed, ParsedGuid) && MovieScene.FindBinding(ParsedGuid))
		{
			OutBindingGuid = ParsedGuid;
			return true;
		}

		const TArray<FMovieSceneBinding>& Bindings = MovieScene.GetBindings();
		int32 NumMatches = 0;
		for (const FMovieSceneBinding& Candidate : Bindings)
		{
			// The text keeps its string alive, so comparing the names makes no copy of them.
			const FText DisplayText = MovieScene.GetObjectDisplayName(Candidate.GetObjectGuid());
			if (DisplayText.ToString().Equals(Trimmed, ESearchCase::CaseSensitive))
			{
				++NumMatches;
				OutBindingGuid = Candidate.GetObjectGuid();
			}
		}
		if (NumMatches == 1)
		{
			return true;
		}
		OutBindingGuid.Invalidate();
		if (NumMatches > 1)
		{
			OutError = FString::Printf(TEXT("%d object bindings are named %s. Pass the guid of the binding, which DescribeCharacter reports as binding_guid"),
				NumMatches, *Trimmed);
			return false;
		}

		// The names are only gathered for the error, into one buffer.
		TStringBuilder<1024> BindingNames;
		const int32 NumListedNames = FMath::Min(Bindings.Num(), MaxNumListedNames);
		for (int32 BindingIndex = 0; BindingIndex < NumListedNames; ++BindingIndex)
		{
			if (BindingIndex > 0)
			{
				BindingNames << TEXT(", ");
			}
			BindingNames << MovieScene.GetObjectDisplayName(Bindings[BindingIndex].GetObjectGuid()).ToString();
		}
		OutError = FString::Printf(TEXT("the sequence has no object binding with the guid or the display name %s. Its bindings are named: %s"),
			*Trimmed, BindingNames.ToString());
		return false;
	}

	// The class of the object a binding stands for: the bound object when there is one, otherwise what the binding was made for.
	const UClass* FindBindingClass(ISequencer& Sequencer, UMovieScene& MovieScene, const FGuid& BindingGuid)
	{
		for (const TWeakObjectPtr<UObject>& BoundObject : Sequencer.FindBoundObjects(BindingGuid, Sequencer.GetFocusedTemplateID()))
		{
			if (const UObject* Object = BoundObject.Get())
			{
				return Object->GetClass();
			}
		}
		if (const FMovieScenePossessable* Possessable = MovieScene.FindPossessable(BindingGuid))
		{
			return Possessable->GetPossessedObjectClass();
		}
		if (const FMovieSceneSpawnable* Spawnable = MovieScene.FindSpawnable(BindingGuid))
		{
			const UObject* ObjectTemplate = Spawnable->GetObjectTemplate();
			return ObjectTemplate ? ObjectTemplate->GetClass() : nullptr;
		}
		return nullptr;
	}

	// Whether another Generated Animation section of the same character plays inside the range, so an attachment over it serves both.
	bool HasOtherGeneratorSection(const UMovieScene& MovieScene, const UAnimGenOfflineGeneratorSection& Section, const TRange<FFrameNumber>& Range)
	{
		const ULevelSequence* Sequence = FindLevelSequence(&Section);
		if (!Sequence)
		{
			return false;
		}
		TArray<UAnimGenOfflineGeneratorSection*> Sections;
		FindGeneratorSections(Sequence, Sections);
		for (const UAnimGenOfflineGeneratorSection* OtherSection : Sections)
		{
			if (OtherSection && OtherSection != &Section && OtherSection->GetBindingGuid() == Section.GetBindingGuid()
				&& FindMovieScene(OtherSection) == &MovieScene && OtherSection->GetRange().Overlaps(Range))
			{
				return true;
			}
		}
		return false;
	}

	// Whether anything but the given attachment follows the spline, so moving its rail keys would move that as well.
	bool HasOtherAttachmentToSpline(const UMovieScene& MovieScene, const UMovieScene3DConstraintSection& AttachSection, const FGuid& SplineGuid)
	{
		for (const FMovieSceneBinding& Binding : MovieScene.GetBindings())
		{
			for (const UMovieSceneTrack* Track : Binding.GetTracks())
			{
				if (!Track || !Track->IsA<UMovieScene3DConstraintTrack>())
				{
					continue;
				}
				for (const UMovieSceneSection* TrackSection : Track->GetAllSections())
				{
					const UMovieScene3DConstraintSection* ConstraintSection = Cast<UMovieScene3DConstraintSection>(TrackSection);
					if (ConstraintSection && ConstraintSection != &AttachSection && ConstraintSection->GetConstraintBindingID().GetGuid() == SplineGuid)
					{
						return true;
					}
				}
			}
		}
		return false;
	}

	// Moves the spline attachment and the rail keys the path functions made for a section along with its start.
	// Returns false, changing nothing, when no attachment starts with the section or when others share the path.
	bool MovePathWithSection(UMovieScene& MovieScene, const UAnimGenOfflineGeneratorSection& Section, FFrameNumber OldStartTick,
		FFrameNumber TickOffset, const TRange<FFrameNumber>& NewRange, bool& bOutPathShared)
	{
		bOutPathShared = false;
		UMovieScene3DAttachTrack* AttachTrack = FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DAttachTrack>(&MovieScene, Section.GetBindingGuid());
		UMovieScene3DConstraintSection* AttachSection = AttachTrack
			? Cast<UMovieScene3DConstraintSection>(FAnimGenOfflineHelpers::FindActiveSectionAtFrame(AttachTrack, OldStartTick))
			: nullptr;
		if (!AttachSection || !AttachSection->HasStartFrame() || !AttachSection->HasEndFrame() || AttachSection->GetInclusiveStartFrame() != OldStartTick)
		{
			return false;
		}
		const FGuid SplineGuid = AttachSection->GetConstraintBindingID().GetGuid();
		const UMovieSceneFloatTrack* RailTrack = FAnimGenOfflineHelpers::FindFloatTrack(&MovieScene, SplineGuid, FName(TEXT("CurrentPositionOnRail")));
		UMovieSceneSection* RailSection = RailTrack ? FAnimGenOfflineHelpers::FindActiveSectionAtFrame(RailTrack, OldStartTick) : nullptr;
		const bool bMovesRail = RailSection && RailSection->HasStartFrame() && RailSection->HasEndFrame()
			&& RailSection->GetInclusiveStartFrame() == OldStartTick;

		// The attachment can carry another section of the character, and the spline another character. Their path stays where it is.
		if (HasOtherGeneratorSection(MovieScene, Section, AttachSection->GetRange())
			|| (bMovesRail && HasOtherAttachmentToSpline(MovieScene, *AttachSection, SplineGuid)))
		{
			bOutPathShared = true;
			return false;
		}

		AttachSection->Modify();
		AttachSection->SetRange(NewRange);
		if (bMovesRail && RailSection)
		{
			RailSection->Modify();
			RailSection->MoveSection(TickOffset);
			RailSection->SetRange(NewRange);

			// The yaw the rail adds over time belongs to the same path and moves with it.
			const UMovieSceneFloatTrack* FacingOffsetTrack = FAnimGenOfflineHelpers::FindFloatTrack(&MovieScene, SplineGuid, FName(TEXT("FacingYawOffset")));
			UMovieSceneSection* FacingOffsetSection = FacingOffsetTrack ? FAnimGenOfflineHelpers::FindActiveSectionAtFrame(FacingOffsetTrack, OldStartTick) : nullptr;
			if (FacingOffsetSection && FacingOffsetSection->HasStartFrame() && FacingOffsetSection->HasEndFrame()
				&& FacingOffsetSection->GetInclusiveStartFrame() == OldStartTick)
			{
				FacingOffsetSection->Modify();
				FacingOffsetSection->MoveSection(TickOffset);
				FacingOffsetSection->SetRange(NewRange);
			}
		}
		return true;
	}

	// Checks a trajectory generator of any class against its limits before it runs. The generators check again when they run.
	bool CheckTrajectoryLimits(const UAnimGenOfflineTrajectoryGenerator& TrajectoryGenerator, const UMovieScene& MovieScene,
		const UAnimGenOfflineGeneratorSection& Section, FString& OutError)
	{
		FString Reason;
		if (!TrajectoryGenerator.CheckLimits(FAnimGenOfflineHelpers::GetSectionDurationSeconds(&MovieScene, Section), Reason))
		{
			OutError = FString::Printf(TEXT("the trajectory generator %s cannot build this path. %s"), *TrajectoryGenerator.GetClass()->GetName(), *Reason);
			return false;
		}
		return true;
	}

	// Gives a section a new range for SetSectionRange and SetSectionDuration, which share every check, effect and result.
	// Raises the script error itself and returns an empty string when the range is refused.
	FString ApplySectionRange(const TCHAR* FunctionName, const FSectionContext& Context, UAnimGenOfflineGeneratorSection& Section,
		const TRange<FFrameNumber>& NewRange)
	{
		UMovieScene* MovieScene = Context.MovieScene;
		if (!MovieScene || !Context.Sequencer.IsValid() || !NewRange.HasLowerBound() || !NewRange.HasUpperBound())
		{
			RaiseScriptError(FunctionName, TEXT("the section is not inside a movie scene that Sequencer shows, or the range has no start or no end"));
			return FString();
		}
		ISequencer& Sequencer = *Context.Sequencer;
		const FFrameNumber StartTick = NewRange.GetLowerBoundValue();
		const FFrameNumber EndTick = NewRange.GetUpperBoundValue();
		const int32 StartFrame = TickToDisplayFrame(MovieScene, StartTick);
		const int32 EndFrame = TickToDisplayFrame(MovieScene, EndTick);

		// Keys move with the section, and a move far from frame zero would leave the tick range. A section is also no longer than a path may take.
		constexpr int32 MaxSectionTick = MAX_int32 / 4;
		const double RangeSeconds = static_cast<double>(static_cast<int64>(EndTick.Value) - static_cast<int64>(StartTick.Value))
			/ MovieScene->GetTickResolution().AsDecimal();
		const bool bCurrentRangeInReach = (!Section.HasStartFrame() || FMath::Abs(static_cast<int64>(Section.GetInclusiveStartFrame().Value)) <= MaxSectionTick)
			&& (!Section.HasEndFrame() || FMath::Abs(static_cast<int64>(Section.GetExclusiveEndFrame().Value)) <= MaxSectionTick);
		if (FMath::Abs(static_cast<int64>(StartTick.Value)) > MaxSectionTick || FMath::Abs(static_cast<int64>(EndTick.Value)) > MaxSectionTick
			|| !(RangeSeconds > 0.0) || RangeSeconds > MaxPathDurationSeconds || !bCurrentRangeInReach)
		{
			const int32 MaxFrame = TickToDisplayFrame(MovieScene, FFrameNumber(MaxSectionTick));
			RaiseScriptError(FunctionName, FString::Printf(
				TEXT("the range %d to %d cannot be set. A section may be at most %.0f seconds long, and it must lie between the frames -%d and %d before and after the call"),
				StartFrame, EndFrame, MaxPathDurationSeconds, MaxFrame, MaxFrame));
			return FString();
		}

		// The keys of a section move with it when its start moves, as they do when it is dragged in Sequencer. A target key that
		// would end up outside the new range would lose its section, so the call is refused before anything changes.
		const bool bHasStart = Section.HasStartFrame();
		const FFrameNumber TickOffset = bHasStart ? StartTick - Section.GetInclusiveStartFrame() : FFrameNumber(0);
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		FString Error;
		if (Generator)
		{
			FTargetGrid NewGrid;
			TArray<int32> OutsidePoseFrames;
			TArray<int32> OutsideTransformFrames;
			BuildTargetGridForRange(*MovieScene, *Generator, NewRange, NewGrid);
			if (NewGrid.FrameNumbers.IsEmpty())
			{
				RaiseScriptError(FunctionName, TEXT("the range is too short to hold a frame of the pose generator"));
				return FString();
			}
			FindTargetKeysOutsideGrid(*Generator, *MovieScene, NewGrid, TickOffset, OutsidePoseFrames, OutsideTransformFrames);
			if (!OutsidePoseFrames.IsEmpty() || !OutsideTransformFrames.IsEmpty())
			{
				FString OutsideKeys;
				if (!OutsidePoseFrames.IsEmpty())
				{
					OutsideKeys = FString::Printf(TEXT("pose targets now at frames %s"), *JoinFrames(OutsidePoseFrames));
				}
				if (!OutsideTransformFrames.IsEmpty())
				{
					OutsideKeys += FString::Printf(TEXT("%starget transforms now at frames %s"), OutsideKeys.IsEmpty() ? TEXT("") : TEXT(", "),
						*JoinFrames(OutsideTransformFrames));
				}
				RaiseScriptError(FunctionName, FString::Printf(
					TEXT("target keys would fall outside the range %d to %d: %s. The keys move with the section by %d frames. Remove them with RemoveTargetKeys first, or choose a range that keeps them"),
					StartFrame, EndFrame, *OutsideKeys, TickToDisplayFrame(MovieScene, TickOffset)));
				return FString();
			}
		}

		const bool bChangesRange = !bHasStart || !Section.HasEndFrame() || Section.GetRange() != NewRange;
		FString Warning;
		bool bPathMoved = false;
		bool bPathShared = false;
		if (bChangesRange)
		{
			const FFrameNumber PreviousStartTick = bHasStart ? Section.GetInclusiveStartFrame() : StartTick;
			const FScopedTransaction Transaction(LOCTEXT("SetSectionRange", "Set Section Range"));
			Section.Modify();
			if (TickOffset != FFrameNumber(0))
			{
				Section.MoveSection(TickOffset);
			}
			Section.SetRange(NewRange);

			// A moved start takes the path of the section along. A new length alone leaves the path, as dragging the section end does.
			if (bHasStart && TickOffset != FFrameNumber(0))
			{
				bPathMoved = MovePathWithSection(*MovieScene, Section, PreviousStartTick, TickOffset, NewRange, bPathShared);
			}

			// The stored targets follow their keys now, inside this undo step, and the animation no longer fits the range.
			const bool bHasTargets = !Section.GetTargetPoseData().PoseKeyframes.IsEmpty() || !Section.GetTargetPoseData().TransformKeyframes.IsEmpty();
			if (Generator && bHasTargets && !ReconcileStoredTargets(Sequencer, Section, *Generator, true, true, false, Error))
			{
				Warning = FString::Printf(TEXT("the stored targets could not be moved along with the section yet. %s"), *Error);
			}
			NotifySectionEdited(Sequencer, Section, true);
		}

		int32 NewStartFrame = 0;
		int32 NewEndFrame = 0;
		FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(MovieScene, Section, NewStartFrame, NewEndFrame);
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("section"), Section.GetPathName());
		Json->SetBoolField(TEXT("changed"), bChangesRange);
		SetJsonFrameRange(*Json, NewStartFrame, NewEndFrame - 1, NewEndFrame, true);
		Json->SetNumberField(TEXT("duration_seconds"), FAnimGenOfflineHelpers::GetSectionDurationSeconds(MovieScene, Section));
		Json->SetNumberField(TEXT("moved_frames"), TickToDisplayFrame(MovieScene, TickOffset));
		Json->SetBoolField(TEXT("path_moved"), bPathMoved);
		Json->SetBoolField(TEXT("path_shared"), bPathShared);
		Json->SetNumberField(TEXT("num_model_frames"), Generator
			? FAnimGenOfflineHelpers::CalcNumFramesForRange(MovieScene, Section.GetRange(), Generator->GetModelFrameRate()) : 0);
		Json->SetBoolField(TEXT("needs_regenerate"), Section.GetNeedsRegenerate());
		Json->SetStringField(TEXT("warning"), Warning);
		SetStatusWarningsField(*Json, Section);
		return JsonToString(Json);
	}
}

TArray<UAnimGenOfflineGeneratorSection*> UAnimGenOfflineScriptingSubsystem::GetGeneratedAnimationSections(ULevelSequence* Sequence, const FString& Character)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("GetGeneratedAnimationSections");

	TArray<UAnimGenOfflineGeneratorSection*> Sections;
	if (!Sequence)
	{
		RaiseScriptError(FunctionName, TEXT("Sequence is None. Pass a level sequence asset"));
		return Sections;
	}
	FindGeneratorSections(Sequence, Sections);
	if (Character.TrimStartAndEnd().IsEmpty())
	{
		return Sections;
	}

	const UMovieScene* MovieScene = Sequence->GetMovieScene();
	FGuid BindingGuid;
	FString Error;
	if (!MovieScene || !SectionHelpers::ResolveBinding(*MovieScene, Character, BindingGuid, Error))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("Character names no character of %s. %s"), *Sequence->GetPathName(),
			Error.IsEmpty() ? TEXT("The sequence has no movie scene") : *Error));
		Sections.Reset();
		return Sections;
	}
	Sections.RemoveAll([&BindingGuid](const UAnimGenOfflineGeneratorSection* Section)
		{
			return !Section || Section->GetBindingGuid() != BindingGuid;
		});
	return Sections;
}

FString UAnimGenOfflineScriptingSubsystem::DescribeSection(UAnimGenOfflineGeneratorSection* Section)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("DescribeSection");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, false, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	ISequencer& Sequencer = *Context.Sequencer;
	const UMovieScene& MovieScene = *Context.MovieScene;

	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("section"), Section->GetPathName());
	Json->SetField(TEXT("sequence"), MakeJsonObjectPath(FindLevelSequence(Section)));
	SectionHelpers::SetSectionIdentityFields(*Json, SectionHelpers::MakeSectionIdentity(*Section));

	// The fields that change with no edit. Sequencer replaces the actor object of a spawned character whenever it spawns it again,
	// and the generation fields move on while a job runs.
	static const TArray<FString> VolatileFields = {TEXT("actor"), TEXT("generation.state"), TEXT("generation.stage"), TEXT("generation.progress"),
		TEXT("generation.is_generating"), TEXT("generation.last_result.seconds_ago")};
	Json->SetArrayField(TEXT("volatile_fields"), MakeJsonStringArray(VolatileFields));

	const AActor* Actor = FAnimGenOfflineEditorHelpers::FindActorForSection(*Section, Sequencer);
	const USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(Section, Sequencer);
	Json->SetField(TEXT("actor"), MakeJsonObjectPath(Actor));
	Json->SetStringField(TEXT("actor_label"), Actor ? GetActorLabelWithoutWriting(*Actor) : FString());
	Json->SetField(TEXT("skeletal_mesh"), MakeJsonObjectPath(MeshComponent ? MeshComponent->GetSkeletalMeshAsset() : nullptr));

	int32 StartFrame = 0;
	int32 EndFrame = 0;
	FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(&MovieScene, *Section, StartFrame, EndFrame);
	SetJsonFrameRange(*Json, StartFrame, EndFrame - 1, EndFrame, true);
	Json->SetNumberField(TEXT("duration_seconds"), FAnimGenOfflineHelpers::GetSectionDurationSeconds(&MovieScene, *Section));
	Json->SetNumberField(TEXT("display_rate"), MovieScene.GetDisplayRate().AsDecimal());

	UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	Json->SetStringField(TEXT("movement_source"), SectionHelpers::GetMovementSourceName(Generator));
	if (Generator)
	{
		const FFrameRate ModelFrameRate = Generator->GetModelFrameRate();
		Json->SetNumberField(TEXT("model_frame_rate"), ModelFrameRate.AsDecimal());
		Json->SetNumberField(TEXT("num_model_frames"), FAnimGenOfflineHelpers::CalcNumFramesForRange(&MovieScene, Section->GetRange(), ModelFrameRate));

		const TSharedRef<FJsonObject> GeneratorJson = SectionHelpers::MakeGeneratorObjectJson(*Generator, false);
		const FSoftObjectPath GenerationMeshPath = Generator->GetGenerationSkeletalMeshPath();
		GeneratorJson->SetBoolField(TEXT("supports_target_poses"), Generator->GetSupportsTargetPoses());
		GeneratorJson->SetBoolField(TEXT("supports_end_effectors"), Generator->GetSupportsTargetPoses() && Generator->GetSupportsEndEffectorTargets());
		GeneratorJson->SetBoolField(TEXT("supports_movement_source"), Generator->GetSupportsMovementSource());
		GeneratorJson->SetBoolField(TEXT("supports_quality_levels"), Generator->GetSupportsQualityLevels());
		GeneratorJson->SetBoolField(TEXT("supports_anim_description"), Generator->GetSupportsAnimDescription());
		GeneratorJson->SetBoolField(TEXT("supports_anim_description_keys"), Generator->GetSupportsAnimDescriptionKeys());
		GeneratorJson->SetBoolField(TEXT("uses_target_transforms"), Generator->GetTargetTransformChannel() && Generator->GetUsesTargetTransforms());
		GeneratorJson->SetStringField(TEXT("generation_skeletal_mesh"), GenerationMeshPath.IsNull() ? FString() : GenerationMeshPath.ToString());
		GeneratorJson->SetObjectField(TEXT("facing_axis"), MakeJsonVector(Generator->GetModelFacingAxis()));
		SectionHelpers::SetVariationCountFields(*GeneratorJson, *Generator);
		SectionHelpers::SetSeedFields(*GeneratorJson, *Generator);
		SectionHelpers::SetGeneratorChoiceFields(*GeneratorJson, *Generator->GetClass());
		Json->SetObjectField(TEXT("pose_generator"), GeneratorJson);
	}
	else
	{
		Json->SetField(TEXT("pose_generator"), MakeShared<FJsonValueNull>());
	}

	if (const UAnimGenOfflineTrajectoryGenerator* TrajectoryGenerator = Section->GetTrajectoryGenerator())
	{
		Json->SetObjectField(TEXT("trajectory_generator"), SectionHelpers::MakeGeneratorObjectJson(*TrajectoryGenerator, false));
	}
	else
	{
		Json->SetField(TEXT("trajectory_generator"), MakeShared<FJsonValueNull>());
	}

	// A mesh here means the character cannot play what the generator makes until it gets that mesh or retargeters.
	Json->SetField(TEXT("pending_character_mesh"), MakeJsonObjectPath(
		Generator ? FAnimGenOfflineEditorHelpers::GetPendingCharacterMeshForGenerator(Sequencer, *Section) : nullptr));

	if (Generator)
	{
		Json->SetObjectField(TEXT("anim_description"), SectionHelpers::MakeAnimDescriptionJson(*Section, MovieScene, *Generator));
	}
	else
	{
		Json->SetField(TEXT("anim_description"), MakeShared<FJsonValueNull>());
	}
	Json->SetField(TEXT("held_anim_description"), SectionHelpers::MakeHeldAnimDescriptionJson(*Section));
	Json->SetArrayField(TEXT("channels"), SectionHelpers::MakeChannelsJson(*Section, MovieScene));
	Json->SetArrayField(TEXT("auto_key_channels"), SectionHelpers::MakeAutoKeyChannelsJson(*Section));

	Json->SetObjectField(TEXT("retargeters"), SectionHelpers::MakeRetargetersJson(Sequencer, *Section));
	Json->SetObjectField(TEXT("export"), SectionHelpers::MakeExportJson(*Section));
	Json->SetObjectField(TEXT("options"), SectionHelpers::MakeOptionsJson(*Section));

	// The targets are summarized from the keys, GetTargets returns the stored data itself.
	const TSharedRef<FJsonObject> TargetsJson = MakeShared<FJsonObject>();
	TArray<int32> PoseKeyFrames;
	TArray<int32> TransformKeyFrames;
	SectionHelpers::FTargetGrid Grid;
	FString GridError;
	if (Generator && SectionHelpers::BuildTargetGrid(*Section, MovieScene, *Generator, Grid, GridError))
	{
		TArray<FMovieSceneAudioTriggerChannel*> PoseChannels;
		SectionHelpers::GatherPoseTargetChannels(*Generator, PoseChannels);
		for (const FMovieSceneAudioTriggerChannel* PoseChannel : PoseChannels)
		{
			if (!PoseChannel)
			{
				continue;
			}
			for (const FFrameNumber& KeyTime : PoseChannel->GetTimes())
			{
				const int32 FrameIndex = Grid.FindFrameIndex(KeyTime);
				if (FrameIndex != INDEX_NONE)
				{
					PoseKeyFrames.AddUnique(TickToDisplayFrame(&MovieScene, Grid.FrameNumbers[FrameIndex]));
				}
			}
		}
		if (const FMovieSceneAudioTriggerChannel* TransformChannel = Generator->GetTargetTransformChannel())
		{
			for (const FFrameNumber& KeyTime : TransformChannel->GetTimes())
			{
				const int32 FrameIndex = Grid.FindFrameIndex(KeyTime);
				if (FrameIndex != INDEX_NONE)
				{
					TransformKeyFrames.AddUnique(TickToDisplayFrame(&MovieScene, Grid.FrameNumbers[FrameIndex]));
				}
			}
		}
	}
	PoseKeyFrames.Sort();
	TransformKeyFrames.Sort();
	TargetsJson->SetNumberField(TEXT("num_pose_keys"), PoseKeyFrames.Num());
	TargetsJson->SetArrayField(TEXT("pose_key_frames"), MakeJsonIntArray(PoseKeyFrames));
	TargetsJson->SetNumberField(TEXT("num_transform_keys"), TransformKeyFrames.Num());
	TargetsJson->SetArrayField(TEXT("transform_key_frames"), MakeJsonIntArray(TransformKeyFrames));
	Json->SetObjectField(TEXT("targets"), TargetsJson);

	FString GenerationStatusError;
	const TSharedPtr<FJsonObject> GenerationJson = ParseJsonObject(GetGenerationStatus(Section), GenerationStatusError);
	if (GenerationJson.IsValid())
	{
		FString State;
		GenerationJson->TryGetStringField(TEXT("state"), State);
		GenerationJson->SetBoolField(TEXT("is_generating"), !State.IsEmpty() && State != TEXT("idle"));
		GenerationJson->SetBoolField(TEXT("auto_generate_on_change"), Section->GetAutoGenerateOnChange());
		GenerationJson->RemoveField(TEXT("section"));
		Json->SetObjectField(TEXT("generation"), GenerationJson.ToSharedRef());
	}
	else
	{
		Json->SetField(TEXT("generation"), MakeShared<FJsonValueNull>());
	}

	Json->SetStringField(TEXT("source_favorite_id"), Section->GetSourceCharacterFavoriteId().IsNone() ? FString() : Section->GetSourceCharacterFavoriteId().ToString());
	Json->SetBoolField(TEXT("has_control_rig"), FAnimGenOfflineEditorHelpers::FindPoseControlRigTrack(*Section, Sequencer) != nullptr);
	Json->SetBoolField(TEXT("is_editing"), FAnimGenOfflineControlRigAuthoring::IsEditing(Sequencer, Section->GetBindingGuid()));
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::ListPoseGeneratorClasses()
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;

	TArray<TSharedPtr<FAnimGenOfflineGeneratorPickerItem>> Items;
	GatherPoseGeneratorPickerItems(Items);
	int32 HighestPriority = MIN_int32;
	for (const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& Item : Items)
	{
		if (Item.IsValid())
		{
			HighestPriority = FMath::Max(HighestPriority, Item->Priority);
		}
	}

	TArray<TSharedPtr<FJsonValue>> PoseClassValues;
	PoseClassValues.Reserve(Items.Num());
	for (const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& Item : Items)
	{
		const UClass* GeneratorClass = Item.IsValid() ? Item->GeneratorClass.Get() : nullptr;
		const UAnimGenOfflinePoseGenerator* DefaultGenerator = GeneratorClass ? Cast<UAnimGenOfflinePoseGenerator>(GeneratorClass->GetDefaultObject()) : nullptr;
		if (!GeneratorClass || !DefaultGenerator)
		{
			continue;
		}
		const TSharedRef<FJsonObject> ClassJson = MakeShared<FJsonObject>();
		ClassJson->SetStringField(TEXT("class_path"), GeneratorClass->GetPathName());
		ClassJson->SetStringField(TEXT("display_name"), Item->DisplayName);
		ClassJson->SetBoolField(TEXT("is_default"), Item->Priority == HighestPriority);
		ClassJson->SetNumberField(TEXT("priority"), Item->Priority);
		ClassJson->SetStringField(TEXT("generation_skeletal_mesh"), Item->SkeletalMeshPath.IsNull() ? FString() : Item->SkeletalMeshPath.ToString());
		ClassJson->SetStringField(TEXT("control_rig"), Item->ControlRigAssetPath.IsNull() ? FString() : Item->ControlRigAssetPath.ToString());
		ClassJson->SetBoolField(TEXT("supports_target_poses"), DefaultGenerator->GetSupportsTargetPoses());
		ClassJson->SetBoolField(TEXT("supports_end_effectors"), DefaultGenerator->GetSupportsTargetPoses() && DefaultGenerator->GetSupportsEndEffectorTargets());
		ClassJson->SetBoolField(TEXT("supports_movement_source"), DefaultGenerator->GetSupportsMovementSource());
		ClassJson->SetBoolField(TEXT("supports_quality_levels"), DefaultGenerator->GetSupportsQualityLevels());

		// False means the class does not use the shared anim description functions. It can still have a text input of its own.
		const bool bSupportsAnimDescription = DefaultGenerator->GetSupportsAnimDescription();
		ClassJson->SetBoolField(TEXT("supports_anim_description"), bSupportsAnimDescription);
		ClassJson->SetBoolField(TEXT("supports_anim_description_keys"), DefaultGenerator->GetSupportsAnimDescriptionKeys());
		ClassJson->SetStringField(TEXT("default_anim_description"),
			bSupportsAnimDescription ? FString(DefaultGenerator->GetDefaultAnimDescription()) : FString());
		ClassJson->SetNumberField(TEXT("model_frame_rate"), DefaultGenerator->GetModelFrameRate().AsDecimal());

		// What the plugin of the generator registered for agents. The variation count and seed are the ones a new generator of the class starts with.
		SectionHelpers::SetAgentInfoFields(*ClassJson, *GeneratorClass);
		SectionHelpers::SetGeneratorChoiceFields(*ClassJson, *GeneratorClass);
		SectionHelpers::SetVariationCountFields(*ClassJson, *DefaultGenerator);
		SectionHelpers::SetSeedFields(*ClassJson, *DefaultGenerator);
		PoseClassValues.Add(MakeShared<FJsonValueObject>(ClassJson));
	}

	TArray<UClass*> TrajectoryClasses;
	SectionHelpers::GatherTrajectoryGeneratorClasses(TrajectoryClasses);
	TArray<TSharedPtr<FJsonValue>> TrajectoryClassValues;
	TrajectoryClassValues.Reserve(TrajectoryClasses.Num());
	for (const UClass* TrajectoryClass : TrajectoryClasses)
	{
		if (!TrajectoryClass)
		{
			continue;
		}
		const TSharedRef<FJsonObject> ClassJson = MakeShared<FJsonObject>();
		ClassJson->SetStringField(TEXT("class_path"), TrajectoryClass->GetPathName());
		ClassJson->SetStringField(TEXT("display_name"), SectionHelpers::GetClassDisplayName(*TrajectoryClass));
		TrajectoryClassValues.Add(MakeShared<FJsonValueObject>(ClassJson));
	}

	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetArrayField(TEXT("pose_generator_classes"), PoseClassValues);
	Json->SetArrayField(TEXT("trajectory_generator_classes"), TrajectoryClassValues);
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::SetPoseGenerator(UAnimGenOfflineGeneratorSection* Section,
	TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass, bool bUpdateCharacterMesh)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetPoseGenerator");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error, false) || !Section || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	const UClass* GeneratorClass = PoseGeneratorClass.Get();
	if (!SectionHelpers::ValidatePoseGeneratorClass(GeneratorClass, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	const FScopedTransaction Transaction(LOCTEXT("SetPoseGenerator", "Set Pose Generator"));
	bool bCharacterMeshUpdated = false;
	const UAnimGenOfflinePoseGenerator* NewGenerator = SectionHelpers::ReplacePoseGenerator(*Context.Sequencer, *Section, GeneratorClass,
		bUpdateCharacterMesh, FunctionName, &bCharacterMeshUpdated);

	// A mesh here means the character still cannot play what the new generator makes.
	const USkeletalMesh* PendingMesh = NewGenerator
		? FAnimGenOfflineEditorHelpers::GetPendingCharacterMeshForGenerator(*Context.Sequencer, *Section)
		: nullptr;
	return JsonToString(SectionHelpers::MakeGeneratorSwitchJson(*Section, Context.MovieScene, PendingMesh, bCharacterMeshUpdated));
}

UAnimGenOfflineGeneratorSection* UAnimGenOfflineScriptingSubsystem::AddGeneratedAnimationTrack(ULevelSequence* Sequence, const FString& Binding,
	TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("AddGeneratedAnimationTrack");

	FString Error;
	const TSharedPtr<ISequencer> Sequencer = OpenSequencer(Sequence, Error);
	UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
	if (!Sequencer.IsValid() || !Sequence || !MovieScene)
	{
		RaiseScriptError(FunctionName, Error.IsEmpty() ? FString(TEXT("the level sequence has no movie scene")) : Error);
		return nullptr;
	}
	if (MovieScene->IsReadOnly() || !Sequencer->IsAllowedToChange())
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the level sequence %s is read only"), *Sequence->GetPathName()));
		return nullptr;
	}

	// None gives the section the default generator, as a new character gets it. The menu entry leaves the section without one.
	const UClass* GeneratorClass = PoseGeneratorClass.Get();
	if (!GeneratorClass)
	{
		GeneratorClass = SectionHelpers::FindDefaultPoseGeneratorClass();
		if (!GeneratorClass)
		{
			RaiseScriptError(FunctionName, TEXT("no pose generator is registered. Enable a pose generator plugin, or pass PoseGeneratorClass"));
			return nullptr;
		}
	}
	FGuid BindingGuid;
	if (!SectionHelpers::ValidatePoseGeneratorClass(GeneratorClass, Error) || !SectionHelpers::ResolveBinding(*MovieScene, Binding, BindingGuid, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return nullptr;
	}
	const UClass* BindingClass = SectionHelpers::FindBindingClass(*Sequencer, *MovieScene, BindingGuid);
	if (!FAnimGenOfflineGeneratorTrackEditor::CanAddTrackToBindingClass(BindingClass))
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("the binding %s stands for a %s, which cannot take a Generated Animation track. Name the binding of an actor or of a skeletal mesh component"),
			*MovieScene->GetObjectDisplayName(BindingGuid).ToString(), BindingClass ? *BindingClass->GetName() : TEXT("missing object")));
		return nullptr;
	}

	// Adding the track refreshes the Sequencer tree inside its transaction, which must end with this call.
	RequestSelectionSyncOutsideTransaction(*Sequencer);

	SectionHelpers::FScriptingTransaction Transaction(LOCTEXT("AddGeneratedAnimationTrack", "Add Generated Animation Track"));
	UAnimGenOfflineGeneratorSection* NewSection = FAnimGenOfflineGeneratorTrackEditor::AddTrackToBinding(*MovieScene, BindingGuid, Sequencer.Get());
	if (!NewSection)
	{
		Transaction.CancelUnchanged();
		RaiseScriptError(FunctionName, TEXT("the Generated Animation track could not be added to the binding. Sequencer does not allow that track class here"));
		return nullptr;
	}
	const UAnimGenOfflinePoseGenerator* NewGenerator = SectionHelpers::ReplacePoseGenerator(*Sequencer, *NewSection, GeneratorClass, false, FunctionName);
	if (!NewGenerator || NewSection->GetPoseGenerator() != NewGenerator)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction, FString::Printf(
			TEXT("the new section did not take a pose generator of the class %s"), *GeneratorClass->GetPathName())));
		return nullptr;
	}
	return NewSection;
}

UAnimGenOfflineGeneratorSection* UAnimGenOfflineScriptingSubsystem::AddSection(UAnimGenOfflineGeneratorSection* Section, int32 StartFrame, int32 EndFrame,
	TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("AddSection");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return nullptr;
	}
	UMovieScene* MovieScene = Context.MovieScene;
	UAnimGenOfflineGeneratorTrack* Track = Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
	if (!Track)
	{
		RaiseScriptError(FunctionName,
			TEXT("the section lies on an animation mixer track. AddSection adds sections to Generated Animation tracks only, add mixer sections in Sequencer"));
		return nullptr;
	}
	FFrameNumber StartTick;
	FFrameNumber EndTick;
	if (!DisplayFrameToTick(MovieScene, StartFrame, StartTick, Error) || !DisplayFrameToTick(MovieScene, EndFrame, EndTick, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return nullptr;
	}

	// The same limits as SetSectionRange: a section ends after it starts, is no longer than a path may take and stays in reach of the tick range.
	constexpr int32 MaxSectionTick = MAX_int32 / 4;
	const double RangeSeconds = static_cast<double>(static_cast<int64>(EndTick.Value) - static_cast<int64>(StartTick.Value)) / MovieScene->GetTickResolution().AsDecimal();
	if (FMath::Abs(static_cast<int64>(StartTick.Value)) > MaxSectionTick || FMath::Abs(static_cast<int64>(EndTick.Value)) > MaxSectionTick
		|| !(RangeSeconds > 0.0) || RangeSeconds > SectionHelpers::MaxPathDurationSeconds)
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("the range %d to %d cannot be used. EndFrame must lie after StartFrame, a section may be at most %.0f seconds long and must lie between the frames -%d and %d"),
			StartFrame, EndFrame, SectionHelpers::MaxPathDurationSeconds, TickToDisplayFrame(MovieScene, FFrameNumber(MaxSectionTick)),
			TickToDisplayFrame(MovieScene, FFrameNumber(MaxSectionTick))));
		return nullptr;
	}
	const TRange<FFrameNumber> NewRange(StartTick, EndTick);

	// None continues the character with the generator class of the given section, or the default class when it has none.
	const UAnimGenOfflinePoseGenerator* SourceGenerator = Section->GetPoseGenerator();
	const UClass* GeneratorClass = PoseGeneratorClass.Get() ? PoseGeneratorClass.Get()
		: (SourceGenerator ? SourceGenerator->GetClass() : SectionHelpers::FindDefaultPoseGeneratorClass());
	if (!GeneratorClass)
	{
		RaiseScriptError(FunctionName, TEXT("no pose generator is registered. Enable a pose generator plugin, or pass PoseGeneratorClass"));
		return nullptr;
	}
	if (!SectionHelpers::ValidatePoseGeneratorClass(GeneratorClass, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return nullptr;
	}
	const UAnimGenOfflinePoseGenerator* GeneratorDefaults = Cast<UAnimGenOfflinePoseGenerator>(GeneratorClass->GetDefaultObject());
	if (!GeneratorDefaults || FAnimGenOfflineHelpers::CalcNumFramesForRange(MovieScene, NewRange, GeneratorDefaults->GetModelFrameRate()) < 1)
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the range %d to %d is too short to hold a frame of the pose generator %s"),
			StartFrame, EndFrame, *GeneratorClass->GetName()));
		return nullptr;
	}

	// Two sections of one character must not play at once, on this track or on another Generated Animation track of the binding.
	TArray<UAnimGenOfflineGeneratorSection*> CharacterSections;
	FindGeneratorSections(FindLevelSequence(Section), CharacterSections);
	TArray<FString> OverlappedRanges;
	for (const UAnimGenOfflineGeneratorSection* OtherSection : CharacterSections)
	{
		if (!OtherSection || OtherSection->GetBindingGuid() != Section->GetBindingGuid() || FindMovieScene(OtherSection) != MovieScene
			|| !OtherSection->GetRange().Overlaps(NewRange))
		{
			continue;
		}
		if (!OtherSection->HasStartFrame() || !OtherSection->HasEndFrame())
		{
			OverlappedRanges.Add(FString::Printf(TEXT("an open range (%s)"), *OtherSection->GetPathName()));
			continue;
		}
		int32 OtherStartFrame = 0;
		int32 OtherEndFrame = 0;
		FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(MovieScene, *OtherSection, OtherStartFrame, OtherEndFrame);
		OverlappedRanges.Add(FString::Printf(TEXT("%d to %d (%s)"), OtherStartFrame, OtherEndFrame, *OtherSection->GetPathName()));
	}
	if (!OverlappedRanges.IsEmpty())
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("the range %d to %d overlaps Generated Animation sections of this character: %s. Ranges end before EndFrame, so a section may start at the end frame of the one before it"),
			StartFrame, EndFrame, *FString::Join(OverlappedRanges, TEXT(", "))));
		return nullptr;
	}

	// A new section refreshes the Sequencer tree inside the transaction, which must end with this call.
	RequestSelectionSyncOutsideTransaction(*Context.Sequencer);

	SectionHelpers::FScriptingTransaction Transaction(LOCTEXT("AddSection", "Add Generated Animation Section"));
	Track->Modify();
	UAnimGenOfflineGeneratorSection* NewSection = Cast<UAnimGenOfflineGeneratorSection>(Track->CreateNewSection());
	if (!NewSection)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction, TEXT("the Generated Animation track made no new section")));
		return nullptr;
	}
	NewSection->SetRange(NewRange);
	NewSection->SetRowIndex(Section->GetRowIndex());
	Track->AddSection(*NewSection);
	FAnimGenOfflineEditorHelpers::InitializeActorOwnershipOfAddedSection(*NewSection);

	// The character keeps its retargeters, which belong to the character and not to one stretch of time.
	NewSection->GetRetargeter() = Section->GetRetargeter();
	NewSection->GetReverseRetargeter() = Section->GetReverseRetargeter();

	const UAnimGenOfflinePoseGenerator* NewGenerator = SectionHelpers::ReplacePoseGenerator(*Context.Sequencer, *NewSection, GeneratorClass, false, FunctionName);
	if (!NewGenerator || NewSection->GetPoseGenerator() != NewGenerator)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction, FString::Printf(
			TEXT("the new section did not take a pose generator of the class %s"), *GeneratorClass->GetPathName()), Context.Sequencer.Get()));
		return nullptr;
	}
	return NewSection;
}

FString UAnimGenOfflineScriptingSubsystem::GetPoseGeneratorProperties(UAnimGenOfflineGeneratorSection* Section, bool bIncludeInfo)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("GetPoseGeneratorProperties");

	FString Error;
	if (!ValidateGeneratorSection(Section, Error) || !Section)
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	const UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	if (!Generator)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeNoGeneratorError());
		return FString();
	}
	return JsonToString(SectionHelpers::MakeGeneratorObjectJson(*Generator, bIncludeInfo));
}

FString UAnimGenOfflineScriptingSubsystem::SetPoseGeneratorProperties(UAnimGenOfflineGeneratorSection* Section, const FString& PropertiesJson)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetPoseGeneratorProperties");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	if (!Generator)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeNoGeneratorError());
		return FString();
	}

	TArray<FClampedPropertyValue> ClampedValues;
	const TSharedPtr<FJsonObject> Values = SectionHelpers::ParseGeneratorProperties(*Generator, PropertiesJson, Error, &ClampedValues);
	if (!Values.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	// Every property the call names with the value it holds before the call, so a script can report the old and the new value.
	TArray<FName> AppliedProperties;
	const TSharedRef<FJsonObject> PreviousValues = MakeShared<FJsonObject>();
	SectionHelpers::GetNamedPropertyValues(*Generator, *Values, AppliedProperties, *PreviousValues);

	SectionHelpers::FScriptingTransaction Transaction(LOCTEXT("SetPoseGeneratorProperties", "Set Pose Generator Properties"));
	Section->Modify();
	TArray<FName> ChangedProperties;
	if (!SectionHelpers::ImportGeneratorProperties(*Generator, *Values, ChangedProperties, Error))
	{
		// The import restores only the named values, while a value it applied can have made the generator change others.
		RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction, Error, Context.Sequencer.Get()));
		return FString();
	}

	// The import only notifies the generator, so the section is told here that one of its inputs changed.
	if (!ChangedProperties.IsEmpty())
	{
		const bool bChannelsChanged = ChangedProperties.Contains(UAnimGenOfflinePoseGenerator::GetMovementSourcePropertyName());
		SectionHelpers::NotifySectionEdited(*Context.Sequencer, *Section, bChannelsChanged);
	}
	else
	{
		Transaction.CancelUnchanged();
	}

	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetArrayField(TEXT("changed"), MakeJsonNameArray(ChangedProperties));
	Json->SetArrayField(TEXT("applied"), MakeJsonNameArray(AppliedProperties));
	Json->SetObjectField(TEXT("previous"), PreviousValues);
	Json->SetArrayField(TEXT("clamped"), MakeClampedValuesJson(ClampedValues));
	Json->SetBoolField(TEXT("needs_regenerate"), Section->GetNeedsRegenerate());
	Json->SetObjectField(TEXT("properties"), ExportPropertiesToJson(Generator));
	SectionHelpers::SetStatusWarningsField(*Json, *Section);
	return JsonToString(Json);
}

UAnimGenOfflineTrajectoryGenerator* UAnimGenOfflineScriptingSubsystem::SetTrajectoryGenerator(UAnimGenOfflineGeneratorSection* Section,
	TSubclassOf<UAnimGenOfflineTrajectoryGenerator> TrajectoryGeneratorClass)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetTrajectoryGenerator");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.Sequencer.IsValid()
		|| !SectionHelpers::ValidateTrajectoryGeneratorClass(TrajectoryGeneratorClass.Get(), Error))
	{
		RaiseScriptError(FunctionName, Error);
		return nullptr;
	}

	// The trajectory generator only matters once it runs, so replacing it does not outdate the animation.
	const FScopedAutoGenerateSuppression AutoGenerateSuppression;
	const FScopedTransaction Transaction(LOCTEXT("SetTrajectoryGenerator", "Set Trajectory Generator"));
	Section->Modify();
	UAnimGenOfflineTrajectoryGenerator* NewGenerator = TrajectoryGeneratorClass.Get()
		? NewObject<UAnimGenOfflineTrajectoryGenerator>(Section, TrajectoryGeneratorClass.Get(), NAME_None, RF_Transactional)
		: nullptr;
	Section->SetTrajectoryGenerator(NewGenerator, true);
	return NewGenerator;
}

FString UAnimGenOfflineScriptingSubsystem::GetTrajectoryGeneratorProperties(UAnimGenOfflineGeneratorSection* Section, bool bIncludeInfo)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("GetTrajectoryGeneratorProperties");

	FString Error;
	if (!ValidateGeneratorSection(Section, Error) || !Section)
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	const UAnimGenOfflineTrajectoryGenerator* TrajectoryGenerator = Section->GetTrajectoryGenerator();
	if (!TrajectoryGenerator)
	{
		RaiseScriptError(FunctionName, TEXT("the section has no trajectory generator. Call SetTrajectoryGenerator with a class from ListPoseGeneratorClasses first"));
		return FString();
	}
	return JsonToString(SectionHelpers::MakeGeneratorObjectJson(*TrajectoryGenerator, bIncludeInfo));
}

FString UAnimGenOfflineScriptingSubsystem::SetTrajectoryGeneratorProperties(UAnimGenOfflineGeneratorSection* Section, const FString& PropertiesJson)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetTrajectoryGeneratorProperties");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.MovieScene)
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	UAnimGenOfflineTrajectoryGenerator* TrajectoryGenerator = Section->GetTrajectoryGenerator();
	if (!TrajectoryGenerator)
	{
		RaiseScriptError(FunctionName, TEXT("the section has no trajectory generator. Call SetTrajectoryGenerator with a class from ListPoseGeneratorClasses first"));
		return FString();
	}

	TArray<FClampedPropertyValue> ClampedValues;
	const TSharedPtr<FJsonObject> Values = SectionHelpers::ParseGeneratorProperties(*TrajectoryGenerator, PropertiesJson, Error, &ClampedValues);
	if (!Values.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	// Values beyond the limits of the generator are refused on a copy, so the generator never holds values it cannot run with.
	UAnimGenOfflineTrajectoryGenerator* PreviewGenerator = DuplicateObject<UAnimGenOfflineTrajectoryGenerator>(TrajectoryGenerator, GetTransientPackage());
	TArray<FName> PreviewChanges;
	if (!PreviewGenerator || !SectionHelpers::ImportGeneratorProperties(*PreviewGenerator, *Values, PreviewChanges, Error)
		|| !SectionHelpers::CheckTrajectoryLimits(*PreviewGenerator, *Context.MovieScene, *Section, Error))
	{
		RaiseScriptError(FunctionName, Error.IsEmpty() ? FString(TEXT("the trajectory generator could not be copied to check the values")) : Error);
		return FString();
	}

	TArray<FName> AppliedProperties;
	const TSharedRef<FJsonObject> PreviousValues = MakeShared<FJsonObject>();
	SectionHelpers::GetNamedPropertyValues(*TrajectoryGenerator, *Values, AppliedProperties, *PreviousValues);

	const FScopedAutoGenerateSuppression AutoGenerateSuppression;
	SectionHelpers::FScriptingTransaction Transaction(LOCTEXT("SetTrajectoryGeneratorProperties", "Set Trajectory Generator Properties"));
	TrajectoryGenerator->SetFlags(RF_Transactional);
	TArray<FName> ChangedProperties;
	const bool bImported = SectionHelpers::ImportGeneratorProperties(*TrajectoryGenerator, *Values, ChangedProperties, Error);
	if (!bImported || ChangedProperties.IsEmpty())
	{
		Transaction.CancelUnchanged();
	}
	if (!bImported)
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetArrayField(TEXT("changed"), MakeJsonNameArray(ChangedProperties));
	Json->SetArrayField(TEXT("applied"), MakeJsonNameArray(AppliedProperties));
	Json->SetObjectField(TEXT("previous"), PreviousValues);
	Json->SetArrayField(TEXT("clamped"), MakeClampedValuesJson(ClampedValues));
	Json->SetObjectField(TEXT("properties"), ExportPropertiesToJson(TrajectoryGenerator));
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::GenerateTrajectory(UAnimGenOfflineGeneratorSection* Section,
	TSubclassOf<UAnimGenOfflineTrajectoryGenerator> TrajectoryGeneratorClass,
	const FString& PropertiesJson)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("GenerateTrajectory");

	SectionHelpers::FSectionContext Context;
	FString Error;
	UClass* RequestedClass = TrajectoryGeneratorClass.Get();
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid()
		|| !SectionHelpers::ValidateTrajectoryGeneratorClass(RequestedClass, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	// The generator that will run is prepared on a copy, so a call that fails here leaves the section as it was.
	UAnimGenOfflineTrajectoryGenerator* CurrentGenerator = Section->GetTrajectoryGenerator();
	const bool bReplaceGenerator = RequestedClass && (!CurrentGenerator || CurrentGenerator->GetClass() != RequestedClass);
	UAnimGenOfflineTrajectoryGenerator* PreparedGenerator = nullptr;
	if (RequestedClass && bReplaceGenerator)
	{
		PreparedGenerator = NewObject<UAnimGenOfflineTrajectoryGenerator>(Section, RequestedClass, NAME_None, RF_Transactional);
	}
	else if (CurrentGenerator)
	{
		PreparedGenerator = DuplicateObject<UAnimGenOfflineTrajectoryGenerator>(CurrentGenerator, GetTransientPackage());
	}
	if (!PreparedGenerator)
	{
		TArray<UClass*> Classes;
		SectionHelpers::GatherTrajectoryGeneratorClasses(Classes);
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("the section has no trajectory generator. Pass TrajectoryGeneratorClass, one of: %s. Or use SetCharacterPath to give world points"),
			*SectionHelpers::JoinClassPaths(Classes)));
		return FString();
	}
	TSharedPtr<FJsonObject> Values;
	TArray<FName> ChangedProperties;
	TArray<FClampedPropertyValue> ClampedValues;
	if (!PropertiesJson.TrimStartAndEnd().IsEmpty())
	{
		Values = SectionHelpers::ParseGeneratorProperties(*PreparedGenerator, PropertiesJson, Error, &ClampedValues);
		if (!Values.IsValid() || !SectionHelpers::ImportGeneratorProperties(*PreparedGenerator, *Values, ChangedProperties, Error))
		{
			RaiseScriptError(FunctionName, Error);
			return FString();
		}
	}
	if (!SectionHelpers::CheckTrajectoryLimits(*PreparedGenerator, *Context.MovieScene, *Section, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	if (!PreparedGenerator->IsReadyToGenerateTrajectory())
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("the trajectory generator %s is not ready to generate. Set its required properties first, see GetTrajectoryGeneratorProperties"),
			*PreparedGenerator->GetClass()->GetName()));
		return FString();
	}

	// A new spline actor refreshes the Sequencer tree inside the transaction, which must end with this call.
	RequestSelectionSyncOutsideTransaction(*Context.Sequencer);

	// What the checks above cannot foresee still fails inside the generator, after the first write. The call is then rolled back.
	SectionHelpers::FScriptingTransaction Transaction(LOCTEXT("GenerateTrajectory", "Generate Trajectory"));
	Section->Modify();
	if (bReplaceGenerator)
	{
		Section->SetTrajectoryGenerator(PreparedGenerator, true);
	}
	else if (CurrentGenerator && Values.IsValid())
	{
		CurrentGenerator->SetFlags(RF_Transactional);
		if (!SectionHelpers::ImportGeneratorProperties(*CurrentGenerator, *Values, ChangedProperties, Error))
		{
			RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction, Error));
			return FString();
		}
	}

	if (!SectionHelpers::RunTrajectoryGenerator(*Context.Sequencer, *Section, nullptr, Error))
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction, Error, Context.Sequencer.Get()));
		return FString();
	}
	const TSharedPtr<FJsonObject> Json = SectionHelpers::MakeCharacterPathJson(*Context.Sequencer, *Section, *Context.MovieScene, 0, Error);
	if (!Json.IsValid())
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction,
			FString::Printf(TEXT("the generated trajectory could not be read back. %s"), *Error), Context.Sequencer.Get()));
		return FString();
	}
	SectionHelpers::UpdateTargetsAfterPathChange(*Context.Sequencer, *Section, *Context.MovieScene, *Json);
	Json->SetArrayField(TEXT("clamped"), MakeClampedValuesJson(ClampedValues));
	return JsonToString(Json.ToSharedRef());
}

FString UAnimGenOfflineScriptingSubsystem::SetCharacterPath(UAnimGenOfflineGeneratorSection* Section,
	const TArray<FVector>& WorldPoints,
	float Speed,
	bool bFaceAlongPath,
	float FacingYawOffset,
	float CornerRadius,
	float AccelerationSeconds,
	float DecelerationSeconds,
	float HoldSecondsAtEnd,
	bool bClearTargetKeys,
	float TurnAngleAtStart,
	float TurnSecondsAtStart,
	float TurnAngleAtEnd,
	float TurnSecondsAtEnd)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetCharacterPath");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	const float Numbers[] = {Speed, FacingYawOffset, CornerRadius, AccelerationSeconds, DecelerationSeconds, HoldSecondsAtEnd};
	bool bNumbersAreFinite = true;
	for (const float Number : Numbers)
	{
		bNumbersAreFinite &= FMath::IsFinite(Number);
	}
	if (!bNumbersAreFinite || Speed < 0.0f || CornerRadius < 0.0f || AccelerationSeconds < 0.0f || DecelerationSeconds < 0.0f || HoldSecondsAtEnd < 0.0f)
	{
		RaiseScriptError(FunctionName,
			TEXT("Speed, FacingYawOffset, CornerRadius, AccelerationSeconds, DecelerationSeconds and HoldSecondsAtEnd must be numbers, and all but FacingYawOffset must not be negative"));
		return FString();
	}
	for (int32 PointIndex = 0; PointIndex < WorldPoints.Num(); ++PointIndex)
	{
		if (!SectionHelpers::IsUsableLocation(WorldPoints[PointIndex]))
		{
			RaiseScriptError(FunctionName, FString::Printf(
				TEXT("world point %d is not a usable location. Every coordinate must be a number between -%.0f and %.0f cm"),
				PointIndex, SectionHelpers::MaxWorldCoordinate, SectionHelpers::MaxWorldCoordinate));
			return FString();
		}
	}

	UAnimGenOfflineWaypointTrajectoryGenerator* PathGenerator = NewObject<UAnimGenOfflineWaypointTrajectoryGenerator>(GetTransientPackage());
	PathGenerator->SetWaypoints(WorldPoints, true);
	PathGenerator->SetSpeed(Speed);
	PathGenerator->SetFacing(bFaceAlongPath, FacingYawOffset);
	PathGenerator->SetCornerRadius(CornerRadius);
	PathGenerator->SetSpeedProfile(AccelerationSeconds, DecelerationSeconds, HoldSecondsAtEnd);
	PathGenerator->SetTurns(TurnAngleAtStart, TurnSecondsAtStart, TurnAngleAtEnd, TurnSecondsAtEnd);

	// The generator has the one set of limits, and its check runs here, before the section changes and before a spline is spawned.
	const double SectionSeconds = FAnimGenOfflineHelpers::GetSectionDurationSeconds(Context.MovieScene, *Section);
	FString LimitReason;
	if (!PathGenerator->CheckLimits(SectionSeconds, LimitReason))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the path cannot be set. %s"), *LimitReason));
		return FString();
	}
	const double PathLength = WorldPoints.Num() < 2 ? 0.0 : PathGenerator->CalcPathLength();
	if (!(PathLength > UE_DOUBLE_KINDA_SMALL_NUMBER))
	{
		RaiseScriptError(FunctionName, TEXT("WorldPoints needs at least two different world locations in cm"));
		return FString();
	}
	// The generator decides what counts as a speed, so a tiny Speed keeps the section duration here as it does there.
	const bool bUsesSpeed = PathGenerator->UsesSpeed();
	const double PathSeconds = bUsesSpeed ? PathGenerator->CalcDuration() : SectionSeconds;
	if (!bUsesSpeed && SectionSeconds <= static_cast<double>(HoldSecondsAtEnd))
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("with Speed zero the path takes the %.2f seconds of the section, which HoldSecondsAtEnd %.2f uses up. Pass a Speed, or a shorter hold"),
			SectionSeconds, HoldSecondsAtEnd));
		return FString();
	}

	// A speed resizes the section to the time the path takes. Target keys behind the new end would lose their section, so the
	// call is refused before anything changes and names them, unless it clears the target keys anyway.
	UAnimGenOfflinePoseGenerator* PoseGenerator = Section->GetPoseGenerator();
	if (PoseGenerator && bUsesSpeed && !bClearTargetKeys)
	{
		SectionHelpers::FTargetGrid NewGrid;
		TArray<int32> OutsidePoseFrames;
		TArray<int32> OutsideTransformFrames;
		const TRange<FFrameNumber> NewRange = FAnimGenOfflineHelpers::CalcSectionRange(Context.MovieScene, Section->GetInclusiveStartFrame(), PathSeconds);
		SectionHelpers::BuildTargetGridForRange(*Context.MovieScene, *PoseGenerator, NewRange, NewGrid);
		SectionHelpers::FindTargetKeysOutsideGrid(*PoseGenerator, *Context.MovieScene, NewGrid, FFrameNumber(0), OutsidePoseFrames, OutsideTransformFrames);
		if (!OutsidePoseFrames.IsEmpty() || !OutsideTransformFrames.IsEmpty())
		{
			RaiseScriptError(FunctionName, FString::Printf(
				TEXT("the path takes %.2f seconds, which ends the section at frame %d, but target keys lie behind that: pose targets at frames %s, target transforms at frames %s. Remove them with RemoveTargetKeys first, pass bClearTargetKeys true (clear_target_keys=True in Python), or pass a lower Speed or Speed zero to keep the section duration"),
				PathSeconds, TickToDisplayFrame(Context.MovieScene, NewRange.GetUpperBoundValue()),
				*SectionHelpers::JoinFrames(OutsidePoseFrames), *SectionHelpers::JoinFrames(OutsideTransformFrames)));
			return FString();
		}
	}

	// A new spline actor refreshes the Sequencer tree inside the transaction, which must end with this call.
	RequestSelectionSyncOutsideTransaction(*Context.Sequencer);

	const TRange<FFrameNumber> PreviousRange = Section->GetRange();
	SectionHelpers::FScriptingTransaction Transaction(LOCTEXT("SetCharacterPath", "Set Character Path"));
	Section->Modify();
	if (!SectionHelpers::RunTrajectoryGenerator(*Context.Sequencer, *Section, PathGenerator, Error))
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction, Error, Context.Sequencer.Get()));
		return FString();
	}

	// The targets were authored for the path that was replaced, so the caller can have them go with it, as drawing a spline offers.
	// A shorter path ends the section earlier, so the rig keys go over the old and the new range together.
	TArray<int32> ClearedPoseFrames;
	TArray<int32> ClearedTransformFrames;
	FAnimGenOfflineClearedTargetKeys ClearedKeys;
	if (bClearTargetKeys)
	{
		if (PoseGenerator)
		{
			// A grid without frames holds no key, so every target key is listed.
			const SectionHelpers::FTargetGrid EmptyGrid{};
			SectionHelpers::FindTargetKeysOutsideGrid(*PoseGenerator, *Context.MovieScene, EmptyGrid, FFrameNumber(0), ClearedPoseFrames, ClearedTransformFrames);
		}
		const FScopedControlRigPoseSource PoseSource(*Context.Sequencer, Section->GetBindingGuid(), EControlRigPoseSource::Current);
		ClearedKeys = ClearTargetKeysForNewPath(*Context.MovieScene, *Section, true, TRange<FFrameNumber>::Hull(PreviousRange, Section->GetRange()));
		SectionHelpers::NotifySectionEdited(*Context.Sequencer, *Section);
	}

	const TSharedPtr<FJsonObject> Json = SectionHelpers::MakeCharacterPathJson(*Context.Sequencer, *Section, *Context.MovieScene, 0, Error);
	if (!Json.IsValid())
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction,
			FString::Printf(TEXT("the new path could not be read back. %s"), *Error), Context.Sequencer.Get()));
		return FString();
	}
	SectionHelpers::UpdateTargetsAfterPathChange(*Context.Sequencer, *Section, *Context.MovieScene, *Json);
	if (bClearTargetKeys)
	{
		Json->SetNumberField(TEXT("num_removed_target_keys"), ClearedKeys.NumTargetTransformKeys + ClearedKeys.NumPoseTargetKeys);
		Json->SetArrayField(TEXT("removed_pose_target_frames"), MakeJsonIntArray(ClearedPoseFrames));
		Json->SetArrayField(TEXT("removed_transform_target_frames"), MakeJsonIntArray(ClearedTransformFrames));
		Json->SetNumberField(TEXT("num_removed_control_rig_keys"), ClearedKeys.NumControlRigKeys);
	}
	return JsonToString(Json.ToSharedRef());
}

FString UAnimGenOfflineScriptingSubsystem::GetCharacterPath(UAnimGenOfflineGeneratorSection* Section, int32 SampleEveryFrames)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("GetCharacterPath");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, false, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	const TSharedPtr<FJsonObject> Json = SectionHelpers::MakeCharacterPathJson(*Context.Sequencer, *Section, *Context.MovieScene, SampleEveryFrames, Error);
	if (!Json.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	return JsonToString(Json.ToSharedRef());
}

void UAnimGenOfflineScriptingSubsystem::SetMovementSource(UAnimGenOfflineGeneratorSection* Section, EAnimGenOfflineMovementSource MovementSource)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetMovementSource");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return;
	}
	UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	if (!Generator)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeNoGeneratorError());
		return;
	}
	if (!Generator->GetSupportsMovementSource() || !Generator->CanSelectMovementSource())
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the pose generator %s has no selectable movement source, see supports_movement_source in DescribeSection"),
			*Generator->GetClass()->GetName()));
		return;
	}
	if (MovementSource != EAnimGenOfflineMovementSource::Sequencer && MovementSource != EAnimGenOfflineMovementSource::GeneratedAnimation)
	{
		RaiseScriptError(FunctionName, TEXT("MovementSource must be Sequencer or GeneratedAnimation"));
		return;
	}
	if (Generator->GetMovementSource() == MovementSource)
	{
		return;
	}

	SectionHelpers::FScriptingTransaction Transaction(LOCTEXT("SetMovementSource", "Set Movement Source"));
	Section->Modify();
	if (!SectionHelpers::ApplyMovementSource(*Generator, MovementSource, Error))
	{
		Transaction.CancelUnchanged();
		RaiseScriptError(FunctionName, Error);
		return;
	}
	SectionHelpers::NotifySectionEdited(*Context.Sequencer, *Section, true);
}

void UAnimGenOfflineScriptingSubsystem::SetRetargeters(UAnimGenOfflineGeneratorSection* Section, UIKRetargeter* ForwardRetargeter, UIKRetargeter* ReverseRetargeter)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetRetargeters");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return;
	}
	const bool bForwardChanged = Section->GetRetargeter().ToSoftObjectPath() != FSoftObjectPath(ForwardRetargeter);
	const bool bReverseChanged = Section->GetReverseRetargeter().ToSoftObjectPath() != FSoftObjectPath(ReverseRetargeter);
	if (!bForwardChanged && !bReverseChanged)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetRetargeters", "Set Retargeters"));
	Section->Modify();
	Section->GetRetargeter() = ForwardRetargeter;
	Section->GetReverseRetargeter() = ReverseRetargeter;
	const FName ChangedPropertyNames[] = { UAnimGenOfflineGeneratorSection::GetRetargeterPropertyName(), UAnimGenOfflineGeneratorSection::GetReverseRetargeterPropertyName() };
	const bool bPropertyChanged[] = { bForwardChanged, bReverseChanged };
	for (int32 PropertyIndex = 0; PropertyIndex < UE_ARRAY_COUNT(ChangedPropertyNames); ++PropertyIndex)
	{
		FProperty* Property = FindFProperty<FProperty>(UAnimGenOfflineGeneratorSection::StaticClass(), ChangedPropertyNames[PropertyIndex]);
		if (Property && bPropertyChanged[PropertyIndex])
		{
			FPropertyChangedEvent PropertyChangedEvent(Property, EPropertyChangeType::ValueSet);
			Section->PostEditChangeProperty(PropertyChangedEvent);
		}
	}
	SectionHelpers::NotifySectionEdited(*Context.Sequencer, *Section);
}

FString UAnimGenOfflineScriptingSubsystem::CreateRetargeterAssets(UAnimGenOfflineGeneratorSection* Section, const FString& FolderPath)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("CreateRetargeterAssets");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	if (!Section->GetPoseGenerator())
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeNoGeneratorError());
		return FString();
	}

	FString TrimmedFolder = FolderPath.TrimStartAndEnd();
	TrimmedFolder.RemoveFromEnd(TEXT("/"));
	FText PathError;
	if (!FPackageName::IsValidLongPackageName(TrimmedFolder, false, &PathError))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("%s is not a valid content folder. %s Use a path such as /Game/Characters/Retargeting"),
			*FolderPath, *PathError.ToString()));
		return FString();
	}
	if (!Section->GetRetargeter().IsNull() && !Section->GetReverseRetargeter().IsNull())
	{
		RaiseScriptError(FunctionName,
			TEXT("the section already has a forward and a reverse retargeter asset. Call SetRetargeters(Section, None, None) first to start from the automatic ones"));
		return FString();
	}
	const FAnimGenOfflineRetargetPair* RetargetPair = GetRetargetPairForSection(*Section, *Context.Sequencer);
	if (!RetargetPair || !RetargetPair->bIsValid)
	{
		RaiseScriptError(FunctionName, RetargetPair
			? FString::Printf(TEXT("no automatic retargeters could be built for the character. %s"), *RetargetPair->FailureReason.ToString())
			: FString(TEXT("the character needs no retargeters, its skeleton is compatible with the skeleton of the pose generator")));
		return FString();
	}

	// The assets are assigned only once all of them exist, so a call that fails leaves the section and the folder as they were.
	SectionHelpers::FScriptingTransaction Transaction(LOCTEXT("CreateRetargeterAssets", "Create Auto-Generated Retargeter Assets"));
	FScopedLogCapture LogCapture;
	if (!CreateAutoGeneratedRetargeterAssets(*Section, *Context.Sequencer, TrimmedFolder))
	{
		Transaction.CancelUnchanged();
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("the retargeter assets could not be created, so the section keeps its retargeters and no asset was left in %s. Check that folder and call again. %s"),
			*TrimmedFolder, *LogCapture.GetSummary()));
		return FString();
	}
	SectionHelpers::NotifySectionEdited(*Context.Sequencer, *Section);
	return JsonToString(SectionHelpers::MakeRetargetersJson(*Context.Sequencer, *Section));
}

FString UAnimGenOfflineScriptingSubsystem::SetExportSettings(UAnimGenOfflineGeneratorSection* Section, const FString& SettingsJson)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetExportSettings");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error, false) || !Section || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	const TSharedPtr<FJsonObject> Settings = ParseJsonObject(SettingsJson, Error);
	if (!Settings.IsValid())
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("SettingsJson is not a JSON object of the settings to change, such as {\"start_at_origin\": false}. %s"), *Error));
		return FString();
	}

	// Only the settings the object names change. The keys are the ones the result and DescribeSection report.
	TOptional<bool> IncludeInBatchExport;
	TOptional<bool> StartAtOrigin;
	TOptional<FString> OutputObjectPath;
	for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Settings->Values)
	{
		const FString Key(*Pair.Key);
		const TSharedPtr<FJsonValue>& Value = Pair.Value;
		const bool bIsBatchKey = Key.Equals(TEXT("include_in_batch_export"), ESearchCase::IgnoreCase);
		if (bIsBatchKey || Key.Equals(TEXT("start_at_origin"), ESearchCase::IgnoreCase))
		{
			bool bValue = false;
			if (!Value.IsValid() || Value->Type != EJson::Boolean || !Value->TryGetBool(bValue))
			{
				RaiseScriptError(FunctionName, FString::Printf(TEXT("%s expects true or false"), *Key));
				return FString();
			}
			(bIsBatchKey ? IncludeInBatchExport : StartAtOrigin) = bValue;
		}
		else if (Key.Equals(TEXT("output_asset_path"), ESearchCase::IgnoreCase) || Key.Equals(TEXT("output_asset"), ESearchCase::IgnoreCase))
		{
			FString PathText;
			if (Value.IsValid() && !Value->IsNull() && !Value->TryGetString(PathText))
			{
				RaiseScriptError(FunctionName, FString::Printf(TEXT("%s expects an asset path such as /Game/Animations/Walk, or null to clear it"), *Key));
				return FString();
			}
			PathText.TrimStartAndEndInline();
			FString ObjectPath;
			const bool bClear = PathText.IsEmpty() || PathText.Equals(TEXT("None"), ESearchCase::IgnoreCase);
			if (!bClear && !ResolveAnimSequenceExportPath(PathText, false, ObjectPath, Error))
			{
				RaiseScriptError(FunctionName, Error);
				return FString();
			}
			if (OutputObjectPath.IsSet() && OutputObjectPath.GetValue() != ObjectPath)
			{
				RaiseScriptError(FunctionName, TEXT("output_asset and output_asset_path name different assets. Pass one of them"));
				return FString();
			}
			OutputObjectPath = ObjectPath;
		}
		else if (!Key.Equals(TEXT("output_asset_name"), ESearchCase::IgnoreCase) && !Key.Equals(TEXT("can_export"), ESearchCase::IgnoreCase))
		{
			RaiseScriptError(FunctionName, FString::Printf(
				TEXT("there is no export setting named %s. The settings are include_in_batch_export, start_at_origin and output_asset_path"),
				*Key.Left(SectionHelpers::MaxNumQuotedTextCharacters)));
			return FString();
		}
	}

	const bool bChangesBatchExport = IncludeInBatchExport.IsSet() && IncludeInBatchExport.GetValue() != Section->GetIncludeInBatchExport();
	const bool bChangesStartAtOrigin = StartAtOrigin.IsSet() && StartAtOrigin.GetValue() != Section->GetExportStartAtOrigin();
	const bool bChangesOutputAsset = OutputObjectPath.IsSet() && (OutputObjectPath.GetValue() != Section->GetOutputAssetPath()
		|| (Section->GetExportOutputAssetPath().IsNull() ? FString() : Section->GetExportOutputAssetPath().ToString()) != OutputObjectPath.GetValue());
	if (!bChangesBatchExport && !bChangesStartAtOrigin && !bChangesOutputAsset)
	{
		return JsonToString(SectionHelpers::MakeExportJson(*Section));
	}

	// Export settings are no generation input, so the edit must not outdate the animation.
	const FScopedAutoGenerateSuppression AutoGenerateSuppression;
	const FScopedTransaction Transaction(LOCTEXT("SetExportSettings", "Set Export Settings"));
	Section->Modify();
	if (bChangesBatchExport)
	{
		Section->SetIncludeInBatchExport(IncludeInBatchExport.GetValue());
	}
	if (bChangesStartAtOrigin)
	{
		Section->SetStartAtOrigin(StartAtOrigin.GetValue());
	}
	if (bChangesOutputAsset)
	{
		Section->SetExportOutputAssetPath(OutputObjectPath.GetValue().IsEmpty() ? FSoftObjectPath() : FSoftObjectPath(OutputObjectPath.GetValue()));
	}
	Section->MarkAsChanged();
	Context.Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	return JsonToString(SectionHelpers::MakeExportJson(*Section));
}

FString UAnimGenOfflineScriptingSubsystem::SetSectionRange(UAnimGenOfflineGeneratorSection* Section, int32 StartFrame, int32 EndFrame)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetSectionRange");

	SectionHelpers::FSectionContext Context;
	FString Error;
	FFrameNumber StartTick;
	FFrameNumber EndTick;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error, false) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid()
		|| !DisplayFrameToTick(Context.MovieScene, StartFrame, StartTick, Error) || !DisplayFrameToTick(Context.MovieScene, EndFrame, EndTick, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	if (EndFrame <= StartFrame)
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("EndFrame %d must lie after StartFrame %d. The section covers StartFrame up to but without EndFrame"),
			EndFrame, StartFrame));
		return FString();
	}

	return SectionHelpers::ApplySectionRange(FunctionName, Context, *Section, TRange<FFrameNumber>(StartTick, EndTick));
}

FString UAnimGenOfflineScriptingSubsystem::SetSectionDuration(UAnimGenOfflineGeneratorSection* Section, float DurationSeconds)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetSectionDuration");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error, false) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	if (!FMath::IsFinite(DurationSeconds) || !(DurationSeconds > 0.0f) || static_cast<double>(DurationSeconds) > SectionHelpers::MaxPathDurationSeconds)
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("DurationSeconds must be a number above zero and at most %.0f seconds"),
			SectionHelpers::MaxPathDurationSeconds));
		return FString();
	}
	if (!Section->HasStartFrame())
	{
		RaiseScriptError(FunctionName, TEXT("the section has no start frame to keep. Give it a start and an end frame with SetSectionRange first"));
		return FString();
	}

	// The end is found the way the path functions find it, so a duration means the same section length everywhere.
	const TRange<FFrameNumber> NewRange = FAnimGenOfflineHelpers::CalcSectionRange(Context.MovieScene, Section->GetInclusiveStartFrame(),
		static_cast<double>(DurationSeconds));
	if (!NewRange.HasLowerBound() || !NewRange.HasUpperBound() || NewRange.GetUpperBoundValue() <= NewRange.GetLowerBoundValue())
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("DurationSeconds %g is shorter than one tick of the sequence"), DurationSeconds));
		return FString();
	}
	return SectionHelpers::ApplySectionRange(FunctionName, Context, *Section, NewRange);
}

FString UAnimGenOfflineScriptingSubsystem::SetSectionOptions(UAnimGenOfflineGeneratorSection* Section, const FString& OptionsJson)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetSectionOptions");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error, false) || !Section || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	const TSharedPtr<FJsonObject> Options = ParseJsonObject(OptionsJson, Error);
	if (!Options.IsValid())
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("OptionsJson is not a JSON object of the options to change, such as {\"auto_generate_on_change\": false}. %s"), *Error));
		return FString();
	}

	// Only the options the object names change. The keys are the ones the result and DescribeSection report.
	TOptional<bool> AutoGenerateOnChange;
	const TSharedRef<FJsonObject> PropertyValues = MakeShared<FJsonObject>();
	const FString FootContactsPropertyName = UAnimGenOfflineGeneratorSection::GetShowFootContactsPropertyName().ToString();
	const FString RetargetDebugPropertyName = UAnimGenOfflineGeneratorSection::GetShowRetargetDebugPropertyName().ToString();
	const FString PriorityPropertyName = SectionHelpers::MixedAnimationPriorityPropertyName.ToString();
	const FString TargetPropertyName = SectionHelpers::MixedAnimationTargetPropertyName.ToString();
	FString Key;
	for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Options->Values)
	{
		Key = *Pair.Key;
		const TSharedPtr<FJsonValue>& Value = Pair.Value;
		const bool bIsAutoGenerateKey = Key.Equals(TEXT("auto_generate_on_change"), ESearchCase::IgnoreCase);
		const bool bIsFootContactsKey = Key.Equals(TEXT("show_foot_contacts"), ESearchCase::IgnoreCase);
		if (bIsAutoGenerateKey || bIsFootContactsKey || Key.Equals(TEXT("show_retarget_debug"), ESearchCase::IgnoreCase))
		{
			bool bValue = false;
			if (!Value.IsValid() || Value->Type != EJson::Boolean || !Value->TryGetBool(bValue))
			{
				RaiseScriptError(FunctionName, FString::Printf(TEXT("%s expects true or false"), *Key));
				return FString();
			}
			if (bIsAutoGenerateKey)
			{
				AutoGenerateOnChange = bValue;
			}
			else
			{
				PropertyValues->SetBoolField(bIsFootContactsKey ? FootContactsPropertyName : RetargetDebugPropertyName, bValue);
			}
		}
		else if (Key.Equals(TEXT("mixed_animation_priority"), ESearchCase::IgnoreCase))
		{
			double Priority = 0.0;
			if (!Value.IsValid() || Value->Type != EJson::Number || !Value->TryGetNumber(Priority) || !FMath::IsFinite(Priority)
				|| Priority != FMath::RoundToDouble(Priority) || FMath::Abs(Priority) > static_cast<double>(MAX_int32))
			{
				RaiseScriptError(FunctionName, TEXT("mixed_animation_priority expects a whole number"));
				return FString();
			}
			PropertyValues->SetNumberField(PriorityPropertyName, Priority);
		}
		else if (Key.Equals(TEXT("mixed_animation_target"), ESearchCase::IgnoreCase))
		{
			if (!Value.IsValid() || Value->Type != EJson::Object)
			{
				RaiseScriptError(FunctionName,
					TEXT("mixed_animation_target expects a JSON object as DescribeSection reports it under options, where _structType names the target struct"));
				return FString();
			}
			PropertyValues->SetField(TargetPropertyName, Value);
		}
		else
		{
			RaiseScriptError(FunctionName, FString::Printf(
				TEXT("there is no section option named %s. The options are auto_generate_on_change, show_foot_contacts, show_retarget_debug, mixed_animation_priority and mixed_animation_target"),
				*Key.Left(SectionHelpers::MaxNumQuotedTextCharacters)));
			return FString();
		}
	}

	TArray<FName> ChangedProperties;
	if (!PropertyValues->Values.IsEmpty() && !ValidatePropertiesJson(Section, *PropertyValues, Error, CPF_Edit, &ChangedProperties))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	const bool bChangesAutoGenerate = AutoGenerateOnChange.IsSet() && AutoGenerateOnChange.GetValue() != Section->GetAutoGenerateOnChange();
	if (!bChangesAutoGenerate && ChangedProperties.IsEmpty())
	{
		return JsonToString(SectionHelpers::MakeOptionsJson(*Section));
	}

	// None of the options is an input of the generation, so the edit must not outdate the animation.
	const FScopedAutoGenerateSuppression AutoGenerateSuppression;
	SectionHelpers::FScriptingTransaction Transaction(ChangedProperties.IsEmpty()
		? LOCTEXT("SetAutoGenerateOnChange", "Set Allow Auto Generate On Change")
		: LOCTEXT("SetSectionOptions", "Set Section Options"));
	Section->Modify();
	if (bChangesAutoGenerate)
	{
		Section->SetAutoGenerateOnChange(AutoGenerateOnChange.GetValue());
	}
	TArray<FName> ImportedProperties;
	if (!ChangedProperties.IsEmpty() && !ImportPropertiesFromJson(Section, *PropertyValues, FText::GetEmpty(), Error, CPF_Edit, &ImportedProperties))
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction, Error));
		return FString();
	}
	Section->MarkAsChanged();
	Context.Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	if (GEditor)
	{
		// The two draw options only show once the level viewports draw again.
		GEditor->RedrawLevelEditingViewports();
	}
	return JsonToString(SectionHelpers::MakeOptionsJson(*Section));
}

FString UAnimGenOfflineScriptingSubsystem::SetAutoKeyChannels(UAnimGenOfflineGeneratorSection* Section, const TArray<FName>& ChannelIds)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetAutoKeyChannels");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error, false) || !Section || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	UAnimGenOfflineGeneratorTrack* Track = Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
	if (!Track)
	{
		RaiseScriptError(FunctionName,
			TEXT("the section is not on a Generated Animation track, so it has no auto key channels. Sections on an Animation Mixer track have none"));
		return FString();
	}
	UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	if (!Generator)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeNoGeneratorError());
		return FString();
	}

	TArray<FAnimGenOfflinePoseTargetChannel> TargetChannels;
	Generator->GetPoseTargetChannels(TargetChannels);
	TArray<FName> ValidChannelIds;
	ValidChannelIds.Reserve(TargetChannels.Num());
	for (const FAnimGenOfflinePoseTargetChannel& TargetChannel : TargetChannels)
	{
		if (!TargetChannel.Id.IsNone())
		{
			ValidChannelIds.AddUnique(TargetChannel.Id);
		}
	}
	if (ValidChannelIds.IsEmpty())
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the pose generator %s has no pose target channels, so there is nothing to key automatically"),
			*Generator->GetClass()->GetName()));
		return FString();
	}
	for (const FName& ChannelId : ChannelIds)
	{
		if (!ValidChannelIds.Contains(ChannelId))
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("%s is not a pose target channel of the pose generator. Its channels are: %s"),
				*ChannelId.ToString().Left(SectionHelpers::MaxNumQuotedTextCharacters), *SectionHelpers::JoinNames(ValidChannelIds)));
			return FString();
		}
	}

	bool bChangesChannels = false;
	for (const FName& ValidChannelId : ValidChannelIds)
	{
		bChangesChannels |= Track->ShouldAutoKeyChannel(ValidChannelId) != ChannelIds.Contains(ValidChannelId);
	}
	if (bChangesChannels)
	{
		// Which channels are keyed automatically is no input of the generation, so the edit must not outdate the animation.
		const FScopedAutoGenerateSuppression AutoGenerateSuppression;
		const FScopedTransaction Transaction(LOCTEXT("SetAutoKeyChannels", "Set Auto Key Channels"));
		Track->Modify();
		for (const FName& ValidChannelId : ValidChannelIds)
		{
			Track->SetAutoKeyChannel(ValidChannelId, ChannelIds.Contains(ValidChannelId));
		}
	}

	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("section"), Section->GetPathName());
	Json->SetBoolField(TEXT("changed"), bChangesChannels);
	Json->SetArrayField(TEXT("auto_key_channels"), SectionHelpers::MakeAutoKeyChannelsJson(*Section));
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::GetTextChannelKeys(UAnimGenOfflineGeneratorSection* Section, FName ChannelName)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("GetTextChannelKeys");

	FString Error;
	SectionHelpers::FTextChannel TextChannel;
	const UMovieScene* MovieScene = ValidateGeneratorSection(Section, Error) ? FindMovieScene(Section) : nullptr;
	if (!MovieScene || !Section || !SectionHelpers::FindTextChannel(*Section, ChannelName, TextChannel, Error))
	{
		RaiseScriptError(FunctionName, Error.IsEmpty() ? TEXT("the section is not inside a movie scene") : Error);
		return FString();
	}
	return JsonToString(SectionHelpers::MakeTextChannelJson(*MovieScene, TextChannel));
}

FString UAnimGenOfflineScriptingSubsystem::SetTextChannelKeys(UAnimGenOfflineGeneratorSection* Section, FName ChannelName, const TArray<int32>& Frames,
	const TArray<FString>& Texts)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetTextChannelKeys");

	SectionHelpers::FSectionContext Context;
	SectionHelpers::FTextChannel TextChannel;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid()
		|| !SectionHelpers::FindTextChannel(*Section, ChannelName, TextChannel, Error) || !TextChannel.Channel)
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	if (Frames.Num() != Texts.Num())
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("Frames has %d entries and Texts has %d. Pass one text per frame"), Frames.Num(), Texts.Num()));
		return FString();
	}

	TArray<FFrameNumber> KeyTicks;
	if (!SectionHelpers::FindTextKeyTicks(*Section, *Context.MovieScene, Frames, KeyTicks, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	// Keys that are already set leave the section as it is, without an undo step.
	if (SectionHelpers::HasTextKeys(*TextChannel.Channel, KeyTicks, Texts))
	{
		return JsonToString(SectionHelpers::MakeTextChannelJson(*Context.MovieScene, TextChannel));
	}

	const FScopedTransaction Transaction(LOCTEXT("SetTextChannelKeys", "Set Text Keys"));
	Section->Modify();
	SectionHelpers::ReplaceTextKeys(*TextChannel.Channel, KeyTicks, Texts);
	SectionHelpers::NotifySectionEdited(*Context.Sequencer, *Section);
	return JsonToString(SectionHelpers::MakeTextChannelJson(*Context.MovieScene, TextChannel));
}

FString UAnimGenOfflineScriptingSubsystem::GetAnimDescription(UAnimGenOfflineGeneratorSection* Section)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("GetAnimDescription");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, false, Context, Error) || !Section || !Context.MovieScene)
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	if (!Generator)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeNoGeneratorError());
		return FString();
	}
	return SectionHelpers::MakeAnimDescriptionResult(*Section, *Context.MovieScene, *Generator);
}

FString UAnimGenOfflineScriptingSubsystem::SetAnimDescription(UAnimGenOfflineGeneratorSection* Section, const FString& Text)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetAnimDescription");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	if (!Generator)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeNoGeneratorError());
		return FString();
	}
	if (!Generator->GetSupportsAnimDescription())
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeNoAnimDescriptionError(*Generator));
		return FString();
	}

	// A text that is already set leaves the section as it is, without an undo step.
	const FString TrimmedText = Text.TrimStartAndEnd();
	if (!Generator->GetAnimDescription().Equals(TrimmedText, ESearchCase::CaseSensitive))
	{
		const FScopedTransaction Transaction(LOCTEXT("SetAnimDescription", "Set Anim Description"));
		Section->Modify();
		SectionHelpers::WriteAnimDescriptionText(*Generator, TrimmedText);
		SectionHelpers::NotifySectionEdited(*Context.Sequencer, *Section);
	}
	return SectionHelpers::MakeAnimDescriptionResult(*Section, *Context.MovieScene, *Generator);
}

FString UAnimGenOfflineScriptingSubsystem::SetAnimDescriptionKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& Frames,
	const TArray<FString>& Texts)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetAnimDescriptionKeys");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	if (!Generator)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeNoGeneratorError());
		return FString();
	}
	if (!Generator->GetSupportsAnimDescription())
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeNoAnimDescriptionError(*Generator));
		return FString();
	}
	FMovieSceneStringChannel* Keys = Generator->GetSupportsAnimDescriptionKeys() ? Generator->GetAnimDescriptionKeys() : nullptr;
	if (Keys == nullptr)
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("the pose generator %s takes one anim description for the whole section and cannot key it. Call SetAnimDescription"),
			*Generator->GetClass()->GetName()));
		return FString();
	}
	const int32 NumKeys = Frames.Num();
	if (NumKeys != Texts.Num())
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("Frames has %d entries and Texts has %d. Pass one text per frame"), NumKeys, Texts.Num()));
		return FString();
	}

	// The generator skips a key without text, so an empty text would silently switch nothing.
	TArray<FString> TrimmedTexts;
	TrimmedTexts.Reserve(NumKeys);
	for (int32 KeyIndex = 0; KeyIndex < NumKeys; ++KeyIndex)
	{
		FString TrimmedText = Texts[KeyIndex].TrimStartAndEnd();
		if (TrimmedText.IsEmpty())
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the text for frame %d is empty, give every key a text"), Frames[KeyIndex]));
			return FString();
		}
		TrimmedTexts.Add(MoveTemp(TrimmedText));
	}
	TArray<FFrameNumber> KeyTicks;
	if (!SectionHelpers::FindTextKeyTicks(*Section, *Context.MovieScene, Frames, KeyTicks, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	// Keys that are already set leave the section as it is, without an undo step.
	if (SectionHelpers::HasTextKeys(*Keys, KeyTicks, TrimmedTexts) && (NumKeys == 0 || Generator->GetAnimDescription().IsEmpty()))
	{
		return SectionHelpers::MakeAnimDescriptionResult(*Section, *Context.MovieScene, *Generator);
	}

	// The keys and the cleared text are one undo step. A text that is set would hide the new keys.
	const FScopedTransaction Transaction(LOCTEXT("SetAnimDescriptionKeys", "Set Anim Description Keys"));
	Section->Modify();
	SectionHelpers::ReplaceTextKeys(*Keys, KeyTicks, TrimmedTexts);
	if (NumKeys > 0 && !Generator->GetAnimDescription().IsEmpty())
	{
		SectionHelpers::WriteAnimDescriptionText(*Generator, FString());
	}
	SectionHelpers::NotifySectionEdited(*Context.Sequencer, *Section);
	return SectionHelpers::MakeAnimDescriptionResult(*Section, *Context.MovieScene, *Generator);
}

#undef LOCTEXT_NAMESPACE
