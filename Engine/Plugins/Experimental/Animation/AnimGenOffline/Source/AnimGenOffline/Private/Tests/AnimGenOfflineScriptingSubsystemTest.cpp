// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Scripting/AnimGenOfflineScriptingUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineActorTransformSources.h"
#include "AnimGenOfflineCharacterFavorite.h"
#include "AnimGenOfflineCharacterFavoriteAsset.h"
#include "AnimGenOfflineCharacterFavoriteStore.h"
#include "AnimGenOfflineCharacterFavoriteUsageStore.h"
#include "AnimGenOfflineCircularTrajectoryGenerator.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineMenuActions.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineRegistry.h"
#include "AnimGenOfflineScriptingSubsystem.h"
#include "AnimGenOfflineSplineActor.h"
#include "AnimGenOfflineStraightTrajectoryGenerator.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "AnimGenOfflineTrajectoryGenerator.h"
#include "AnimGenOfflineTurnTrajectoryGenerator.h"
#include "AnimGenOfflineWaypointTrajectoryGenerator.h"
#include "AnimGenOfflineWorkerProcess.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Async/Async.h"
#include "AsyncFunctionResult/AsyncFunctionResultContext.h"
#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneChannel.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Channels/MovieSceneStringChannel.h"
#include "CineCameraRigRail.h"
#include "CineSplineComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SplineComponent.h"
#include "CoreGlobals.h"
#include "Curves/KeyHandle.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/FrameRate.h"
#include "Misc/Guid.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "Misc/StringBuilder.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneBinding.h"
#include "MovieSceneCommonHelpers.h"
#include "MovieSceneFolder.h"
#include "MovieSceneToolsProjectSettings.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "ReferenceSkeleton.h"
#include "Retargeter/IKRetargeter.h"
#include "ScopedTransaction.h"
#include "Scripting/AnimGenOfflineScriptingSectionHelpers.h"
#include "Sections/MovieScene3DAttachSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Tracks/MovieScene3DAttachTrack.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Tasks/Task.h"
#include "Tests/AnimGenOfflineAnimDescriptionTestFixtures.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "Tests/AnimGenOfflineScriptingTestFixtures.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

#include <limits>

namespace UE::AnimGenOffline::Tests::Scripting
{
	/** A Generated Animation section with a pose generator on a generator track, in a named package sequence. */
	struct FFixture
	{
		FFixture()
		{
			const FString FolderPath = FString::Printf(TEXT("/Temp/AnimGenOfflineTests/Scripting/%s"), *FGuid::NewGuid().ToString());
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), TEXT("Sequence"), RF_Public | RF_Standalone | RF_Transactional));
			Sequence->Initialize();
			UMovieScene* MovieScene = Sequence->GetMovieScene();
			if (!MovieScene)
			{
				return;
			}
			const FGuid Binding = MovieScene->AddPossessable(TEXT("Scripting test object"), UObject::StaticClass());
			UAnimGenOfflineGeneratorTrack* NewTrack = MovieScene->AddTrack<UAnimGenOfflineGeneratorTrack>(Binding);
			if (!NewTrack)
			{
				return;
			}
			UAnimGenOfflineGeneratorSection* NewSection = Cast<UAnimGenOfflineGeneratorSection>(NewTrack->CreateNewSection());
			if (!NewSection)
			{
				return;
			}
			NewTrack->AddSection(*NewSection);
			NewSection->SetPoseGenerator(NewObject<UAnimGenOfflineRegressionGenerator>(NewSection, NAME_None, RF_Transactional), false);
			Track.Reset(NewTrack);
			Section.Reset(NewSection);
			Package->SetDirtyFlag(false);
		}

		~FFixture()
		{
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		}

		// False when the sequence could not be built, in which case a test has nothing to run against.
		bool IsValid() const
		{
			return Track.IsValid() && Section.IsValid() && Section->GetPoseGenerator() != nullptr;
		}

		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<UAnimGenOfflineGeneratorTrack> Track;
		TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section;
	};

	// The scripting subsystem of the editor, or null when the editor has none.
	UAnimGenOfflineScriptingSubsystem* FindScriptingSubsystem()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UAnimGenOfflineScriptingSubsystem>() : nullptr;
	}

	TSharedPtr<FJsonObject> ParseJson(const FString& Text)
	{
		FString Error;
		return UE::AnimGenOffline::Scripting::ParseJsonObject(Text, Error);
	}

	int32 GetNumJsonEntries(const TSharedPtr<FJsonObject>& Json, const TCHAR* FieldName);

	// The object a field of a JSON object holds, or an empty object so a test can read from it without a null check.
	TSharedRef<FJsonObject> GetJsonObject(const TSharedPtr<FJsonObject>& Json, const TCHAR* FieldName)
	{
		const TSharedPtr<FJsonObject>* Field = nullptr;
		if (Json.IsValid() && Json->TryGetObjectField(FieldName, Field) && Field && Field->IsValid())
		{
			return Field->ToSharedRef();
		}
		return MakeShared<FJsonObject>();
	}

	// One entry of an array of JSON objects, or an empty object when there is none.
	TSharedRef<FJsonObject> GetJsonArrayObject(const TSharedPtr<FJsonObject>& Json, const TCHAR* FieldName, int32 EntryIndex)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		const TSharedPtr<FJsonObject>* Entry = nullptr;
		if (Json.IsValid() && Json->TryGetArrayField(FieldName, Values) && Values && Values->IsValidIndex(EntryIndex)
			&& (*Values)[EntryIndex].IsValid() && (*Values)[EntryIndex]->TryGetObject(Entry) && Entry && Entry->IsValid())
		{
			return Entry->ToSharedRef();
		}
		return MakeShared<FJsonObject>();
	}

	double GetJsonNumber(const TSharedPtr<FJsonObject>& Json, const TCHAR* FieldName)
	{
		double Number = 0.0;
		return Json.IsValid() && Json->TryGetNumberField(FieldName, Number) ? Number : TNumericLimits<double>::Lowest();
	}

	FString GetJsonString(const TSharedPtr<FJsonObject>& Json, const TCHAR* FieldName)
	{
		FString Text;
		return Json.IsValid() && Json->TryGetStringField(FieldName, Text) ? Text : FString();
	}

	bool GetJsonBool(const TSharedPtr<FJsonObject>& Json, const TCHAR* FieldName, bool bDefault = false)
	{
		bool bValue = bDefault;
		return Json.IsValid() && Json->TryGetBoolField(FieldName, bValue) ? bValue : bDefault;
	}

	// The {x, y, z} object a field holds as a vector.
	FVector GetJsonVector(const TSharedPtr<FJsonObject>& Json, const TCHAR* FieldName)
	{
		const TSharedRef<FJsonObject> VectorJson = GetJsonObject(Json, FieldName);
		return FVector(GetJsonNumber(VectorJson, TEXT("x")), GetJsonNumber(VectorJson, TEXT("y")), GetJsonNumber(VectorJson, TEXT("z")));
	}

	// The asset an export function reports in its JSON result, or null.
	UAnimSequence* FindExportedSequence(const TSharedPtr<FJsonObject>& ExportJson)
	{
		const FString AssetPath = GetJsonString(ExportJson, TEXT("asset"));
		return AssetPath.IsEmpty() ? nullptr : FindObject<UAnimSequence>(nullptr, *AssetPath);
	}

	// The location of the root bone track of an exported sequence at one of its keys.
	FVector GetExportedRootLocation(const UAnimSequence* Sequence, int32 KeyIndex)
	{
		const IAnimationDataModel* DataModel = Sequence ? Sequence->GetDataModel() : nullptr;
		return DataModel ? DataModel->GetBoneTrackTransform(FName("root"), FFrameNumber(KeyIndex)).GetLocation() : FVector(TNumericLimits<double>::Lowest());
	}
}

// 1. Each It block builds what it needs of its own: a transient fixture sequence under /Temp with a Generated Animation section, a scripting test generator, or neither.
// 2. ConvertFrames and FindAndValidateSections convert display frames and ticks and accept only sections that still lie in their sequence, also on a track of the movie scene.
// 3. WriteAndParseJson, ExportAndImportProperties and EvaluateEnumsAndFunctionConditions round trip transforms and properties, apply edit conditions, roll back a refused call and match enum names.
// 4. RejectObjectPathsThatNameNothing, ImportInAnyOrderAndInsideStructs and NeverExportSecrets check object paths, soft references, import order, struct members, one undo step per import and secret placeholders.
// 5. RefuseNamesThatAreTooLong, RefuseStructTextThatCanNameObjects, RefuseNumbersThePropertyCannotHold and RefuseJsonOfTheWrongShape expect each bad value refused with a reason and nothing changed, while valid values still import.
// 6. ReportTheFunctionAScriptCalled expects script errors to name the outermost function, the missing animation error to name the call to make first and frame ranges to report every end field. CaptureTheNewestLogLines and CaptureLinesAsSoonAsTheyAreLogged expect the log capture to keep the newest warnings of its category from any thread.
// 7. Each fixture clears the flags of its sequence and releases it when its It block ends, and ImportInAnyOrderAndInsideStructs resets the undo history.
BEGIN_DEFINE_SPEC(FAnimGenOfflineScriptingUtilsSpec, "Animation.AnimGenOffline.Core.Scripting.Utils",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FAnimGenOfflineScriptingUtilsSpec)

void FAnimGenOfflineScriptingUtilsSpec::Define()
{
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	It("ConvertFrames", [this]()
	{
		FFixture Fixture;
		if (!TestTrue(TEXT("The fixture sequence is built"), Fixture.IsValid()))
		{
			return;
		}
		UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
		if (!TestNotNull(TEXT("The sequence has a movie scene"), MovieScene) || !MovieScene)
		{
			return;
		}

		// The rates are set here, so the tick of a frame is a known number whatever the defaults of a new sequence are.
		MovieScene->SetDisplayRate(FFrameRate(30, 1));
		MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
		FString Error;
		FFrameNumber Tick;
		TestTrue(TEXT("A display frame converts"), DisplayFrameToTick(MovieScene, 15, Tick, Error));
		TestEqual(TEXT("Frame 15 at 30 frames and 24000 ticks per second is tick 12000"), Tick.Value, 12000);
		TestEqual(TEXT("The tick converts back"), TickToDisplayFrame(MovieScene, Tick), 15);
		FFrameNumber NegativeTick;
		TestTrue(TEXT("A negative display frame converts"), DisplayFrameToTick(MovieScene, -30, NegativeTick, Error));
		TestEqual(TEXT("Frame -30 is tick -24000"), NegativeTick.Value, -24000);
		TestEqual(TEXT("A tick between two frames converts to the nearest frame"), TickToDisplayFrame(MovieScene, FFrameNumber(12300)), 15);
		TestEqual(TEXT("A section converts through its movie scene"), TickToDisplayFrame(Fixture.Section.Get(), Tick), 15);

		TArray<FFrameNumber> Ticks;
		TestTrue(TEXT("A frame list converts"), DisplayFramesToTicks(MovieScene, {0, -30, 15}, Ticks, Error));
		TestEqual(TEXT("One tick per frame"), Ticks.Num(), 3);
		TestEqual(TEXT("The frame array holds display frames"), MakeJsonFrameArray(MovieScene, Ticks).Num(), 3);

		TestFalse(TEXT("A frame outside the tick range fails"), DisplayFrameToTick(MovieScene, MAX_int32, Tick, Error));
		TestTrue(TEXT("The failure names the frame"), Error.Contains(FString::FromInt(MAX_int32)));
		TestFalse(TEXT("A null movie scene fails"), DisplayFrameToTick(static_cast<const UMovieScene*>(nullptr), 0, Tick, Error));
	});

	It("FindAndValidateSections", [this]()
	{
		FFixture Fixture;
		if (!TestTrue(TEXT("The fixture sequence is built"), Fixture.IsValid()))
		{
			return;
		}
		TArray<UAnimGenOfflineGeneratorSection*> Sections;
		FindGeneratorSections(Fixture.Sequence.Get(), Sections);
		TestEqual(TEXT("The generator track section is found"), Sections.Num(), 1);
		TestEqual(TEXT("The section resolves its level sequence"), FindLevelSequence(Fixture.Section.Get()), Fixture.Sequence.Get());

		FString Error;
		TestTrue(TEXT("A section on a track is valid"), ValidateGeneratorSection(Fixture.Section.Get(), Error));
		TestFalse(TEXT("A null section is rejected"), ValidateGeneratorSection(nullptr, Error));
		TestTrue(TEXT("The rejection says so"), Error.Contains(TEXT("null")));
		Fixture.Track->RemoveSection(*Fixture.Section);
		TestFalse(TEXT("A removed section is rejected"), ValidateGeneratorSection(Fixture.Section.Get(), Error));
		FindGeneratorSections(Fixture.Sequence.Get(), Sections);
		TestEqual(TEXT("A removed section is no longer found"), Sections.Num(), 0);

		// A section keeps its track when the binding of the track goes, as undo needs, but it is no longer part of the sequence.
		FFixture BindingFixture;
		UMovieScene* BindingMovieScene = BindingFixture.Sequence.IsValid() ? BindingFixture.Sequence->GetMovieScene() : nullptr;
		FGuid TrackBinding;
		if (TestTrue(TEXT("The second fixture sequence is built"), BindingFixture.IsValid() && BindingMovieScene != nullptr) && BindingMovieScene
			&& TestTrue(TEXT("The track lies on a binding"), BindingMovieScene->FindTrackBinding(*BindingFixture.Track, TrackBinding)))
		{
			BindingMovieScene->RemovePossessable(TrackBinding);
			TestTrue(TEXT("The section still lies on its track"), BindingFixture.Track->HasSection(*BindingFixture.Section));
			TestFalse(TEXT("A section on a track of a removed binding is rejected"), ValidateGeneratorSection(BindingFixture.Section.Get(), Error));
			TestTrue(TEXT("The rejection says the section left its sequence"), Error.Contains(TEXT("no longer part of its level sequence")));
		}

		// A track of the movie scene itself, outside any binding, still holds valid sections.
		UAnimGenOfflineGeneratorTrack* RootTrack = BindingMovieScene ? BindingMovieScene->AddTrack<UAnimGenOfflineGeneratorTrack>() : nullptr;
		UAnimGenOfflineGeneratorSection* RootSection = RootTrack ? Cast<UAnimGenOfflineGeneratorSection>(RootTrack->CreateNewSection()) : nullptr;
		if (TestNotNull(TEXT("A track of the movie scene takes a section"), RootSection) && RootTrack && RootSection)
		{
			RootTrack->AddSection(*RootSection);
			TestTrue(TEXT("A section on a track of the movie scene is valid"), ValidateGeneratorSection(RootSection, Error));
		}
	});

	It("WriteAndParseJson", [this]()
	{
		const FTransform Transform(FRotator(10.0, 20.0, 30.0), FVector(1.0, 2.0, 3.0), FVector(2.0));
		const TSharedRef<FJsonObject> TransformObject = MakeJsonTransform(Transform, true);
		const TSharedPtr<FJsonObject> Parsed = ParseJson(JsonToString(TransformObject));
		if (!TestTrue(TEXT("Written JSON parses again"), Parsed.IsValid()))
		{
			return;
		}
		const TSharedPtr<FJsonObject>* Location = nullptr;
		const TSharedPtr<FJsonObject>* Rotation = nullptr;
		if (TestTrue(TEXT("Has a location and a rotation"), Parsed->TryGetObjectField(TEXT("location"), Location)
			&& Parsed->TryGetObjectField(TEXT("rotation"), Rotation) && Location && Rotation && Location->IsValid() && Rotation->IsValid())
			&& Location && Rotation)
		{
			TestEqual(TEXT("Location y"), (*Location)->GetNumberField(TEXT("y")), 2.0);
			TestTrue(TEXT("Rotation yaw"), FMath::IsNearlyEqual((*Rotation)->GetNumberField(TEXT("yaw")), 20.0, 0.001));
		}
		TestTrue(TEXT("Scale is written on request"), Parsed->HasField(TEXT("scale")));
		TestTrue(TEXT("A null object writes JSON null"), MakeJsonObjectPath(nullptr)->IsNull());

		FString Error;
		TestFalse(TEXT("Text that is no JSON object fails"), ParseJsonObject(TEXT("not json"), Error).IsValid());
		TestFalse(TEXT("The failure is explained"), Error.IsEmpty());
	});

	It("ExportAndImportProperties", [this]()
	{
		FFixture Fixture;
		if (!TestTrue(TEXT("The fixture sequence is built"), Fixture.IsValid()))
		{
			return;
		}
		UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
		const UAnimGenOfflinePoseGenerator* SectionGenerator = Section ? Section->GetPoseGenerator() : nullptr;
		if (!TestNotNull(TEXT("The fixture has a section"), Section) || !TestNotNull(TEXT("The section has a pose generator"), SectionGenerator)
			|| !Section || !SectionGenerator)
		{
			return;
		}
		const TSharedRef<FJsonObject> Exported = ExportPropertiesToJson(Section);
		TestTrue(TEXT("Editable properties are exported by C++ name"),
			Exported->HasField(TEXT("bIncludeInBatchExport")) && Exported->HasField(TEXT("bStartAtOrigin")) && Exported->HasField(TEXT("OutputAsset")));
		TestFalse(TEXT("Properties the details panel hides are not exported"), Exported->HasField(TEXT("OutputAssetPath")));
		TestEqual(TEXT("An instanced object exports as its path"), Exported->GetStringField(TEXT("PoseGenerator")), SectionGenerator->GetPathName());

		FString Error;
		TArray<FName> ChangedProperties;
		const TSharedPtr<FJsonObject> DisableExport = ParseJson(TEXT("{\"bIncludeInBatchExport\": false}"));
		const TSharedPtr<FJsonObject> LockedValue = ParseJson(TEXT("{\"bStartAtOrigin\": false}"));
		const TSharedPtr<FJsonObject> UnlockAndSet = ParseJson(TEXT("{\"bStartAtOrigin\": false, \"bIncludeInBatchExport\": true, \"OutputAsset\": \"/Game/Folder/Anim.Anim\"}"));
		const TSharedPtr<FJsonObject> UnknownName = ParseJson(TEXT("{\"NoSuchProperty\": 1}"));
		const TSharedPtr<FJsonObject> WrongType = ParseJson(TEXT("{\"MixedAnimationPriority\": 3, \"bShowFootContacts\": \"yes\"}"));
		const TSharedPtr<FJsonObject> ClearInstanced = ParseJson(TEXT("{\"PoseGenerator\": null}"));
		if (!TestTrue(TEXT("The test JSON parses"), DisableExport.IsValid() && LockedValue.IsValid() && UnlockAndSet.IsValid()
			&& UnknownName.IsValid() && WrongType.IsValid() && ClearInstanced.IsValid()))
		{
			return;
		}

		TestTrue(TEXT("A plain value imports"), ImportPropertiesFromJson(Section, *DisableExport, FText::GetEmpty(), Error, CPF_Edit, &ChangedProperties));
		TestFalse(TEXT("The value is applied"), Section->GetIncludeInBatchExport());
		TestEqual(TEXT("The change is reported"), ChangedProperties.Num(), 1);
		TestTrue(TEXT("Importing the same value again changes nothing"),
			ImportPropertiesFromJson(Section, *DisableExport, FText::GetEmpty(), Error, CPF_Edit, &ChangedProperties) && ChangedProperties.IsEmpty());

		TestFalse(TEXT("A value behind a failing edit condition is refused"), ImportPropertiesFromJson(Section, *LockedValue, FText::GetEmpty(), Error));
		TestTrue(TEXT("The refusal names the condition"), Error.Contains(TEXT("bIncludeInBatchExport")));
		TestTrue(TEXT("The refused value is unchanged"), Section->GetExportStartAtOrigin());

		TestTrue(TEXT("A condition and the value it unlocks import in one call"),
			ImportPropertiesFromJson(Section, *UnlockAndSet, FText::GetEmpty(), Error, CPF_Edit, &ChangedProperties));
		TestTrue(TEXT("Both values are applied"), Section->GetIncludeInBatchExport() && !Section->GetExportStartAtOrigin());
		TestEqual(TEXT("A struct imports from its text form"), Section->GetExportOutputAssetPath().ToString(), FString(TEXT("/Game/Folder/Anim.Anim")));
		TestEqual(TEXT("All three changes are reported"), ChangedProperties.Num(), 3);

		TestFalse(TEXT("An unknown name is refused"), ImportPropertiesFromJson(Section, *UnknownName, FText::GetEmpty(), Error));
		TestTrue(TEXT("The refusal lists the unknown and the valid names"), Error.Contains(TEXT("NoSuchProperty")) && Error.Contains(TEXT("bStartAtOrigin")));

		const TSharedRef<FJsonObject> BeforeWrongType = ExportPropertiesToJson(Section);
		TestFalse(TEXT("A value of the wrong type is refused"), ImportPropertiesFromJson(Section, *WrongType, FText::GetEmpty(), Error));
		TestTrue(TEXT("The refusal names the property"), Error.Contains(TEXT("bShowFootContacts")));
		TestEqual(TEXT("Nothing is applied when one value is refused"),
			ExportPropertiesToJson(Section)->GetNumberField(TEXT("MixedAnimationPriority")), BeforeWrongType->GetNumberField(TEXT("MixedAnimationPriority")));

		// One value is applied before the other is refused, so the refusal has to put the first one back.
		const TSharedPtr<FJsonObject> LockExport = ParseJson(TEXT("{\"bIncludeInBatchExport\": false}"));
		const TSharedPtr<FJsonObject> AppliedThenRefused = ParseJson(TEXT("{\"MixedAnimationPriority\": 77, \"bStartAtOrigin\": true}"));
		if (TestTrue(TEXT("The rollback JSON parses"), LockExport.IsValid() && AppliedThenRefused.IsValid())
			&& TestTrue(TEXT("The condition is switched off"), ImportPropertiesFromJson(Section, *LockExport, FText::GetEmpty(), Error)))
		{
			const double PriorityBefore = ExportPropertiesToJson(Section)->GetNumberField(TEXT("MixedAnimationPriority"));
			TestFalse(TEXT("A call with one refused value is refused"), ImportPropertiesFromJson(Section, *AppliedThenRefused, FText::GetEmpty(), Error));
			TestEqual(TEXT("The value that was applied first is put back"), ExportPropertiesToJson(Section)->GetNumberField(TEXT("MixedAnimationPriority")), PriorityBefore);
			TestTrue(TEXT("The refused value is unchanged"), !Section->GetExportStartAtOrigin() && !Section->GetIncludeInBatchExport());
		}

		TestFalse(TEXT("An instanced sub object cannot be replaced by reference"), ValidatePropertiesJson(Section, *ClearInstanced, Error));
		if (!TestTrue(TEXT("Exported values pass validation unchanged"), ValidatePropertiesJson(Section, *ExportPropertiesToJson(Section), Error)))
		{
			AddError(Error);
		}

		const TSharedRef<FJsonObject> LockedDescriptions = DescribePropertiesToJson(Section);
		TestFalse(TEXT("The property is not editable while its condition fails"),
			GetJsonBool(GetJsonObject(LockedDescriptions, TEXT("bStartAtOrigin")), TEXT("editable"), true));
		const TSharedPtr<FJsonObject> UnlockExport = ParseJson(TEXT("{\"bIncludeInBatchExport\": true}"));
		TestTrue(TEXT("The condition is switched on"), UnlockExport.IsValid() && ImportPropertiesFromJson(Section, *UnlockExport, FText::GetEmpty(), Error));
		const TSharedRef<FJsonObject> Descriptions = DescribePropertiesToJson(Section);
		const TSharedPtr<FJsonObject>* StartAtOrigin = nullptr;
		if (TestTrue(TEXT("Properties are described"), Descriptions->TryGetObjectField(TEXT("bStartAtOrigin"), StartAtOrigin) && StartAtOrigin && StartAtOrigin->IsValid())
			&& StartAtOrigin)
		{
			TestEqual(TEXT("The edit condition is described"), (*StartAtOrigin)->GetStringField(TEXT("edit_condition")), FString(TEXT("bIncludeInBatchExport")));
			TestTrue(TEXT("The property is editable while its condition passes"), (*StartAtOrigin)->GetBoolField(TEXT("editable")));
		}
	});

	It("EvaluateEnumsAndFunctionConditions", [this]()
	{
		FFixture Fixture;
		if (!TestTrue(TEXT("The fixture sequence is built"), Fixture.IsValid()))
		{
			return;
		}
		UAnimGenOfflinePoseGenerator* Generator = Fixture.Section->GetPoseGenerator();
		if (!TestNotNull(TEXT("The fixture has a pose generator"), Generator) || !Generator)
		{
			return;
		}
		const FProperty* MovementSource = Generator->GetClass()->FindPropertyByName(UAnimGenOfflinePoseGenerator::GetMovementSourcePropertyName());
		if (!TestNotNull(TEXT("The generator has a movement source"), MovementSource) || !MovementSource)
		{
			return;
		}
		TestEqual(TEXT("A condition that calls a function follows that function"), IsPropertyEditable(MovementSource, Generator), Generator->CanSelectMovementSource());

		FString Error;
		const TSharedPtr<FJsonObject> BadEnum = ParseJson(TEXT("{\"MovementSource\": \"Sideways\"}"));
		const TSharedPtr<FJsonObject> GoodEnum = ParseJson(TEXT("{\"MovementSource\": \"generatedanimation\"}"));
		if (!TestTrue(TEXT("The test JSON parses"), BadEnum.IsValid() && GoodEnum.IsValid()))
		{
			return;
		}
		TestFalse(TEXT("An unknown enum name is refused"), ValidatePropertiesJson(Generator, *BadEnum, Error));
		TestTrue(TEXT("The refusal lists the enum names"), Error.Contains(TEXT("GeneratedAnimation")) && Error.Contains(TEXT("Sequencer")));
		TestTrue(TEXT("An enum name matches without case"), ValidatePropertiesJson(Generator, *GoodEnum, Error));
		TestEqual(TEXT("Enums export by name"), ExportPropertiesToJson(Generator)->GetStringField(TEXT("MovementSource")), FString(TEXT("Sequencer")));
	});

	It("RejectObjectPathsThatNameNothing", [this]()
	{
		FFixture Fixture;
		if (!TestTrue(TEXT("The fixture sequence is built"), Fixture.IsValid()))
		{
			return;
		}
		const TStrongObjectPtr<UAnimGenOfflineScriptingTestGenerator> GeneratorGuard(NewObject<UAnimGenOfflineScriptingTestGenerator>(GetTransientPackage()));
		UAnimGenOfflineScriptingTestGenerator* Generator = GeneratorGuard.Get();
		UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
		if (!TestNotNull(TEXT("The test generator is created"), Generator) || !Generator || !Section)
		{
			return;
		}
		FString Error;
		const auto Import = [Generator, &Error](const FString& JsonText)
			{
				const TSharedPtr<FJsonObject> Values = ParseJson(JsonText);
				return Values.IsValid() && ImportPropertiesFromJson(Generator, *Values, FText::GetEmpty(), Error);
			};

		// A double slash in a package name ends the editor when it reaches the loader, so it has to stop here.
		TestFalse(TEXT("A path with a double slash is refused"), Import(TEXT("{\"TestObject\": \"/Game//Characters/Foo.Foo\"}")));
		TestTrue(TEXT("The refusal says the text is no object path"), Error.Contains(TEXT("not an object path")));
		TestFalse(TEXT("A path that names nothing is refused"), Import(TEXT("{\"TestObject\": \"/Game/AnimGenOfflineScriptingTests/NoSuchAsset.NoSuchAsset\"}")));
		TestTrue(TEXT("The refusal says nothing was found"), Error.Contains(TEXT("no object was found")));
		TestNull(TEXT("A path that names nothing creates no package"), FindPackage(nullptr, TEXT("/Game/AnimGenOfflineScriptingTests/NoSuchAsset")));
		TestTrue(TEXT("A path to an asset sets the reference"), Import(FString::Printf(TEXT("{\"TestObject\": \"%s\"}"), TestAssetPaths::MannyMesh)));
		TestTrue(TEXT("The reference points at the asset"), Generator->TestObject && Generator->TestObject->GetPathName() == TestAssetPaths::MannyMesh);
		TestTrue(TEXT("A package path without the asset name is completed"), Import(FString::Printf(TEXT("{\"TestObject\": \"%s\"}"),
			*FSoftObjectPath(TestAssetPaths::QuinnMesh).GetLongPackageName())));
		TestTrue(TEXT("The completed path points at the asset"), Generator->TestObject && Generator->TestObject->GetPathName() == TestAssetPaths::QuinnMesh);

		// An instanced sub object is refused before any lookup, so a bad path on it reads as that refusal.
		const TSharedPtr<FJsonObject> BadInstancedPath = ParseJson(TEXT("{\"PoseGenerator\": \"/Game//Characters/Foo.Foo\"}"));
		TestFalse(TEXT("A path on an instanced sub object is refused"), BadInstancedPath.IsValid() && ValidatePropertiesJson(Section, *BadInstancedPath, Error));
		TestTrue(TEXT("The refusal names the instanced sub object"), Error.Contains(TEXT("instanced sub object")));

		// A soft reference stays unloaded, so its text and the class of its asset are checked against the asset registry.
		Generator->TestSoftMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TestAssetPaths::MannyMesh));
		TestFalse(TEXT("A short asset name on a soft reference is refused"), Import(TEXT("{\"TestSoftMesh\": \"SKM_Manny\"}")));
		TestTrue(TEXT("The refusal says the text is no object path"), Error.Contains(TEXT("not an object path")));
		TestEqual(TEXT("A refused soft reference keeps its value"), Generator->TestSoftMesh.ToSoftObjectPath().ToString(), FString(TestAssetPaths::MannyMesh));
		TestFalse(TEXT("An asset of another class is refused"), Import(FString::Printf(TEXT("{\"TestSoftMesh\": \"%s\"}"), TestAssetPaths::MannequinBodyControlRig)));
		TestTrue(TEXT("The refusal names the expected class"), Error.Contains(TEXT("expects a SkeletalMesh")));
		TestFalse(TEXT("A soft reference to nothing is refused"), Import(TEXT("{\"TestSoftMesh\": \"/AnimGenOffline/NoSuchFolder/NoSuchMesh.NoSuchMesh\"}")));
		TestTrue(TEXT("The refusal says no asset was found"), Error.Contains(TEXT("no asset was found")));
		TestEqual(TEXT("Refused soft references keep the value"), Generator->TestSoftMesh.ToSoftObjectPath().ToString(), FString(TestAssetPaths::MannyMesh));
		TestTrue(TEXT("Another mesh sets the soft reference"), Import(FString::Printf(TEXT("{\"TestSoftMesh\": \"%s\"}"), TestAssetPaths::QuinnMesh)));
		TestEqual(TEXT("The soft reference points at the mesh"), Generator->TestSoftMesh.ToSoftObjectPath().ToString(), FString(TestAssetPaths::QuinnMesh));
		TestTrue(TEXT("Null clears a soft reference"), Import(TEXT("{\"TestSoftMesh\": null}")) && Generator->TestSoftMesh.IsNull());

		// A soft reference whose asset is gone is what an export of the properties returns, so it has to pass back as it is.
		const TCHAR* StalePath = TEXT("/AnimGenOffline/NoSuchFolder/DeletedMesh.DeletedMesh");
		Generator->TestSoftMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(StalePath));
		Generator->TestValue = 5;
		TestTrue(TEXT("A stale soft reference passes back unchanged next to another value"),
			Import(FString::Printf(TEXT("{\"TestSoftMesh\": \"%s\", \"TestValue\": 11}"), StalePath)));
		TestTrue(TEXT("The other value is applied and the stale reference stays"), Generator->TestValue == 11
			&& Generator->TestSoftMesh.ToSoftObjectPath().ToString() == StalePath);
		TestFalse(TEXT("Another path that names nothing is still refused"),
			Import(TEXT("{\"TestSoftMesh\": \"/AnimGenOffline/NoSuchFolder/OtherMesh.OtherMesh\", \"TestValue\": 12}")));
		TestTrue(TEXT("The refused call changes neither value"), Generator->TestValue == 11
			&& Generator->TestSoftMesh.ToSoftObjectPath().ToString() == StalePath);

		// A soft object path struct names an asset that may not exist yet, so only its form is checked.
		const TSharedPtr<FJsonObject> BadOutputAsset = ParseJson(TEXT("{\"OutputAsset\": \"NotAPath\"}"));
		const FString OutputAssetBefore = Section->GetExportOutputAssetPath().ToString();
		TestFalse(TEXT("Text that is no path is refused for a soft object path"),
			BadOutputAsset.IsValid() && ImportPropertiesFromJson(Section, *BadOutputAsset, FText::GetEmpty(), Error));
		TestEqual(TEXT("A refused soft object path keeps its value"), Section->GetExportOutputAssetPath().ToString(), OutputAssetBefore);

		// A name of more than a thousand characters cannot be a property, and looking it up must not assert.
		TestFalse(TEXT("An over long property name is refused"), Import(FString::Printf(TEXT("{\"%s\": 1}"), *FString::ChrN(1500, TEXT('A')))));
		TestTrue(TEXT("The refusal lists the valid names"), Error.Contains(TEXT("has no property named")) && Error.Contains(TEXT("TestObject")));
	});

	It("ImportInAnyOrderAndInsideStructs", [this]()
	{
		const TStrongObjectPtr<UAnimGenOfflineScriptingTestGenerator> GeneratorGuard(
			NewObject<UAnimGenOfflineScriptingTestGenerator>(GetTransientPackage(), NAME_None, RF_Transactional));
		UAnimGenOfflineScriptingTestGenerator* Generator = GeneratorGuard.Get();
		if (!TestNotNull(TEXT("The test generator is created"), Generator) || !Generator)
		{
			return;
		}
		FString Error;
		const auto Import = [Generator, &Error](const FString& JsonText, const FText& TransactionText)
			{
				const TSharedPtr<FJsonObject> Values = ParseJson(JsonText);
				return Values.IsValid() && ImportPropertiesFromJson(Generator, *Values, TransactionText, Error);
			};

		// TestGatedValue is declared before the bTestGate it depends on, so applying in declaration order would refuse it.
		TestTrue(TEXT("A value and the condition declared after it import in one call"), Import(TEXT("{\"TestGatedValue\": 7, \"bTestGate\": true}"), FText::GetEmpty()));
		TestTrue(TEXT("Both are applied"), Generator->TestGatedValue == 7 && Generator->bTestGate);
		TestFalse(TEXT("A value whose condition the same call switches off is refused"), Import(TEXT("{\"TestGatedValue\": 9, \"bTestGate\": false}"), FText::GetEmpty()));
		TestTrue(TEXT("The refusal names the condition"), Error.Contains(TEXT("bTestGate")));
		TestTrue(TEXT("The refused call changes nothing"), Generator->TestGatedValue == 7 && Generator->bTestGate);

		// Changing TestMode makes the generator reset TestValue, which the call asked to keep at 5.
		Generator->TestMode = 0;
		Generator->TestValue = 5;
		TestTrue(TEXT("A value that already matched imports with a value that resets it"), Import(TEXT("{\"TestMode\": 1, \"TestValue\": 5}"), FText::GetEmpty()));
		TestTrue(TEXT("The value the call asked for survives the reset"), Generator->TestMode == 1 && Generator->TestValue == 5);

		TestTrue(TEXT("A number inside a struct imports"), Import(TEXT("{\"TestStruct\": {\"Weight\": 5.0}}"), FText::GetEmpty()));
		TestEqual(TEXT("A number inside a struct is clamped to its range"), Generator->TestStruct.Weight, 1.0f);
		TestFalse(TEXT("A struct member that does not exist is refused"), Import(TEXT("{\"TestStruct\": {\"Wieght\": 0.5}}"), FText::GetEmpty()));
		TestTrue(TEXT("The refusal names the member and lists the members"), Error.Contains(TEXT("has no member named Wieght")) && Error.Contains(TEXT("Weight")));
		Generator->TestStruct.Reference = Generator;
		TestTrue(TEXT("Null clears a reference inside a struct"), Import(TEXT("{\"TestStruct\": {\"Reference\": null}}"), FText::GetEmpty())
			&& Generator->TestStruct.Reference == nullptr);
		TestFalse(TEXT("Null is refused for a number inside a struct"), Import(TEXT("{\"TestStruct\": {\"Weight\": null}}"), FText::GetEmpty()));
		Generator->TestObjects = {Generator, Generator};
		TestTrue(TEXT("Null clears one reference of an array"), Import(FString::Printf(TEXT("{\"TestObjects\": [null, \"%s\"]}"), *Generator->GetPathName()), FText::GetEmpty()));
		TestTrue(TEXT("The other reference of the array stays"), Generator->TestObjects.Num() == 2 && Generator->TestObjects[0] == nullptr
			&& Generator->TestObjects[1] == Generator);

		// With a transaction text the import is one undo step, and a refused import leaves a transaction of the caller alone.
		if (TestNotNull(TEXT("The editor exists"), GEditor) && GEditor)
		{
			Generator->TestValue = 5;
			const UTransactor* Transactor = GEditor->Trans;
			const int32 NumTransactionsBefore = Transactor ? Transactor->GetQueueLength() : 0;
			TestTrue(TEXT("An import with a transaction text applies"), Import(TEXT("{\"TestValue\": 8}"), FText::FromString(TEXT("Scripting import test"))));
			TestEqual(TEXT("The value is applied"), Generator->TestValue, 8);

			// Undo is only asked for when the import recorded its own step, so a failure here never undoes an edit of the session.
			const bool bRecordedTransaction = Transactor && Transactor->GetQueueLength() == NumTransactionsBefore + 1;
			if (TestTrue(TEXT("The import recorded one undo step"), bRecordedTransaction))
			{
				TestTrue(TEXT("The import can be undone"), GEditor->UndoTransaction());
				TestEqual(TEXT("Undo puts the value back"), Generator->TestValue, 5);
			}
			{
				FScopedTransaction CallerTransaction(FText::FromString(TEXT("Scripting caller transaction")));
				Generator->bTestGate = false;
				TestFalse(TEXT("A refused import inside a caller transaction is refused"),
					Import(TEXT("{\"TestGatedValue\": 3}"), FText::FromString(TEXT("Scripting refused import"))));
				TestTrue(TEXT("The refused import does not cancel the caller transaction"), GEditor->IsTransactionActive());
				CallerTransaction.Cancel();
			}
			GEditor->ResetTransaction(FText::FromString(TEXT("Scripting import test teardown")));
		}
	});

	It("NeverExportSecrets", [this]()
	{
		const TStrongObjectPtr<UAnimGenOfflineScriptingTestGenerator> GeneratorGuard(NewObject<UAnimGenOfflineScriptingTestGenerator>(GetTransientPackage()));
		UAnimGenOfflineScriptingTestGenerator* Generator = GeneratorGuard.Get();
		const FProperty* SecretProperty = Generator ? Generator->GetClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UAnimGenOfflineScriptingTestGenerator, TestSecret)) : nullptr;
		if (!TestNotNull(TEXT("The test generator has a secret property"), SecretProperty) || !Generator || !SecretProperty)
		{
			return;
		}
		const FString Secret(TEXT("scripting-test-secret-value"));
		TestTrue(TEXT("An empty secret exports as empty text"), ExportPropertiesToJson(Generator)->GetStringField(TEXT("TestSecret")).IsEmpty());
		Generator->TestSecret = Secret;
		const TSharedRef<FJsonObject> Exported = ExportPropertiesToJson(Generator);
		TestEqual(TEXT("A secret that holds a value exports as the placeholder"), Exported->GetStringField(TEXT("TestSecret")), FString(RedactedValueText));
		TestFalse(TEXT("The export of all properties does not hold the secret"), JsonToString(Exported).Contains(Secret));
		const TSharedRef<FJsonObject> SingleExport = MakeShared<FJsonObject>();
		SingleExport->SetField(TEXT("value"), ExportPropertyToJson(SecretProperty, Generator));
		TestFalse(TEXT("The export of the one property does not hold the secret"), JsonToString(SingleExport).Contains(Secret));
		const TSharedRef<FJsonObject> Descriptions = DescribePropertiesToJson(Generator);
		TestTrue(TEXT("The description marks the property as a secret"), GetJsonBool(GetJsonObject(Descriptions, TEXT("TestSecret")), TEXT("is_secret")));
		TestFalse(TEXT("The descriptions do not hold the secret"), JsonToString(Descriptions).Contains(Secret));

		FString Error;
		TArray<FName> ChangedProperties;
		TestTrue(TEXT("The exported values pass back"), ImportPropertiesFromJson(Generator, *Exported, FText::GetEmpty(), Error, CPF_Edit, &ChangedProperties));
		TestTrue(TEXT("Passing the placeholder back keeps the secret"), Generator->TestSecret == Secret && !ChangedProperties.Contains(SecretProperty->GetFName()));
		const TSharedPtr<FJsonObject> WrongType = ParseJson(TEXT("{\"TestSecret\": 5}"));
		TestFalse(TEXT("A secret of the wrong type is refused"), WrongType.IsValid() && ImportPropertiesFromJson(Generator, *WrongType, FText::GetEmpty(), Error));
		TestFalse(TEXT("The refusal does not hold the secret"), Error.Contains(Secret));
		const TSharedPtr<FJsonObject> NewSecret = ParseJson(TEXT("{\"TestSecret\": \"another-value\"}"));
		TestTrue(TEXT("A new secret can be set"), NewSecret.IsValid() && ImportPropertiesFromJson(Generator, *NewSecret, FText::GetEmpty(), Error)
			&& Generator->TestSecret == TEXT("another-value"));
	});

	It("RefuseNamesThatAreTooLong", [this]()
	{
		const TStrongObjectPtr<UAnimGenOfflineScriptingTestGenerator> GeneratorGuard(NewObject<UAnimGenOfflineScriptingTestGenerator>(GetTransientPackage()));
		UAnimGenOfflineScriptingTestGenerator* Generator = GeneratorGuard.Get();
		if (!TestNotNull(TEXT("The test generator is created"), Generator) || !Generator)
		{
			return;
		}
		FString Error;
		const auto Validate = [Generator, &Error](const FString& JsonText)
			{
				const TSharedPtr<FJsonObject> Values = ParseJson(JsonText);
				return Values.IsValid() && ValidatePropertiesJson(Generator, *Values, Error);
			};
		const auto Import = [Generator, &Error](const FString& JsonText)
			{
				const TSharedPtr<FJsonObject> Values = ParseJson(JsonText);
				return Values.IsValid() && ImportPropertiesFromJson(Generator, *Values, FText::GetEmpty(), Error);
			};

		// Text of NAME_SIZE characters or more ends the editor when it becomes a name, so every place a name can stand is tried
		// with the shortest text that is too long and with a much longer one, in validation and in import.
		const TCHAR* const NameFormats[] =
		{
			TEXT("{\"TestName\": \"%s\"}"),
			TEXT("{\"TestNames\": [\"Short\", \"%s\"]}"),
			TEXT("{\"TestNameMap\": {\"%s\": 1}}"),
			TEXT("{\"TestStruct\": {\"Label\": \"%s\"}}"),
			TEXT("{\"TestStructMap\": {\"Entry\": {\"Label\": \"%s\"}}}"),
			TEXT("{\"TestStructMap\": {\"%s\": {\"Weight\": 0.5}}}")
		};
		const FString TooLongTexts[] = {FString::ChrN(NAME_SIZE, TEXT('N')), FString::ChrN(3000, TEXT('N'))};
		FString JsonText;
		for (const FString& TooLongText : TooLongTexts)
		{
			for (const TCHAR* NameFormat : NameFormats)
			{
				JsonText = FString(NameFormat).Replace(TEXT("%s"), *TooLongText);
				Error.Reset();
				TestFalse(TEXT("Validation refuses a name that is too long"), Validate(JsonText));
				TestTrue(TEXT("The refusal says how long a name may be"), Error.Contains(TEXT("expects a name of fewer than 1024 characters")));
				Error.Reset();
				TestFalse(TEXT("Import refuses a name that is too long"), Import(JsonText));
				TestTrue(TEXT("The import refusal says how long a name may be"), Error.Contains(TEXT("expects a name of fewer than 1024 characters")));
			}
			TestFalse(TEXT("An enum value that is too long to be a name is refused"),
				Import(FString::Printf(TEXT("{\"MovementSource\": \"%s\"}"), *TooLongText)));
			TestTrue(TEXT("The refusal lists the enum names"), Error.Contains(TEXT("Sequencer")));
			TestFalse(TEXT("A struct type path that is too long to be a name is refused"),
				Import(FString::Printf(TEXT("{\"TestInstancedStruct\": {\"_structType\": \"/Script/%s\"}}"), *TooLongText)));
			TestTrue(TEXT("The refusal names _structType"), Error.Contains(TEXT("_structType")));
		}
		TestTrue(TEXT("Refused names change nothing"), Generator->TestName.IsNone() && Generator->TestNames.IsEmpty() && Generator->TestNameMap.IsEmpty()
			&& Generator->TestStruct.Label.IsNone() && Generator->TestStructMap.IsEmpty() && !Generator->TestInstancedStruct.IsValid());

		// The longest text that still is a name, and names in every one of those places, import.
		const FString LongestName = FString::ChrN(NAME_SIZE - 1, TEXT('L'));
		TestTrue(TEXT("Names of a valid length import in every place"), Import(FString::Printf(
			TEXT("{\"TestName\": \"%s\", \"TestNames\": [\"First\", \"Second\"], \"TestNameMap\": {\"Key\": 3}, \"TestStruct\": {\"Label\": \"Member\"}, \"TestStructMap\": {\"Entry\": {\"Label\": \"Inner\", \"Weight\": 0.5}}}"),
			*LongestName)));
		TestEqual(TEXT("The longest name is stored"), Generator->TestName.ToString(), LongestName);
		TestTrue(TEXT("The names of the array are stored in order"), Generator->TestNames.Num() == 2 && Generator->TestNames[0] == FName("First")
			&& Generator->TestNames[1] == FName("Second"));
		const int32* MapValue = Generator->TestNameMap.Find(FName("Key"));
		TestTrue(TEXT("The key of the map is stored with its value"), MapValue && *MapValue == 3);
		TestEqual(TEXT("The name inside the struct is stored"), Generator->TestStruct.Label, FName("Member"));
		const FAnimGenOfflineScriptingTestStruct* MapStruct = Generator->TestStructMap.Find(FName("Entry"));
		TestTrue(TEXT("The struct inside the map is stored"), MapStruct && MapStruct->Label == FName("Inner") && MapStruct->Weight == 0.5f);
		TestFalse(TEXT("A struct member that does not exist is refused inside a map"),
			Import(TEXT("{\"TestStructMap\": {\"Entry\": {\"Lable\": \"Inner\"}}}")));
		TestTrue(TEXT("The refusal names the member"), Error.Contains(TEXT("has no member named Lable")));
		TestFalse(TEXT("Null is refused for a number in a map"), Import(TEXT("{\"TestNameMap\": {\"Key\": null}}")));
		TestTrue(TEXT("The refused calls leave the maps alone"), Generator->TestStructMap.Num() == 1 && Generator->TestNameMap.Num() == 1);
	});

	It("RefuseStructTextThatCanNameObjects", [this]()
	{
		FFixture Fixture;
		if (!TestTrue(TEXT("The fixture sequence is built"), Fixture.IsValid()))
		{
			return;
		}
		const TStrongObjectPtr<UAnimGenOfflineScriptingTestGenerator> GeneratorGuard(NewObject<UAnimGenOfflineScriptingTestGenerator>(GetTransientPackage()));
		UAnimGenOfflineScriptingTestGenerator* Generator = GeneratorGuard.Get();
		UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
		if (!TestNotNull(TEXT("The test generator is created"), Generator) || !Generator || !Section)
		{
			return;
		}
		FString Error;
		const auto Import = [Generator, &Error](const FString& JsonText)
			{
				const TSharedPtr<FJsonObject> Values = ParseJson(JsonText);
				return Values.IsValid() && ImportPropertiesFromJson(Generator, *Values, FText::GetEmpty(), Error);
			};

		// The text form of a struct goes through the text import of the engine, which loads the objects it names. A double
		// slash there ends the editor and a path to nothing creates an empty package, so such text has to stop before it.
		TestFalse(TEXT("Struct text with a double slash path is refused"), Import(TEXT("{\"TestStruct\": \"(Reference=/Game//Characters/Foo.Foo)\"}")));
		TestTrue(TEXT("The refusal asks for a JSON object"), Error.Contains(TEXT("expects a JSON object with the members of AnimGenOfflineScriptingTestStruct")));
		TestFalse(TEXT("Struct text with a path that names nothing is refused"),
			Import(TEXT("{\"TestStruct\": \"(Reference=/Game/AnimGenOfflineScriptingTests/NoSuchStructAsset.NoSuchStructAsset)\"}")));
		TestNull(TEXT("Refused struct text creates no package"), FindPackage(nullptr, TEXT("/Game/AnimGenOfflineScriptingTests/NoSuchStructAsset")));
		TestFalse(TEXT("Struct text is refused inside a map"), Import(TEXT("{\"TestStructMap\": {\"Entry\": \"(Reference=/Game//Characters/Foo.Foo)\"}}")));
		TestFalse(TEXT("Text is refused for an instanced struct"), Import(TEXT("{\"TestInstancedStruct\": \"/Script/CoreUObject.Vector(X=1.0)\"}")));
		TestTrue(TEXT("Refused struct text changes nothing"), Generator->TestStruct.Reference == nullptr && Generator->TestStruct.Weight == 0.0f
			&& Generator->TestStructMap.IsEmpty() && !Generator->TestInstancedStruct.IsValid());

		// The same path inside the JSON object form reaches the path check of the reference itself.
		TestFalse(TEXT("A double slash path inside a struct object is refused"), Import(TEXT("{\"TestStruct\": {\"Reference\": \"/Game//Characters/Foo.Foo\"}}")));
		TestTrue(TEXT("The refusal says the text is no object path"), Error.Contains(TEXT("not an object path")));

		// A soft object path is one path string. Its members as a JSON object would store a path nothing checked.
		const TSharedPtr<FJsonObject> PathAsObject = ParseJson(TEXT("{\"OutputAsset\": {\"AssetPath\": {\"PackageName\": \"/Game//Bad\", \"AssetName\": \"Bad\"}}}"));
		const FString OutputAssetBefore = Section->GetExportOutputAssetPath().ToString();
		TestFalse(TEXT("The JSON object form of a soft object path is refused"),
			PathAsObject.IsValid() && ImportPropertiesFromJson(Section, *PathAsObject, FText::GetEmpty(), Error));
		TestTrue(TEXT("The refusal asks for a path string"), Error.Contains(TEXT("expects an object path string or null")));
		TestEqual(TEXT("The refused soft object path keeps its value"), Section->GetExportOutputAssetPath().ToString(), OutputAssetBefore);

		// A struct that can hold no reference keeps both forms, as long as its text is short.
		TestTrue(TEXT("A struct without references imports from text"), Import(TEXT("{\"TestVector\": \"(X=1.0,Y=2.0,Z=3.0)\"}")));
		TestTrue(TEXT("The text is applied"), Generator->TestVector.Equals(FVector(1.0, 2.0, 3.0)));
		TestTrue(TEXT("A struct without references imports from a JSON object"), Import(TEXT("{\"TestVector\": {\"X\": 4.0, \"Y\": 5.0, \"Z\": 6.0}}")));
		TestTrue(TEXT("The object is applied"), Generator->TestVector.Equals(FVector(4.0, 5.0, 6.0)));
		TestFalse(TEXT("Struct text of the length of a name is refused"),
			Import(FString::Printf(TEXT("{\"TestVector\": \"(X=1.0%s)\"}"), *FString::ChrN(NAME_SIZE, TEXT(' ')))));
		TestTrue(TEXT("The refusal says how long the text may be"), Error.Contains(TEXT("expects text of fewer than 1024 characters")));
		TestTrue(TEXT("The refused text changes nothing"), Generator->TestVector.Equals(FVector(4.0, 5.0, 6.0)));

		// An instanced struct names its type by path, which is checked as text and then has to be a loaded struct.
		TestFalse(TEXT("A struct type with a double slash is refused"), Import(TEXT("{\"TestInstancedStruct\": {\"_structType\": \"/Script//Bad.Struct\"}}")));
		TestFalse(TEXT("A struct type that is not loaded is refused"),
			Import(TEXT("{\"TestInstancedStruct\": {\"_structType\": \"/Script/CoreUObject.NoSuchStructForScriptingTests\"}}")));
		TestTrue(TEXT("The refusal says no such struct is loaded"), Error.Contains(TEXT("no such struct is loaded")));
		TestFalse(TEXT("A struct type that is no string is refused"), Import(TEXT("{\"TestInstancedStruct\": {\"_structType\": 5}}")));
		const FString TestStructPath = FAnimGenOfflineScriptingTestStruct::StaticStruct()->GetPathName();
		TestFalse(TEXT("A member the named struct does not have is refused"),
			Import(FString::Printf(TEXT("{\"TestInstancedStruct\": {\"_structType\": \"%s\", \"Wieght\": 0.25}}"), *TestStructPath)));
		TestTrue(TEXT("The refusal names the member of the held struct"), Error.Contains(TEXT("has no member named Wieght")));
		TestFalse(TEXT("A bad path inside the held struct is refused"),
			Import(FString::Printf(TEXT("{\"TestInstancedStruct\": {\"_structType\": \"%s\", \"Reference\": \"/Game//Characters/Foo.Foo\"}}"), *TestStructPath)));
		TestFalse(TEXT("Refused calls leave the instanced struct empty"), Generator->TestInstancedStruct.IsValid());
		TestTrue(TEXT("A loaded struct type with its members imports"),
			Import(FString::Printf(TEXT("{\"TestInstancedStruct\": {\"_structType\": \"%s\", \"Weight\": 0.25, \"Label\": \"Held\"}}"), *TestStructPath)));
		const FAnimGenOfflineScriptingTestStruct* HeldStruct = Generator->TestInstancedStruct.GetPtr<FAnimGenOfflineScriptingTestStruct>();
		TestTrue(TEXT("The instanced struct holds the named struct with its values"), HeldStruct && HeldStruct->Weight == 0.25f && HeldStruct->Label == FName("Held"));
		TestTrue(TEXT("The exported values pass back unchanged"), ValidatePropertiesJson(Generator, *ExportPropertiesToJson(Generator), Error));
	});

	It("RefuseNumbersThePropertyCannotHold", [this]()
	{
		const TStrongObjectPtr<UAnimGenOfflineScriptingTestGenerator> GeneratorGuard(NewObject<UAnimGenOfflineScriptingTestGenerator>(GetTransientPackage()));
		UAnimGenOfflineScriptingTestGenerator* Generator = GeneratorGuard.Get();
		if (!TestNotNull(TEXT("The test generator is created"), Generator) || !Generator)
		{
			return;
		}
		FString Error;
		const auto Import = [Generator, &Error](const FString& JsonText)
			{
				const TSharedPtr<FJsonObject> Values = ParseJson(JsonText);
				return Values.IsValid() && ImportPropertiesFromJson(Generator, *Values, FText::GetEmpty(), Error);
			};
		const auto ImportNumber = [Generator, &Error](const TCHAR* PropertyName, double Number)
			{
				const TSharedRef<FJsonObject> Values = MakeShared<FJsonObject>();
				Values->SetNumberField(PropertyName, Number);
				return ImportPropertiesFromJson(Generator, *Values, FText::GetEmpty(), Error);
			};

		Generator->TestFloat = 1.5f;
		Generator->TestValue = 5;
		Generator->TestByte = 7;
		TestFalse(TEXT("A number too large for a float is refused"), ImportNumber(TEXT("TestFloat"), 1.0e39));
		TestTrue(TEXT("The refusal says the number does not fit"), Error.Contains(TEXT("fits a float")));
		TestFalse(TEXT("Infinity is refused"), ImportNumber(TEXT("TestFloat"), std::numeric_limits<double>::infinity()));
		TestTrue(TEXT("The refusal asks for a finite number"), Error.Contains(TEXT("expects a finite number")));
		TestFalse(TEXT("Not a number is refused"), ImportNumber(TEXT("TestFloat"), std::numeric_limits<double>::quiet_NaN()));
		TestFalse(TEXT("Not a number is refused for a whole number"), ImportNumber(TEXT("TestValue"), std::numeric_limits<double>::quiet_NaN()));
		TestFalse(TEXT("A fraction is refused for a whole number"), Import(TEXT("{\"TestValue\": 2.5}")));
		TestTrue(TEXT("The refusal asks for a whole number"), Error.Contains(TEXT("expects a whole number, got 2.5")));
		TestFalse(TEXT("A number above the range of the property is refused"), Import(TEXT("{\"TestValue\": 3000000000}")));
		TestTrue(TEXT("The refusal gives the range"), Error.Contains(TEXT("from -2147483648 to 2147483647")));
		TestFalse(TEXT("A negative number is refused for an unsigned property"), Import(TEXT("{\"TestByte\": -1}")));
		TestFalse(TEXT("A number above an unsigned byte is refused"), Import(TEXT("{\"TestByte\": 256}")));
		TestTrue(TEXT("The refusal gives the range of a byte"), Error.Contains(TEXT("from 0 to 255")));
		TestFalse(TEXT("A fraction is refused as an enum value"), Import(TEXT("{\"MovementSource\": 0.5}")));
		const TSharedRef<FJsonObject> VectorValues = MakeShared<FJsonObject>();
		const TSharedRef<FJsonObject> VectorMembers = MakeShared<FJsonObject>();
		VectorMembers->SetNumberField(TEXT("X"), std::numeric_limits<double>::infinity());
		VectorValues->SetObjectField(TEXT("TestVector"), VectorMembers);
		TestFalse(TEXT("Infinity is refused inside a struct"), ImportPropertiesFromJson(Generator, *VectorValues, FText::GetEmpty(), Error));
		TestTrue(TEXT("Refused numbers change nothing"), Generator->TestFloat == 1.5f && Generator->TestValue == 5 && Generator->TestByte == 7
			&& Generator->TestVector.IsZero());

		TestTrue(TEXT("Numbers the properties can hold import"), Import(TEXT("{\"TestFloat\": 2.5, \"TestValue\": -7.0, \"TestByte\": 255}")));
		TestTrue(TEXT("The numbers are applied"), Generator->TestFloat == 2.5f && Generator->TestValue == -7 && Generator->TestByte == 255);
	});

	It("RefuseJsonOfTheWrongShape", [this]()
	{
		const TStrongObjectPtr<UAnimGenOfflineScriptingTestGenerator> GeneratorGuard(NewObject<UAnimGenOfflineScriptingTestGenerator>(GetTransientPackage()));
		UAnimGenOfflineScriptingTestGenerator* Generator = GeneratorGuard.Get();
		if (!TestNotNull(TEXT("The test generator is created"), Generator) || !Generator)
		{
			return;
		}
		FString Error;
		const auto Import = [Generator, &Error](const FString& JsonText)
			{
				const TSharedPtr<FJsonObject> Values = ParseJson(JsonText);
				return Values.IsValid() && ImportPropertiesFromJson(Generator, *Values, FText::GetEmpty(), Error);
			};

		// The converter of the engine reads the first element of an array into a single value, which would hide a wrong call.
		Generator->TestValue = 5;
		TestFalse(TEXT("An array is refused for a number"), Import(TEXT("{\"TestValue\": [3, \"junk\"]}")));
		TestTrue(TEXT("The refusal says an array came for one value"), Error.Contains(TEXT("TestValue expects a single value, got an array")));
		TestFalse(TEXT("An empty array is refused for a flag"), Import(TEXT("{\"bTestGate\": []}")));
		TestFalse(TEXT("An array is refused for a struct"), Import(TEXT("{\"TestStruct\": [{\"Weight\": 0.5}]}")));
		TestTrue(TEXT("The refusal asks for an object"), Error.Contains(TEXT("TestStruct expects an object, got an array")));
		TestFalse(TEXT("An array is refused for a map"), Import(TEXT("{\"TestNameMap\": [1]}")));
		TestFalse(TEXT("An array is refused for an element of an array"), Import(TEXT("{\"TestNames\": [[\"First\"]]}")));
		TestFalse(TEXT("An object is refused for a number"), Import(TEXT("{\"TestValue\": {\"Value\": 3}}")));
		TestTrue(TEXT("The refusal says an object came for a number"), Error.Contains(TEXT("expects a number, got an object")));
		TestFalse(TEXT("An object is refused for a flag"), Import(TEXT("{\"bTestGate\": {}}")));
		TestFalse(TEXT("An object is refused for a name"), Import(TEXT("{\"TestName\": {\"Name\": \"First\"}}")));
		TestTrue(TEXT("Refused shapes change nothing"), Generator->TestValue == 5 && !Generator->bTestGate && Generator->TestStruct.Weight == 0.0f
			&& Generator->TestNameMap.IsEmpty() && Generator->TestNames.IsEmpty() && Generator->TestName.IsNone());
		TestTrue(TEXT("An array still imports into an array"), Import(TEXT("{\"TestNames\": [\"First\", \"Second\"]}")));
		TestEqual(TEXT("The array holds its elements"), Generator->TestNames.Num(), 2);

		// An instanced struct that holds no struct has nowhere to put members, and the converter would drop them in silence.
		TestFalse(TEXT("Members for an empty instanced struct are refused"), Import(TEXT("{\"TestInstancedStruct\": {\"Weight\": 0.25}}")));
		TestTrue(TEXT("The refusal asks for the struct type"), Error.Contains(TEXT("Add _structType")));
		TestTrue(TEXT("An object without members leaves an empty instanced struct as it is"), Import(TEXT("{\"TestInstancedStruct\": {}}")));
		TestFalse(TEXT("The instanced struct is still empty"), Generator->TestInstancedStruct.IsValid());

		// Null clears a soft path that is a member of a struct, as it clears one that is a property.
		const FString SettingsStructPath = FAnimGenOfflineCharacterSettings::StaticStruct()->GetPathName();
		const FString MeshPath = TEXT("/Game/AnimGenOfflineScriptingTests/Mesh.Mesh");
		TestTrue(TEXT("A soft path member takes a path"),
			Import(FString::Printf(TEXT("{\"TestInstancedStruct\": {\"_structType\": \"%s\", \"SkeletalMeshPath\": \"%s\"}}"), *SettingsStructPath, *MeshPath)));
		const FAnimGenOfflineCharacterSettings* HeldSettings = Generator->TestInstancedStruct.GetPtr<FAnimGenOfflineCharacterSettings>();
		TestTrue(TEXT("The soft path member holds the path"), HeldSettings && HeldSettings->SkeletalMeshPath.ToString() == MeshPath);
		TestTrue(TEXT("Null is accepted for a soft path member"), Import(TEXT("{\"TestInstancedStruct\": {\"SkeletalMeshPath\": null}}")));
		HeldSettings = Generator->TestInstancedStruct.GetPtr<FAnimGenOfflineCharacterSettings>();
		TestTrue(TEXT("Null cleared the soft path and kept the struct"), HeldSettings && HeldSettings->SkeletalMeshPath.IsNull());
		TestFalse(TEXT("Null is still refused for a member that is no reference"), Import(TEXT("{\"TestInstancedStruct\": {\"Source\": null}}")));
		TestTrue(TEXT("The refusal names the member"), Error.Contains(TEXT("does not accept null for its member Source")));
	});

	It("ReportTheFunctionAScriptCalled", [this]()
	{
		// A script error raised outside a script logs its message and an empty script call stack.
		AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
		AddExpectedMessagePlain(TEXT("ScriptingOuterFunction: wrapped failure"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		AddExpectedMessagePlain(TEXT("ScriptingInnerFunction: plain failure"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		{
			// The outermost name wins, so a function that wraps a function that wraps another still reports itself.
			const FScopedScriptFunctionName OuterName(TEXT("ScriptingOuterFunction"));
			const FScopedScriptFunctionName NestedName(TEXT("ScriptingNestedFunction"));
			RaiseScriptError(TEXT("ScriptingInnerFunction"), FString(TEXT("wrapped failure")));
		}
		RaiseScriptError(TEXT("ScriptingInnerFunction"), FString(TEXT("plain failure")));

		TestTrue(TEXT("The missing animation error names the call to make first"),
			MakeNoGeneratedAnimationError().Contains(TEXT("Call GenerateAnimationsAsync with the section first")));

		const TSharedRef<FJsonObject> ExclusiveRange = MakeShared<FJsonObject>();
		SetJsonFrameRange(*ExclusiveRange, 10.0, 39.0, 40.0, true);
		TestTrue(TEXT("A range whose end_frame is exclusive reports every field"), GetJsonNumber(ExclusiveRange, TEXT("start_frame")) == 10.0
			&& GetJsonNumber(ExclusiveRange, TEXT("last_frame")) == 39.0 && GetJsonNumber(ExclusiveRange, TEXT("end_frame_exclusive")) == 40.0
			&& GetJsonNumber(ExclusiveRange, TEXT("end_frame")) == 40.0);
		const TSharedRef<FJsonObject> InclusiveRange = MakeShared<FJsonObject>();
		SetJsonFrameRange(*InclusiveRange, 10.0, 39.0, 40.0, false);
		TestTrue(TEXT("A range whose end_frame is the last frame reports that frame"), GetJsonNumber(InclusiveRange, TEXT("end_frame")) == 39.0
			&& GetJsonNumber(InclusiveRange, TEXT("last_frame")) == 39.0 && GetJsonNumber(InclusiveRange, TEXT("end_frame_exclusive")) == 40.0);
	});

	It("CaptureTheNewestLogLines", [this]()
	{
		// The lines go straight to the capture, since a test run lowers the verbosity of the warnings it logs.
		FScopedLogCapture Capture(LogAnimGenOffline.GetCategoryName());
		Capture.Serialize(TEXT("ScriptingCaptureTest other category"), ELogVerbosity::Warning, LogTemp.GetCategoryName());
		Capture.Serialize(TEXT("ScriptingCaptureTest quiet line"), ELogVerbosity::Display, LogAnimGenOffline.GetCategoryName());
		constexpr int32 NumLoggedLines = 20;
		TStringBuilder<64> LineText;
		for (int32 LineIndex = 0; LineIndex < NumLoggedLines; ++LineIndex)
		{
			LineText.Reset();
			LineText.Appendf(TEXT("ScriptingCaptureTest line %d end"), LineIndex);
			Capture.Serialize(*LineText, ELogVerbosity::Warning, LogAnimGenOffline.GetCategoryName());
		}
		const FString Everything = Capture.GetSummary(1000);
		TestTrue(TEXT("The newest line is captured"), Everything.Contains(TEXT("line 19 end")));
		TestFalse(TEXT("A full capture let go of its oldest line"), Everything.Contains(TEXT("line 0 end")));
		TestFalse(TEXT("A line of another category is left out"), Everything.Contains(TEXT("other category")));
		TestFalse(TEXT("A line below a warning is left out"), Everything.Contains(TEXT("quiet line")));
		TestTrue(TEXT("The summary quotes the newest lines"), Capture.GetSummary(2).Contains(TEXT("line 19 end")) && Capture.GetSummary(2).Contains(TEXT("line 18 end"))
			&& !Capture.GetSummary(2).Contains(TEXT("line 17 end")));
	});

	It("CaptureLinesAsSoonAsTheyAreLogged", [this]()
	{
		// The editor log thread would get a line from the game thread later, but a script error quotes the capture right after the call.
		AddExpectedMessagePlain(TEXT("ScriptingCaptureTest logged on the game thread"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		AddExpectedMessagePlain(TEXT("ScriptingCaptureTest logged on another thread"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		FScopedLogCapture Capture(LogAnimGenOffline.GetCategoryName());
		GLog->Serialize(TEXT("ScriptingCaptureTest logged on the game thread"), ELogVerbosity::Warning, LogAnimGenOffline.GetCategoryName());
		TestTrue(TEXT("A line logged on the game thread is captured when its call returns"),
			Capture.GetSummary().Contains(TEXT("logged on the game thread")));
		Async(EAsyncExecution::Thread, []()
			{
				GLog->Serialize(TEXT("ScriptingCaptureTest logged on another thread"), ELogVerbosity::Warning, LogAnimGenOffline.GetCategoryName());
			}).Wait();
		TestTrue(TEXT("A line logged on another thread is captured when that thread is done"),
			Capture.GetSummary().Contains(TEXT("logged on another thread")));
	});
}

// 1. Read all settings and verify the four groups, that each setting is listed once, and that the result without info has every value of the full result.
// 2. Pass an unknown name, a wrong type, a valid value next to a refused one and a name that is too long, and verify each raises a script error and changes no setting.
// 3. Flip a global draw toggle by its id, pass edited GetSettings results back for the toggle and for live_update_enabled, and verify each edit applies.
// 4. Pass two different values for one setting and a wrong type for a global setting, and verify both are refused.
// 5. Flip and restore bAutoRewindAfterGenerate, and verify it is stored in the user config and the default config file of the project is not written.
// 6. Read the worker status and verify the totals, the graphics memory sum and that each listed worker is found by its script and its generator class.
// 7. Restore the draw toggle and Live Updates on scope exit.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingSettingsTest, "Animation.AnimGenOffline.Core.Scripting.Settings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingSettingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
	{
		return false;
	}

	const FString SettingsText = Subsystem->GetSettings();
	const TSharedPtr<FJsonObject> Settings = ParseJson(SettingsText);
	if (!TestTrue(TEXT("GetSettings returns a JSON object"), Settings.IsValid()))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* EditorSettings = nullptr;
	const TSharedPtr<FJsonObject>* UserState = nullptr;
	const TSharedPtr<FJsonObject>* GlobalSettings = nullptr;
	const TSharedPtr<FJsonObject>* Info = nullptr;
	if (!TestTrue(TEXT("The settings are grouped"), Settings->TryGetObjectField(TEXT("editor_settings"), EditorSettings)
		&& Settings->TryGetObjectField(TEXT("user_state"), UserState) && Settings->TryGetObjectField(TEXT("global_settings"), GlobalSettings)
		&& Settings->TryGetObjectField(TEXT("info"), Info) && EditorSettings && UserState && GlobalSettings && Info
		&& EditorSettings->IsValid() && UserState->IsValid() && GlobalSettings->IsValid() && Info->IsValid())
		|| !EditorSettings || !UserState || !GlobalSettings || !Info)
	{
		return false;
	}
	TestTrue(TEXT("Editor settings are keyed by property name"), (*EditorSettings)->HasField(TEXT("bAutoRewindAfterGenerate")));
	TestTrue(TEXT("Global settings are keyed by setting id"), (*GlobalSettings)->HasField(TEXT("AnimGenOffline.DrawTargetPoses")));
	TestEqual(TEXT("live_update_enabled reports Live Updates"), Settings->GetBoolField(TEXT("live_update_enabled")), Subsystem->IsLiveUpdateEnabled());
	TestFalse(TEXT("Live Updates is listed once, not also in the user state"), (*UserState)->HasField(TEXT("bLiveUpdateEnabled")));
	TestFalse(TEXT("A draw toggle is listed once, under its global setting id"), (*UserState)->HasField(TEXT("bDrawTargetPoses")));
	TestTrue(TEXT("Live Updates is described"), (*Info)->HasField(TEXT("live_update_enabled")));
	const TSharedPtr<FJsonObject>* RewindInfo = nullptr;
	if (TestTrue(TEXT("Each setting is described"), (*Info)->TryGetObjectField(TEXT("bAutoRewindAfterGenerate"), RewindInfo) && RewindInfo && RewindInfo->IsValid()))
	{
		TestEqual(TEXT("The description names the group"), (*RewindInfo)->GetStringField(TEXT("group")), FString(TEXT("editor_settings")));
		TestEqual(TEXT("The description has the display name"), (*RewindInfo)->GetStringField(TEXT("display_name")), FString(TEXT("Auto Rewind After Generate")));
	}

	// Without the info block the same values come back, so a script that only reads values gets a short result.
	const TSharedPtr<FJsonObject> ValuesOnly = ParseJson(Subsystem->GetSettings(false));
	if (TestTrue(TEXT("GetSettings without info returns a JSON object"), ValuesOnly.IsValid()) && ValuesOnly.IsValid())
	{
		TestFalse(TEXT("GetSettings without info leaves the info block out"), ValuesOnly->HasField(TEXT("info")));
		ValuesOnly->SetObjectField(TEXT("info"), *Info);
		TestEqual(TEXT("GetSettings without info has every value of the full result"), UE::AnimGenOffline::Scripting::JsonToString(ValuesOnly.ToSharedRef()),
			UE::AnimGenOffline::Scripting::JsonToString(Settings.ToSharedRef()));
	}

	// A script error raised outside a script logs its message and an empty script call stack.
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("there is no setting named NoSuchSetting"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("bAutoRewindAfterGenerate expects true or false"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
	AddExpectedMessagePlain(TEXT("LastCharacterFavoriteId expects a name of fewer than 1024 characters"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);

	// The two per user toggles this test flips are put back when it ends, also when a check in between fails. They are put
	// back through the objects that hold them, not through the functions under test.
	const TCHAR* ToggleId = TEXT("AnimGenOffline.DrawTargetPoses");
	const bool bToggleBefore = (*GlobalSettings)->GetBoolField(ToggleId);
	const bool bLiveUpdateBefore = Subsystem->IsLiveUpdateEnabled();
	ON_SCOPE_EXIT
	{
		UE::AnimGenOffline::FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<UE::AnimGenOffline::FAnimGenOfflineModule>("AnimGenOffline");
		if (Module)
		{
			Module->GetRegistry().SetGlobalSettingBool(FName(ToggleId), bToggleBefore);
		}
		if (UAnimGenOfflineEditorUserState* RestoredUserState = GetMutableDefault<UAnimGenOfflineEditorUserState>())
		{
			RestoredUserState->SetLiveUpdateEnabled(bLiveUpdateBefore);
		}
	};

	TestTrue(TEXT("An unknown setting returns nothing"), Subsystem->SetSettings(TEXT("{\"NoSuchSetting\": 1}")).IsEmpty());
	TestTrue(TEXT("A value of the wrong type returns nothing"),
		Subsystem->SetSettings(TEXT("{\"bAutoRewindAfterGenerate\": \"yes\"}")).IsEmpty());

	// The toggle is valid and lives on another settings object than the refused value, and it comes first. Applying
	// the values one object at a time would flip it before the refusal, so it shows whether everything is checked first.
	TestTrue(TEXT("A call with a valid value on one object and a refused value on another returns nothing"), Subsystem->SetSettings(
		FString::Printf(TEXT("{\"%s\": %s, \"bAutoRewindAfterGenerate\": \"yes\"}"), ToggleId, bToggleBefore ? TEXT("false") : TEXT("true"))).IsEmpty());
	TestEqual(TEXT("The valid value of the refused call is not applied"),
		GetJsonBool(GetJsonObject(ParseJson(Subsystem->GetSettings()), TEXT("global_settings")), ToggleId, !bToggleBefore), bToggleBefore);

	// A name of 1024 characters or more ends the editor when it is created, which validation of the settings would do.
	TestTrue(TEXT("A name that is too long returns nothing"), Subsystem->SetSettings(
		FString::Printf(TEXT("{\"LastCharacterFavoriteId\": \"%s\"}"), *FString::ChrN(NAME_SIZE, TEXT('N')))).IsEmpty());
	TestEqual(TEXT("Refused calls change no setting"), Subsystem->GetSettings(), SettingsText);

	// The success path runs on a draw toggle, which lives in the per user config.
	const TSharedPtr<FJsonObject> Toggled = ParseJson(Subsystem->SetSettings(FString::Printf(TEXT("{\"%s\": %s}"), ToggleId, bToggleBefore ? TEXT("false") : TEXT("true"))));
	TestTrue(TEXT("SetSettings sets a setting by its id and returns the settings"),
		GetJsonBool(GetJsonObject(Toggled, TEXT("global_settings")), ToggleId, bToggleBefore) == !bToggleBefore);

	// The result of GetSettings, edited and passed back as a whole, must apply the edit. No other name of the setting may undo it.
	const TSharedPtr<FJsonObject> Edited = ParseJson(Subsystem->GetSettings());
	GetJsonObject(Edited, TEXT("global_settings"))->SetBoolField(ToggleId, bToggleBefore);
	const TSharedPtr<FJsonObject> RoundTrip = Edited.IsValid() ? ParseJson(Subsystem->SetSettings(UE::AnimGenOffline::Scripting::JsonToString(Edited.ToSharedRef()))) : nullptr;
	TestTrue(TEXT("An edited GetSettings result applies its edit"),
		RoundTrip.IsValid() && GetJsonBool(GetJsonObject(RoundTrip, TEXT("global_settings")), ToggleId, !bToggleBefore) == bToggleBefore);
	const TSharedPtr<FJsonObject> LiveEdited = ParseJson(Subsystem->GetSettings());
	if (TestTrue(TEXT("GetSettings returns a JSON object again"), LiveEdited.IsValid()))
	{
		LiveEdited->SetBoolField(TEXT("live_update_enabled"), !bLiveUpdateBefore);
		TestFalse(TEXT("The edited result is accepted"), Subsystem->SetSettings(UE::AnimGenOffline::Scripting::JsonToString(LiveEdited.ToSharedRef())).IsEmpty());
		TestEqual(TEXT("An edit of live_update_enabled in the whole result is applied"), Subsystem->IsLiveUpdateEnabled(), !bLiveUpdateBefore);
		Subsystem->SetLiveUpdateEnabled(bLiveUpdateBefore);
	}
	AddExpectedMessagePlain(TEXT("are the same setting but were given different values"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Two different values for one setting are refused"),
		Subsystem->SetSettings(TEXT("{\"live_update_enabled\": true, \"bLiveUpdateEnabled\": false}")).IsEmpty());
	TestEqual(TEXT("The refused call leaves Live Updates as it was"), Subsystem->IsLiveUpdateEnabled(), bLiveUpdateBefore);
	AddExpectedMessagePlain(TEXT("AnimGenOffline.DrawTargetPoses expects true or false"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A wrong type for a global setting is refused under the id the caller used"),
		Subsystem->SetSettings(FString::Printf(TEXT("{\"%s\": \"yes\"}"), ToggleId)).IsEmpty());

	// The editor settings keep their project defaults in a default config file under source control. A script sets values of
	// this user, so they go into the user config and the default file stays. The value is put back the same way.
	{
		UAnimGenOfflineEditorSettings* EditorSettingsObject = GetMutableDefault<UAnimGenOfflineEditorSettings>();
		const UClass* EditorSettingsClass = UAnimGenOfflineEditorSettings::StaticClass();
		if (!EditorSettingsObject || !EditorSettingsClass || !GConfig || !EditorSettings || !EditorSettings->IsValid())
		{
			AddError(TEXT("The editor settings or the config system are missing."));
			return false;
		}
		const FString DefaultConfigFile = EditorSettingsObject->GetDefaultConfigFilename();
		FString DefaultConfigBefore;
		FFileHelper::LoadFileToString(DefaultConfigBefore, *DefaultConfigFile);
		const bool bRewindBefore = (*EditorSettings)->GetBoolField(TEXT("bAutoRewindAfterGenerate"));
		const auto SetRewind = [Subsystem](bool bRewind)
			{
				return ParseJson(Subsystem->SetSettings(FString::Printf(TEXT("{\"bAutoRewindAfterGenerate\": %s}"), bRewind ? TEXT("true") : TEXT("false"))));
			};
		const TSharedPtr<FJsonObject> Rewound = SetRewind(!bRewindBefore);
		bool bStoredRewind = bRewindBefore;
		const bool bStored = GConfig->GetBool(*EditorSettingsClass->GetPathName(), TEXT("bAutoRewindAfterGenerate"), bStoredRewind, EditorSettingsClass->GetConfigName());
		SetRewind(bRewindBefore);
		FString DefaultConfigAfter;
		FFileHelper::LoadFileToString(DefaultConfigAfter, *DefaultConfigFile);
		TestEqual(TEXT("SetSettings applies an editor setting"),
			GetJsonBool(GetJsonObject(Rewound, TEXT("editor_settings")), TEXT("bAutoRewindAfterGenerate"), bRewindBefore), !bRewindBefore);
		TestTrue(TEXT("The editor setting is stored in the user config"), bStored && bStoredRewind == !bRewindBefore);
		TestEqual(TEXT("The default config file of the project is not written"), DefaultConfigAfter, DefaultConfigBefore);
		TestEqual(TEXT("The editor setting is put back"), GetDefault<UAnimGenOfflineEditorSettings>()->GetRewindAfterGenerate(), bRewindBefore);
	}

	const TSharedPtr<FJsonObject> WorkerStatus = ParseJson(Subsystem->GetWorkerStatus());
	if (TestTrue(TEXT("GetWorkerStatus returns a JSON object"), WorkerStatus.IsValid()))
	{
		TestTrue(TEXT("The status lists workers and totals"), WorkerStatus->HasField(TEXT("workers")) && WorkerStatus->HasField(TEXT("total_vram_bytes"))
			&& WorkerStatus->HasField(TEXT("is_generating")));

		// The figure the Statistics entry of the toolbar shows: the graphics memory of the editor plus that of the workers.
		// editor_vram_bytes is null when the editor runs without a graphics card to ask.
		TestTrue(TEXT("The status reports the graphics memory of the editor and the sum"),
			WorkerStatus->HasField(TEXT("editor_vram_bytes")) && WorkerStatus->HasField(TEXT("vram_used_bytes")));
		double EditorVideoMemoryBytes = 0.0;
		double WorkerVideoMemoryBytes = 0.0;
		double UsedVideoMemoryBytes = 0.0;
		const bool bHasEditorVideoMemory = WorkerStatus->TryGetNumberField(TEXT("editor_vram_bytes"), EditorVideoMemoryBytes);
		if (TestTrue(TEXT("The worker total and the sum are numbers"), WorkerStatus->TryGetNumberField(TEXT("total_vram_bytes"), WorkerVideoMemoryBytes)
			&& WorkerStatus->TryGetNumberField(TEXT("vram_used_bytes"), UsedVideoMemoryBytes)))
		{
			TestEqual(TEXT("vram_used_bytes is the editor plus the workers"), UsedVideoMemoryBytes,
				(bHasEditorVideoMemory ? EditorVideoMemoryBytes : 0.0) + WorkerVideoMemoryBytes);
			TestTrue(TEXT("An editor that reports its graphics memory uses some"), !bHasEditorVideoMemory || EditorVideoMemoryBytes > 0.0);
		}

		// The accessors for other plugins must report each listed worker, found by its script and by its generator class.
		const TArray<TSharedPtr<FJsonValue>>* WorkerValues = nullptr;
		if (WorkerStatus->TryGetArrayField(TEXT("workers"), WorkerValues) && WorkerValues)
		{
			for (const TSharedPtr<FJsonValue>& WorkerValue : *WorkerValues)
			{
				const TSharedPtr<FJsonObject>* Worker = nullptr;
				if (!WorkerValue.IsValid() || !WorkerValue->TryGetObject(Worker) || !Worker || !Worker->IsValid())
				{
					continue;
				}
				const FString ScriptPath = (*Worker)->GetStringField(TEXT("script"));
				FAnimGenOfflineWorkerStatus StatusByScript;
				if (TestTrue(TEXT("A listed worker is found by its script"), Subsystem->FindWorkerStatusByScript(ScriptPath, StatusByScript)))
				{
					TestEqual(TEXT("The status name matches the JSON"), StatusByScript.Status, (*Worker)->GetStringField(TEXT("status")));
					TestEqual(TEXT("The running state matches the JSON"), StatusByScript.bIsRunning, (*Worker)->GetBoolField(TEXT("is_running")));
					TestEqual(TEXT("The model state matches the JSON"), FString(LexToString(StatusByScript.ModelState)), (*Worker)->GetStringField(TEXT("model_state")));
					TestTrue(TEXT("A worker that is not running holds no model"), StatusByScript.bIsRunning
						|| (StatusByScript.ModelState == EAnimGenOfflineWorkerModelState::NotLoaded && StatusByScript.ModelDetailFlags == 0));
				}
				FString GeneratorClassPath;
				const UClass* GeneratorClass = (*Worker)->TryGetStringField(TEXT("generator_class"), GeneratorClassPath)
					? FindObject<UClass>(nullptr, *GeneratorClassPath) : nullptr;
				if (GeneratorClass)
				{
					FAnimGenOfflineWorkerStatus StatusByClass;
					TestTrue(TEXT("A worker is found by its generator class"), Subsystem->FindWorkerStatusByGeneratorClass(GeneratorClass, StatusByClass)
						&& FPaths::IsSamePath(StatusByClass.ScriptPath, ScriptPath));
				}
			}
		}
		FAnimGenOfflineWorkerStatus MissingStatus;
		TestFalse(TEXT("An unknown worker script is not found"), Subsystem->FindWorkerStatusByScript(TEXT("NoSuchWorkerScript.py"), MissingStatus));
		TestFalse(TEXT("A null generator class is not found"), Subsystem->FindWorkerStatusByGeneratorClass(nullptr, MissingStatus));
	}
	return true;
}

// 1. Register the test generator, verify a null sequence and a null section raise script errors, and open a test level sequence.
// 2. Verify an abstract class, an unregistered class and an unknown favorite add nothing, then add a character with a spline, a transform track and an automatic Control Rig.
// 3. Verify its description, volatile fields and binding label, that a label read stores nothing on an unlabeled actor, and that edit mode switches on and off.
// 4. Add characters without options, with the project defaults and with FK bone controls, set up rigs later, and verify edit mode and the rig classes follow the options.
// 5. Verify contradicting arguments, an actor class without a mesh, an option value outside the enum and a batch import output path that is too long add nothing.
// 6. Remove the first character with its spline and verify one undo brings it back, then remove a character with bRemoveSpline false and verify its spline stays.
// 7. On the next tick close the sequence, unregister the generator and reset the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingCharactersTest, "Animation.AnimGenOffline.Core.Scripting.Characters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingCharactersTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
	{
		return false;
	}

	FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
	if (!TestNotNull(TEXT("The AnimGenOffline module is loaded"), Module) || !Module)
	{
		return false;
	}

	// Sequencer builds a section editor for the test generator, which needs its editor factory registered.
	FAnimGenOfflineRegistry& Registry = Module->GetRegistry();
	const bool bRegisterGenerator = !Registry.HasPoseGeneratorFactory(UAnimGenOfflineRegressionGenerator::StaticClass());
	if (bRegisterGenerator)
	{
		Registry.RegisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
	}
	const auto UnregisterGenerator = [bRegisterGenerator]()
		{
			FAnimGenOfflineModule* LoadedModule = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
			if (bRegisterGenerator && LoadedModule)
			{
				LoadedModule->GetRegistry().UnregisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass());
			}
		};

	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	const TSharedPtr<FJsonObject> Favorites = ParseJson(Subsystem->ListCharacterFavorites());
	TestTrue(TEXT("ListCharacterFavorites returns its favorites"), Favorites.IsValid() && Favorites->HasField(TEXT("favorites")));

	AddExpectedMessagePlain(TEXT("AddCharacter: the level sequence is null"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("A null sequence adds nothing"), Subsystem->AddCharacter(nullptr, nullptr, UAnimGenOfflineRegressionGenerator::StaticClass()));
	AddExpectedMessagePlain(TEXT("DescribeCharacter: the section is null"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A null section describes nothing"), Subsystem->DescribeCharacter(nullptr).IsEmpty());

	const TSharedRef<FAnimGenOfflineTestLevelSequence> Sequence = MakeShared<FAnimGenOfflineTestLevelSequence>(TEXT("LS_ScriptingCharacters"));
	if (!TestTrue(TEXT("The test level sequence is open in Sequencer"), Sequence->IsOpen()))
	{
		UnregisterGenerator();
		return false;
	}
	AddExpectedMessagePlain(TEXT("cannot be instanced"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("An abstract pose generator class adds nothing"),
		Subsystem->AddCharacter(Sequence->GetLevelSequence(), nullptr, UAnimGenOfflinePoseGenerator::StaticClass()));
	if (!Registry.HasPoseGeneratorFactory(UAnimGenOfflineScriptingOtherSkeletonGenerator::StaticClass()))
	{
		AddExpectedMessagePlain(TEXT("AddCharacter: the pose generator class AnimGenOfflineScriptingOtherSkeletonGenerator is not registered"),
			ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		TestNull(TEXT("A pose generator class without a registered editor adds nothing"),
			Subsystem->AddCharacter(Sequence->GetLevelSequence(), nullptr, UAnimGenOfflineScriptingOtherSkeletonGenerator::StaticClass()));
	}
	AddExpectedMessagePlain(TEXT("there is no character favorite named"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("An unknown favorite adds nothing"),
		Subsystem->AddCharacterFromFavorite(Sequence->GetLevelSequence(), TEXT("No Such Favorite For Scripting Tests")));

	UAnimGenOfflineGeneratorSection* Section = Subsystem->AddCharacter(
		Sequence->GetLevelSequence(), nullptr, UAnimGenOfflineRegressionGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Enabled,
		EAnimGenOfflineCharacterFeature::Enabled, EAnimGenOfflineCharacterFeature::Enabled, nullptr);
	TestFalse(TEXT("AddCharacter leaves no transaction open"), GEditor && GEditor->IsTransactionActive());
	if (!TestNotNull(TEXT("AddCharacter returns the Generated Animation section"), Section) || !Section)
	{
		Sequence->Close();
		UnregisterGenerator();
		return false;
	}
	const UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	TestTrue(TEXT("The section has the requested pose generator"), Generator && Generator->GetClass() == UAnimGenOfflineRegressionGenerator::StaticClass());

	const TSharedPtr<FJsonObject> Description = ParseJson(Subsystem->DescribeCharacter(Section));
	if (TestTrue(TEXT("DescribeCharacter returns a JSON object"), Description.IsValid()))
	{
		TestEqual(TEXT("The mesh is the generation mesh"), Description->GetStringField(TEXT("skeletal_mesh")), FString(TestAssetPaths::MannyMesh));
		TestFalse(TEXT("The character has a spline actor"), Description->HasTypedField<EJson::Null>(TEXT("spline_actor")));
		TestTrue(TEXT("The character has a transform track"), Description->GetBoolField(TEXT("has_transform_track")));
		TestFalse(TEXT("The character has a managed Control Rig track"), Description->HasTypedField<EJson::Null>(TEXT("control_rig_track")));
		TestTrue(TEXT("The rig is managed"), Description->GetBoolField(TEXT("is_managed_rig")));
		TestFalse(TEXT("A new character starts in view mode"), Description->GetBoolField(TEXT("is_editing")));

		// The spawned actor carries the name of its binding as its label from the start, which Sequencer gives it again on every spawn.
		const AActor* SpawnedActor = FindObject<AActor>(nullptr, *GetJsonString(Description, TEXT("actor")));
		TestTrue(TEXT("A new spawned character is labeled with its binding name"), SpawnedActor
			&& GetJsonString(Description, TEXT("actor_label")) == GetJsonString(Description, TEXT("binding_name"))
			&& SpawnedActor->GetActorLabel(false) == GetJsonString(Description, TEXT("binding_name")));
		const FString SectionLabel = GetJsonString(ParseJson(Subsystem->DescribeSection(Section)), TEXT("actor_label"));
		TestEqual(TEXT("DescribeSection reports the same label"), SectionLabel, GetJsonString(Description, TEXT("binding_name")));

		// Sequencer replaces the actor objects of a spawned character and spline when it spawns them again, so the reads name those fields.
		TArray<FString> CharacterVolatileFields;
		TArray<FString> SectionVolatileFields;
		Description->TryGetStringArrayField(TEXT("volatile_fields"), CharacterVolatileFields);
		const TSharedPtr<FJsonObject> SectionDescription = ParseJson(Subsystem->DescribeSection(Section));
		if (SectionDescription.IsValid())
		{
			SectionDescription->TryGetStringArrayField(TEXT("volatile_fields"), SectionVolatileFields);
		}
		TestTrue(TEXT("DescribeCharacter names the actor and the spline actor as volatile"), CharacterVolatileFields.Num() == 2
			&& CharacterVolatileFields.Contains(TEXT("actor")) && CharacterVolatileFields.Contains(TEXT("spline_actor")));
		TestTrue(TEXT("DescribeSection names the actor, the generation progress and the age of the last result as volatile"), SectionVolatileFields.Num() == 6
			&& SectionVolatileFields.Contains(TEXT("actor")) && SectionVolatileFields.Contains(TEXT("generation.last_result.seconds_ago"))
			&& SectionVolatileFields.Contains(TEXT("generation.state")) && SectionVolatileFields.Contains(TEXT("generation.progress"))
			&& SectionDescription.IsValid() && SectionDescription->HasField(TEXT("actor")));
	}

	// A read reports the default label of an actor without a label and stores none, so reading changes nothing.
	UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	AActor* UnlabeledActor = nullptr;
	if (EditorWorld)
	{
		FActorSpawnParameters SpawnParameters;
		SpawnParameters.ObjectFlags = RF_Transient;
		SpawnParameters.bTemporaryEditorActor = true;
		SpawnParameters.bCreateActorPackage = false;
		// An open Scene Outliner reads the label of an actor it lists, and that read creates the default label.
		SpawnParameters.bHideFromSceneOutliner = true;
		UnlabeledActor = EditorWorld->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParameters);
	}
	if (TestNotNull(TEXT("An actor without a label is spawned"), UnlabeledActor) && UnlabeledActor && EditorWorld)
	{
		TestTrue(TEXT("The spawned actor has no label"), UnlabeledActor->GetActorLabel(false).IsEmpty());
		TestEqual(TEXT("The label read of an unlabeled actor is its default label"),
			UE::AnimGenOffline::Scripting::GetActorLabelWithoutWriting(*UnlabeledActor), UnlabeledActor->GetDefaultActorLabel());
		TestTrue(TEXT("The label read stores no label"), UnlabeledActor->GetActorLabel(false).IsEmpty());
		EditorWorld->DestroyActor(UnlabeledActor);
	}
	Subsystem->SetCharacterEditing(Section, true);
	TestTrue(TEXT("Edit mode switches on"), Subsystem->IsCharacterEditing(Section));
	Subsystem->SetCharacterEditing(Section, false);
	TestFalse(TEXT("Edit mode switches off"), Subsystem->IsCharacterEditing(Section));
	TestFalse(TEXT("SetCharacterEditing leaves no transaction open"), GEditor && GEditor->IsTransactionActive());

	UAnimGenOfflineGeneratorSection* BareSection = Subsystem->AddCharacter(
		Sequence->GetLevelSequence(), nullptr, UAnimGenOfflineRegressionGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Disabled,
		EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr);
	if (TestNotNull(TEXT("A character without options is added"), BareSection))
	{
		AddExpectedMessagePlain(TEXT("the character has no Control Rig"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		Subsystem->SetCharacterEditing(BareSection, true);
		TestFalse(TEXT("A character without a rig stays in view mode"), Subsystem->IsCharacterEditing(BareSection));
		Subsystem->SetupControlRig(BareSection, nullptr);
		TestFalse(TEXT("SetupControlRig leaves no transaction open"), GEditor && GEditor->IsTransactionActive());
		Subsystem->SetCharacterEditing(BareSection, true);
		TestTrue(TEXT("A rig set up afterwards enables edit mode"), Subsystem->IsCharacterEditing(BareSection));
	}

	// What the caller leaves open follows the Add Character Defaults of the project settings, as the dialog does.
	const UAnimGenOfflineEditorSettings* EditorSettings = GetDefault<UAnimGenOfflineEditorSettings>();
	UAnimGenOfflineGeneratorSection* DefaultSection = Subsystem->AddCharacter(
		Sequence->GetLevelSequence(), nullptr, UAnimGenOfflineRegressionGenerator::StaticClass());
	const TSharedPtr<FJsonObject> DefaultDescription = DefaultSection ? ParseJson(Subsystem->DescribeCharacter(DefaultSection)) : nullptr;
	if (TestTrue(TEXT("A character with the project defaults is added and described"), DefaultDescription.IsValid() && EditorSettings != nullptr)
		&& EditorSettings)
	{
		TestEqual(TEXT("The Control Rig follows the project setting"), !DefaultDescription->HasTypedField<EJson::Null>(TEXT("control_rig_track")),
			EditorSettings->GetSetupLayeredControlRigForNewCharacter());
		TestEqual(TEXT("The spline follows the project setting"), !DefaultDescription->HasTypedField<EJson::Null>(TEXT("spline_actor")),
			EditorSettings->GetCreateSplineForNewCharacter());
		TestEqual(TEXT("The transform track follows the project setting"), DefaultDescription->GetBoolField(TEXT("has_transform_track")),
			EditorSettings->GetAddTransformTrackForNewCharacter());
	}
	AddExpectedMessagePlain(TEXT("no Control Rig is to be set up"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("A rig asset with the rig disabled adds nothing"), Subsystem->AddCharacter(Sequence->GetLevelSequence(), nullptr,
		UAnimGenOfflineRegressionGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Disabled,
		EAnimGenOfflineCharacterFeature::Disabled, Sequence->GetLevelSequence()));

	// The extended options: FK bone controls on a new and on an existing character.
	UAnimGenOfflineGeneratorSection* FKSection = Subsystem->AddCharacter(
		Sequence->GetLevelSequence(), nullptr, UAnimGenOfflineRegressionGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Disabled,
		EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::ProjectDefault, nullptr, nullptr, NAME_None, true);
	const TSharedPtr<FJsonObject> FKDescription = FKSection ? ParseJson(Subsystem->DescribeCharacter(FKSection)) : nullptr;
	if (TestTrue(TEXT("A character with FK bone controls is added and described"), FKDescription.IsValid()))
	{
		TestTrue(TEXT("bUseFKControls sets up the FK Control Rig whatever the project default says"),
			GetJsonString(FKDescription, TEXT("control_rig_class")).Contains(TEXT("FKControlRig")));
	}
	UAnimGenOfflineGeneratorSection* LateFKSection = Subsystem->AddCharacter(
		Sequence->GetLevelSequence(), nullptr, UAnimGenOfflineRegressionGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Disabled,
		EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr);
	if (TestNotNull(TEXT("A character for a later rig setup is added"), LateFKSection) && LateFKSection)
	{
		Subsystem->SetupControlRig(LateFKSection, nullptr, true);
		TestFalse(TEXT("SetupControlRig leaves no transaction open"), GEditor && GEditor->IsTransactionActive());
		const TSharedPtr<FJsonObject> LateFKDescription = ParseJson(Subsystem->DescribeCharacter(LateFKSection));
		TestTrue(TEXT("SetupControlRig with bUseFKControls sets up the FK Control Rig"),
			GetJsonString(LateFKDescription, TEXT("control_rig_class")).Contains(TEXT("FKControlRig")));
	}

	// Arguments that contradict each other, an actor class that is no character and an unknown option value add nothing.
	const int32 NumSectionsBeforeRefusals = Subsystem->GetGeneratedAnimationSections(Sequence->GetLevelSequence()).Num();
	USkeletalMesh* MannyMesh = LoadObject<USkeletalMesh>(nullptr, TestAssetPaths::MannyMesh);
	if (TestNotNull(TEXT("The plugin mesh loads"), MannyMesh) && MannyMesh)
	{
		AddExpectedMessagePlain(TEXT("SkeletalMesh and ActorClass were both given"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		TestNull(TEXT("A skeletal mesh together with an actor class adds nothing"), Subsystem->AddCharacter(Sequence->GetLevelSequence(), MannyMesh,
			UAnimGenOfflineRegressionGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Disabled,
			EAnimGenOfflineCharacterFeature::Disabled, nullptr, AActor::StaticClass()));
	}
	AddExpectedMessagePlain(TEXT("MainMeshComponentName was given without ActorClass"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("A main mesh name without an actor class adds nothing"), Subsystem->AddCharacter(Sequence->GetLevelSequence(), nullptr,
		UAnimGenOfflineRegressionGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Disabled,
		EAnimGenOfflineCharacterFeature::Disabled, nullptr, nullptr, FName("Body")));
	AddExpectedMessagePlain(TEXT("ControlRigAsset and bUseFKControls were both given"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
	TestNull(TEXT("A rig asset together with FK bone controls adds nothing"), Subsystem->AddCharacter(Sequence->GetLevelSequence(), nullptr,
		UAnimGenOfflineRegressionGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Disabled,
		EAnimGenOfflineCharacterFeature::ProjectDefault, Sequence->GetLevelSequence(), nullptr, NAME_None, true));
	if (BareSection)
	{
		Subsystem->SetupControlRig(BareSection, Sequence->GetLevelSequence(), true);
	}
	AddExpectedMessagePlain(TEXT("could not be prepared as a character"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("An actor class without a skeletal mesh component adds nothing"), Subsystem->AddCharacter(Sequence->GetLevelSequence(), nullptr,
		UAnimGenOfflineRegressionGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Disabled,
		EAnimGenOfflineCharacterFeature::Disabled, nullptr, AActor::StaticClass()));
	AddExpectedMessagePlain(TEXT("is none of ProjectDefault, Enabled and Disabled"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("An option value outside the enum adds nothing"), Subsystem->AddCharacter(Sequence->GetLevelSequence(), nullptr,
		UAnimGenOfflineRegressionGenerator::StaticClass(), static_cast<EAnimGenOfflineCharacterFeature>(7)));
	TestEqual(TEXT("Refused calls add no character"), Subsystem->GetGeneratedAnimationSections(Sequence->GetLevelSequence()).Num(), NumSectionsBeforeRefusals);

	// The output asset of a batch import is checked as a whole path, the folder plus the name of the animation.
	FString LongExportFolder = TEXT("/Game");
	for (int32 FolderIndex = 0; FolderIndex < 49; ++FolderIndex)
	{
		LongExportFolder += TEXT("/EEEEEEEEEEEEEEEEEEE");
	}
	UAnimSequence* LongNamedAnimation = NewObject<UAnimSequence>(GetTransientPackage(), FName(*FString::ChrN(40, TEXT('L'))), RF_Transient);
	AddExpectedMessagePlain(TEXT("the output asset of the animation sequence"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("An output asset path that is too long as a whole imports nothing"), Subsystem->BatchImportAnimTrajectories(
		Sequence->GetLevelSequence(), {LongNamedAnimation}, nullptr, UAnimGenOfflineRegressionGenerator::StaticClass(), true, 150.0, LongExportFolder).IsEmpty());

	// RemoveCharacter takes the first character out with its actor and its spline and leaves the others alone.
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	FGuid CharacterGuid;
	FGuid SplineGuid;
	const bool bHasGuids = Description.IsValid() && FGuid::Parse(GetJsonString(Description, TEXT("binding_guid")), CharacterGuid)
		&& FGuid::Parse(GetJsonString(Description, TEXT("spline_binding_guid")), SplineGuid);
	const FString CharacterActorPath = GetJsonString(Description, TEXT("actor"));
	const TWeakObjectPtr<AActor> CharacterActor = CharacterActorPath.IsEmpty() ? nullptr : FindObject<AActor>(nullptr, *CharacterActorPath);
	if (TestTrue(TEXT("The character has a binding, a spline binding and an actor"), bHasGuids && MovieScene != nullptr && CharacterActor.IsValid())
		&& MovieScene)
	{
		const TSharedPtr<FJsonObject> Removal = ParseJson(Subsystem->RemoveCharacter(Section));
		TestFalse(TEXT("RemoveCharacter leaves no transaction open"), GEditor && GEditor->IsTransactionActive());
		TestEqual(TEXT("The character went as a whole"), GetJsonString(Removal, TEXT("removed_scope")), FString(TEXT("character")));
		TestEqual(TEXT("The character and its spline are reported as removed"), GetNumJsonEntries(Removal, TEXT("removed_bindings")), 2);
		TestEqual(TEXT("One section went with the character"), GetJsonNumber(Removal, TEXT("num_removed_sections")), 1.0);
		TestTrue(TEXT("The binding of the character is gone"), MovieScene->FindBinding(CharacterGuid) == nullptr);
		TestTrue(TEXT("The binding of its spline is gone"), MovieScene->FindBinding(SplineGuid) == nullptr);
		TestFalse(TEXT("The actor of the character is gone"), CharacterActor.IsValid());
		TestTrue(TEXT("Another character is untouched"), BareSection && ParseJson(Subsystem->DescribeCharacter(BareSection)).IsValid());
		AddExpectedMessagePlain(TEXT("is no longer part of its level sequence"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
		TestTrue(TEXT("Removing a character twice raises"), Subsystem->RemoveCharacter(Section).IsEmpty());
		TestTrue(TEXT("A section whose character was removed is not described as part of the sequence"), Subsystem->DescribeSection(Section).IsEmpty());

		// The removal is one undo step, which only shows when no transaction was left open.
		if (GEditor && !GEditor->IsTransactionActive())
		{
			TestTrue(TEXT("The removal can be undone"), GEditor->UndoTransaction());
			TestTrue(TEXT("One undo brings the binding of the character back"), MovieScene->FindBinding(CharacterGuid) != nullptr);
			TestTrue(TEXT("One undo brings the binding of the spline back"), MovieScene->FindBinding(SplineGuid) != nullptr);

			// The actors of the character and of its spline come back with the next evaluation of the sequence.
			const TSharedPtr<ISequencer> UndoSequencer = Sequence->GetSequencer();
			if (UndoSequencer.IsValid())
			{
				UndoSequencer->ForceEvaluate();
			}
			const UMovieSceneTrack* RestoredTrack = Section->GetTypedOuter<UMovieSceneTrack>();
			TestTrue(TEXT("One undo brings the section back on its track"), RestoredTrack && RestoredTrack->HasSection(*Section)
				&& Section->GetBindingGuid() == CharacterGuid);
			const TSharedPtr<FJsonObject> Restored = ParseJson(Subsystem->DescribeCharacter(Section));
			TestTrue(TEXT("One undo brings the actor of the character back"), Restored.IsValid() && !GetJsonString(Restored, TEXT("actor")).IsEmpty());
			TestTrue(TEXT("One undo brings the spline actor back"), Restored.IsValid() && !GetJsonString(Restored, TEXT("spline_actor")).IsEmpty()
				&& GetJsonString(Restored, TEXT("spline_binding_guid")) == GetJsonString(Description, TEXT("spline_binding_guid")));
		}
	}

	// With bRemoveSpline false the spline of the character stays in the sequence.
	UAnimGenOfflineGeneratorSection* SplineSection = Subsystem->AddCharacter(
		Sequence->GetLevelSequence(), nullptr, UAnimGenOfflineRegressionGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Enabled,
		EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr);
	const TSharedPtr<FJsonObject> SplineDescription = SplineSection ? ParseJson(Subsystem->DescribeCharacter(SplineSection)) : nullptr;
	FGuid KeptSplineGuid;
	if (TestTrue(TEXT("A character with a spline is added"), SplineDescription.IsValid() && MovieScene != nullptr
		&& FGuid::Parse(GetJsonString(SplineDescription, TEXT("spline_binding_guid")), KeptSplineGuid)) && MovieScene)
	{
		const TSharedPtr<FJsonObject> KeptRemoval = ParseJson(Subsystem->RemoveCharacter(SplineSection, false));
		TestEqual(TEXT("Only the character is reported as removed"), GetNumJsonEntries(KeptRemoval, TEXT("removed_bindings")), 1);
		TestTrue(TEXT("The spline stays when bRemoveSpline is false"), MovieScene->FindBinding(KeptSplineGuid) != nullptr);
		TestTrue(TEXT("No spline is reported as removed"), KeptRemoval.IsValid() && KeptRemoval->HasTypedField<EJson::Null>(TEXT("removed_spline")));
	}

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Sequence, UnregisterGenerator]()
		{
			Sequence->Close();
			UnregisterGenerator();
			if (GEditor)
			{
				GEditor->ResetTransaction(FText::FromString(TEXT("Scripting characters test teardown")));
			}
			return true;
		}));
	return true;
}

namespace UE::AnimGenOffline::Scripting::CharacterHelpers
{
	// Defined with the character functions of the subsystem. Sends the favorite usage record to a file a test names.
	void SetFavoriteUsageFilenameForTests(const FString& Filename);
}

namespace UE::AnimGenOffline::Tests::Scripting
{
	// One source control action a favorite file operation reported, with the file it was for.
	struct FFavoriteSourceControlRecord
	{
		EAnimGenOfflineFavoriteSourceControlAction Action = EAnimGenOfflineFavoriteSourceControlAction::None;
		FString Filename;
	};

	// What the replaced file operations of the favorite store counted and reported, the file states they act on, and the
	// assets the store made in memory.
	struct FFavoriteFileState
	{
		TArray<TWeakObjectPtr<UAnimGenOfflineCharacterFavoriteAsset>> Assets;
		TArray<FFavoriteSourceControlRecord> SourceControlRecords;
		TSet<FString> SavedFilenames;
		TSet<FString> AddedFilenames;
		TSet<FString> TrackedFilenames;
		TSet<FString> CheckedOutFilenames;
		int32 NumSaves = 0;
		int32 NumAddRequests = 0;
		int32 NumDeletes = 0;
		bool bSourceControlAvailable = true;
		bool bFailAdd = false;

		int32 CountRecords(EAnimGenOfflineFavoriteSourceControlAction Action) const
		{
			int32 NumRecords = 0;
			for (const FFavoriteSourceControlRecord& Record : SourceControlRecords)
			{
				NumRecords += Record.Action == Action ? 1 : 0;
			}
			return NumRecords;
		}
	};

	// The file the favorite store saves an asset to, which is how the replaced operations tell the favorites apart.
	FString GetFavoriteAssetFilename(const UAnimGenOfflineCharacterFavoriteAsset& Asset)
	{
		const UPackage* AssetPackage = Asset.GetPackage();
		return AssetPackage ? FPackageName::LongPackageNameToFilename(AssetPackage->GetName(), FPackageName::GetAssetPackageExtension()) : FString();
	}

	// The file of a favorite as its listing names the asset, or an empty string for a favorite without one.
	FString GetListedFavoriteFilename(const TSharedPtr<FJsonObject>& ListedFavorite)
	{
		const FString AssetPath = GetJsonString(ListedFavorite, TEXT("asset_path"));
		return AssetPath.IsEmpty() ? FString()
			: FPackageName::LongPackageNameToFilename(FPackageName::ObjectPathToPackageName(AssetPath), FPackageName::GetAssetPackageExtension());
	}

	// Takes a favorite asset that only lives in memory out of the asset registry and gives it to the garbage collector.
	void RemoveFavoriteAssetFromMemory(UAnimGenOfflineCharacterFavoriteAsset& Asset)
	{
		FAssetRegistryModule::AssetDeleted(&Asset);
		if (UPackage* AssetPackage = Asset.GetPackage())
		{
			AssetPackage->SetDirtyFlag(false);
		}
		Asset.ClearFlags(RF_Public | RF_Standalone);
		Asset.MarkAsGarbage();
	}

	// The favorite with this id as ListCharacterFavorites lists it, or null when it is not listed.
	TSharedPtr<FJsonObject> FindListedFavorite(UAnimGenOfflineScriptingSubsystem& Subsystem, const FString& FavoriteId)
	{
		const TSharedPtr<FJsonObject> Listing = ParseJson(Subsystem.ListCharacterFavorites());
		const TArray<TSharedPtr<FJsonValue>>* FavoriteValues = nullptr;
		if (!Listing.IsValid() || !Listing->TryGetArrayField(TEXT("favorites"), FavoriteValues) || !FavoriteValues)
		{
			return nullptr;
		}
		for (const TSharedPtr<FJsonValue>& FavoriteValue : *FavoriteValues)
		{
			const TSharedPtr<FJsonObject>* FavoriteJson = nullptr;
			if (FavoriteValue.IsValid() && FavoriteValue->TryGetObject(FavoriteJson) && FavoriteJson && FavoriteJson->IsValid()
				&& GetJsonString(*FavoriteJson, TEXT("id")) == FavoriteId)
			{
				return *FavoriteJson;
			}
		}
		return nullptr;
	}
}

// 1. Register the test generators and a temporary plugin default favorite, replace and record the file and source control operations of the favorite store, and send the usage record to Saved/Automation.
// 2. Create a favorite with FK bone controls and verify its listing, then verify taken, too long and control character names create nothing.
// 3. Update the favorite by key and by a listed favorite passed back, verify refused updates save nothing, and verify an update and a rename of a tracked file report a checkout.
// 4. Rename, duplicate with and without source control, fail an add and create with an add, and verify each source control record and each refusal of AddCharacterFavoriteToSourceControl.
// 5. Verify a new pose generator clears the retargeters, a plugin default refuses a thumbnail and deletion, an override renames it while its name stays taken, and removing the override restores it.
// 6. Add a character from a favorite and verify the usage record under Saved, then remove favorites and verify the reverted add, the open for delete and every source control record without a submit.
// 7. On scope exit remove the file overrides, delete the usage file, release the assets and unregister the plugin default favorite and the test generators. On the next tick close the sequence and reset the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingFavoritesTest, "Animation.AnimGenOffline.Core.Scripting.Favorites",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingFavoritesTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
	{
		return false;
	}
	FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
	if (!TestNotNull(TEXT("The AnimGenOffline module is loaded"), Module) || !Module)
	{
		return false;
	}

	// The favorites of this test use the test generators and one plugin default favorite that only exists while the test runs.
	const FString TestId = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8);
	const FString FavoriteName = FString::Printf(TEXT("Scripting Favorite %s"), *TestId);
	const FString RenamedName = FString::Printf(TEXT("Scripting Renamed %s"), *TestId);
	const FString GeneratorClassPath = UAnimGenOfflineRegressionGenerator::StaticClass()->GetPathName();
	FAnimGenOfflineRegistry& Registry = Module->GetRegistry();
	const bool bRegisterGenerator = !Registry.HasPoseGeneratorFactory(UAnimGenOfflineRegressionGenerator::StaticClass());
	if (bRegisterGenerator)
	{
		Registry.RegisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
	}
	const bool bRegisterSecondGenerator = !Registry.HasPoseGeneratorFactory(UAnimGenOfflineScriptingTestGenerator::StaticClass());
	if (bRegisterSecondGenerator)
	{
		Registry.RegisterPoseGenerator(UAnimGenOfflineScriptingTestGenerator::StaticClass(), &UAnimGenOfflineScriptingTestEditor::MakeInstance);
	}
	const bool bRegisterListedGenerator = !Registry.HasPoseGeneratorFactory(UAnimGenOfflineScriptingListedGenerator::StaticClass());
	if (bRegisterListedGenerator)
	{
		Registry.RegisterPoseGenerator(UAnimGenOfflineScriptingListedGenerator::StaticClass(), &UAnimGenOfflineScriptingTestEditor::MakeInstance);
	}
	FAnimGenOfflineCharacterFavorite DefaultFavorite;
	DefaultFavorite.FavoriteId = FName(*FString::Printf(TEXT("AnimGenOfflineTests.ScriptingDefault.%s"), *TestId));
	DefaultFavorite.Name = FString::Printf(TEXT("Scripting Default %s"), *TestId);
	DefaultFavorite.Settings.PoseGeneratorClass = FSoftClassPath(UAnimGenOfflineRegressionGenerator::StaticClass());
	Registry.RegisterDefaultCharacterFavorite(DefaultFavorite);

	const TSharedRef<FFavoriteFileState> FileState = MakeShared<FFavoriteFileState>();
	FAnimGenOfflineCharacterFavoriteFileOverrides Overrides;
	Overrides.PrepareFavoriteFile = [FileState](const FString& Filename, FText&)
		{
			// A tracked file that is not open yet is checked out, as the real operation does.
			if (FileState->TrackedFilenames.Contains(Filename) && !FileState->CheckedOutFilenames.Contains(Filename))
			{
				FileState->CheckedOutFilenames.Add(Filename);
				FAnimGenOfflineCharacterFavoriteStore::ReportSourceControlAction(EAnimGenOfflineFavoriteSourceControlAction::CheckedOut, Filename);
			}
			return true;
		};
	Overrides.PrepareThumbnailFile = Overrides.PrepareFavoriteFile;
	Overrides.CanAddFavoriteFile = [FileState](const FString& Filename, FText& OutError)
		{
			if (!FileState->bSourceControlAvailable)
			{
				OutError = FText::FromString(TEXT("Source control is off in this test."));
				return false;
			}
			if (!FileState->SavedFilenames.Contains(Filename))
			{
				OutError = FText::FromString(TEXT("The favorite file of this test is not saved."));
				return false;
			}
			if (FileState->AddedFilenames.Contains(Filename))
			{
				OutError = FText::FromString(TEXT("The favorite file of this test is already marked for add."));
				return false;
			}
			if (FileState->TrackedFilenames.Contains(Filename))
			{
				OutError = FText::FromString(TEXT("The favorite file of this test is already tracked."));
				return false;
			}
			return true;
		};
	Overrides.AddFavoriteFile = [FileState](const FString& Filename, FText& OutError)
		{
			++FileState->NumAddRequests;
			if (FileState->bFailAdd)
			{
				OutError = FText::FromString(TEXT("The add failed in this test."));
				return false;
			}
			FileState->AddedFilenames.Add(Filename);
			FAnimGenOfflineCharacterFavoriteStore::ReportSourceControlAction(EAnimGenOfflineFavoriteSourceControlAction::MarkedForAdd, Filename);
			return true;
		};
	Overrides.SaveFavoriteFile = [FileState](UAnimGenOfflineCharacterFavoriteAsset& Asset)
		{
			++FileState->NumSaves;
			FileState->Assets.AddUnique(TWeakObjectPtr<UAnimGenOfflineCharacterFavoriteAsset>(&Asset));
			FileState->SavedFilenames.Add(GetFavoriteAssetFilename(Asset));
			return FAnimGenOfflineCharacterFavoriteSaveResult{true, FText::GetEmpty()};
		};
	Overrides.DeleteFavoriteAsset = [FileState](UAnimGenOfflineCharacterFavoriteAsset& Asset)
		{
			// The delete reverts a file that is marked for add and opens a tracked one for delete, as the engine does.
			++FileState->NumDeletes;
			const FString Filename = GetFavoriteAssetFilename(Asset);
			if (FileState->AddedFilenames.Remove(Filename) > 0)
			{
				FAnimGenOfflineCharacterFavoriteStore::ReportSourceControlAction(EAnimGenOfflineFavoriteSourceControlAction::RevertedAdd, Filename);
			}
			else if (FileState->TrackedFilenames.Contains(Filename))
			{
				FAnimGenOfflineCharacterFavoriteStore::ReportSourceControlAction(EAnimGenOfflineFavoriteSourceControlAction::OpenedForDelete, Filename);
			}
			FileState->SavedFilenames.Remove(Filename);
			RemoveFavoriteAssetFromMemory(Asset);
			return true;
		};
	Overrides.RecordSourceControlAction = [FileState](EAnimGenOfflineFavoriteSourceControlAction Action, const FString& Filename)
		{
			FFavoriteSourceControlRecord& Record = FileState->SourceControlRecords.AddDefaulted_GetRef();
			Record.Action = Action;
			Record.Filename = Filename;
		};
	FAnimGenOfflineCharacterFavoriteStore::SetFileOverridesForTests(&Overrides);

	// The record of a favorite that was used goes to a file of this test under the Saved folder, not to the one of the user.
	const FString UsageFilename = FPaths::ConvertRelativePathToFull(
		FPaths::AutomationTransientDir() / FString::Printf(TEXT("AnimGenOfflineFavoriteUsage_%s.json"), *TestId));
	UE::AnimGenOffline::Scripting::CharacterHelpers::SetFavoriteUsageFilenameForTests(UsageFilename);
	const FName DefaultFavoriteId = DefaultFavorite.FavoriteId;
	ON_SCOPE_EXIT
	{
		FAnimGenOfflineCharacterFavoriteStore::SetFileOverridesForTests(nullptr);
		UE::AnimGenOffline::Scripting::CharacterHelpers::SetFavoriteUsageFilenameForTests(FString());
		IFileManager::Get().Delete(*UsageFilename, false, true, true);
		for (const TWeakObjectPtr<UAnimGenOfflineCharacterFavoriteAsset>& WeakAsset : FileState->Assets)
		{
			if (UAnimGenOfflineCharacterFavoriteAsset* Asset = WeakAsset.Get())
			{
				RemoveFavoriteAssetFromMemory(*Asset);
			}
		}
		if (FAnimGenOfflineModule* LoadedModule = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline"))
		{
			LoadedModule->GetRegistry().UnregisterDefaultCharacterFavorite(DefaultFavoriteId);
			if (bRegisterListedGenerator)
			{
				LoadedModule->GetRegistry().UnregisterPoseGenerator(UAnimGenOfflineScriptingListedGenerator::StaticClass());
			}
			if (bRegisterSecondGenerator)
			{
				LoadedModule->GetRegistry().UnregisterPoseGenerator(UAnimGenOfflineScriptingTestGenerator::StaticClass());
			}
			if (bRegisterGenerator)
			{
				LoadedModule->GetRegistry().UnregisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass());
			}
		}
	};
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);

	// Create: FK bone controls turn the rig on although bSetupControlRig is false, and nothing is added to source control.
	const FName FavoriteId = Subsystem->CreateCharacterFavorite(FavoriteName, nullptr, UAnimGenOfflineRegressionGenerator::StaticClass(), false, true,
		false, nullptr, nullptr, NAME_None, true);
	const FString FavoriteIdText = FavoriteId.ToString();
	TestFalse(TEXT("CreateCharacterFavorite returns the id of the new favorite"), FavoriteId.IsNone());
	TestEqual(TEXT("The new favorite was saved once"), FileState->NumSaves, 1);
	TestEqual(TEXT("A new favorite is not added to source control unless asked"), FileState->NumAddRequests, 0);
	TestEqual(TEXT("A new favorite touches nothing in source control"), FileState->SourceControlRecords.Num(), 0);
	const TSharedPtr<FJsonObject> Created = FindListedFavorite(*Subsystem, FavoriteIdText);
	const FString FavoriteFilename = GetListedFavoriteFilename(Created);
	if (TestTrue(TEXT("The new favorite is listed"), Created.IsValid()))
	{
		TestEqual(TEXT("The favorite has its name"), GetJsonString(Created, TEXT("name")), FavoriteName);
		TestFalse(TEXT("The favorite is a project favorite"), GetJsonBool(Created, TEXT("is_plugin_default"), true));
		TestFalse(TEXT("A project favorite overrides no plugin default"), GetJsonBool(Created, TEXT("overrides_plugin_default"), true));
		TestEqual(TEXT("The source is a skeletal mesh"), GetJsonString(Created, TEXT("source")), FString(TEXT("skeletal_mesh")));
		TestEqual(TEXT("None for the mesh stores the generation mesh"), GetJsonString(Created, TEXT("skeletal_mesh")), FString(TestAssetPaths::MannyMesh));
		TestEqual(TEXT("The favorite has the pose generator"), GetJsonString(Created, TEXT("pose_generator_class")), GeneratorClassPath);
		TestFalse(TEXT("bCreateSpline false is stored"), GetJsonBool(Created, TEXT("create_spline"), true));
		TestTrue(TEXT("bAddTransformTrack true is stored"), GetJsonBool(Created, TEXT("add_transform_track"), false));
		TestTrue(TEXT("FK bone controls turn the Control Rig on"), GetJsonBool(Created, TEXT("setup_control_rig"), false));
		TestEqual(TEXT("The rig selection is FK"), GetJsonString(Created, TEXT("rig_selection")), FString(TEXT("fk")));
		TestTrue(TEXT("FK bone controls name no rig asset"), Created->HasTypedField<EJson::Null>(TEXT("control_rig")));
		TestTrue(TEXT("A skeletal mesh favorite lists an empty main mesh"), Created->HasTypedField<EJson::String>(TEXT("main_mesh"))
			&& GetJsonString(Created, TEXT("main_mesh")).IsEmpty());
		TestFalse(TEXT("The favorite has an asset in the project"), FavoriteFilename.IsEmpty());
	}

	// Names that are refused before anything is saved: one that is taken, one that is too long and one with control characters.
	// The store operations are replaced, so a check that failed to refuse could still write nothing.
	AddExpectedMessagePlain(TEXT("is taken by a character favorite"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 5);
	TestTrue(TEXT("A name that is taken creates nothing"),
		Subsystem->CreateCharacterFavorite(FavoriteName, nullptr, UAnimGenOfflineRegressionGenerator::StaticClass()).IsNone());
	AddExpectedMessagePlain(TEXT("CreateCharacterFavorite: Name must hold 1 to"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("An over long favorite name creates nothing"), Subsystem->CreateCharacterFavorite(FString::ChrN(2000, TEXT('N'))).IsNone());
	AddExpectedMessagePlain(TEXT("must not hold control characters"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
	TestTrue(TEXT("A name with a line break creates nothing"), Subsystem->CreateCharacterFavorite(TEXT("Scripting\nFavorite")).IsNone());
	if (!Registry.HasPoseGeneratorFactory(UAnimGenOfflineScriptingOtherSkeletonGenerator::StaticClass()))
	{
		AddExpectedMessagePlain(TEXT("CreateCharacterFavorite: the pose generator class AnimGenOfflineScriptingOtherSkeletonGenerator is not registered"),
			ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		TestTrue(TEXT("A pose generator class without a registered editor creates nothing"), Subsystem->CreateCharacterFavorite(
			FString::Printf(TEXT("Scripting Unregistered %s"), *TestId), nullptr, UAnimGenOfflineScriptingOtherSkeletonGenerator::StaticClass()).IsNone());
	}
	TestEqual(TEXT("Refused creations save nothing"), FileState->NumSaves, 1);

	// Update: only the keys the JSON names change, and a listed favorite passes back with one edit.
	const TSharedPtr<FJsonObject> Updated = ParseJson(Subsystem->UpdateCharacterFavorite(FavoriteName,
		TEXT("{\"create_spline\": true, \"rig_selection\": \"auto\"}")));
	if (TestTrue(TEXT("UpdateCharacterFavorite returns the favorite"), Updated.IsValid()))
	{
		TestEqual(TEXT("The update keeps the id"), GetJsonString(Updated, TEXT("id")), FavoriteIdText);
		TestTrue(TEXT("create_spline changed"), GetJsonBool(Updated, TEXT("create_spline"), false));
		TestEqual(TEXT("rig_selection changed"), GetJsonString(Updated, TEXT("rig_selection")), FString(TEXT("auto")));
		TestTrue(TEXT("add_transform_track was not named and keeps its value"), GetJsonBool(Updated, TEXT("add_transform_track"), false));
		TestTrue(TEXT("setup_control_rig was not named and keeps its value"), GetJsonBool(Updated, TEXT("setup_control_rig"), false));
		TestEqual(TEXT("skeletal_mesh was not named and keeps its value"), GetJsonString(Updated, TEXT("skeletal_mesh")), FString(TestAssetPaths::MannyMesh));
		TestEqual(TEXT("A file that is not tracked needs no source control action"), GetJsonString(Updated, TEXT("source_control_action")), FString(TEXT("none")));
	}
	TestEqual(TEXT("The update saved the favorite once more"), FileState->NumSaves, 2);
	const TSharedPtr<FJsonObject> Relisted = FindListedFavorite(*Subsystem, FavoriteIdText);
	if (TestTrue(TEXT("The updated favorite is listed with its new values"), Relisted.IsValid() && GetJsonBool(Relisted, TEXT("create_spline"), false)))
	{
		// The action an earlier call reported is part of a returned favorite and passes back unread.
		Relisted->SetBoolField(TEXT("add_transform_track"), false);
		Relisted->SetStringField(TEXT("source_control_action"), TEXT("checked_out"));
		const TSharedPtr<FJsonObject> RoundTrip = ParseJson(Subsystem->UpdateCharacterFavorite(FavoriteIdText,
			UE::AnimGenOffline::Scripting::JsonToString(Relisted.ToSharedRef())));
		TestTrue(TEXT("A listed favorite passes back with its one edit"), RoundTrip.IsValid() && !GetJsonBool(RoundTrip, TEXT("add_transform_track"), true)
			&& GetJsonBool(RoundTrip, TEXT("create_spline"), false) && GetJsonString(RoundTrip, TEXT("name")) == FavoriteName);
	}
	TestEqual(TEXT("The round trip saved the favorite once more"), FileState->NumSaves, 3);

	// Refused updates change nothing.
	AddExpectedMessagePlain(TEXT("there is no favorite setting named"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("An unknown key is refused"), Subsystem->UpdateCharacterFavorite(FavoriteIdText, TEXT("{\"no_such_setting\": 1}")).IsEmpty());
	AddExpectedMessagePlain(TEXT("skeletal_mesh holds"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A malformed path is refused"), Subsystem->UpdateCharacterFavorite(FavoriteIdText, TEXT("{\"skeletal_mesh\": \"/Game//Bad\"}")).IsEmpty());
	AddExpectedMessagePlain(TEXT("no Control Rig asset was found"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A path that names nothing is refused"),
		Subsystem->UpdateCharacterFavorite(FavoriteIdText, TEXT("{\"control_rig\": \"/Game/NoSuchFolderForScriptingTests/NoSuchRig\"}")).IsEmpty());
	AddExpectedMessagePlain(TEXT("cannot be changed by UpdateCharacterFavorite"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("The id cannot be changed"), Subsystem->UpdateCharacterFavorite(FavoriteIdText, TEXT("{\"id\": \"another-id\"}")).IsEmpty());
	AddExpectedMessagePlain(TEXT("setup_control_rig is false"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("FK bone controls together with a refused rig are a contradiction"),
		Subsystem->UpdateCharacterFavorite(FavoriteIdText, TEXT("{\"rig_selection\": \"fk\", \"setup_control_rig\": false}")).IsEmpty());
	AddExpectedMessagePlain(TEXT("SettingsJson is not a JSON object"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Text that is no JSON object is refused"), Subsystem->UpdateCharacterFavorite(FavoriteIdText, TEXT("not json")).IsEmpty());
	AddExpectedMessagePlain(TEXT("create_spline expects true or false"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A number for a flag is refused"), Subsystem->UpdateCharacterFavorite(FavoriteIdText, TEXT("{\"create_spline\": 1}")).IsEmpty());
	const TSharedPtr<FJsonObject> AfterRefusals = FindListedFavorite(*Subsystem, FavoriteIdText);
	TestEqual(TEXT("Refused updates save nothing"), FileState->NumSaves, 3);
	TestTrue(TEXT("Refused updates change nothing"), AfterRefusals.IsValid() && GetJsonBool(AfterRefusals, TEXT("create_spline"), false)
		&& GetJsonString(AfterRefusals, TEXT("rig_selection")) == TEXT("auto") && GetJsonString(AfterRefusals, TEXT("skeletal_mesh")) == TestAssetPaths::MannyMesh);

	// A file that source control tracks is checked out by an update and by a rename, and the result says so.
	FileState->TrackedFilenames.Add(FavoriteFilename);
	const TSharedPtr<FJsonObject> CheckedOutUpdate = ParseJson(Subsystem->UpdateCharacterFavorite(FavoriteIdText, TEXT("{\"add_transform_track\": true}")));
	TestEqual(TEXT("Updating a tracked favorite reports the checkout"), GetJsonString(CheckedOutUpdate, TEXT("source_control_action")), FString(TEXT("checked_out")));
	TestTrue(TEXT("The checkout is recorded once, for the file of the favorite"), FileState->SourceControlRecords.Num() == 1
		&& FileState->SourceControlRecords[0].Action == EAnimGenOfflineFavoriteSourceControlAction::CheckedOut
		&& FileState->SourceControlRecords[0].Filename == FavoriteFilename);
	FileState->CheckedOutFilenames.Reset();

	// Rename: the id stays, the old name is gone, and a rename that only changes the case of the name is saved.
	const TSharedPtr<FJsonObject> Renamed = ParseJson(Subsystem->RenameCharacterFavorite(FavoriteName, RenamedName));
	TestTrue(TEXT("RenameCharacterFavorite returns the favorite under its new name"), Renamed.IsValid()
		&& GetJsonString(Renamed, TEXT("name")) == RenamedName && GetJsonString(Renamed, TEXT("id")) == FavoriteIdText);
	TestEqual(TEXT("Renaming a tracked favorite reports the checkout"), GetJsonString(Renamed, TEXT("source_control_action")), FString(TEXT("checked_out")));
	TestEqual(TEXT("The second checkout is recorded"), FileState->CountRecords(EAnimGenOfflineFavoriteSourceControlAction::CheckedOut), 2);
	AddExpectedMessagePlain(TEXT("there is no character favorite named"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
	TestTrue(TEXT("The old name no longer finds the favorite"), Subsystem->UpdateCharacterFavorite(FavoriteName, TEXT("{}")).IsEmpty());
	AddExpectedMessagePlain(TEXT("RenameCharacterFavorite: NewName must hold 1 to"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("An over long new name is refused"), Subsystem->RenameCharacterFavorite(RenamedName, FString::ChrN(2000, TEXT('N'))).IsEmpty());
	TestTrue(TEXT("A new name with a tab is refused"), Subsystem->RenameCharacterFavorite(RenamedName, TEXT("Scripting\tRenamed")).IsEmpty());
	const int32 NumSavesBeforeCaseRename = FileState->NumSaves;
	const FString UpperCaseName = RenamedName.ToUpper();
	const TSharedPtr<FJsonObject> CaseRenamed = ParseJson(Subsystem->RenameCharacterFavorite(RenamedName, UpperCaseName));
	TestTrue(TEXT("A rename that only changes the case takes effect"), GetJsonString(CaseRenamed, TEXT("name")).Equals(UpperCaseName, ESearchCase::CaseSensitive));
	TestEqual(TEXT("The case only rename is saved"), FileState->NumSaves, NumSavesBeforeCaseRename + 1);
	TestTrue(TEXT("The favorite takes its mixed case name back"),
		GetJsonString(ParseJson(Subsystem->RenameCharacterFavorite(UpperCaseName, RenamedName)), TEXT("name")).Equals(RenamedName, ESearchCase::CaseSensitive));

	// Duplicate: the proposed names, the copied settings, and source control only when asked.
	const int32 NumAddRecordsBeforeCopies = FileState->CountRecords(EAnimGenOfflineFavoriteSourceControlAction::MarkedForAdd);
	const FName CopyId = Subsystem->DuplicateCharacterFavorite(RenamedName);
	const TSharedPtr<FJsonObject> Copy = FindListedFavorite(*Subsystem, CopyId.ToString());
	const FString CopyFilename = GetListedFavoriteFilename(Copy);
	TestTrue(TEXT("DuplicateCharacterFavorite returns the id of a new favorite"), !CopyId.IsNone() && CopyId != FavoriteId);
	if (TestTrue(TEXT("The copy is listed"), Copy.IsValid()))
	{
		TestEqual(TEXT("An empty name takes the proposed name"), GetJsonString(Copy, TEXT("name")), RenamedName + TEXT(" Copy"));
		TestTrue(TEXT("The copy has the settings of its source"), GetJsonBool(Copy, TEXT("create_spline"), false)
			&& GetJsonBool(Copy, TEXT("add_transform_track"), false) && GetJsonString(Copy, TEXT("rig_selection")) == TEXT("auto")
			&& GetJsonString(Copy, TEXT("pose_generator_class")) == GeneratorClassPath);
	}
	TestEqual(TEXT("A copy is not added to source control unless asked"), FileState->NumAddRequests, 0);
	const FName SecondCopyId = Subsystem->DuplicateCharacterFavorite(FavoriteIdText, FString(), true);
	const TSharedPtr<FJsonObject> SecondCopy = FindListedFavorite(*Subsystem, SecondCopyId.ToString());
	const FString SecondCopyFilename = GetListedFavoriteFilename(SecondCopy);
	TestTrue(TEXT("The second copy takes the next proposed name"), SecondCopy.IsValid()
		&& GetJsonString(SecondCopy, TEXT("name")) == RenamedName + TEXT(" Copy 2"));
	TestEqual(TEXT("bAddToSourceControl asks for one add"), FileState->NumAddRequests, 1);
	TestTrue(TEXT("The add of the copy is recorded once, for the file of the copy"),
		FileState->CountRecords(EAnimGenOfflineFavoriteSourceControlAction::MarkedForAdd) == NumAddRecordsBeforeCopies + 1
		&& FileState->SourceControlRecords.Last().Action == EAnimGenOfflineFavoriteSourceControlAction::MarkedForAdd
		&& !SecondCopyFilename.IsEmpty() && FileState->SourceControlRecords.Last().Filename == SecondCopyFilename);
	TestTrue(TEXT("Renaming to a name that is taken is refused"), Subsystem->RenameCharacterFavorite(CopyId.ToString(), RenamedName).IsEmpty());

	// A favorite that is saved but could not be added keeps its id for the caller, with a warning in the log.
	AddExpectedMessagePlain(TEXT("but it could not be added to source control"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	FileState->bFailAdd = true;
	const FName FailedAddId = Subsystem->DuplicateCharacterFavorite(FavoriteIdText, FString::Printf(TEXT("Scripting Failed Add %s"), *TestId), true);
	FileState->bFailAdd = false;
	const TSharedPtr<FJsonObject> FailedAddFavorite = FindListedFavorite(*Subsystem, FailedAddId.ToString());
	const FString FailedAddFilename = GetListedFavoriteFilename(FailedAddFavorite);
	TestTrue(TEXT("A failed add still returns the id of the saved favorite"), !FailedAddId.IsNone() && FailedAddFavorite.IsValid());
	TestEqual(TEXT("The failed add was asked for once"), FileState->NumAddRequests, 2);

	// CreateCharacterFavorite with bAddToSourceControl: one add for the file of the new favorite and nothing else.
	const int32 NumRecordsBeforeAddedCreate = FileState->SourceControlRecords.Num();
	const FName AddedId = Subsystem->CreateCharacterFavorite(FString::Printf(TEXT("Scripting Added %s"), *TestId), nullptr,
		UAnimGenOfflineRegressionGenerator::StaticClass(), false, false, false, nullptr, nullptr, NAME_None, false, nullptr, nullptr, true);
	const FString AddedFilename = GetListedFavoriteFilename(FindListedFavorite(*Subsystem, AddedId.ToString()));
	TestTrue(TEXT("Creating with bAddToSourceControl records exactly one add, for the file of the new favorite"), !AddedId.IsNone()
		&& FileState->SourceControlRecords.Num() == NumRecordsBeforeAddedCreate + 1
		&& FileState->SourceControlRecords.Last().Action == EAnimGenOfflineFavoriteSourceControlAction::MarkedForAdd
		&& !AddedFilename.IsEmpty() && FileState->SourceControlRecords.Last().Filename == AddedFilename);

	// AddCharacterFavoriteToSourceControl: one add for the right file, and each refusal with its own reason.
	const int32 NumRecordsBeforeAdd = FileState->SourceControlRecords.Num();
	const int32 NumAddRequestsBeforeAdd = FileState->NumAddRequests;
	const TSharedPtr<FJsonObject> AddResult = ParseJson(Subsystem->AddCharacterFavoriteToSourceControl(CopyId.ToString()));
	TestTrue(TEXT("AddCharacterFavoriteToSourceControl reports the add of the favorite file"), AddResult.IsValid()
		&& GetJsonString(AddResult, TEXT("source_control_action")) == TEXT("marked_for_add") && GetJsonString(AddResult, TEXT("id")) == CopyId.ToString()
		&& !CopyFilename.IsEmpty() && GetJsonString(AddResult, TEXT("file")) == CopyFilename);
	TestTrue(TEXT("The add is recorded once, for the file of the favorite, and nothing else happened"),
		FileState->SourceControlRecords.Num() == NumRecordsBeforeAdd + 1 && FileState->NumAddRequests == NumAddRequestsBeforeAdd + 1
		&& FileState->SourceControlRecords.Last().Action == EAnimGenOfflineFavoriteSourceControlAction::MarkedForAdd
		&& FileState->SourceControlRecords.Last().Filename == CopyFilename);
	AddExpectedMessagePlain(TEXT("is a plugin default favorite without an asset in the project"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A plugin default has no file to add"), Subsystem->AddCharacterFavoriteToSourceControl(DefaultFavorite.Name).IsEmpty());
	AddExpectedMessagePlain(TEXT("is already marked for add"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A file that is marked for add is not added again"), Subsystem->AddCharacterFavoriteToSourceControl(CopyId.ToString()).IsEmpty());
	AddExpectedMessagePlain(TEXT("is already tracked"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A tracked file is not added"), Subsystem->AddCharacterFavoriteToSourceControl(FavoriteIdText).IsEmpty());
	AddExpectedMessagePlain(TEXT("is not saved"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	FileState->SavedFilenames.Remove(FailedAddFilename);
	TestTrue(TEXT("A file that is not saved is not added"), Subsystem->AddCharacterFavoriteToSourceControl(FailedAddId.ToString()).IsEmpty());
	FileState->SavedFilenames.Add(FailedAddFilename);
	AddExpectedMessagePlain(TEXT("Source control is off in this test"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	FileState->bSourceControlAvailable = false;
	TestTrue(TEXT("Nothing is added while source control is off"), Subsystem->AddCharacterFavoriteToSourceControl(FailedAddId.ToString()).IsEmpty());
	FileState->bSourceControlAvailable = true;
	TestTrue(TEXT("The refusals asked for no add and recorded nothing"), FileState->NumAddRequests == NumAddRequestsBeforeAdd + 1
		&& FileState->SourceControlRecords.Num() == NumRecordsBeforeAdd + 1);

	// A new pose generator starts without the retargeters and the mesh that were set up for the old one.
	USkeletalMesh* QuinnMesh = LoadObject<USkeletalMesh>(nullptr, TestAssetPaths::QuinnMesh);
	UIKRetargeter* ForwardRetargeter = NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient);
	UIKRetargeter* ReverseRetargeter = NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient);
	if (TestTrue(TEXT("The mesh and the retargeters of the generator change exist"), QuinnMesh && ForwardRetargeter && ReverseRetargeter))
	{
		const FName RetargetedId = Subsystem->CreateCharacterFavorite(FString::Printf(TEXT("Scripting Retargeted %s"), *TestId), QuinnMesh,
			UAnimGenOfflineRegressionGenerator::StaticClass(), false, false, false, nullptr, nullptr, NAME_None, false, ForwardRetargeter, ReverseRetargeter);
		const TSharedPtr<FJsonObject> Retargeted = FindListedFavorite(*Subsystem, RetargetedId.ToString());
		TestTrue(TEXT("The favorite starts with its mesh and its retargeters"), Retargeted.IsValid()
			&& GetJsonString(Retargeted, TEXT("skeletal_mesh")) == TestAssetPaths::QuinnMesh
			&& !GetJsonString(Retargeted, TEXT("forward_retargeter")).IsEmpty() && !GetJsonString(Retargeted, TEXT("reverse_retargeter")).IsEmpty());
		const FString NewGeneratorJson = FString::Printf(TEXT("{\"pose_generator_class\": \"%s\"}"),
			*UAnimGenOfflineScriptingListedGenerator::StaticClass()->GetPathName());
		const TSharedPtr<FJsonObject> Regenerated = ParseJson(Subsystem->UpdateCharacterFavorite(RetargetedId.ToString(), NewGeneratorJson));
		TestTrue(TEXT("A new pose generator clears both retargeters"), Regenerated.IsValid()
			&& Regenerated->HasTypedField<EJson::Null>(TEXT("forward_retargeter")) && Regenerated->HasTypedField<EJson::Null>(TEXT("reverse_retargeter")));
		TestEqual(TEXT("A new pose generator takes the mesh back to its generation mesh"), GetJsonString(Regenerated, TEXT("skeletal_mesh")),
			FString(TestAssetPaths::MannyMesh));
		TestEqual(TEXT("The favorite has the new pose generator"), GetJsonString(Regenerated, TEXT("pose_generator_class")),
			UAnimGenOfflineScriptingListedGenerator::StaticClass()->GetPathName());
	}

	// Plugin defaults: what the thumbnail and delete functions refuse while the default has no project override.
	const TSharedPtr<FJsonObject> ListedDefault = FindListedFavorite(*Subsystem, DefaultFavoriteId.ToString());
	TestTrue(TEXT("The plugin default favorite is listed as one without an override"), ListedDefault.IsValid()
		&& GetJsonBool(ListedDefault, TEXT("is_plugin_default"), false) && !GetJsonBool(ListedDefault, TEXT("overrides_plugin_default"), true));
	AddExpectedMessagePlain(TEXT("whose thumbnail is fixed"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
	TestTrue(TEXT("A plugin default takes no thumbnail"), Subsystem->CaptureCharacterFavoriteThumbnail(DefaultFavorite.Name).IsEmpty());
	TestTrue(TEXT("An unknown favorite takes no thumbnail"), Subsystem->CaptureCharacterFavoriteThumbnail(TEXT("No Such Favorite For Scripting Tests")).IsEmpty());
	AddExpectedMessagePlain(TEXT("without a project override, so there is nothing to delete"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
	TestTrue(TEXT("A plugin default favorite is not deleted"), Subsystem->RemoveCharacterFavorite(DefaultFavorite.Name).IsEmpty());

	// A change of a plugin default saves a project override. While the override renames the default, the name the plugin
	// registered stays taken, so no favorite can be saved under it and then vanish from the list with its file left behind.
	const FString DefaultRenamedName = FString::Printf(TEXT("Scripting Default Renamed %s"), *TestId);
	const FString DefaultEditJson = FString::Printf(TEXT("{\"create_spline\": %s}"), GetJsonBool(ListedDefault, TEXT("create_spline"), false) ? TEXT("false") : TEXT("true"));
	const TSharedPtr<FJsonObject> OverriddenDefault = ParseJson(Subsystem->UpdateCharacterFavorite(DefaultFavorite.Name, DefaultEditJson));
	TestTrue(TEXT("Updating a plugin default saves a project override"), GetJsonBool(OverriddenDefault, TEXT("is_plugin_default"), false)
		&& GetJsonBool(OverriddenDefault, TEXT("overrides_plugin_default"), false) && !GetListedFavoriteFilename(OverriddenDefault).IsEmpty());
	const TSharedPtr<FJsonObject> RenamedDefault = ParseJson(Subsystem->RenameCharacterFavorite(DefaultFavorite.Name, DefaultRenamedName));
	TestEqual(TEXT("The override renames the plugin default"), GetJsonString(RenamedDefault, TEXT("name")), DefaultRenamedName);
	const int32 NumSavesBeforeShadowing = FileState->NumSaves;
	TestTrue(TEXT("The registered name of a renamed plugin default creates nothing"),
		Subsystem->CreateCharacterFavorite(DefaultFavorite.Name, nullptr, UAnimGenOfflineRegressionGenerator::StaticClass()).IsNone());
	TestTrue(TEXT("No favorite is renamed to the registered name of a renamed plugin default"),
		Subsystem->RenameCharacterFavorite(CopyId.ToString(), DefaultFavorite.Name).IsEmpty());
	TestTrue(TEXT("No favorite is copied to the registered name of a renamed plugin default"),
		Subsystem->DuplicateCharacterFavorite(FavoriteIdText, DefaultFavorite.Name).IsNone());
	TestEqual(TEXT("The refused names saved nothing"), FileState->NumSaves, NumSavesBeforeShadowing);
	TestTrue(TEXT("An overridden plugin default takes no thumbnail either, as in the dialog"),
		Subsystem->CaptureCharacterFavoriteThumbnail(DefaultRenamedName).IsEmpty());

	// Removing the override brings the plugin default back as the plugin registers it.
	const int32 NumDeletesBeforeRestore = FileState->NumDeletes;
	const TSharedPtr<FJsonObject> RestoreResult = ParseJson(Subsystem->RemoveCharacterFavorite(DefaultRenamedName));
	TestTrue(TEXT("Removing the override of a plugin default restores the default"), RestoreResult.IsValid()
		&& GetJsonBool(RestoreResult, TEXT("restored_plugin_default"), false) && FileState->NumDeletes == NumDeletesBeforeRestore + 1);
	const TSharedPtr<FJsonObject> RestoredDefault = FindListedFavorite(*Subsystem, DefaultFavoriteId.ToString());
	TestTrue(TEXT("The plugin default is listed again under its registered name and without an asset"), RestoredDefault.IsValid()
		&& GetJsonString(RestoredDefault, TEXT("name")) == DefaultFavorite.Name && !GetJsonBool(RestoredDefault, TEXT("overrides_plugin_default"), true)
		&& RestoredDefault->HasTypedField<EJson::Null>(TEXT("asset_path")));
	TestTrue(TEXT("A plugin default without an override is not deleted"), Subsystem->RemoveCharacterFavorite(DefaultFavorite.Name).IsEmpty());

	// AddCharacterFromFavorite notes the use of the favorite in the user state file, which is no file under Content.
	const FName UsedId = Subsystem->CreateCharacterFavorite(FString::Printf(TEXT("Scripting Used %s"), *TestId), nullptr,
		UAnimGenOfflineScriptingListedGenerator::StaticClass(), false, false, false);
	const TSharedRef<FAnimGenOfflineTestLevelSequence> Sequence = MakeShared<FAnimGenOfflineTestLevelSequence>(TEXT("LS_ScriptingFavoriteUse"));
	if (TestTrue(TEXT("The favorite to use is saved and the test level sequence is open"), !UsedId.IsNone() && Sequence->IsOpen()))
	{
		const UAnimGenOfflineGeneratorSection* UsedSection = Subsystem->AddCharacterFromFavorite(Sequence->GetLevelSequence(), UsedId.ToString());
		TestNotNull(TEXT("AddCharacterFromFavorite adds the character of the favorite"), UsedSection);
		FAnimGenOfflineCharacterFavoriteUsageStore UsageStore(UsageFilename);
		TestTrue(TEXT("The use of the favorite is recorded as the most recent one"), UsageStore.Load() && !UsageStore.GetEntries().IsEmpty()
			&& UsageStore.GetEntries()[0].FavoriteId == UsedId);
		TestTrue(TEXT("The usage record is a file under the Saved folder and not under Content"), IFileManager::Get().FileExists(*UsageFilename)
			&& FPaths::IsUnderDirectory(UsageFilename, FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()))
			&& !FPaths::IsUnderDirectory(UsageFilename, FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir())));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Sequence]()
		{
			Sequence->Close();
			if (GEditor)
			{
				GEditor->ResetTransaction(FText::FromString(TEXT("Scripting favorites test teardown")));
			}
			return true;
		}));

	// Remove: a file that was marked for add is reverted, a tracked one is opened for delete, an unknown favorite is left alone.
	const TSharedPtr<FJsonObject> CopyRemoval = ParseJson(Subsystem->RemoveCharacterFavorite(CopyId.ToString()));
	TestTrue(TEXT("RemoveCharacterFavorite deletes the copy and reports the reverted add"), CopyRemoval.IsValid()
		&& GetJsonString(CopyRemoval, TEXT("source_control_action")) == TEXT("reverted_add") && !GetJsonBool(CopyRemoval, TEXT("restored_plugin_default"), true)
		&& GetJsonString(CopyRemoval, TEXT("file")) == CopyFilename);
	TestFalse(TEXT("The deleted copy is no longer listed"), FindListedFavorite(*Subsystem, CopyId.ToString()).IsValid());
	TestTrue(TEXT("An unknown favorite removes nothing and returns an empty string"),
		Subsystem->RemoveCharacterFavorite(TEXT("No Such Favorite For Scripting Tests")).IsEmpty());
	TestTrue(TEXT("The source of the copy is still listed"), FindListedFavorite(*Subsystem, FavoriteIdText).IsValid());
	const TSharedPtr<FJsonObject> TrackedRemoval = ParseJson(Subsystem->RemoveCharacterFavorite(FavoriteIdText));
	TestEqual(TEXT("Removing a tracked favorite reports the file as opened for delete"), GetJsonString(TrackedRemoval, TEXT("source_control_action")),
		FString(TEXT("opened_for_delete")));
	TestTrue(TEXT("The delete is recorded for the file of the favorite"), !FileState->SourceControlRecords.IsEmpty()
		&& FileState->SourceControlRecords.Last().Action == EAnimGenOfflineFavoriteSourceControlAction::OpenedForDelete
		&& FileState->SourceControlRecords.Last().Filename == FavoriteFilename);

	// Everything this test did in source control is recorded. Nothing in it is a submit, and no other action happened.
	TestEqual(TEXT("No favorite function ever submits"), FileState->CountRecords(EAnimGenOfflineFavoriteSourceControlAction::Submitted), 0);
	TestEqual(TEXT("Two saves checked a tracked file out"), FileState->CountRecords(EAnimGenOfflineFavoriteSourceControlAction::CheckedOut), 2);
	TestEqual(TEXT("Three files were marked for add"), FileState->CountRecords(EAnimGenOfflineFavoriteSourceControlAction::MarkedForAdd), 3);
	TestEqual(TEXT("One add was reverted"), FileState->CountRecords(EAnimGenOfflineFavoriteSourceControlAction::RevertedAdd), 1);
	TestEqual(TEXT("One file was opened for delete"), FileState->CountRecords(EAnimGenOfflineFavoriteSourceControlAction::OpenedForDelete), 1);
	TestEqual(TEXT("Nothing else was done in source control"), FileState->SourceControlRecords.Num(), 7);
	return true;
}

// 1. Queue a teardown that closes every created sequence and takes it out of the asset registry on the next tick.
// 2. Create a level sequence under /Temp at 24 frames per second for two seconds, and verify its name, rate, range, description, that it is open and that nothing is saved.
// 3. Ask for it again and verify the same sequence keeps its rate and range, then create sequences with the project defaults and at 23.976, 29.97 and 59.94 and verify the exact rates.
// 4. Verify bad paths, an asset name that differs from its package, another asset type, a read only root, and bad rates and durations create nothing and leave the open sequence open.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingLevelSequencesTest, "Animation.AnimGenOffline.Core.Scripting.LevelSequences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingLevelSequencesTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
	{
		return false;
	}
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);

	// Every sequence this test creates is closed and taken out of the asset registry again on the next tick.
	const TSharedRef<TArray<TStrongObjectPtr<ULevelSequence>>> CreatedSequences = MakeShared<TArray<TStrongObjectPtr<ULevelSequence>>>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([CreatedSequences]()
		{
			for (const TStrongObjectPtr<ULevelSequence>& CreatedSequence : *CreatedSequences)
			{
				ULevelSequence* Sequence = CreatedSequence.Get();
				if (!Sequence)
				{
					continue;
				}
				if (ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() == Sequence)
				{
					ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
				}

				// The creation announced the asset to the asset registry, which would list it for the rest of the session.
				FAssetRegistryModule::AssetDeleted(Sequence);
				Sequence->ClearFlags(RF_Public | RF_Standalone);
				if (UPackage* SequencePackage = Sequence->GetPackage())
				{
					SequencePackage->SetDirtyFlag(false);
				}
			}
			return true;
		}));

	const FString FolderPath = FString::Printf(TEXT("/Temp/AnimGenOfflineTests/Scripting/%s"), *FGuid::NewGuid().ToString());
	const FString PackageName = FolderPath / TEXT("LS_Created");
	ULevelSequence* Created = Subsystem->OpenOrCreateLevelSequence(PackageName, 24.0f, 2.0f);
	CreatedSequences->Add(TStrongObjectPtr<ULevelSequence>(Created));
	if (!TestNotNull(TEXT("OpenOrCreateLevelSequence creates the level sequence"), Created) || !Created)
	{
		return false;
	}

	const UMovieScene* MovieScene = Created->GetMovieScene();
	if (TestNotNull(TEXT("The new level sequence has a movie scene"), MovieScene) && MovieScene)
	{
		const TRange<FFrameNumber> PlaybackRange = MovieScene->GetPlaybackRange();
		TestEqual(TEXT("The asset has the name of its package"), Created->GetPathName(), PackageName + TEXT(".LS_Created"));
		TestTrue(TEXT("The new sequence has the display rate that was asked for"), MovieScene->GetDisplayRate() == FFrameRate(24, 1));
		TestEqual(TEXT("The playback range starts at frame zero"), PlaybackRange.GetLowerBoundValue().Value, 0);
		TestEqual(TEXT("Two seconds at 24 frames per second end at frame 48"), FFrameRate::TransformTime(FFrameTime(PlaybackRange.GetUpperBoundValue()),
			MovieScene->GetTickResolution(), MovieScene->GetDisplayRate()).RoundToFrame().Value, 48);
	}
	TestFalse(TEXT("Nothing was saved to disk"), FPackageName::DoesPackageExist(PackageName));
	TestTrue(TEXT("The new sequence is open in Sequencer"), ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() == Created);

	// DescribeLevelSequence tells that the call created the sequence, and what it is like.
	const TSharedPtr<FJsonObject> CreatedDescription = ParseJson(Subsystem->DescribeLevelSequence(Created));
	if (TestTrue(TEXT("DescribeLevelSequence returns a JSON object"), CreatedDescription.IsValid()))
	{
		TestTrue(TEXT("The sequence was created by the last call"), GetJsonBool(CreatedDescription, TEXT("created_by_last_open_or_create"), false));
		TestFalse(TEXT("The new sequence has no file on disk"), GetJsonBool(CreatedDescription, TEXT("exists_on_disk"), true));
		TestTrue(TEXT("The new sequence is unsaved"), GetJsonBool(CreatedDescription, TEXT("is_dirty"), false));
		TestTrue(TEXT("The description names the sequence as open"), GetJsonBool(CreatedDescription, TEXT("is_open_in_sequencer"), false));
		TestEqual(TEXT("The description has the display rate"), GetJsonNumber(CreatedDescription, TEXT("display_rate")), 24.0);
		TestEqual(TEXT("The description has the exact display rate"), GetJsonString(CreatedDescription, TEXT("display_rate_fraction")), FString(TEXT("24/1")));
		TestEqual(TEXT("The description has the start frame"), GetJsonNumber(CreatedDescription, TEXT("start_frame")), 0.0);
		TestEqual(TEXT("The description has the end frame"), GetJsonNumber(CreatedDescription, TEXT("end_frame")), 48.0);
		TestEqual(TEXT("The description has the duration"), GetJsonNumber(CreatedDescription, TEXT("duration_seconds")), 2.0);
	}

	// A second call finds the sequence and leaves its rate and range alone.
	TestTrue(TEXT("Asking again returns the same level sequence"), Subsystem->OpenOrCreateLevelSequence(PackageName + TEXT(".LS_Created"), 60.0f, 9.0f) == Created);
	if (MovieScene)
	{
		TestTrue(TEXT("An existing sequence keeps its display rate"), MovieScene->GetDisplayRate() == FFrameRate(24, 1));
		TestEqual(TEXT("An existing sequence keeps its playback range"), FFrameRate::TransformTime(
			FFrameTime(MovieScene->GetPlaybackRange().GetUpperBoundValue()), MovieScene->GetTickResolution(), MovieScene->GetDisplayRate()).RoundToFrame().Value, 48);
	}
	TestFalse(TEXT("A call that opened an existing sequence did not create it"),
		GetJsonBool(ParseJson(Subsystem->DescribeLevelSequence(Created)), TEXT("created_by_last_open_or_create"), true));

	// Zero for the display rate and the duration takes what the project gives a new level sequence.
	ULevelSequence* ProjectDefaultSequence = Subsystem->OpenOrCreateLevelSequence(FolderPath / TEXT("LS_ProjectDefault"));
	CreatedSequences->Add(TStrongObjectPtr<ULevelSequence>(ProjectDefaultSequence));
	ULevelSequence* ProbeSequence = NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient);
	ProbeSequence->Initialize();
	const UMovieScene* ProjectDefaultMovieScene = ProjectDefaultSequence ? ProjectDefaultSequence->GetMovieScene() : nullptr;
	const UMovieScene* ProbeMovieScene = ProbeSequence->GetMovieScene();
	const UMovieSceneToolsProjectSettings* ProjectSettings = GetDefault<UMovieSceneToolsProjectSettings>();
	if (TestTrue(TEXT("A level sequence with the project defaults is created"), ProjectDefaultMovieScene && ProbeMovieScene && ProjectSettings)
		&& ProjectDefaultMovieScene && ProbeMovieScene && ProjectSettings)
	{
		const FFrameRate TickResolution = ProjectDefaultMovieScene->GetTickResolution();
		const TRange<FFrameNumber> ProjectRange = ProjectDefaultMovieScene->GetPlaybackRange();
		TestTrue(TEXT("Zero takes the display rate of the project"), ProjectDefaultMovieScene->GetDisplayRate() == ProbeMovieScene->GetDisplayRate());
		TestEqual(TEXT("Zero takes the start time of the project"), ProjectRange.GetLowerBoundValue().Value,
			(ProjectSettings->DefaultStartTime * TickResolution).FloorToFrame().Value);
		TestEqual(TEXT("Zero takes the duration of the project"), (ProjectRange.GetUpperBoundValue() - ProjectRange.GetLowerBoundValue()).Value,
			(ProjectSettings->DefaultDuration * TickResolution).FloorToFrame().Value);
		TestTrue(TEXT("The sequence with the project defaults was created by the last call"),
			GetJsonBool(ParseJson(Subsystem->DescribeLevelSequence(ProjectDefaultSequence)), TEXT("created_by_last_open_or_create"), false));
	}
	ProbeSequence->MarkAsGarbage();

	// The NTSC rates are taken as their exact fractions, with a tick resolution they divide.
	ULevelSequence* FilmSequence = Subsystem->OpenOrCreateLevelSequence(FolderPath / TEXT("LS_Film"), 23.976f, 1.0f);
	CreatedSequences->Add(TStrongObjectPtr<ULevelSequence>(FilmSequence));
	const UMovieScene* FilmMovieScene = FilmSequence ? FilmSequence->GetMovieScene() : nullptr;
	TestTrue(TEXT("23.976 creates a sequence at 24000/1001"), FilmMovieScene && FilmMovieScene->GetDisplayRate() == FFrameRate(24000, 1001)
		&& FilmMovieScene->GetDisplayRate().IsMultipleOf(FilmMovieScene->GetTickResolution()));
	ULevelSequence* VideoSequence = Subsystem->OpenOrCreateLevelSequence(FolderPath / TEXT("LS_Video"), 29.97f, 1.0f);
	CreatedSequences->Add(TStrongObjectPtr<ULevelSequence>(VideoSequence));
	const UMovieScene* VideoMovieScene = VideoSequence ? VideoSequence->GetMovieScene() : nullptr;
	TestTrue(TEXT("29.97 creates a sequence at 30000/1001 with a tick resolution it divides"), VideoMovieScene
		&& VideoMovieScene->GetDisplayRate() == FFrameRate(30000, 1001) && VideoMovieScene->GetDisplayRate().IsMultipleOf(VideoMovieScene->GetTickResolution()));
	if (VideoMovieScene)
	{
		TestEqual(TEXT("One second at 29.97 frames per second ends at frame 30"), FFrameRate::TransformTime(
			FFrameTime(VideoMovieScene->GetPlaybackRange().GetUpperBoundValue()), VideoMovieScene->GetTickResolution(), VideoMovieScene->GetDisplayRate()).RoundToFrame().Value, 30);
	}
	ULevelSequence* FastVideoSequence = Subsystem->OpenOrCreateLevelSequence(FolderPath / TEXT("LS_FastVideo"), 59.94f, 1.0f);
	CreatedSequences->Add(TStrongObjectPtr<ULevelSequence>(FastVideoSequence));
	const UMovieScene* FastVideoMovieScene = FastVideoSequence ? FastVideoSequence->GetMovieScene() : nullptr;
	TestTrue(TEXT("59.94 creates a sequence at 60000/1001 with a tick resolution it divides"), FastVideoMovieScene
		&& FastVideoMovieScene->GetDisplayRate() == FFrameRate(60000, 1001)
		&& FastVideoMovieScene->GetDisplayRate().IsMultipleOf(FastVideoMovieScene->GetTickResolution()));
	const ULevelSequence* OpenSequence = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence();

	// Bad paths and numbers raise and create nothing.
	AddExpectedMessagePlain(TEXT("is not a valid asset path"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 3);
	TestNull(TEXT("An empty path creates nothing"), Subsystem->OpenOrCreateLevelSequence(TEXT("")));
	TestNull(TEXT("A path with a double slash creates nothing"), Subsystem->OpenOrCreateLevelSequence(TEXT("/Temp//Bad/LS_Bad")));
	TestNull(TEXT("An over long path creates nothing"), Subsystem->OpenOrCreateLevelSequence(TEXT("/Temp/") + FString::ChrN(2000, TEXT('P'))));
	AddExpectedMessagePlain(TEXT("names an asset that differs from its package"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("An asset name that differs from the package creates nothing"), Subsystem->OpenOrCreateLevelSequence(PackageName + TEXT(".OtherName")));
	AddExpectedMessagePlain(TEXT("which is not a level sequence"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("A path that holds another kind of asset creates nothing"), Subsystem->OpenOrCreateLevelSequence(TestAssetPaths::MannyMesh));

	// A read only root other than /Temp: a path that is only valid when read only roots count.
	FString ReadOnlyPackageName;
	const TCHAR* const ReadOnlyCandidates[] = {TEXT("/Config/AnimGenOfflineTests/LS_ReadOnly"), TEXT("/Extra/AnimGenOfflineTests/LS_ReadOnly")};
	for (const TCHAR* ReadOnlyCandidate : ReadOnlyCandidates)
	{
		if (ReadOnlyPackageName.IsEmpty() && FPackageName::IsValidLongPackageName(ReadOnlyCandidate, true)
			&& !FPackageName::IsValidLongPackageName(ReadOnlyCandidate, false))
		{
			ReadOnlyPackageName = ReadOnlyCandidate;
		}
	}
	if (TestFalse(TEXT("This editor has a read only root to refuse"), ReadOnlyPackageName.IsEmpty()))
	{
		AddExpectedMessagePlain(TEXT("no level sequence can be created at"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		TestNull(TEXT("A path under a read only root creates nothing"), Subsystem->OpenOrCreateLevelSequence(ReadOnlyPackageName));
		TestNull(TEXT("The read only root holds no new level sequence"), FindObject<ULevelSequence>(nullptr, *(ReadOnlyPackageName + TEXT(".LS_ReadOnly"))));
	}
	const FString RefusedPackageName = FolderPath / TEXT("LS_Refused");
	AddExpectedMessagePlain(TEXT("DisplayRate must be 0 for the project default, or a number of frames per second"), ELogVerbosity::Error,
		EAutomationExpectedMessageFlags::Contains, 3);
	TestNull(TEXT("A display rate that is no number creates nothing"),
		Subsystem->OpenOrCreateLevelSequence(RefusedPackageName, std::numeric_limits<float>::quiet_NaN()));
	TestNull(TEXT("A negative display rate creates nothing"), Subsystem->OpenOrCreateLevelSequence(RefusedPackageName, -30.0f));
	TestNull(TEXT("A huge display rate creates nothing"), Subsystem->OpenOrCreateLevelSequence(RefusedPackageName, 1000.0f));
	AddExpectedMessagePlain(TEXT("DurationSeconds must be 0 for the project default, or a number above zero"), ELogVerbosity::Error,
		EAutomationExpectedMessageFlags::Contains, 3);
	TestNull(TEXT("A duration that is no number creates nothing"),
		Subsystem->OpenOrCreateLevelSequence(RefusedPackageName, 30.0f, std::numeric_limits<float>::quiet_NaN()));
	TestNull(TEXT("A negative duration creates nothing"), Subsystem->OpenOrCreateLevelSequence(RefusedPackageName, 30.0f, -1.0f));
	TestNull(TEXT("A huge duration creates nothing"), Subsystem->OpenOrCreateLevelSequence(RefusedPackageName, 30.0f, 1.0e9f));
	AddExpectedMessagePlain(TEXT("fits no tick resolution of a level sequence"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("A display rate that fits no tick resolution creates nothing"), Subsystem->OpenOrCreateLevelSequence(RefusedPackageName, 7.0f));
	TestNull(TEXT("No refused call left a level sequence behind"), FindObject<ULevelSequence>(nullptr, *(RefusedPackageName + TEXT(".LS_Refused"))));
	TestTrue(TEXT("The refused calls left the open sequence open"), ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() == OpenSequence);
	AddExpectedMessagePlain(TEXT("DescribeLevelSequence: the level sequence is null"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A null sequence describes nothing"), Subsystem->DescribeLevelSequence(nullptr).IsEmpty());
	return true;
}

// 1. Register the test generator, open a test sequence, and bind a transient level actor with a mesh and its own transform track as a possessable.
// 2. Add a Generated Animation track to the actor and verify it does not own the actor, then verify RemoveCharacter and RemoveGeneratedAnimationTrack take only the track and each undo restores it.
// 3. Set up the transform sources on the user track and verify Delete Selected on the binding keeps the actor, its binding and its track and removes only the generated tracks.
// 4. Add a Generated Animation section to a mixer track of the actor and verify RemoveCharacter takes only that section.
// 5. Add a character with Add Character plus a second track on its binding, verify that track belongs to it and goes alone, and verify RemoveCharacter takes the character as a whole.
// 6. On the next tick close the sequence, destroy the actor, unregister the generator and reset the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingActorOwnershipTest, "Animation.AnimGenOffline.Core.Scripting.ActorOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingActorOwnershipTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
	if (!TestTrue(TEXT("The scripting subsystem and the AnimGenOffline module exist"), Subsystem && Module) || !Subsystem || !Module)
	{
		return false;
	}
	FAnimGenOfflineRegistry& Registry = Module->GetRegistry();
	const bool bRegisterGenerator = !Registry.HasPoseGeneratorFactory(UAnimGenOfflineRegressionGenerator::StaticClass());
	if (bRegisterGenerator)
	{
		Registry.RegisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
	}

	const TSharedRef<FAnimGenOfflineTestLevelSequence> Sequence = MakeShared<FAnimGenOfflineTestLevelSequence>(TEXT("LS_ScriptingActorOwnership"));
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	USkeletalMesh* MannyMesh = LoadObject<USkeletalMesh>(nullptr, TestAssetPaths::MannyMesh);
	ULevelSequence* LevelSequence = Sequence->GetLevelSequence();
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	const TSharedPtr<ISequencer> Sequencer = Sequence->GetSequencer();

	// An actor the test puts into the level stands for one the user had there. It is transient and goes in the teardown.
	AActor* UserActor = nullptr;
	if (World)
	{
		FActorSpawnParameters SpawnParameters;
		SpawnParameters.ObjectFlags = RF_Transient;
		UserActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParameters);
	}
	const TWeakObjectPtr<AActor> WeakUserActor(UserActor);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Sequence, WeakUserActor, bRegisterGenerator]()
		{
			Sequence->Close();
			if (AActor* LiveActor = WeakUserActor.Get())
			{
				LiveActor->Destroy();
			}
			FAnimGenOfflineModule* LoadedModule = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
			if (bRegisterGenerator && LoadedModule)
			{
				LoadedModule->GetRegistry().UnregisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass());
			}
			if (GEditor)
			{
				GEditor->ResetTransaction(FText::FromString(TEXT("Scripting actor ownership test teardown")));
			}
			return true;
		}));
	if (!TestTrue(TEXT("The test level sequence is open and the actor of the user is in the level"), Sequence->IsOpen() && UserActor && MannyMesh
		&& LevelSequence && MovieScene && Sequencer.IsValid()) || !UserActor || !MannyMesh || !LevelSequence || !MovieScene || !Sequencer.IsValid())
	{
		return false;
	}
	USkeletalMeshComponent* MeshComponent = NewObject<USkeletalMeshComponent>(UserActor, TEXT("Body"));
	UserActor->AddInstanceComponent(MeshComponent);
	MeshComponent->SetSkinnedAssetAndUpdate(MannyMesh);
	MeshComponent->RegisterComponent();
	UserActor->SetRootComponent(MeshComponent);

	// The user bound the actor as a possessable and gave it a transform track of its own.
	const FGuid ActorGuid = MovieScene->AddPossessable(TEXT("ScriptingUserActor"), UserActor->GetClass());
	LevelSequence->BindPossessableObject(ActorGuid, *UserActor, World);
	UMovieScene3DTransformTrack* UserTransformTrack = MovieScene->AddTrack<UMovieScene3DTransformTrack>(ActorGuid);
	UMovieSceneSection* UserTransformSection = UserTransformTrack ? UserTransformTrack->CreateNewSection() : nullptr;
	if (!TestTrue(TEXT("The actor of the user has a binding with a transform track"), ActorGuid.IsValid() && UserTransformTrack && UserTransformSection)
		|| !UserTransformTrack || !UserTransformSection)
	{
		return false;
	}
	UserTransformSection->SetRange(TRange<FFrameNumber>::All());
	UserTransformTrack->AddSection(*UserTransformSection);
	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
	const FString ActorGuidText = ActorGuid.ToString(EGuidFormats::DigitsWithHyphens);

	// What must hold after every removal from the actor of the user: it lives, and its binding and transform track are there.
	const auto IsUserActorUntouched = [WeakUserActor, MovieScene, ActorGuid, UserTransformTrack]()
		{
			const AActor* LiveActor = WeakUserActor.Get();
			const FMovieSceneBinding* Binding = MovieScene->FindBinding(ActorGuid);
			return LiveActor && !LiveActor->IsActorBeingDestroyed() && Binding && Binding->GetTracks().Contains(UserTransformTrack);
		};
	const auto HasTrack = [MovieScene, ActorGuid](const UMovieSceneTrack* Track)
		{
			const FMovieSceneBinding* Binding = MovieScene->FindBinding(ActorGuid);
			return Binding && Track && Binding->GetTracks().Contains(Track);
		};

	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("RemoveGeneratedAnimationTrack: the section is null"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A null section removes no track"), Subsystem->RemoveGeneratedAnimationTrack(nullptr).IsEmpty());

	UAnimGenOfflineGeneratorSection* TrackSection = Subsystem->AddGeneratedAnimationTrack(LevelSequence, ActorGuidText,
		UAnimGenOfflineRegressionGenerator::StaticClass());
	if (TestNotNull(TEXT("A Generated Animation track is added to the actor of the user"), TrackSection) && TrackSection)
	{
		const UMovieSceneTrack* GeneratorTrack = TrackSection->GetTypedOuter<UMovieSceneTrack>();
		TestFalse(TEXT("A track added to an actor that was there does not own the actor"), TrackSection->OwnsCharacterActor());
		TestFalse(TEXT("The actor of the binding is not one a removal may destroy"),
			FAnimGenOfflineEditorHelpers::OwnsBoundActor(*Sequencer, *MovieScene, ActorGuid));
		const TSharedPtr<FJsonObject> TrackDescription = ParseJson(Subsystem->DescribeCharacter(TrackSection));
		TestTrue(TEXT("DescribeCharacter says that the section does not own the actor"), TrackDescription.IsValid()
			&& TrackDescription->HasField(TEXT("owns_actor")) && !GetJsonBool(TrackDescription, TEXT("owns_actor"), true));

		// RemoveCharacter takes only the track.
		const TSharedPtr<FJsonObject> Removal = ParseJson(Subsystem->RemoveCharacter(TrackSection));
		TestFalse(TEXT("RemoveCharacter leaves no transaction open"), GEditor->IsTransactionActive());
		TestEqual(TEXT("RemoveCharacter reports that only the track went"), GetJsonString(Removal, TEXT("removed_scope")), FString(TEXT("track")));
		TestTrue(TEXT("RemoveCharacter reports no removed actor and no removed binding"), Removal.IsValid()
			&& Removal->HasTypedField<EJson::Null>(TEXT("removed_actor")) && GetNumJsonEntries(Removal, TEXT("removed_bindings")) == 0);
		TestTrue(TEXT("RemoveCharacter names the actor it kept"), GetJsonString(Removal, TEXT("kept_actor")).Contains(UserActor->GetName()));
		TestTrue(TEXT("RemoveCharacter leaves the actor, its binding and its transform track"), IsUserActorUntouched());
		TestFalse(TEXT("RemoveCharacter removed the Generated Animation track"), HasTrack(GeneratorTrack));
		TestTrue(TEXT("The removal of the track can be undone"), GEditor->UndoTransaction());
		TestTrue(TEXT("One undo restores the track with its section"), HasTrack(GeneratorTrack) && GeneratorTrack && GeneratorTrack->HasSection(*TrackSection));

		// RemoveGeneratedAnimationTrack does the same, whoever owns the actor.
		const TSharedPtr<FJsonObject> TrackRemoval = ParseJson(Subsystem->RemoveGeneratedAnimationTrack(TrackSection));
		TestFalse(TEXT("RemoveGeneratedAnimationTrack leaves no transaction open"), GEditor->IsTransactionActive());
		TestEqual(TEXT("RemoveGeneratedAnimationTrack reports the removed track"), GetJsonString(TrackRemoval, TEXT("removed_scope")), FString(TEXT("track")));
		TestEqual(TEXT("RemoveGeneratedAnimationTrack reports the binding it left"), GetJsonString(TrackRemoval, TEXT("binding_guid")), ActorGuidText);
		TestTrue(TEXT("RemoveGeneratedAnimationTrack leaves the actor, its binding and its transform track"), IsUserActorUntouched());
		TestFalse(TEXT("RemoveGeneratedAnimationTrack removed the Generated Animation track"), HasTrack(GeneratorTrack));
		TestTrue(TEXT("The removal by RemoveGeneratedAnimationTrack can be undone"), GEditor->UndoTransaction());
		TestTrue(TEXT("One undo restores the track again"), HasTrack(GeneratorTrack) && GeneratorTrack && GeneratorTrack->HasSection(*TrackSection));

		// With the transform sources set up, the transform track of the user is the authoring track. Delete Selected on the
		// binding must leave it, give it its evaluation back and take only the generated track.
		FActorTransformSourceChanges SourceChanges;
		UAnimGenOfflineGeneratorTrack* SourcesTrack = TrackSection->GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
		const bool bUserTrackWasEvaluated = !UserTransformTrack->IsEvalDisabled();
		if (TestTrue(TEXT("The transform sources are set up on the transform track of the user"),
			EnsureActorTransformSources(*TrackSection, *Sequencer, &SourceChanges) && SourcesTrack) && SourcesTrack)
		{
			const UMovieScene3DTransformTrack* GeneratedTransformTrack = SourcesTrack->GeneratedTransformTrack.Get();
			TestTrue(TEXT("The transform track of the user is the authoring track and is not owned"), SourceChanges.CreatedAuthoringTrack == nullptr
				&& SourcesTrack->AuthoringTransformTrack.Get() == UserTransformTrack && !SourcesTrack->bAuthoringTransformTrackOwned
				&& HasTrack(GeneratedTransformTrack));
			TSet<FGuid> BindingsToDelete;
			BindingsToDelete.Add(ActorGuid);
			TestTrue(TEXT("Delete Selected removes something from the binding"), FAnimGenOfflineMenuActions::DeleteBindingsTracksAndFolders(
				*Sequencer, *MovieScene, BindingsToDelete, TSet<UMovieSceneTrack*>(), TSet<UMovieSceneFolder*>()));
			TestTrue(TEXT("Delete Selected leaves the actor, its binding and its transform track"), IsUserActorUntouched());
			TestTrue(TEXT("Delete Selected removed the Generated Animation track and the generated transform track"),
				!HasTrack(GeneratorTrack) && !HasTrack(GeneratedTransformTrack));
			TestEqual(TEXT("The transform track of the user evaluates as it did before"), !UserTransformTrack->IsEvalDisabled(), bUserTrackWasEvaluated);
		}
	}

	// A Generated Animation section on a mixer track of the user: only that section goes, the mixer track stays.
	UMovieSceneAnimationMixerTrack* MixerTrack = MovieScene->AddTrack<UMovieSceneAnimationMixerTrack>(ActorGuid);
	UAnimGenOfflineGeneratorSection* MixerSection = MixerTrack
		? FAnimGenOfflineEditorHelpers::AddMixerGeneratorSection(*MixerTrack, 0, FFrameNumber(0), UAnimGenOfflineRegressionGenerator::StaticClass())
		: nullptr;
	if (TestNotNull(TEXT("A Generated Animation section is added to a mixer track of the actor"), MixerSection) && MixerSection)
	{
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
		TestFalse(TEXT("A mixer section on an actor that was there does not own the actor"), MixerSection->OwnsCharacterActor());
		const TSharedPtr<FJsonObject> MixerRemoval = ParseJson(Subsystem->RemoveCharacter(MixerSection));
		TestEqual(TEXT("RemoveCharacter on a mixer section reports that only the section went"), GetJsonString(MixerRemoval, TEXT("removed_scope")),
			FString(TEXT("section")));
		TestTrue(TEXT("The mixer track stays without the section"), HasTrack(MixerTrack) && !MixerTrack->HasSection(*MixerSection));
		TestTrue(TEXT("The actor, its binding and its transform track stay"), IsUserActorUntouched());
	}

	// A character Add Character made still goes as a whole, and a second track on its binding belongs to that character.
	UAnimGenOfflineGeneratorSection* OwnedSection = Subsystem->AddCharacter(LevelSequence, nullptr, UAnimGenOfflineRegressionGenerator::StaticClass(),
		EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Enabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr);
	if (TestNotNull(TEXT("A character is added by Add Character"), OwnedSection) && OwnedSection)
	{
		const FGuid OwnedGuid = OwnedSection->GetBindingGuid();
		const TSharedPtr<FJsonObject> OwnedDescription = ParseJson(Subsystem->DescribeCharacter(OwnedSection));
		const FString OwnedActorPath = GetJsonString(OwnedDescription, TEXT("actor"));
		TestTrue(TEXT("DescribeCharacter says that the character owns its actor"), GetJsonBool(OwnedDescription, TEXT("owns_actor"), false));
		const TWeakObjectPtr<AActor> OwnedActor = OwnedActorPath.IsEmpty() ? nullptr : FindObject<AActor>(nullptr, *OwnedActorPath);
		TestTrue(TEXT("A character of Add Character owns its actor"), OwnedSection->OwnsCharacterActor() && OwnedActor.IsValid()
			&& FAnimGenOfflineEditorHelpers::OwnsBoundActor(*Sequencer, *MovieScene, OwnedGuid));
		UAnimGenOfflineGeneratorSection* SecondSection = Subsystem->AddGeneratedAnimationTrack(LevelSequence,
			OwnedGuid.ToString(EGuidFormats::DigitsWithHyphens), UAnimGenOfflineRegressionGenerator::StaticClass());
		if (TestNotNull(TEXT("A second track is added to the binding of the character"), SecondSection) && SecondSection)
		{
			TestTrue(TEXT("A track on the binding of a character belongs to the character"), SecondSection->OwnsCharacterActor()
				&& FAnimGenOfflineEditorHelpers::OwnsBoundActor(*Sequencer, *MovieScene, OwnedGuid));
			const TSharedPtr<FJsonObject> SecondRemoval = ParseJson(Subsystem->RemoveGeneratedAnimationTrack(SecondSection));
			const UMovieSceneTrack* OwnedTrack = OwnedSection->GetTypedOuter<UMovieSceneTrack>();
			TestTrue(TEXT("RemoveGeneratedAnimationTrack takes only the second track of the character"),
				GetJsonString(SecondRemoval, TEXT("removed_scope")) == TEXT("track") && MovieScene->FindBinding(OwnedGuid) != nullptr && OwnedActor.IsValid()
				&& OwnedTrack && OwnedTrack->HasSection(*OwnedSection));
		}
		const TSharedPtr<FJsonObject> OwnedRemoval = ParseJson(Subsystem->RemoveCharacter(OwnedSection));
		TestEqual(TEXT("RemoveCharacter reports that the character went as a whole"), GetJsonString(OwnedRemoval, TEXT("removed_scope")),
			FString(TEXT("character")));
		TestTrue(TEXT("The binding and the actor of the character are gone"), MovieScene->FindBinding(OwnedGuid) == nullptr && !OwnedActor.IsValid());
		TestTrue(TEXT("The actor of the user is still untouched"), IsUserActorUntouched());
	}
	return true;
}

namespace UE::AnimGenOffline::Tests::Scripting
{
	/** A character with the deterministic test generator in an open test sequence, plus the pending result a test waits for. */
	struct FGenerationState
	{
		~FGenerationState()
		{
			for (const TWeakObjectPtr<UAnimSequence>& WeakExported : ExportedSequences)
			{
				UAnimSequence* Exported = WeakExported.Get();
				if (!Exported)
				{
					continue;
				}

				// The export announced the asset to the asset registry, which would list it for the rest of the session.
				FAssetRegistryModule::AssetDeleted(Exported);
				Exported->ClearFlags(RF_Public | RF_Standalone);
				if (UPackage* ExportedPackage = Exported->GetPackage())
				{
					ExportedPackage->SetDirtyFlag(false);
				}
			}
			int32 NumSplineActorsFound = 0;
			const int32 NumSplineActorsLeft = DestroySplineActors(NumSplineActorsFound);
			if (OwnerTest && NumSplineActorsFound > 0)
			{
				OwnerTest->TestEqual(TEXT("The spline actors the test spawned are gone from the editor world"), NumSplineActorsLeft, 0);
			}
			FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
			UAnimGenOfflineGeneratorSection* LiveSection = Section.Get();
			if (Module && LiveSection && LiveSection->GetPoseGenerator())
			{
				// The warm test worker would otherwise outlive the test until its own inactivity deadline.
				UAnimGenOfflinePoseGeneratorEditor* Editor = FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(LiveSection->GetPoseGenerator());
				FAnimGenOfflineWorkerPool* WorkerPool = FAnimGenOfflineModule::GetWorkerPool();
				if (Editor && WorkerPool)
				{
					FAnimGenOfflineWorkerLaunchConfig Config;
					Editor->GetInferenceWorkerConfig(Config.WorkerScriptPath, Config.ExtraPythonPaths);
					if (FAnimGenOfflineWorkerProcess* Worker = WorkerPool->FindOrAddWorker(Config))
					{
						Worker->Shutdown();
					}
				}
				Module->GetRegistry().RemovePoseGeneratorEditorInstance(LiveSection->GetPoseGenerator());
			}
			if (Sequence.IsValid())
			{
				Sequence->Close();
			}
			if (Module && bRegisteredGenerator)
			{
				Module->GetRegistry().UnregisterPoseGenerator(GeneratorClass.Get());
			}

			// The undo steps of the test hold the objects of the sequence that was just closed, so they cannot stay in the history.
			if (GEditor)
			{
				GEditor->ResetTransaction(FText::FromString(TEXT("Scripting test teardown")));
			}
			if (bLiveUpdateOverridden)
			{
				RestoreLiveUpdate(bPreviousLiveUpdate);
			}
		}

		// Sets Live Updates in memory only, so a test never writes its own value into the config of the user.
		static void SetLiveUpdateWithoutSaving(bool bEnabled)
		{
			UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
			const FBoolProperty* Property = FindFProperty<FBoolProperty>(UAnimGenOfflineEditorUserState::StaticClass(), TEXT("bLiveUpdateEnabled"));
			if (!UserState)
			{
				return;
			}
			if (Property)
			{
				Property->SetPropertyValue_InContainer(UserState, bEnabled);
				return;
			}
			UserState->SetLiveUpdateEnabled(bEnabled);
		}

		// Puts Live Updates back. The config is only saved when something saved the value of the test into it meanwhile.
		static void RestoreLiveUpdate(bool bEnabled)
		{
			SetLiveUpdateWithoutSaving(bEnabled);
			UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
			const UClass* UserStateClass = UAnimGenOfflineEditorUserState::StaticClass();
			if (!UserState || !UserStateClass || !GConfig)
			{
				return;
			}
			bool bStoredValue = false;
			if (GConfig->GetBool(*UserStateClass->GetPathName(), TEXT("bLiveUpdateEnabled"), bStoredValue, UserStateClass->GetConfigName())
				&& bStoredValue != bEnabled)
			{
				UserState->SaveConfig();
			}
		}

		// bScriptingGenerator runs the test generator that has effector, target transform and text channels.
		bool Initialize(FAutomationTestBase& Test, bool bScriptingGenerator = false)
		{
			GeneratorClass = bScriptingGenerator ? UAnimGenOfflineScriptingTestGenerator::StaticClass() : UAnimGenOfflineRegressionGenerator::StaticClass();
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			if (!Test.TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
			{
				return false;
			}
			FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
			if (!Test.TestNotNull(TEXT("The AnimGenOffline module is loaded"), Module) || !Module)
			{
				return false;
			}
			OwnerTest = &Test;
			const UAnimGenOfflineEditorUserState* UserState = GetDefault<UAnimGenOfflineEditorUserState>();
			if (!Test.TestNotNull(TEXT("The user state of the editor exists"), UserState) || !UserState)
			{
				return false;
			}
			bPreviousLiveUpdate = UserState->IsLiveUpdateEnabled();
			bLiveUpdateOverridden = true;
			SetLiveUpdateWithoutSaving(false);
			FAnimGenOfflineRegistry& Registry = Module->GetRegistry();
			bRegisteredGenerator = !Registry.HasPoseGeneratorFactory(GeneratorClass.Get());
			if (bRegisteredGenerator)
			{
				Registry.RegisterPoseGenerator(GeneratorClass.Get(), bScriptingGenerator
					? &UAnimGenOfflineScriptingTestEditor::MakeInstance : &UAnimGenOfflineRegressionEditor::MakeInstance);
			}
			Sequence = MakeShared<FAnimGenOfflineTestLevelSequence>(TEXT("LS_ScriptingGeneration"));
			if (!Test.TestTrue(TEXT("The test level sequence is open in Sequencer"), Sequence->IsOpen()))
			{
				return false;
			}
			Section = Subsystem->AddCharacter(Sequence->GetLevelSequence(), nullptr, GeneratorClass.Get(), EAnimGenOfflineCharacterFeature::Disabled,
				EAnimGenOfflineCharacterFeature::Enabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr);
			UAnimGenOfflineGeneratorSection* NewSection = Section.Get();
			if (!Test.TestNotNull(TEXT("AddCharacter returns the Generated Animation section"), NewSection) || !NewSection)
			{
				return false;
			}
			UAnimGenOfflineRegressionGenerator* NewGenerator = Cast<UAnimGenOfflineRegressionGenerator>(NewSection->GetPoseGenerator());
			if (!Test.TestNotNull(TEXT("The section has the test generator"), NewGenerator) || !NewGenerator)
			{
				return false;
			}
			NewGenerator->NumTestVariations = 2;
			NewGenerator->NumTestFrames = NumGeneratedFrames;
			ExportFolder = FString::Printf(TEXT("/Temp/AnimGenOfflineTests/Scripting/%s"), *FGuid::NewGuid().ToString());
			return true;
		}

		UAnimGenOfflineRegressionGenerator* GetGenerator() const
		{
			const UAnimGenOfflineGeneratorSection* LiveSection = Section.Get();
			return LiveSection ? Cast<UAnimGenOfflineRegressionGenerator>(LiveSection->GetPoseGenerator()) : nullptr;
		}

		// A path given to a character without a spline spawns a spline actor into the editor world, bound as a possessable.
		// Closing the sequence only removes spawnables, so they are destroyed here. Returns how many of them are still there.
		int32 DestroySplineActors(int32& OutNumFound) const
		{
			OutNumFound = 0;
			const TSharedPtr<ISequencer> Sequencer = Sequence.IsValid() ? Sequence->GetSequencer() : nullptr;
			UMovieScene* MovieScene = Sequence.IsValid() ? Sequence->GetMovieScene() : nullptr;
			if (!Sequencer.IsValid() || !MovieScene)
			{
				return 0;
			}
			TArray<AAnimGenOfflineSplineActor*> SplineActors;
			for (int32 PossessableIndex = 0; PossessableIndex < MovieScene->GetPossessableCount(); ++PossessableIndex)
			{
				const FGuid BindingGuid = MovieScene->GetPossessable(PossessableIndex).GetGuid();
				for (const TWeakObjectPtr<UObject>& BoundObject : Sequencer->FindBoundObjects(BindingGuid, Sequencer->GetFocusedTemplateID()))
				{
					if (AAnimGenOfflineSplineActor* SplineActor = Cast<AAnimGenOfflineSplineActor>(BoundObject.Get()))
					{
						SplineActors.AddUnique(SplineActor);
					}
				}
			}
			OutNumFound = SplineActors.Num();
			int32 NumLeft = 0;
			for (AAnimGenOfflineSplineActor* SplineActor : SplineActors)
			{
				UWorld* World = SplineActor ? SplineActor->GetWorld() : nullptr;
				if (World)
				{
					World->DestroyActor(SplineActor);
				}
				if (SplineActor && IsValid(SplineActor) && SplineActor->GetWorld() != nullptr)
				{
					++NumLeft;
				}
			}
			return NumLeft;
		}

		void Generate(bool bForce)
		{
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			if (!Subsystem)
			{
				return;
			}
			Result.Reset(Subsystem->GenerateAnimationsAsync({Section.Get()}, bForce, 60.0f));
			PhaseStartTimeSeconds = FPlatformTime::Seconds();
		}

		// The report of the first section once the pending result has completed, or null while it is still pending.
		TSharedPtr<FJsonObject> FindFinishedSectionReport() const
		{
			const UAsyncFunctionResultString* PendingResult = Result.Get();
			if (!PendingResult || !PendingResult->bIsComplete)
			{
				return nullptr;
			}
			const TSharedPtr<FJsonObject> Report = ParseJson(PendingResult->Value);
			const TArray<TSharedPtr<FJsonValue>>* SectionValues = nullptr;
			if (!Report.IsValid() || !Report->TryGetArrayField(TEXT("sections"), SectionValues) || !SectionValues || SectionValues->IsEmpty())
			{
				return MakeShared<FJsonObject>();
			}
			const TSharedPtr<FJsonObject>* SectionReport = nullptr;
			return (*SectionValues)[0]->TryGetObject(SectionReport) && SectionReport ? *SectionReport : MakeShared<FJsonObject>();
		}

		// The test worker moves the root one cm along X per frame, so this many frames travel 30 cm in one second.
		static constexpr int32 NumGeneratedFrames = 31;

		TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence;
		TWeakObjectPtr<UAnimGenOfflineGeneratorSection> Section;
		TSubclassOf<UAnimGenOfflineRegressionGenerator> GeneratorClass;
		TStrongObjectPtr<UAsyncFunctionResultString> Result;
		TStrongObjectPtr<UAsyncFunctionResultString> OtherResult;
		TStrongObjectPtr<UAnimGenOfflineScriptingTestListener> Listener;
		TWeakObjectPtr<UAnimGenOfflineGeneratorSection> OtherSection;
		TArray<TWeakObjectPtr<UAnimSequence>> ExportedSequences;
		TSharedPtr<UE::Tasks::FCancellationToken> CancelSource;
		FString ExportFolder;
		double PhaseStartTimeSeconds = 0.0;
		int32 Phase = 0;
		bool bRegisteredGenerator = false;
		bool bPreviousLiveUpdate = false;
		bool bLiveUpdateOverridden = false;

		// The test that owns the fixture, which the teardown reports to. Automation tests are static objects, so it stays valid.
		FAutomationTestBase* OwnerTest = nullptr;
	};
}

// 1. Verify null and empty calls fail at once, the queue status is idle, and generator editors map worker status codes to stages.
// 2. Add a character with the deterministic test generator, and verify reads and exports without an animation fail and sections of two level sequences are refused.
// 3. Generate and verify the report, the worker model state, cached and duplicate calls, bone transforms, motion summaries, the pose difference, the variation switch, unsaved exports under /Temp and the refusals of an open range.
// 4. Verify a worker error fails the section, a blocking warning blocks it, a forced call regenerates, a canceled job reports canceled, and ClearAnimation clears the section.
// 5. Verify a call right after a cancel or after an edit of a running job generates, a call that joins a timed out job reports how it ended, and a canceled client call cancels its job.
// 6. The fixture removes the exports, stops the worker, closes the sequence, resets the undo history and restores Live Updates.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingGenerationTest, "Animation.AnimGenOffline.Core.Scripting.Generation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingGenerationTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
	{
		return false;
	}

	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("ClearAnimation: the section is null"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	Subsystem->ClearAnimation(nullptr);
	const UAsyncFunctionResultString* EmptyResult = Subsystem->GenerateAnimationsAsync({}, false, 0.0f);
	TestTrue(TEXT("An empty section list fails at once"), EmptyResult && EmptyResult->bIsComplete && EmptyResult->Error.Contains(TEXT("no sections were given")));
	const UAsyncFunctionResultString* NullResult = Subsystem->GenerateAllAnimationsAsync(nullptr, false, 0.0f);
	TestTrue(TEXT("A null sequence fails at once"), NullResult && NullResult->bIsComplete && NullResult->Error.Contains(TEXT("the level sequence is null")));
	const TSharedPtr<FJsonObject> QueueStatus = ParseJson(Subsystem->GetGenerationStatus(nullptr));
	TestTrue(TEXT("The queue status has a state and a stage"), QueueStatus.IsValid() && QueueStatus->HasField(TEXT("state")) && QueueStatus->HasField(TEXT("is_busy"))
		&& GetJsonString(QueueStatus, TEXT("stage")) == TEXT("idle"));

	// The stage of a running job comes from the status code of the worker, which only the generator editor can read.
	const TStrongObjectPtr<UAnimGenOfflineScriptingTestEditor> StageEditor(NewObject<UAnimGenOfflineScriptingTestEditor>(GetTransientPackage()));
	const TStrongObjectPtr<UAnimGenOfflineRegressionEditor> PlainEditor(NewObject<UAnimGenOfflineRegressionEditor>(GetTransientPackage()));
	TestEqual(TEXT("A generator maps its download code"), FString(LexToString(FAnimGenOfflineGenerationManager::ResolveWorkerStage(
		StageEditor.Get(), UAnimGenOfflineScriptingTestEditor::DownloadingStatusCode))), FString(TEXT("downloading")));
	TestEqual(TEXT("A generator maps its model load code"), FString(LexToString(FAnimGenOfflineGenerationManager::ResolveWorkerStage(
		StageEditor.Get(), UAnimGenOfflineScriptingTestEditor::LoadingModelStatusCode))), FString(TEXT("loading_model")));
	TestEqual(TEXT("A generator maps its text encode code"), FString(LexToString(FAnimGenOfflineGenerationManager::ResolveWorkerStage(
		StageEditor.Get(), UAnimGenOfflineScriptingTestEditor::EncodingTextStatusCode))), FString(TEXT("encoding_text")));
	TestEqual(TEXT("Code zero is generating"), FString(LexToString(FAnimGenOfflineGenerationManager::ResolveWorkerStage(StageEditor.Get(), 0))),
		FString(TEXT("generating")));
	TestEqual(TEXT("A code the generator does not map is preparing"), FString(LexToString(FAnimGenOfflineGenerationManager::ResolveWorkerStage(
		PlainEditor.Get(), 7))), FString(TEXT("preparing")));
	TestEqual(TEXT("A worker that still starts is starting_worker"), FString(LexToString(FAnimGenOfflineGenerationManager::ResolveWorkerStage(
		StageEditor.Get(), FAnimGenOfflineWorkerProcess::InitializingStatusCode))), FString(TEXT("starting_worker")));

	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* NewSection = State->Section.Get();
	if (!NewSection)
	{
		return false;
	}
	// Every read and export of a section without an animation raises the same error, which names the call to make first.
	const FString NoAnimationError = UE::AnimGenOffline::Scripting::MakeNoGeneratedAnimationError();
	TestTrue(TEXT("The error for a missing animation names the call that makes one"), NoAnimationError.Contains(TEXT("GenerateAnimationsAsync")));
	AddExpectedMessagePlain(NoAnimationError, ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 5);
	TestTrue(TEXT("Bone transforms need an animation"), Subsystem->GetGeneratedBoneTransforms(NewSection, {}, {}, true).IsEmpty());
	TestTrue(TEXT("A motion summary needs an animation"), Subsystem->GetGeneratedMotionSummary(NewSection).IsEmpty());
	TestTrue(TEXT("A pose difference needs an animation"), Subsystem->GetGeneratedPoseDifference(NewSection, 0, 1, {}).IsEmpty());
	TestTrue(TEXT("An export needs an animation"),
		Subsystem->ExportAnimation(NewSection, State->ExportFolder / TEXT("TooEarly"), false).IsEmpty());
	Subsystem->SetActiveVariation(NewSection, 0);
	TestEqual(TEXT("A section without an animation has no variation to switch to"), NewSection->GetNumGeneratedVariations(), 0);

	// One call generates the sections of one level sequence, since it opens that sequence in Sequencer.
	const FFixture OtherSequence;
	if (TestTrue(TEXT("A second level sequence with a section is built"), OtherSequence.IsValid()))
	{
		const UAsyncFunctionResultString* MixedResult = Subsystem->GenerateAnimationsAsync({NewSection, OtherSequence.Section.Get()}, false, 0.0f);
		TestTrue(TEXT("Sections of two level sequences are refused"), MixedResult && MixedResult->bIsComplete
			&& MixedResult->Error.Contains(TEXT("different level sequences")));
		TestEqual(TEXT("The refused call started no job"), GetJsonString(ParseJson(Subsystem->GetGenerationStatus(NewSection)), TEXT("state")), FString(TEXT("idle")));
	}

	// The worker error mode logs its failure, and exporting to a /Temp package can warn about its import data.
	AddExpectedMessagePlain(TEXT("Async generation failed in the worker process"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("Deterministic test worker error"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("EnsureDependenciesAreLoaded"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

	State->Generate(false);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			if (!Subsystem)
			{
				AddError(TEXT("The scripting subsystem was removed while the test ran."));
				return true;
			}
			UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
			UAnimGenOfflineRegressionGenerator* Generator = State->GetGenerator();
			if (!Section || !Generator)
			{
				AddError(TEXT("The test section was deleted while the test ran."));
				return true;
			}
			if (FPlatformTime::Seconds() - State->PhaseStartTimeSeconds > 90.0)
			{
				AddError(FString::Printf(TEXT("Phase %d of the generation test timed out."), State->Phase));
				Subsystem->CancelGeneration(nullptr);
				return true;
			}

			// These phases first wait for the worker to pick the job up, so that what follows meets a running job.
			if (State->Phase == 3 || State->Phase == 5 || State->Phase == 7 || State->Phase == 9 || State->Phase == 11)
			{
				// Phase 9 also waits for the call that runs into its wait limit.
				const UAsyncFunctionResultString* WaitingResult = State->Result.Get();
				if (State->Phase == 9 && (!WaitingResult || !WaitingResult->bIsComplete))
				{
					return false;
				}
				const TSharedPtr<FJsonObject> RunningStatus = ParseJson(Subsystem->GetGenerationStatus(Section));
				if (!RunningStatus.IsValid() || RunningStatus->GetStringField(TEXT("state")) != TEXT("running"))
				{
					return false;
				}
				TestTrue(TEXT("A running job has a serial"), RunningStatus->GetNumberField(TEXT("job_serial")) > 0.0);
				const FString Stage = GetJsonString(RunningStatus, TEXT("stage"));
				TestTrue(TEXT("A running job is starting its worker or generating"), Stage == TEXT("generating") || Stage == TEXT("starting_worker"));
				TestTrue(TEXT("A running job that nothing outdated is current"), GetJsonBool(RunningStatus, TEXT("job_is_current")));
				if (State->Phase == 3)
				{
					// The cancel is only a request, so the job still runs, but the status says it will end without a result.
					Subsystem->CancelGeneration(Section);
					TestFalse(TEXT("A job that was asked to cancel is no longer current"),
						GetJsonBool(ParseJson(Subsystem->GetGenerationStatus(Section)), TEXT("job_is_current"), true));
					State->Phase = 4;
				}
				else if (State->Phase == 5)
				{
					// A cancel is only a request. Asking for the animation again right away must give a new generation,
					// not the cancel of the job that is still on its way out.
					Subsystem->CancelGeneration(Section);
					Generator->WorkerMode = TEXT("success");
					State->Generate(false);
					State->Phase = 6;
				}
				else if (State->Phase == 7)
				{
					// An edit while a job runs outdates that job. The next call must restart it, not wait for it.
					Subsystem->AddTargetPoseKeys(Section, {static_cast<int32>(GetJsonNumber(ParseJson(Subsystem->DescribeSection(Section)), TEXT("start_frame")))});
					Generator->WorkerMode = TEXT("success");
					State->Generate(false);
					State->Phase = 8;
				}
				else if (State->Phase == 9)
				{
					// The wait limit ended the first call while its job runs on. A second call joins that job and does not restart it.
					const TSharedPtr<FJsonObject> TimedOutReport = WaitingResult ? ParseJson(WaitingResult->Value) : nullptr;
					const FString TimedOutStatus = GetJsonString(GetJsonArrayObject(TimedOutReport, TEXT("sections"), 0), TEXT("status"));
					TestFalse(TEXT("A call that ran out of time is not completed"), GetJsonBool(TimedOutReport, TEXT("completed"), true));
					TestEqual(TEXT("A call that ran out of time counts its section as pending"), static_cast<int32>(GetJsonNumber(TimedOutReport, TEXT("num_pending"))), 1);
					TestTrue(TEXT("A call that ran out of time reports where the job is"), TimedOutStatus == TEXT("queued") || TimedOutStatus == TEXT("running"));
					State->Generate(false);
					TestEqual(TEXT("A second call joins the running job"), GetJsonNumber(ParseJson(Subsystem->GetGenerationStatus(Section)), TEXT("job_serial")),
						RunningStatus->GetNumberField(TEXT("job_serial")));
					Subsystem->CancelGeneration(Section);
					State->Phase = 10;
				}
				else
				{
					// The client cancels its call while the job runs.
					if (State->CancelSource.IsValid())
					{
						State->CancelSource->Cancel();
					}
					State->Phase = 12;
				}
				return false;
			}

			const TSharedPtr<FJsonObject> SectionReport = State->FindFinishedSectionReport();
			if (!SectionReport.IsValid())
			{
				return false;
			}
			const FString Status = SectionReport->HasField(TEXT("status")) ? SectionReport->GetStringField(TEXT("status")) : FString();
			const FString Error = SectionReport->HasField(TEXT("error")) ? SectionReport->GetStringField(TEXT("error")) : FString();
			const int32 NumFrames = Generator->NumTestFrames;
			if (State->Phase == 0)
			{
				TestEqual(TEXT("The first generation generates"), Status, FString(TEXT("generated")));
				if (Status != TEXT("generated"))
				{
					AddError(FString::Printf(TEXT("The first generation reported: %s"), *Error));
					return true;
				}
				TestEqual(TEXT("The report counts the variations"), static_cast<int32>(SectionReport->GetNumberField(TEXT("num_variations"))), 2);
				TestEqual(TEXT("The report counts the frames"), static_cast<int32>(SectionReport->GetNumberField(TEXT("num_frames"))), NumFrames);
				TestFalse(TEXT("A generated section is up to date"), SectionReport->GetBoolField(TEXT("needs_regenerate")));

				// The test worker reports its model as loaded with a fixed flags value once it served a request.
				FString TestWorkerScriptPath;
				TArray<FString> TestWorkerPythonPaths;
				if (const UAnimGenOfflinePoseGeneratorEditor* GeneratorEditor = FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Generator))
				{
					GeneratorEditor->GetInferenceWorkerConfig(TestWorkerScriptPath, TestWorkerPythonPaths);
				}
				FAnimGenOfflineWorkerStatus TestWorkerStatus;
				if (TestTrue(TEXT("The test worker is found by its script"), Subsystem->FindWorkerStatusByScript(TestWorkerScriptPath, TestWorkerStatus)))
				{
					TestTrue(TEXT("The worker reports its model as loaded"), TestWorkerStatus.ModelState == EAnimGenOfflineWorkerModelState::Loaded);
					TestEqual(TEXT("The worker reports its detail flags"), TestWorkerStatus.ModelDetailFlags, 5);
				}
				TestEqual(TEXT("A finished section reports the idle stage"), GetJsonString(SectionReport, TEXT("stage")), FString(TEXT("idle")));

				const int32 NumFinalizedAfterFirst = Generator->NumFinalized;
				State->Generate(false);
				const TSharedPtr<FJsonObject> CachedReport = State->FindFinishedSectionReport();
				TestTrue(TEXT("An unchanged section is skipped at once"),
					CachedReport.IsValid() && CachedReport->HasField(TEXT("status")) && CachedReport->GetStringField(TEXT("status")) == TEXT("up_to_date"));
				TestEqual(TEXT("A skipped section does not run the generator"), Generator->NumFinalized, NumFinalizedAfterFirst);
				const UAsyncFunctionResultString* TwiceResult = Subsystem->GenerateAnimationsAsync({Section, Section}, false, 60.0f);
				TestEqual(TEXT("A section that is passed twice is reported once"),
					GetNumJsonEntries(TwiceResult && TwiceResult->bIsComplete ? ParseJson(TwiceResult->Value) : nullptr, TEXT("sections")), 1);

				const TSharedPtr<FJsonObject> SectionStatus = ParseJson(Subsystem->GetGenerationStatus(Section));
				if (TestTrue(TEXT("GetGenerationStatus returns a JSON object"), SectionStatus.IsValid()))
				{
					TestEqual(TEXT("A finished section is idle"), SectionStatus->GetStringField(TEXT("state")), FString(TEXT("idle")));
					TestEqual(TEXT("A finished section is in the idle stage"), GetJsonString(SectionStatus, TEXT("stage")), FString(TEXT("idle")));
					TestTrue(TEXT("A finished section has an animation"), SectionStatus->GetBoolField(TEXT("has_animation")));
					TestEqual(TEXT("The status remembers the last result"), GetJsonString(GetJsonObject(SectionStatus, TEXT("last_result")), TEXT("status")),
						FString(TEXT("generated")));
				}

				// The test worker puts the root of generated frame N at X = N + 1 cm, facing along X, at 30 frames per second.
				const TSharedPtr<FJsonObject> Transforms = ParseJson(Subsystem->GetGeneratedBoneTransforms(Section, {}, {}, true));
				int32 StartFrame = 0;
				if (TestTrue(TEXT("GetGeneratedBoneTransforms returns a JSON object"), Transforms.IsValid()))
				{
					StartFrame = static_cast<int32>(Transforms->GetNumberField(TEXT("start_frame")));

					// The animation covers the display frames up to the last one. end_frame is that last frame in a read.
					const double LastReadFrame = static_cast<double>(StartFrame + NumFrames - 1);
					TestTrue(TEXT("A read names its last frame and the frame after it"), FMath::IsNearlyEqual(GetJsonNumber(Transforms, TEXT("last_frame")), LastReadFrame, 0.001)
						&& FMath::IsNearlyEqual(GetJsonNumber(Transforms, TEXT("end_frame")), LastReadFrame, 0.001)
						&& FMath::IsNearlyEqual(GetJsonNumber(Transforms, TEXT("end_frame_exclusive")), LastReadFrame + 1.0, 0.001));
					const TArray<TSharedPtr<FJsonValue>>* BoneValues = nullptr;
					TestEqual(TEXT("Empty frames read every generated frame"), GetNumJsonEntries(Transforms, TEXT("frames")), NumFrames);
					TestTrue(TEXT("Empty bone names read the pelvis"), Transforms->TryGetArrayField(TEXT("bone_names"), BoneValues) && BoneValues
						&& BoneValues->Num() == 1 && (*BoneValues)[0]->AsString() == TEXT("pelvis"));
					const TSharedRef<FJsonObject> FirstFrame = GetJsonArrayObject(Transforms, TEXT("frames"), 0);
					const TSharedRef<FJsonObject> LastFrame = GetJsonArrayObject(Transforms, TEXT("frames"), NumFrames - 1);
					const TSharedRef<FJsonObject> MiddleFrame = GetJsonArrayObject(Transforms, TEXT("frames"), 10);
					TestTrue(TEXT("The first frame has the root where the worker put it"),
						GetJsonVector(GetJsonObject(FirstFrame, TEXT("root")), TEXT("location")).Equals(FVector(1.0, 0.0, 0.0), 0.01));
					TestTrue(TEXT("The last frame has the root where the worker put it"),
						GetJsonVector(GetJsonObject(LastFrame, TEXT("root")), TEXT("location")).Equals(FVector(static_cast<double>(NumFrames), 0.0, 0.0), 0.01));
					TestTrue(TEXT("A frame reports its display frame"), FMath::IsNearlyEqual(GetJsonNumber(MiddleFrame, TEXT("frame")), static_cast<double>(StartFrame + 10), 0.001));
					TestTrue(TEXT("A frame reports its time"), FMath::IsNearlyEqual(GetJsonNumber(MiddleFrame, TEXT("time")), 10.0 / 30.0, 0.001));
					TestTrue(TEXT("One cm per frame is 30 cm per second"), FMath::IsNearlyEqual(GetJsonNumber(MiddleFrame, TEXT("speed")), 30.0, 0.01)
						&& FMath::IsNearlyEqual(GetJsonNumber(FirstFrame, TEXT("speed")), 30.0, 0.01) && FMath::IsNearlyEqual(GetJsonNumber(LastFrame, TEXT("speed")), 30.0, 0.01));
					TestTrue(TEXT("The character faces along X"), FMath::IsNearlyEqual(GetJsonNumber(MiddleFrame, TEXT("facing_yaw")), 0.0, 0.01));
				}
				const TSharedPtr<FJsonObject> WorldHand = ParseJson(Subsystem->GetGeneratedBoneTransforms(Section, {StartFrame + 10}, {FName("hand_r"), FName("root")}, true));
				const TSharedPtr<FJsonObject> RootSpaceHand = ParseJson(Subsystem->GetGeneratedBoneTransforms(Section, {StartFrame + 10}, {FName("hand_r"), FName("root")}, false));
				TestTrue(TEXT("One frame and two bones read one row"), GetNumJsonEntries(WorldHand, TEXT("frames")) == 1 && GetNumJsonEntries(RootSpaceHand, TEXT("frames")) == 1);
				const TSharedRef<FJsonObject> WorldBones = GetJsonObject(GetJsonArrayObject(WorldHand, TEXT("frames"), 0), TEXT("bones"));
				const TSharedRef<FJsonObject> RootSpaceBones = GetJsonObject(GetJsonArrayObject(RootSpaceHand, TEXT("frames"), 0), TEXT("bones"));
				const FVector WorldHandLocation = GetJsonVector(GetJsonObject(WorldBones, TEXT("hand_r")), TEXT("location"));
				const FVector RootSpaceHandLocation = GetJsonVector(GetJsonObject(RootSpaceBones, TEXT("hand_r")), TEXT("location"));
				TestTrue(TEXT("World space is root space moved by the root"), WorldHandLocation.Equals(RootSpaceHandLocation + FVector(11.0, 0.0, 0.0), 0.01));
				TestTrue(TEXT("The hand is not at the root"), RootSpaceHandLocation.Size() > 10.0);
				TestTrue(TEXT("The root is at the origin of root space"), GetJsonVector(GetJsonObject(RootSpaceBones, TEXT("root")), TEXT("location")).IsNearlyZero(0.01)
					&& GetJsonVector(GetJsonObject(WorldBones, TEXT("root")), TEXT("location")).Equals(FVector(11.0, 0.0, 0.0), 0.01));
				AddExpectedMessagePlain(TEXT("has no bone named no_such_bone"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
				TestTrue(TEXT("An unknown bone reads nothing"),
					Subsystem->GetGeneratedBoneTransforms(Section, {}, {FName("no_such_bone")}, true).IsEmpty());
				AddExpectedMessagePlain(TEXT("lies outside the generated animation"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 3);
				TestTrue(TEXT("A frame outside the animation reads nothing"),
					Subsystem->GetGeneratedBoneTransforms(Section, {StartFrame + 1000}, {}, true).IsEmpty());

				// A display rate of twice the generator rate puts every second display frame between two generated frames.
				UMovieScene* MovieScene = State->Sequence.IsValid() ? State->Sequence->GetMovieScene() : nullptr;
				if (TestNotNull(TEXT("The test sequence has a movie scene"), MovieScene) && MovieScene)
				{
					const FFrameRate PreviousDisplayRate = MovieScene->GetDisplayRate();
					MovieScene->SetDisplayRate(FFrameRate(60, 1));
					const TSharedPtr<FJsonObject> FastRate = ParseJson(Subsystem->GetGeneratedBoneTransforms(Section, {}, {}, true));
					const int32 FastStartFrame = static_cast<int32>(GetJsonNumber(FastRate, TEXT("start_frame")));
					const TSharedPtr<FJsonObject> Between = ParseJson(Subsystem->GetGeneratedBoneTransforms(Section, {FastStartFrame + 1}, {}, true));
					TestTrue(TEXT("A frame between two generated frames is interpolated"),
						GetJsonVector(GetJsonObject(GetJsonArrayObject(Between, TEXT("frames"), 0), TEXT("root")), TEXT("location")).Equals(FVector(1.5, 0.0, 0.0), 0.01));
					MovieScene->SetDisplayRate(PreviousDisplayRate);
				}

				const TSharedPtr<FJsonObject> Summary = ParseJson(Subsystem->GetGeneratedMotionSummary(Section));
				if (TestTrue(TEXT("The motion summary covers every frame"), Summary.IsValid()
					&& static_cast<int32>(Summary->GetNumberField(TEXT("num_frames"))) == NumFrames && GetJsonBool(Summary, TEXT("is_whole_animation"))))
				{
					const double Travel = static_cast<double>(NumFrames - 1);
					TestTrue(TEXT("The summary measures the travel"), FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("travel_distance")), Travel, 0.01)
						&& FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("net_distance")), Travel, 0.01));
					TestTrue(TEXT("The summary measures the speeds"), FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("average_speed")), 30.0, 0.01)
						&& FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("peak_speed")), 30.0, 0.01) && FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("lowest_speed")), 30.0, 0.01));
					TestTrue(TEXT("The motion is forward, not sideways"), FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("forward_distance")), Travel, 0.01)
						&& FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("right_distance")), 0.0, 0.01));
					TestTrue(TEXT("A straight walk does not turn"), FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("net_heading_change")), 0.0, 0.01)
						&& FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("travel_yaw")), 0.0, 0.01));
					TestTrue(TEXT("The summary starts and ends where the motion does"), GetJsonVector(Summary, TEXT("start_location")).Equals(FVector(1.0, 0.0, 0.0), 0.01)
						&& GetJsonVector(Summary, TEXT("end_location")).Equals(FVector(static_cast<double>(NumFrames), 0.0, 0.0), 0.01));
					TestTrue(TEXT("The summary names its frame range"), FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("start_frame")), static_cast<double>(StartFrame), 0.001)
						&& FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("last_frame")), static_cast<double>(StartFrame + NumFrames - 1), 0.001)
						&& FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("end_frame")), static_cast<double>(StartFrame + NumFrames - 1), 0.001)
						&& FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("end_frame_exclusive")), static_cast<double>(StartFrame + NumFrames), 0.001));

					// The report of the generation carries the same summary, so a script needs no second call for it.
					const TSharedRef<FJsonObject> ReportSummary = GetJsonObject(SectionReport, TEXT("motion_summary"));
					TestTrue(TEXT("The report of a generated section carries its motion summary"),
						static_cast<int32>(GetJsonNumber(ReportSummary, TEXT("num_frames"))) == static_cast<int32>(GetJsonNumber(Summary, TEXT("num_frames")))
						&& FMath::IsNearlyEqual(GetJsonNumber(ReportSummary, TEXT("travel_distance")), GetJsonNumber(Summary, TEXT("travel_distance")), 0.0001)
						&& FMath::IsNearlyEqual(GetJsonNumber(ReportSummary, TEXT("travel_distance")), Travel, 0.01)
						&& GetJsonBool(ReportSummary, TEXT("is_whole_animation")));
					TestTrue(TEXT("The report of a section that was up to date carries its motion summary too"),
						FMath::IsNearlyEqual(GetJsonNumber(GetJsonObject(CachedReport, TEXT("motion_summary")), TEXT("travel_distance")), Travel, 0.01));
				}
				const TSharedPtr<FJsonObject> Window = ParseJson(Subsystem->GetGeneratedMotionSummary(Section, StartFrame + 10, StartFrame + 20));
				TestTrue(TEXT("A window measures only its frames"), Window.IsValid() && !GetJsonBool(Window, TEXT("is_whole_animation"), true)
					&& static_cast<int32>(GetJsonNumber(Window, TEXT("num_frames"))) == 11 && FMath::IsNearlyEqual(GetJsonNumber(Window, TEXT("net_distance")), 10.0, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(Window, TEXT("average_speed")), 30.0, 0.01)
					&& GetJsonVector(Window, TEXT("start_location")).Equals(FVector(11.0, 0.0, 0.0), 0.01));
				TestTrue(TEXT("A window names its own frame range"), FMath::IsNearlyEqual(GetJsonNumber(Window, TEXT("start_frame")), static_cast<double>(StartFrame + 10), 0.001)
					&& FMath::IsNearlyEqual(GetJsonNumber(Window, TEXT("last_frame")), static_cast<double>(StartFrame + 20), 0.001)
					&& FMath::IsNearlyEqual(GetJsonNumber(Window, TEXT("end_frame_exclusive")), static_cast<double>(StartFrame + 21), 0.001));
				AddExpectedMessagePlain(TEXT("holds no motion"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
				TestTrue(TEXT("A window that runs backward reads nothing"), Subsystem->GetGeneratedMotionSummary(Section, StartFrame + 20, StartFrame + 10).IsEmpty());

				// Every bone of the test animation holds its reference pose, so two frames differ by the travel of the root only.
				const TSharedPtr<FJsonObject> Difference = ParseJson(Subsystem->GetGeneratedPoseDifference(Section, StartFrame + 5, StartFrame + 15, {}));
				if (TestTrue(TEXT("GetGeneratedPoseDifference returns a JSON object"), Difference.IsValid()))
				{
					TestTrue(TEXT("Every animated bone is compared"), GetJsonNumber(Difference, TEXT("num_bones")) > 20.0);
					TestTrue(TEXT("Equal poses have no rotation difference"), FMath::IsNearlyEqual(GetJsonNumber(Difference, TEXT("max_rotation_difference")), 0.0, 0.01));
					TestTrue(TEXT("Equal poses have no position difference without the root travel"),
						FMath::IsNearlyEqual(GetJsonNumber(Difference, TEXT("max_position_difference")), 0.0, 0.01));
					TestTrue(TEXT("With the root travel the bones are apart by that travel"),
						FMath::IsNearlyEqual(GetJsonNumber(Difference, TEXT("max_world_position_difference")), 10.0, 0.01));
					TestTrue(TEXT("The root travel is reported"), FMath::IsNearlyEqual(GetJsonNumber(Difference, TEXT("root_distance")), 10.0, 0.01)
						&& GetJsonVector(Difference, TEXT("root_translation")).Equals(FVector(10.0, 0.0, 0.0), 0.01));
					TestTrue(TEXT("The pelvis keeps its height"), FMath::IsNearlyEqual(GetJsonNumber(Difference, TEXT("pelvis_height_difference")), 0.0, 0.01)
						&& FMath::IsNearlyEqual(GetJsonNumber(Difference, TEXT("pelvis_world_height_difference")), 0.0, 0.01)
						&& GetJsonNumber(Difference, TEXT("pelvis_height_a")) > 50.0);
				}
				TestTrue(TEXT("An unknown bone compares nothing"), Subsystem->GetGeneratedPoseDifference(Section, StartFrame, StartFrame + 1, {FName("no_such_bone")}).IsEmpty());
				TestTrue(TEXT("A frame outside the animation compares nothing"), Subsystem->GetGeneratedPoseDifference(Section, StartFrame, StartFrame + 1000, {}).IsEmpty());
				TestTrue(TEXT("A window outside the animation reads nothing"), Subsystem->GetGeneratedMotionSummary(Section, StartFrame, StartFrame + 1000).IsEmpty());

				Subsystem->SetActiveVariation(Section, 1);
				TestEqual(TEXT("The second variation becomes active"), Section->GetActiveVariationIndex(), 1);
				TestEqual(TEXT("The second variation is baked"), Section->GetBakedVariationIndex(), 1);
				AddExpectedMessagePlain(TEXT("variation 5 does not exist"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
				Subsystem->SetActiveVariation(Section, 5);
				TestEqual(TEXT("A missing variation changes nothing"), Section->GetActiveVariationIndex(), 1);
				TestFalse(TEXT("Switching the variation keeps the section up to date"), Section->GetNeedsRegenerate());

				// Exports stay in memory unless a save is asked for, and say whether they took the place of an asset.
				const TSharedPtr<FJsonObject> ExportJson = ParseJson(Subsystem->ExportAnimation(Section, State->ExportFolder / TEXT("Exported")));
				UAnimSequence* Exported = FindExportedSequence(ExportJson);
				State->ExportedSequences.Add(Exported);
				if (TestNotNull(TEXT("ExportAnimation reports the Anim Sequence it made"), Exported) && Exported)
				{
					const IAnimationDataModel* ExportedModel = Exported->GetDataModel();
					TestTrue(TEXT("The export holds every generated frame"), ExportedModel && ExportedModel->GetNumberOfFrames() == NumFrames
						&& static_cast<int32>(GetJsonNumber(ExportJson, TEXT("num_frames"))) == NumFrames);
					const UPackage* ExportedPackage = Exported->GetPackage();
					TestTrue(TEXT("The export is not saved"), ExportedPackage && ExportedPackage->IsDirty() && !GetJsonBool(ExportJson, TEXT("saved"), true));
					TestFalse(TEXT("A first export replaces nothing"), GetJsonBool(ExportJson, TEXT("replaced_existing"), true));
					TestEqual(TEXT("The export path becomes the output asset of the section"), Section->GetOutputAssetPath(), Exported->GetPathName());
					TestTrue(TEXT("An export starts at the origin by default"), GetExportedRootLocation(Exported, 0).IsNearlyZero(0.01)
						&& GetExportedRootLocation(Exported, 10).Equals(FVector(10.0, 0.0, 0.0), 0.01));
				}
				TestFalse(TEXT("An export keeps the section up to date"), Section->GetNeedsRegenerate());
				const TSharedPtr<FJsonObject> SecondExportJson = ParseJson(Subsystem->ExportAnimation(Section));
				TestTrue(TEXT("An export over an existing asset says that it replaced it"), GetJsonBool(SecondExportJson, TEXT("replaced_existing"))
					&& GetJsonString(SecondExportJson, TEXT("asset")) == GetJsonString(ExportJson, TEXT("asset")));
				AddExpectedMessagePlain(TEXT("is not in a content folder that can be saved"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
				TestTrue(TEXT("A save to a path that cannot be saved is refused before anything is exported"),
					Subsystem->ExportAnimation(Section, State->ExportFolder / TEXT("NotSavable"), true).IsEmpty()
					&& FindObject<UAnimSequence>(nullptr, *(State->ExportFolder / TEXT("NotSavable.NotSavable"))) == nullptr);
				TestEqual(TEXT("A refused export keeps the output asset"), Section->GetOutputAssetPath(), GetJsonString(ExportJson, TEXT("asset")));

				// Without the move to the origin the two variations differ: the second one continues where the first one ended.
				Subsystem->SetExportSettings(Section, TEXT("{\"start_at_origin\": false}"));
				const TSharedPtr<FJsonObject> VariationsJson = ParseJson(Subsystem->ExportAllVariations(Section, State->ExportFolder / TEXT("Variation")));
				UAnimSequence* FirstVariation = FindExportedSequence(GetJsonArrayObject(VariationsJson, TEXT("assets"), 0));
				UAnimSequence* SecondVariation = FindExportedSequence(GetJsonArrayObject(VariationsJson, TEXT("assets"), 1));
				State->ExportedSequences.Add(FirstVariation);
				State->ExportedSequences.Add(SecondVariation);
				TestEqual(TEXT("Every variation exports"), GetNumJsonEntries(VariationsJson, TEXT("assets")), 2);
				TestTrue(TEXT("Each exported asset names the variation it holds"),
					GetJsonNumber(GetJsonArrayObject(VariationsJson, TEXT("assets"), 0), TEXT("variation_index")) == 0.0
					&& GetJsonNumber(GetJsonArrayObject(VariationsJson, TEXT("assets"), 1), TEXT("variation_index")) == 1.0);
				TestTrue(TEXT("Each variation exports its own frames"), GetExportedRootLocation(FirstVariation, 0).Equals(FVector(1.0, 0.0, 0.0), 0.01)
					&& GetExportedRootLocation(SecondVariation, 0).Equals(FVector(static_cast<double>(NumFrames + 1), 0.0, 0.0), 0.01));
				TestEqual(TEXT("Exporting the variations keeps the active one"), Section->GetActiveVariationIndex(), 1);
				TestEqual(TEXT("Exporting the variations keeps the output asset"), Section->GetOutputAssetPath(), GetJsonString(ExportJson, TEXT("asset")));

				// A prefix that fits can still make a path that is too long once the variation number is added.
				AddExpectedMessagePlain(TEXT("is not a valid asset path. It is too long"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
				const FString LongPrefix = State->ExportFolder / FString::ChrN(NAME_SIZE - 3 - State->ExportFolder.Len(), TEXT('A'));
				TestTrue(TEXT("A prefix that is too long with its variation number exports nothing"), LongPrefix.Len() == NAME_SIZE - 2
					&& Subsystem->ExportAllVariations(Section, LongPrefix).IsEmpty());

				// A range ends on the pose of its end frame: 10 frames with 11 keys, the last key 10 frames of travel after the first.
				// The export keeps its place in the world here, so a range that started on another frame would show.
				const TSharedPtr<FJsonObject> RangeJson = ParseJson(Subsystem->ExportAnimationRange(Section, StartFrame + 5, StartFrame + 15,
					State->ExportFolder / TEXT("Range")));
				UAnimSequence* ExportedRange = FindExportedSequence(RangeJson);
				State->ExportedSequences.Add(ExportedRange);
				if (TestNotNull(TEXT("ExportAnimationRange reports the Anim Sequence it made"), ExportedRange) && ExportedRange)
				{
					const IAnimationDataModel* RangeModel = ExportedRange->GetDataModel();
					TestTrue(TEXT("The range export holds its frames and the key that closes the last one"), RangeModel && RangeModel->GetNumberOfFrames() == 10
						&& RangeModel->GetNumberOfKeys() == 11 && GetJsonBool(RangeJson, TEXT("has_closing_key")));
					// The active variation is the second one, whose frame N has its root at X = NumFrames + N + 1.
					TestTrue(TEXT("The range starts on the pose of its start frame"),
						GetExportedRootLocation(ExportedRange, 0).Equals(FVector(static_cast<double>(NumFrames + 6), 0.0, 0.0), 0.01));
					TestTrue(TEXT("The range ends on the pose of its end frame, not on a held frame"),
						GetExportedRootLocation(ExportedRange, 10).Equals(FVector(static_cast<double>(NumFrames + 16), 0.0, 0.0), 0.01));
					TestTrue(TEXT("A range that was not rounded reports the frames that were asked for"), !GetJsonBool(RangeJson, TEXT("rounded"), true)
						&& FMath::IsNearlyEqual(GetJsonNumber(RangeJson, TEXT("start_frame")), static_cast<double>(StartFrame + 5), 0.001)
						&& FMath::IsNearlyEqual(GetJsonNumber(RangeJson, TEXT("end_frame")), static_cast<double>(StartFrame + 15), 0.001)
						&& FMath::IsNearlyEqual(GetJsonNumber(RangeJson, TEXT("last_frame")), static_cast<double>(StartFrame + 15), 0.001)
						&& FMath::IsNearlyEqual(GetJsonNumber(RangeJson, TEXT("end_frame_exclusive")), static_cast<double>(StartFrame + 16), 0.001)
						&& static_cast<int32>(GetJsonNumber(RangeJson, TEXT("requested_start_frame"))) == StartFrame + 5
						&& static_cast<int32>(GetJsonNumber(RangeJson, TEXT("requested_end_frame"))) == StartFrame + 15);
					TestFalse(TEXT("The seam of a range with a closing pose ends on a new pose"),
						GetJsonBool(ParseJson(Subsystem->GetAnimationLoopSeam(ExportedRange)), TEXT("last_key_repeats_previous"), true));
				}
				const TSharedPtr<FJsonObject> TailJson = ParseJson(Subsystem->ExportAnimationRange(Section, StartFrame + 1, StartFrame + NumFrames,
					State->ExportFolder / TEXT("Tail")));
				UAnimSequence* ExportedTail = FindExportedSequence(TailJson);
				State->ExportedSequences.Add(ExportedTail);
				TestTrue(TEXT("A range up to the end of the animation has no pose to close on"), ExportedTail && ExportedTail->GetDataModel()
					&& ExportedTail->GetDataModel()->GetNumberOfFrames() == NumFrames - 1 && !GetJsonBool(TailJson, TEXT("has_closing_key"), true));
				TestTrue(TEXT("A range without a closing pose ends before its end frame"),
					FMath::IsNearlyEqual(GetJsonNumber(TailJson, TEXT("last_frame")), static_cast<double>(StartFrame + NumFrames - 1), 0.001)
					&& FMath::IsNearlyEqual(GetJsonNumber(TailJson, TEXT("end_frame")), static_cast<double>(StartFrame + NumFrames), 0.001)
					&& FMath::IsNearlyEqual(GetJsonNumber(TailJson, TEXT("end_frame_exclusive")), static_cast<double>(StartFrame + NumFrames), 0.001));
				TestTrue(TEXT("The seam of a range without a closing pose reports the held last key"), ExportedTail
					&& GetJsonBool(ParseJson(Subsystem->GetAnimationLoopSeam(ExportedTail)), TEXT("last_key_repeats_previous")));

				// At 24 display frames per second a display frame is 1.25 generated frames, so display frame 1 lies between two
				// generated frames. The range starts on the nearest one and says which display frame that is.
				UMovieScene* RangeMovieScene = State->Sequence.IsValid() ? State->Sequence->GetMovieScene() : nullptr;
				if (TestNotNull(TEXT("The test sequence still has a movie scene"), RangeMovieScene) && RangeMovieScene)
				{
					const FFrameRate PreviousDisplayRate = RangeMovieScene->GetDisplayRate();
					RangeMovieScene->SetDisplayRate(FFrameRate(24, 1));
					const int32 SlowStartFrame = static_cast<int32>(GetJsonNumber(ParseJson(Subsystem->GetGeneratedBoneTransforms(Section, {}, {}, true)), TEXT("start_frame")));
					const TSharedPtr<FJsonObject> RoundedJson = ParseJson(Subsystem->ExportAnimationRange(Section, SlowStartFrame + 1, SlowStartFrame + 8,
						State->ExportFolder / TEXT("Rounded")));
					UAnimSequence* ExportedRounded = FindExportedSequence(RoundedJson);
					State->ExportedSequences.Add(ExportedRounded);
					TestTrue(TEXT("A rounded range exports whole generated frames"), ExportedRounded && ExportedRounded->GetDataModel()
						&& ExportedRounded->GetDataModel()->GetNumberOfFrames() == 9 && GetJsonBool(RoundedJson, TEXT("rounded")));
					TestTrue(TEXT("A rounded range reports the frames it really holds next to the ones that were asked for"),
						FMath::IsNearlyEqual(GetJsonNumber(RoundedJson, TEXT("start_frame")), static_cast<double>(SlowStartFrame) + 0.8, 0.001)
						&& FMath::IsNearlyEqual(GetJsonNumber(RoundedJson, TEXT("end_frame")), static_cast<double>(SlowStartFrame + 8), 0.001)
						&& static_cast<int32>(GetJsonNumber(RoundedJson, TEXT("requested_start_frame"))) == SlowStartFrame + 1
						&& static_cast<int32>(GetJsonNumber(RoundedJson, TEXT("requested_end_frame"))) == SlowStartFrame + 8);
					TestTrue(TEXT("A rounded range starts on the generated frame nearest to its start"),
						GetExportedRootLocation(ExportedRounded, 0).Equals(FVector(static_cast<double>(NumFrames + 2), 0.0, 0.0), 0.01));
					RangeMovieScene->SetDisplayRate(PreviousDisplayRate);
				}
				Subsystem->SetExportSettings(Section, TEXT("{\"start_at_origin\": true}"));
				TestEqual(TEXT("A range export keeps the full animation on the section"), Section->GetFrameData().GetNumFrames(), NumFrames);
				TestEqual(TEXT("A range export keeps the output asset"), Section->GetOutputAssetPath(), GetJsonString(ExportJson, TEXT("asset")));
				AddExpectedMessagePlain(TEXT("is not a valid asset path"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
				TestTrue(TEXT("A bad path exports nothing"), Subsystem->ExportAnimation(Section, TEXT("not a path")).IsEmpty());
				TestTrue(TEXT("A path with a double slash exports nothing"), Subsystem->ExportAnimation(Section, TEXT("/Temp//Broken/Path")).IsEmpty());
				AddExpectedMessagePlain(TEXT("holds no frames"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
				TestTrue(TEXT("An empty range exports nothing"),
					Subsystem->ExportAnimationRange(Section, StartFrame + 1, StartFrame + 1, State->ExportFolder / TEXT("Empty")).IsEmpty());

				const TSharedPtr<FJsonObject> BatchExport = ParseJson(Subsystem->ExportAllAnimations(State->Sequence->GetLevelSequence()));
				TestTrue(TEXT("The batch export exports the section"), BatchExport.IsValid()
					&& static_cast<int32>(BatchExport->GetNumberField(TEXT("num_exported"))) == 1);
				const TSharedRef<FJsonObject> BatchSection = GetJsonArrayObject(BatchExport, TEXT("sections"), 0);
				TestTrue(TEXT("The batch export says what it did to the asset"), GetJsonBool(BatchSection, TEXT("replaced_existing"))
					&& !GetJsonBool(BatchSection, TEXT("saved"), true));

				// A section without an end frame can neither bake a variation nor be evaluated after a clear, so both calls refuse it.
				const TRange<FFrameNumber> ClosedRange = Section->GetRange();
				Section->SetEndFrame(TRangeBound<FFrameNumber>::Open());
				AddExpectedMessagePlain(TEXT("the section has no closed range"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
				Subsystem->SetActiveVariation(Section, 0);
				TestEqual(TEXT("A section with an open range keeps its active variation"), Section->GetActiveVariationIndex(), 1);
				Subsystem->ClearAnimation(Section);
				TestTrue(TEXT("A section with an open range keeps its animation"), Section->GetFrameData().IsValid() && Section->GetNumGeneratedVariations() == 2);
				Section->SetRange(ClosedRange);

				Generator->WorkerMode = TEXT("error");
				State->Generate(true);
				State->Phase = 1;
				return false;
			}
			if (State->Phase == 1)
			{
				TestEqual(TEXT("A worker error fails the section"), Status, FString(TEXT("failed")));
				TestTrue(TEXT("The report quotes the worker error"), Error.Contains(TEXT("Deterministic test worker error")));
				TestTrue(TEXT("A failed generation keeps the previous animation"), Section->GetFrameData().IsValid());
				TestTrue(TEXT("A failed section reports no motion summary"), SectionReport->HasTypedField<EJson::Null>(TEXT("motion_summary")));

				Generator->WorkerMode = TEXT("success");
				Generator->bTestWarning = true;
				Generator->bBlockGeneration = true;
				State->Generate(true);
				const TSharedPtr<FJsonObject> BlockedReport = State->FindFinishedSectionReport();
				TestTrue(TEXT("A blocking warning blocks the section at once"), BlockedReport.IsValid() && BlockedReport->HasField(TEXT("status"))
					&& BlockedReport->GetStringField(TEXT("status")) == TEXT("blocked")
					&& BlockedReport->GetStringField(TEXT("error")).Contains(TEXT("Test generation warning")));
				TestTrue(TEXT("A blocked section reports no motion summary"), BlockedReport.IsValid() && BlockedReport->HasTypedField<EJson::Null>(TEXT("motion_summary")));

				// The status lists the warning of the generator with the code the generator gave it.
				const TSharedPtr<FJsonObject> BlockedStatus = ParseJson(Subsystem->GetGenerationStatus(Section));
				const TSharedRef<FJsonObject> BlockingWarning = GetJsonArrayObject(BlockedStatus, TEXT("warnings"), 0);
				TestEqual(TEXT("A warning of the generator carries its code"), GetJsonString(BlockingWarning, TEXT("code")), FString(TEXT("Test.Warning")));
				TestTrue(TEXT("A warning of the generator carries its message and whether it blocks"),
					GetJsonString(BlockingWarning, TEXT("message")).Contains(TEXT("Test generation warning")) && GetJsonBool(BlockingWarning, TEXT("blocks_generation"))
					&& !GetJsonBool(BlockedStatus, TEXT("can_generate"), true));
				TestTrue(TEXT("A section without a job has no current job"), BlockedStatus.IsValid() && BlockedStatus->HasTypedField<EJson::Null>(TEXT("job_is_current")));
				TestEqual(TEXT("A blocked call is remembered as the last result"), GetJsonString(GetJsonObject(
					ParseJson(Subsystem->GetGenerationStatus(Section)), TEXT("last_result")), TEXT("status")), FString(TEXT("blocked")));
				Generator->bTestWarning = false;
				Generator->bBlockGeneration = false;

				State->Generate(true);
				State->Phase = 2;
				return false;
			}
			if (State->Phase == 2)
			{
				TestEqual(TEXT("A forced generation regenerates an up to date section"), Status, FString(TEXT("generated")));
				Generator->WorkerMode = TEXT("cancel");
				State->Generate(true);
				State->Phase = 3;
				return false;
			}
			if (State->Phase == 4)
			{
				TestEqual(TEXT("A canceled job reports canceled"), Status, FString(TEXT("canceled")));
				TestEqual(TEXT("A canceled job is remembered as the last result"), GetJsonString(GetJsonObject(
					ParseJson(Subsystem->GetGenerationStatus(Section)), TEXT("last_result")), TEXT("status")), FString(TEXT("canceled")));
				Subsystem->ClearAnimation(Section);
				TestFalse(TEXT("ClearAnimation removes the animation"), Section->GetFrameData().IsValid());
				TestTrue(TEXT("A cleared section is outdated"), Section->GetNeedsRegenerate());
				TestEqual(TEXT("ClearAnimation removes the variations"), Section->GetNumGeneratedVariations(), 0);

				// The section is outdated now, so a call without force starts a job, which the cancel mode keeps running.
				Generator->WorkerMode = TEXT("cancel");
				State->Generate(false);
				State->Phase = 5;
				return false;
			}
			if (State->Phase == 6)
			{
				TestEqual(TEXT("Generating right after a cancel generates"), Status, FString(TEXT("generated")));
				TestTrue(TEXT("The generation after the cancel made the animation"), Section->GetFrameData().IsValid() && !Section->GetNeedsRegenerate());
				Generator->WorkerMode = TEXT("cancel");
				State->Generate(true);
				State->Phase = 7;
				return false;
			}

			if (State->Phase == 8)
			{
				TestEqual(TEXT("Generating after an edit of a running job generates"), Status, FString(TEXT("generated")));
				TestFalse(TEXT("The generation after the edit used the edited section"), Section->GetNeedsRegenerate());

				// The cancel mode keeps the job running, so the call below runs into its wait limit first.
				Generator->WorkerMode = TEXT("cancel");
				State->Result.Reset(Subsystem->GenerateAnimationsAsync({Section}, true, 0.001f));
				State->PhaseStartTimeSeconds = FPlatformTime::Seconds();
				State->Phase = 9;
				return false;
			}
			if (State->Phase == 10)
			{
				TestEqual(TEXT("The call that joined reports how the job ended"), Status, FString(TEXT("canceled")));

				// A client that cancels its call takes the job with it, since no other call waits for that job.
				Generator->WorkerMode = TEXT("cancel");
				State->Generate(true);
				State->CancelSource = MakeShared<UE::Tasks::FCancellationToken>();
				UE::AsyncFunctionResult::FAsyncFunctionResultContext CallContext;
				CallContext.CancellationToken = State->CancelSource;
				if (UAsyncFunctionResultString* CancelableResult = State->Result.Get())
				{
					CancelableResult->SetToolCallContext(MoveTemp(CallContext));
				}
				State->Phase = 11;
				return false;
			}
			if (State->Phase == 12)
			{
				const UAsyncFunctionResultString* CanceledResult = State->Result.Get();
				TestTrue(TEXT("A canceled call ends with the cancel error and no report"), CanceledResult
					&& CanceledResult->Error == UE::AsyncFunctionResult::CancelError && CanceledResult->Value.IsEmpty());
				State->Phase = 13;
				return false;
			}

			// The job of the canceled call winds down on its own.
			const TSharedPtr<FJsonObject> FinalStatus = ParseJson(Subsystem->GetGenerationStatus(Section));
			if (GetJsonString(FinalStatus, TEXT("state")) != TEXT("idle"))
			{
				return false;
			}
			TestEqual(TEXT("The job of a canceled call is canceled"), GetJsonString(GetJsonObject(FinalStatus, TEXT("last_result")), TEXT("status")),
				FString(TEXT("canceled")));
			return true;
		}));
	return true;
}

namespace UE::AnimGenOffline::Scripting::GenerationHelpers
{
	// Defined with the generation functions of the subsystem. Lets a test drive a subsystem instance the editor does not own.
	extern bool bAllowOtherSubsystemInstancesForTests;
}

// 1. Create a character with the scripting test generator in a test sequence and turn on its turning motion, which yaws, drifts sideways, raises the pelvis and turns one bone.
// 2. Generate the section through the subsystem and wait for the report, failing after 90 seconds.
// 3. Verify the generated bone transforms against values worked out by hand: root location and yaw, facing yaw, speed, and world space as root space rotated and moved by the root.
// 4. Verify the motion summary of the section, of the generation report and of a frame window: travel, net distance, heading change, travel yaw, forward and right distance and pelvis height.
// 5. Verify the pose difference between two frames for the turning bone, its child, a hand, the pelvis height and the root travel and turn, and that swapping the frames flips the signs.
// 6. The fixture closes the sequence, shuts down the test worker and resets the undo history on teardown.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingReadbackTest, "Animation.AnimGenOffline.Core.Scripting.Readback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingReadbackTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
	{
		return false;
	}
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineScriptingTestGenerator* TurningGenerator = Cast<UAnimGenOfflineScriptingTestGenerator>(State->GetGenerator());
	if (!TestNotNull(TEXT("The section has the scripting test generator"), TurningGenerator) || !TurningGenerator)
	{
		return false;
	}

	// Frame N of the turning motion: the root sits N + 1 cm along the X axis of a character that has turned 3 N degrees to
	// its right and drifted 2 N cm along world Y. The pelvis has risen N / 2 cm and the ik_foot_root bone has turned 2 N degrees.
	TurningGenerator->bTestTurningMotion = true;
	State->Generate(false);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
			if (!Subsystem || !Section)
			{
				AddError(TEXT("The scripting subsystem or the test section went away while the test ran."));
				return true;
			}
			if (FPlatformTime::Seconds() - State->PhaseStartTimeSeconds > 90.0)
			{
				AddError(TEXT("The generation of the readback test timed out."));
				Subsystem->CancelGeneration(nullptr);
				return true;
			}
			const TSharedPtr<FJsonObject> SectionReport = State->FindFinishedSectionReport();
			if (!SectionReport.IsValid())
			{
				return false;
			}
			if (GetJsonString(SectionReport, TEXT("status")) != TEXT("generated"))
			{
				AddError(FString::Printf(TEXT("The turning animation was not generated: %s"), *GetJsonString(SectionReport, TEXT("error"))));
				return true;
			}

			// Where the root of a frame is in the world, from the motion described above.
			const auto GetExpectedRoot = [](int32 FrameIndex)
				{
					const double Frame = static_cast<double>(FrameIndex);
					const double Yaw = FMath::DegreesToRadians(3.0 * Frame);
					return FVector((Frame + 1.0) * FMath::Cos(Yaw), (Frame + 1.0) * FMath::Sin(Yaw) + 2.0 * Frame, 0.0);
				};
			const int32 NumFrames = FGenerationState::NumGeneratedFrames;
			double ExpectedTravel = 0.0;
			for (int32 FrameIndex = 1; FrameIndex < NumFrames; ++FrameIndex)
			{
				ExpectedTravel += FVector::Dist2D(GetExpectedRoot(FrameIndex - 1), GetExpectedRoot(FrameIndex));
			}

			const TSharedPtr<FJsonObject> Transforms = ParseJson(Subsystem->GetGeneratedBoneTransforms(Section, {}, {}, true));
			const int32 StartFrame = static_cast<int32>(GetJsonNumber(Transforms, TEXT("start_frame")));
			const TSharedRef<FJsonObject> FirstFrame = GetJsonArrayObject(Transforms, TEXT("frames"), 0);
			const TSharedRef<FJsonObject> TenthFrame = GetJsonArrayObject(Transforms, TEXT("frames"), 10);
			const TSharedRef<FJsonObject> LastFrame = GetJsonArrayObject(Transforms, TEXT("frames"), NumFrames - 1);
			TestEqual(TEXT("Every generated frame is read"), GetNumJsonEntries(Transforms, TEXT("frames")), NumFrames);
			TestTrue(TEXT("The first frame has its root one cm along X"),
				GetJsonVector(GetJsonObject(FirstFrame, TEXT("root")), TEXT("location")).Equals(FVector(1.0, 0.0, 0.0), 0.01));
			TestTrue(TEXT("Frame 10 has its root 11 cm along a 30 degree heading, 20 cm along Y"),
				GetJsonVector(GetJsonObject(TenthFrame, TEXT("root")), TEXT("location")).Equals(FVector(9.52628, 25.5, 0.0), 0.01));
			TestTrue(TEXT("The last frame has its root 31 cm along a 90 degree heading, 60 cm along Y"),
				GetJsonVector(GetJsonObject(LastFrame, TEXT("root")), TEXT("location")).Equals(FVector(0.0, 91.0, 0.0), 0.01));
			TestTrue(TEXT("The root turns with the character"),
				FMath::IsNearlyEqual(GetJsonNumber(GetJsonObject(GetJsonObject(TenthFrame, TEXT("root")), TEXT("rotation")), TEXT("yaw")), 30.0, 0.01));
			TestTrue(TEXT("The facing yaw is the turn of the character in degrees, positive toward world Y"),
				FMath::IsNearlyEqual(GetJsonNumber(FirstFrame, TEXT("facing_yaw")), 0.0, 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(TenthFrame, TEXT("facing_yaw")), 30.0, 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(LastFrame, TEXT("facing_yaw")), 90.0, 0.01));
			TestTrue(TEXT("The speed is the horizontal travel between the neighbor frames per second"), FMath::IsNearlyEqual(
				GetJsonNumber(TenthFrame, TEXT("speed")), FVector::Dist2D(GetExpectedRoot(9), GetExpectedRoot(11)) * 30.0 / 2.0, 0.01));

			// With a root that is turned and moved, world space is root space rotated by the root and then moved by it.
			const TSharedPtr<FJsonObject> WorldHand = ParseJson(Subsystem->GetGeneratedBoneTransforms(Section, {StartFrame + 10}, {FName("hand_r")}, true));
			const TSharedPtr<FJsonObject> RootSpaceHand = ParseJson(Subsystem->GetGeneratedBoneTransforms(Section, {StartFrame + 10}, {FName("hand_r")}, false));
			const FVector WorldHandLocation = GetJsonVector(GetJsonObject(GetJsonObject(GetJsonArrayObject(WorldHand, TEXT("frames"), 0), TEXT("bones")),
				TEXT("hand_r")), TEXT("location"));
			const FVector RootSpaceHandLocation = GetJsonVector(GetJsonObject(GetJsonObject(GetJsonArrayObject(RootSpaceHand, TEXT("frames"), 0), TEXT("bones")),
				TEXT("hand_r")), TEXT("location"));
			const FVector ExpectedWorldHandLocation = FRotator(0.0, 30.0, 0.0).RotateVector(RootSpaceHandLocation) + FVector(9.52628, 25.5, 0.0);
			TestTrue(TEXT("World space is root space rotated and moved by the root"), WorldHandLocation.Equals(ExpectedWorldHandLocation, 0.02));
			TestFalse(TEXT("The rotation of the root is part of world space"),
				WorldHandLocation.Equals(RootSpaceHandLocation + FVector(9.52628, 25.5, 0.0), 1.0));

			const TSharedPtr<FJsonObject> Summary = ParseJson(Subsystem->GetGeneratedMotionSummary(Section));
			if (TestTrue(TEXT("The motion summary covers every frame"), Summary.IsValid()
				&& static_cast<int32>(GetJsonNumber(Summary, TEXT("num_frames"))) == NumFrames))
			{
				TestTrue(TEXT("The summary starts and ends where the motion does"), GetJsonVector(Summary, TEXT("start_location")).Equals(FVector(1.0, 0.0, 0.0), 0.01)
					&& GetJsonVector(Summary, TEXT("end_location")).Equals(FVector(0.0, 91.0, 0.0), 0.01)
					&& GetJsonVector(Summary, TEXT("net_displacement")).Equals(FVector(-1.0, 91.0, 0.0), 0.01));
				TestTrue(TEXT("The net distance is the straight line, the travel distance is the path"),
					FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("net_distance")), 91.00549, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("travel_distance")), ExpectedTravel, 0.01)
					&& ExpectedTravel > 91.1);
				TestTrue(TEXT("The average speed is the path over the one second it takes"),
					FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("average_speed")), ExpectedTravel, 0.01));
				TestTrue(TEXT("A quarter turn toward world Y is a heading change of plus 90 degrees"),
					FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("net_heading_change")), 90.0, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("start_facing_yaw")), 0.0, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("end_facing_yaw")), 90.0, 0.01));
				TestTrue(TEXT("The travel yaw is the world yaw of the net displacement"),
					FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("travel_yaw")), 90.6296, 0.01));
				TestTrue(TEXT("Motion toward world Y of a character that starts facing X is to its right, not forward"),
					FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("right_distance")), 91.0, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("forward_distance")), -1.0, 0.01));
				TestTrue(TEXT("The pelvis rises 15 cm over the 30 frame steps"),
					FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("pelvis_end_height")) - GetJsonNumber(Summary, TEXT("pelvis_start_height")), 15.0, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("pelvis_max_height")) - GetJsonNumber(Summary, TEXT("pelvis_min_height")), 15.0, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(Summary, TEXT("pelvis_min_height")), GetJsonNumber(Summary, TEXT("pelvis_start_height")), 0.01));

				const TSharedRef<FJsonObject> ReportSummary = GetJsonObject(SectionReport, TEXT("motion_summary"));
				TestTrue(TEXT("The report of the generation carries the same motion summary"),
					static_cast<int32>(GetJsonNumber(ReportSummary, TEXT("num_frames"))) == NumFrames
					&& FMath::IsNearlyEqual(GetJsonNumber(ReportSummary, TEXT("travel_distance")), ExpectedTravel, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(ReportSummary, TEXT("net_heading_change")), 90.0, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(ReportSummary, TEXT("right_distance")), 91.0, 0.01));
			}
			const TSharedPtr<FJsonObject> Window = ParseJson(Subsystem->GetGeneratedMotionSummary(Section, StartFrame + 10, StartFrame + 20));
			TestTrue(TEXT("A window turns only as far as its own frames"), FMath::IsNearlyEqual(GetJsonNumber(Window, TEXT("net_heading_change")), 30.0, 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(Window, TEXT("start_facing_yaw")), 30.0, 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(Window, TEXT("end_facing_yaw")), 60.0, 0.01)
				&& GetJsonVector(Window, TEXT("start_location")).Equals(FVector(9.52628, 25.5, 0.0), 0.01));

			// The bone that turns swings its child around the vertical axis of the root. The chord of that swing is worked out
			// from the reference pose of the skeleton, which is all the test needs to know about it.
			const UAnimSequence* AnimSequence = Section->GetAnimSequence();
			const USkeleton* Skeleton = AnimSequence ? AnimSequence->GetSkeleton() : nullptr;
			if (!TestNotNull(TEXT("The generated animation has a skeleton"), Skeleton) || !Skeleton)
			{
				return true;
			}
			const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
			const FName TurningBoneName = UAnimGenOfflineScriptingTestEditor::GetTurningBoneName();
			const FName TurningChildName = UAnimGenOfflineScriptingTestEditor::GetTurningChildBoneName();
			const int32 TurningBoneIndex = RefSkeleton.FindBoneIndex(TurningBoneName);
			const int32 TurningChildIndex = RefSkeleton.FindBoneIndex(TurningChildName);
			const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
			if (!RefPose.IsValidIndex(TurningBoneIndex) || !RefPose.IsValidIndex(TurningChildIndex) || RefSkeleton.GetParentIndex(TurningBoneIndex) != 0
				|| RefSkeleton.GetParentIndex(TurningChildIndex) != TurningBoneIndex)
			{
				AddError(TEXT("The test skeleton has no turning bone under its root with the expected child, so the pose difference cannot be checked."));
				return true;
			}
			const double SwingRadius = RefPose[TurningBoneIndex].GetRotation().RotateVector(RefPose[TurningChildIndex].GetTranslation()).Size2D();
			if (SwingRadius < 1.0)
			{
				AddError(TEXT("The child of the turning bone sits on its axis in the test skeleton, so the pose difference cannot be checked."));
				return true;
			}
			const double ExpectedChord = 2.0 * SwingRadius * FMath::Sin(FMath::DegreesToRadians(10.0));

			const TSharedPtr<FJsonObject> Difference = ParseJson(Subsystem->GetGeneratedPoseDifference(Section, StartFrame + 5, StartFrame + 15, {}));
			if (TestTrue(TEXT("GetGeneratedPoseDifference returns a JSON object"), Difference.IsValid()))
			{
				const TSharedRef<FJsonObject> BonesJson = GetJsonObject(Difference, TEXT("bones"));
				const TSharedRef<FJsonObject> TurningBoneJson = GetJsonObject(BonesJson, *TurningBoneName.ToString());
				const TSharedRef<FJsonObject> TurningChildJson = GetJsonObject(BonesJson, *TurningChildName.ToString());
				const TSharedRef<FJsonObject> HandJson = GetJsonObject(BonesJson, TEXT("hand_r"));
				TestTrue(TEXT("A bone that turned 2 degrees per frame differs by 20 degrees over 10 frames"),
					FMath::IsNearlyEqual(GetJsonNumber(TurningBoneJson, TEXT("rotation_difference")), 20.0, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(Difference, TEXT("max_rotation_difference")), 20.0, 0.01)
					&& GetJsonString(Difference, TEXT("max_rotation_bone")) == TurningBoneName.ToString());
				TestTrue(TEXT("The child of the turning bone moved along the chord of that turn and kept its own rotation"),
					FMath::IsNearlyEqual(GetJsonNumber(TurningChildJson, TEXT("position_difference")), ExpectedChord, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(TurningChildJson, TEXT("rotation_difference")), 0.0, 0.01));
				TestTrue(TEXT("A bone below the pelvis moved by the 5 cm the pelvis rose and kept its own rotation"),
					FMath::IsNearlyEqual(GetJsonNumber(HandJson, TEXT("position_difference")), 5.0, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(HandJson, TEXT("rotation_difference")), 0.0, 0.01));
				TestTrue(TEXT("The largest position difference is the larger of the two motions"),
					FMath::IsNearlyEqual(GetJsonNumber(Difference, TEXT("max_position_difference")), FMath::Max(5.0, ExpectedChord), 0.01));
				TestTrue(TEXT("The pelvis is 5 cm higher at the later frame, in root space and in the world"),
					FMath::IsNearlyEqual(GetJsonNumber(Difference, TEXT("pelvis_height_difference")), 5.0, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(Difference, TEXT("pelvis_world_height_difference")), 5.0, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(Difference, TEXT("pelvis_height_b")) - GetJsonNumber(Difference, TEXT("pelvis_height_a")), 5.0, 0.01));
				const FVector ExpectedRootTranslation = GetExpectedRoot(15) - GetExpectedRoot(5);
				TestTrue(TEXT("The root travel between the frames is reported"),
					GetJsonVector(Difference, TEXT("root_translation")).Equals(ExpectedRootTranslation, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(Difference, TEXT("root_distance")), ExpectedRootTranslation.Size2D(), 0.01));
				TestTrue(TEXT("The root and the hips turned 30 degrees toward world Y between the frames"),
					FMath::IsNearlyEqual(GetJsonNumber(Difference, TEXT("root_yaw_difference")), 30.0, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(Difference, TEXT("facing_yaw_difference")), 30.0, 0.01));
			}
			const TSharedPtr<FJsonObject> ReversedDifference = ParseJson(Subsystem->GetGeneratedPoseDifference(Section, StartFrame + 15, StartFrame + 5, {}));
			TestTrue(TEXT("Swapping the frames flips the sign of the height and the turn"),
				FMath::IsNearlyEqual(GetJsonNumber(ReversedDifference, TEXT("pelvis_height_difference")), -5.0, 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(ReversedDifference, TEXT("facing_yaw_difference")), -30.0, 0.01));
			return true;
		}));
	return true;
}

// 1. Create a character with the scripting test generator and verify GetTargetErrors refuses a section without an animation.
// 2. Generate the section and wait for the report, then verify that without targets the lists are empty and nothing is outdated.
// 3. Store a left hand target and a full body target from the generated pose and verify both lie near the animation, the section is outdated and no bone or target is skipped.
// 4. Offset the hips of both stored poses and verify the reported errors equal the offsets and match the distance between the stored and the generated hand.
// 5. In generated movement, add a target transform 50 cm beside the hips turned 25 degrees and verify its position and heading errors and the section maximums.
// 6. Read frame windows and verify only the targets inside each window are listed and a reversed window is refused. The fixture tears down the sequence and the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingTargetErrorsTest, "Animation.AnimGenOffline.Core.Scripting.TargetErrors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingTargetErrorsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
	{
		return false;
	}
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}

	// Without an animation there is nothing to compare the targets with.
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("GetTargetErrors: the section has no generated animation"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A section without an animation has no target errors"), Subsystem->GetTargetErrors(State->Section.Get()).IsEmpty());

	State->Generate(false);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
			if (!Subsystem || !Section)
			{
				AddError(TEXT("The scripting subsystem or the test section went away while the test ran."));
				return true;
			}
			if (FPlatformTime::Seconds() - State->PhaseStartTimeSeconds > 90.0)
			{
				AddError(TEXT("The generation of the target errors test timed out."));
				Subsystem->CancelGeneration(nullptr);
				return true;
			}
			const TSharedPtr<FJsonObject> SectionReport = State->FindFinishedSectionReport();
			if (!SectionReport.IsValid())
			{
				return false;
			}
			if (GetJsonString(SectionReport, TEXT("status")) != TEXT("generated"))
			{
				AddError(FString::Printf(TEXT("The animation of the target errors test was not generated: %s"), *GetJsonString(SectionReport, TEXT("error"))));
				return true;
			}

			const TSharedPtr<FJsonObject> Transforms = ParseJson(Subsystem->GetGeneratedBoneTransforms(Section, {}, {}, true));
			const int32 StartFrame = static_cast<int32>(GetJsonNumber(Transforms, TEXT("start_frame")));
			const int32 EffectorFrame = StartFrame + 10;
			const int32 FullBodyFrame = StartFrame + 15;
			const int32 TransformFrame = StartFrame + 20;

			const TSharedPtr<FJsonObject> NoTargets = ParseJson(Subsystem->GetTargetErrors(Section));
			TestTrue(TEXT("Without targets the lists are empty and nothing is outdated"), NoTargets.IsValid() && GetJsonBool(NoTargets, TEXT("has_animation"))
				&& !GetJsonBool(NoTargets, TEXT("needs_regenerate"), true) && !GetJsonBool(NoTargets, TEXT("is_stale"), true)
				&& GetNumJsonEntries(NoTargets, TEXT("pose_targets")) == 0 && GetNumJsonEntries(NoTargets, TEXT("transform_targets")) == 0);

			// A left hand target and a full body target, both captured from the generated animation, lie where the animation is.
			TestFalse(TEXT("A left hand target is stored from the generated pose"),
				Subsystem->AddEffectorTargetKeys(Section, {EAnimGenOfflineEffector::LeftHand}, {EffectorFrame}, true, false).IsEmpty());
			TestFalse(TEXT("A full body target is stored from the generated pose"), Subsystem->AddKeysFromGeneratedPose(Section, {FullBodyFrame}).IsEmpty());
			const TSharedPtr<FJsonObject> Captured = ParseJson(Subsystem->GetTargetErrors(Section));
			if (TestEqual(TEXT("GetTargetErrors lists both pose targets"), GetNumJsonEntries(Captured, TEXT("pose_targets")), 2))
			{
				const TSharedRef<FJsonObject> EffectorTarget = GetJsonArrayObject(Captured, TEXT("pose_targets"), 0);
				const TSharedRef<FJsonObject> FullBodyTarget = GetJsonArrayObject(Captured, TEXT("pose_targets"), 1);
				const TSharedRef<FJsonObject> LeftHand = GetJsonObject(GetJsonObject(EffectorTarget, TEXT("effectors")), TEXT("LeftHand"));
				const TSharedRef<FJsonObject> FullBody = GetJsonObject(FullBodyTarget, TEXT("full_body"));
				TestTrue(TEXT("The pose targets are listed by display frame, in order"), static_cast<int32>(GetJsonNumber(EffectorTarget, TEXT("frame"))) == EffectorFrame
					&& static_cast<int32>(GetJsonNumber(FullBodyTarget, TEXT("frame"))) == FullBodyFrame);
				TestTrue(TEXT("Only the full body target has full body errors"), !GetJsonBool(EffectorTarget, TEXT("is_full_body"), true)
					&& GetJsonBool(FullBodyTarget, TEXT("is_full_body")) && !EffectorTarget->HasTypedField<EJson::Object>(TEXT("full_body"))
					&& FullBodyTarget->HasTypedField<EJson::Object>(TEXT("full_body")));
				TestEqual(TEXT("The effector names the bone it compares"), GetJsonString(LeftHand, TEXT("bone")), FString(TEXT("hand_l")));
				TestTrue(TEXT("An effector target captured from the animation is where the animation is"),
					FMath::IsNearlyZero(GetJsonNumber(LeftHand, TEXT("position_error")), 0.1) && FMath::IsNearlyZero(GetJsonNumber(LeftHand, TEXT("rotation_error")), 0.5));
				// The capture reads the shown mesh, whose helper bones follow its post process animation. The baked animation does not
				// hold that, so the worst bone is a helper bone a few mm off (0.29 cm measured), while the mean stays near zero.
				if (!TestTrue(TEXT("A full body target captured from the animation is where the animation is"),
					FMath::IsNearlyZero(GetJsonNumber(FullBody, TEXT("max_position_error")), 0.5) && FMath::IsNearlyZero(GetJsonNumber(FullBody, TEXT("mean_position_error")), 0.1)
					&& GetJsonNumber(FullBody, TEXT("num_bones")) >= 2.0))
				{
					AddInfo(FString::Printf(TEXT("The full body target reads max %f cm at %s and mean %f cm over %d bones"),
						GetJsonNumber(FullBody, TEXT("max_position_error")), *GetJsonString(FullBody, TEXT("worst_bone")),
						GetJsonNumber(FullBody, TEXT("mean_position_error")), static_cast<int32>(GetJsonNumber(FullBody, TEXT("num_bones")))));
				}
			}
			TestTrue(TEXT("A new target outdates the animation and the result says so"), GetJsonBool(Captured, TEXT("needs_regenerate"))
				&& !GetJsonString(Captured, TEXT("warning")).IsEmpty() && !GetJsonBool(Captured, TEXT("is_stale"), true));
			TestEqual(TEXT("Every stored bone is a bone of the animation"), GetJsonNumber(Captured, TEXT("num_skipped_bones")), 0.0);
			TestEqual(TEXT("Every target lies inside the animation"), GetJsonNumber(Captured, TEXT("num_targets_outside_animation")), 0.0);

			// Moving the hips of a stored pose moves every bone below them by the same offset, which is then the error of those bones.
			TestFalse(TEXT("The hips of the left hand target move 7 cm up"), Subsystem->OffsetTargetPoseBones(Section, EffectorFrame, {FName("pelvis")}, {},
				{FVector(0.0, 0.0, 7.0)}, {}, EAnimGenOfflineTargetSpace::World).IsEmpty());
			TestFalse(TEXT("The hips of the full body target move 5 cm sideways"), Subsystem->OffsetTargetPoseBones(Section, FullBodyFrame, {FName("pelvis")}, {},
				{FVector(3.0, 4.0, 0.0)}, {}, EAnimGenOfflineTargetSpace::World).IsEmpty());
			const TSharedPtr<FJsonObject> Moved = ParseJson(Subsystem->GetTargetErrors(Section));
			if (TestEqual(TEXT("GetTargetErrors still lists both pose targets"), GetNumJsonEntries(Moved, TEXT("pose_targets")), 2))
			{
				const TSharedRef<FJsonObject> LeftHand = GetJsonObject(GetJsonObject(GetJsonArrayObject(Moved, TEXT("pose_targets"), 0), TEXT("effectors")), TEXT("LeftHand"));
				const TSharedRef<FJsonObject> FullBody = GetJsonObject(GetJsonArrayObject(Moved, TEXT("pose_targets"), 1), TEXT("full_body"));
				TestTrue(TEXT("The hand that moved 7 cm with the hips is 7 cm from the animation and turned by nothing"),
					FMath::IsNearlyEqual(GetJsonNumber(LeftHand, TEXT("position_error")), 7.0, 0.1) && FMath::IsNearlyZero(GetJsonNumber(LeftHand, TEXT("rotation_error")), 0.5));
				TestTrue(TEXT("The body that moved 3 and 4 cm is 5 cm from the animation at its worst bone"),
					FMath::IsNearlyEqual(GetJsonNumber(FullBody, TEXT("max_position_error")), 5.0, 0.35) && !GetJsonString(FullBody, TEXT("worst_bone")).IsEmpty());
				TestTrue(TEXT("The root did not move, so the mean lies below the maximum"),
					GetJsonNumber(FullBody, TEXT("mean_position_error")) > 0.0 && GetJsonNumber(FullBody, TEXT("mean_position_error")) < 5.0);

				// The same number worked out from the two reads a script would otherwise combine: the stored bone and the generated bone.
				const TSharedPtr<FJsonObject> Targets = ParseJson(Subsystem->GetTargets(Section));
				const TSharedPtr<FJsonObject> GeneratedHandJson = ParseJson(Subsystem->GetGeneratedBoneTransforms(Section, {EffectorFrame}, {FName("hand_l")}, true));
				const FVector StoredHand = GetJsonVector(GetJsonObject(GetJsonObject(GetJsonArrayObject(Targets, TEXT("pose_keyframes"), 0),
					TEXT("effector_targets")), TEXT("LeftHand")), TEXT("location"));
				const FVector GeneratedHand = GetJsonVector(GetJsonObject(GetJsonObject(GetJsonArrayObject(GeneratedHandJson, TEXT("frames"), 0),
					TEXT("bones")), TEXT("hand_l")), TEXT("location"));
				TestTrue(TEXT("The position error is the distance between the stored bone and the generated bone"),
					FMath::IsNearlyEqual(GetJsonNumber(LeftHand, TEXT("position_error")), FVector::Dist(StoredHand, GeneratedHand), 0.02));
			}
			TestTrue(TEXT("The largest errors are reported for the whole section"), FMath::IsNearlyEqual(GetJsonNumber(Moved, TEXT("max_effector_position_error")), 7.0, 0.1)
				&& FMath::IsNearlyEqual(GetJsonNumber(Moved, TEXT("max_full_body_position_error")), 5.0, 0.35)
				&& FMath::IsNearlyZero(GetJsonNumber(Moved, TEXT("max_transform_position_error")), 0.01));

			// A target transform 30 and 40 cm beside the hips of the generated character, turned 25 degrees against its facing.
			Subsystem->SetMovementSource(Section, EAnimGenOfflineMovementSource::GeneratedAnimation);
			const TSharedPtr<FJsonObject> Hips = ParseJson(Subsystem->GetGeneratedBoneTransforms(Section, {TransformFrame}, {FName("pelvis")}, true));
			const TSharedRef<FJsonObject> HipsFrame = GetJsonArrayObject(Hips, TEXT("frames"), 0);
			const FVector HipsLocation = GetJsonVector(GetJsonObject(GetJsonObject(HipsFrame, TEXT("bones")), TEXT("pelvis")), TEXT("location"));
			const double FacingYaw = GetJsonNumber(HipsFrame, TEXT("facing_yaw"));
			if (!TestTrue(TEXT("The hips of the generated character are readable"), Hips.IsValid() && FMath::Abs(FacingYaw) <= 180.0 && FMath::Abs(HipsLocation.X) < 1.0e6))
			{
				return true;
			}
			const FTransform TargetTransform(FRotator(0.0, FacingYaw + 25.0, 0.0), FVector(HipsLocation.X + 30.0, HipsLocation.Y + 40.0, 0.0));
			TestFalse(TEXT("A target transform is stored"), Subsystem->AddTargetTransformKeys(Section, {TransformFrame}, {TargetTransform}).IsEmpty());
			const TSharedPtr<FJsonObject> WithTransform = ParseJson(Subsystem->GetTargetErrors(Section));
			if (TestEqual(TEXT("GetTargetErrors lists the target transform"), GetNumJsonEntries(WithTransform, TEXT("transform_targets")), 1))
			{
				const TSharedRef<FJsonObject> TransformTarget = GetJsonArrayObject(WithTransform, TEXT("transform_targets"), 0);
				TestEqual(TEXT("The target transform is listed by display frame"), static_cast<int32>(GetJsonNumber(TransformTarget, TEXT("frame"))), TransformFrame);
				TestTrue(TEXT("A target 30 and 40 cm beside the hips is 50 cm from the character"),
					FMath::IsNearlyEqual(GetJsonNumber(TransformTarget, TEXT("position_error")), 50.0, 0.05));
				TestTrue(TEXT("A target turned 25 degrees against the facing is 25 degrees off"),
					FMath::IsNearlyEqual(GetJsonNumber(TransformTarget, TEXT("heading_error")), 25.0, 0.1));
			}
			TestTrue(TEXT("The largest target transform error is reported and the pose targets stay listed"),
				FMath::IsNearlyEqual(GetJsonNumber(WithTransform, TEXT("max_transform_position_error")), 50.0, 0.05)
				&& GetNumJsonEntries(WithTransform, TEXT("pose_targets")) == 2 && !GetJsonBool(WithTransform, TEXT("is_stale"), true));
			TestTrue(TEXT("Without frames every target is read and the result says so"), GetJsonBool(WithTransform, TEXT("is_all_targets"))
				&& WithTransform->HasTypedField<EJson::Null>(TEXT("window_start_frame")) && WithTransform->HasTypedField<EJson::Null>(TEXT("window_end_frame")));

			// A frame window reads only the targets inside it, its two ends included, and the largest errors cover only those.
			const TSharedPtr<FJsonObject> PoseWindow = ParseJson(Subsystem->GetTargetErrors(Section, EffectorFrame, FullBodyFrame));
			TestTrue(TEXT("A window from the hand target to the full body target lists both and not the target transform"),
				GetNumJsonEntries(PoseWindow, TEXT("pose_targets")) == 2 && GetNumJsonEntries(PoseWindow, TEXT("transform_targets")) == 0
				&& GetJsonNumber(PoseWindow, TEXT("max_transform_position_error")) == 0.0 && !GetJsonBool(PoseWindow, TEXT("is_all_targets"), true)
				&& static_cast<int32>(GetJsonNumber(PoseWindow, TEXT("window_start_frame"))) == EffectorFrame
				&& static_cast<int32>(GetJsonNumber(PoseWindow, TEXT("window_end_frame"))) == FullBodyFrame);
			const TSharedPtr<FJsonObject> LateWindow = ParseJson(Subsystem->GetTargetErrors(Section, FullBodyFrame + 1, TransformFrame));
			TestTrue(TEXT("A window behind the pose targets lists only the target transform"),
				GetNumJsonEntries(LateWindow, TEXT("pose_targets")) == 0 && GetNumJsonEntries(LateWindow, TEXT("transform_targets")) == 1
				&& FMath::IsNearlyEqual(GetJsonNumber(LateWindow, TEXT("max_transform_position_error")), 50.0, 0.05)
				&& GetJsonNumber(LateWindow, TEXT("max_full_body_position_error")) == 0.0);
			const TSharedPtr<FJsonObject> EmptyWindow = ParseJson(Subsystem->GetTargetErrors(Section, EffectorFrame + 1, FullBodyFrame - 1));
			TestTrue(TEXT("A window between two targets lists nothing"),
				EmptyWindow.IsValid() && GetNumJsonEntries(EmptyWindow, TEXT("pose_targets")) == 0 && GetNumJsonEntries(EmptyWindow, TEXT("transform_targets")) == 0);
			AddExpectedMessagePlain(TEXT("GetTargetErrors: the window"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			TestTrue(TEXT("A window that ends before it starts is refused"), Subsystem->GetTargetErrors(Section, FullBodyFrame, EffectorFrame).IsEmpty());
			return true;
		}));
	return true;
}

// 1. Create a character with the deterministic test generator in its slow worker mode and start a forced generation with a call that stops waiting at once.
// 2. Once the job runs, start a second call that joins it, verify the job serial of the generation status stays the same, then cancel the second call through its cancellation token.
// 3. Verify the canceled call ends with the cancel error.
// 4. Wait until the job is idle and verify it still generated and left its animation on an up to date section. The fixture tears down the sequence and the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingJoinedCallTest, "Animation.AnimGenOffline.Core.Scripting.JoinedCall",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingJoinedCallTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
	{
		return false;
	}
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	UAnimGenOfflineRegressionGenerator* Generator = State->GetGenerator();
	if (!Section || !Generator)
	{
		return false;
	}

	// The slow mode keeps the job running for a while and then succeeds. The first call starts it and stops waiting at once,
	// so while the job runs no call waits for it, as after a click on Generate.
	Generator->WorkerMode = TEXT("slow");
	State->OtherResult.Reset(Subsystem->GenerateAnimationsAsync({Section}, true, 0.001f));
	State->PhaseStartTimeSeconds = FPlatformTime::Seconds();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
			if (!Subsystem || !Section)
			{
				AddError(TEXT("The scripting subsystem or the test section went away while the test ran."));
				return true;
			}
			if (FPlatformTime::Seconds() - State->PhaseStartTimeSeconds > 60.0)
			{
				AddError(FString::Printf(TEXT("Phase %d of the joined call test timed out."), State->Phase));
				Subsystem->CancelGeneration(nullptr);
				return true;
			}
			const TSharedPtr<FJsonObject> Status = ParseJson(Subsystem->GetGenerationStatus(Section));
			if (State->Phase == 0)
			{
				const UAsyncFunctionResultString* StarterResult = State->OtherResult.Get();
				if (!StarterResult || !StarterResult->bIsComplete || GetJsonString(Status, TEXT("state")) != TEXT("running"))
				{
					return false;
				}

				// The second call joins the running job, and its client cancels it right away.
				State->Generate(false);
				TestEqual(TEXT("The second call joins the running job"), GetJsonNumber(ParseJson(Subsystem->GetGenerationStatus(Section)), TEXT("job_serial")),
					GetJsonNumber(Status, TEXT("job_serial")));
				State->CancelSource = MakeShared<UE::Tasks::FCancellationToken>();
				UE::AsyncFunctionResult::FAsyncFunctionResultContext CallContext;
				CallContext.CancellationToken = State->CancelSource;
				UAsyncFunctionResultString* JoinedResult = State->Result.Get();
				if (!TestNotNull(TEXT("The joining call returns a result"), JoinedResult) || !JoinedResult)
				{
					return true;
				}
				JoinedResult->SetToolCallContext(MoveTemp(CallContext));
				State->CancelSource->Cancel();
				State->Phase = 1;
				return false;
			}
			if (State->Phase == 1)
			{
				const UAsyncFunctionResultString* JoinedResult = State->Result.Get();
				if (!JoinedResult || !JoinedResult->bIsComplete)
				{
					return false;
				}
				TestTrue(TEXT("The canceled call ends with the cancel error"), JoinedResult->Error == UE::AsyncFunctionResult::CancelError);
				State->Phase = 2;
				return false;
			}

			// The job was not started by the canceled call, so it runs to its end and leaves its animation.
			if (GetJsonString(Status, TEXT("state")) != TEXT("idle"))
			{
				return false;
			}
			TestEqual(TEXT("The job the canceled call had only joined still generated"), GetJsonString(GetJsonObject(Status, TEXT("last_result")), TEXT("status")),
				FString(TEXT("generated")));
			TestTrue(TEXT("The job left its animation on the section"), GetJsonBool(Status, TEXT("has_animation")) && !Section->GetNeedsRegenerate());
			return true;
		}));
	return true;
}

namespace UE::AnimGenOffline::Tests::Scripting
{
	/** The stored target pose of a section at a grid frame, or null. The test sequences use the generator frame rate as display rate. */
	const FAnimGenOfflineTargetPoseKeyframe* FindStoredPose(const UAnimGenOfflineGeneratorSection& Section, int32 FrameIndex)
	{
		return Section.GetTargetPoseData().PoseKeyframes.FindByPredicate([FrameIndex](const FAnimGenOfflineTargetPoseKeyframe& Keyframe)
			{
				return Keyframe.FrameIndex == FrameIndex;
			});
	}

	/** World position of a named bone in a stored target pose, or zero when the bone is missing. */
	FVector GetStoredBonePosition(const UAnimGenOfflineGeneratorSection& Section, const FAnimGenOfflineTargetPoseKeyframe& Keyframe, FName BoneName)
	{
		const int32 BoneIndex = Section.GetTargetPoseData().BoneNames.IndexOfByKey(BoneName);
		return Keyframe.BonePositions.IsValidIndex(BoneIndex) ? FVector(Keyframe.BonePositions[BoneIndex]) : FVector::ZeroVector;
	}

	// Whether a field of a JSON object is there and holds null.
	bool IsJsonNull(const TSharedPtr<FJsonObject>& Json, const TCHAR* FieldName)
	{
		const TSharedPtr<FJsonValue> Value = Json.IsValid() ? Json->TryGetField(FieldName) : nullptr;
		return Value.IsValid() && Value->IsNull();
	}

	// The class path SetPoseGenerator reports for the generator the section has after the call, or an empty string for none.
	FString GetSwitchedGeneratorClass(const TSharedPtr<FJsonObject>& SwitchJson)
	{
		return GetJsonString(GetJsonObject(SwitchJson, TEXT("pose_generator")), TEXT("class"));
	}

	int32 GetNumJsonEntries(const TSharedPtr<FJsonObject>& Json, const TCHAR* FieldName)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		return Json.IsValid() && Json->TryGetArrayField(FieldName, Values) && Values ? Values->Num() : INDEX_NONE;
	}
}

// 1. Verify a null section and a null sequence are refused and ListPoseGeneratorClasses lists the pose and trajectory generator classes.
// 2. Create a character with the deterministic test generator, verify it is listed and DescribeSection reports its generator, generation status, channels and export settings.
// 3. Add, offset, aim, place, copy and remove target poses and verify the stored bones, then verify bad bones, frames, properties and features the generator lacks raise script errors.
// 4. Add a character with a spline, generate a straight trajectory, edit its properties, set and read a waypoint path, and remove and set its pose generator.
// 5. Generate the first section, then verify SetExportSettings changes only the named settings and refuses bad input, and a pose captured from the generated animation matches the generated root.
// 6. The fixture closes the sequence, shuts down the test worker and resets the undo history on teardown.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingSectionsTest, "Animation.AnimGenOffline.Core.Scripting.Sections",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingSectionsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
	{
		return false;
	}

	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("DescribeSection: the section is null"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A null section describes nothing"), Subsystem->DescribeSection(nullptr).IsEmpty());
	AddExpectedMessagePlain(TEXT("GetGeneratedAnimationSections: Sequence is None"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A null sequence lists nothing"), Subsystem->GetGeneratedAnimationSections(nullptr).IsEmpty());

	const TSharedPtr<FJsonObject> Classes = ParseJson(Subsystem->ListPoseGeneratorClasses());
	TestTrue(TEXT("ListPoseGeneratorClasses lists both kinds of generators"), Classes.IsValid() && Classes->HasField(TEXT("pose_generator_classes"))
		&& GetNumJsonEntries(Classes, TEXT("trajectory_generator_classes")) >= 4);

	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	ULevelSequence* LevelSequence = State->Sequence.IsValid() ? State->Sequence->GetLevelSequence() : nullptr;
	if (!Section || !LevelSequence)
	{
		return false;
	}
	TestTrue(TEXT("The section is listed"), Subsystem->GetGeneratedAnimationSections(LevelSequence).Contains(Section));

	const TSharedPtr<FJsonObject> Description = ParseJson(Subsystem->DescribeSection(Section));
	if (TestTrue(TEXT("DescribeSection returns a JSON object"), Description.IsValid()))
	{
		const TSharedPtr<FJsonObject>* GeneratorJson = nullptr;
		const TSharedPtr<FJsonObject>* GenerationJson = nullptr;
		TestTrue(TEXT("The pose generator is described"), Description->TryGetObjectField(TEXT("pose_generator"), GeneratorJson) && GeneratorJson
			&& GeneratorJson->IsValid() && (*GeneratorJson)->GetStringField(TEXT("class")) == UAnimGenOfflineRegressionGenerator::StaticClass()->GetPathName()
			&& (*GeneratorJson)->GetBoolField(TEXT("supports_target_poses")));
		TestTrue(TEXT("The generation status is embedded"), Description->TryGetObjectField(TEXT("generation"), GenerationJson) && GenerationJson
			&& GenerationJson->IsValid() && (*GenerationJson)->GetBoolField(TEXT("needs_regenerate")) && !(*GenerationJson)->GetBoolField(TEXT("is_generating")));
		TestTrue(TEXT("The channels are listed"), GetNumJsonEntries(Description, TEXT("channels")) >= 2);
		TestTrue(TEXT("The export settings are described"), Description->HasField(TEXT("export")) && Description->HasField(TEXT("retargeters")));
	}

	// Target poses: three keys, shaped without a Control Rig. Character space is world space for the unrotated test character.
	const TSharedPtr<FJsonObject> AddedTargets = ParseJson(Subsystem->AddTargetPoseKeys(Section, {0, 30, 60}));
	TestEqual(TEXT("AddTargetPoseKeys stores a pose per key at once"), GetNumJsonEntries(AddedTargets, TEXT("pose_keyframes")), 3);
	TestEqual(TEXT("The stored data holds the three poses"), Section->GetTargetPoseData().PoseKeyframes.Num(), 3);
	AddExpectedMessagePlain(TEXT("frame 100000 is outside the section"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A frame outside the section adds nothing"), Subsystem->AddTargetPoseKeys(Section, {100000}).IsEmpty());

	const FAnimGenOfflineTargetPoseKeyframe* InitialPose = FindStoredPose(*Section, 30);
	if (!TestNotNull(TEXT("The key at frame 30 has a stored pose"), InitialPose) || !InitialPose)
	{
		return false;
	}
	const FVector InitialPelvis = GetStoredBonePosition(*Section, *InitialPose, TEXT("pelvis"));
	const FVector InitialFoot = GetStoredBonePosition(*Section, *InitialPose, TEXT("foot_l"));
	const FVector InitialHand = GetStoredBonePosition(*Section, *InitialPose, TEXT("hand_l"));

	Subsystem->OffsetTargetPoseBones(Section, 30, {FName("pelvis")}, {}, {FVector(0.0, 0.0, -20.0)}, {FName("foot_l"), FName("foot_r")},
		EAnimGenOfflineTargetSpace::Character);
	const FAnimGenOfflineTargetPoseKeyframe* LoweredPose = FindStoredPose(*Section, 30);
	if (TestNotNull(TEXT("The lowered pose is stored"), LoweredPose) && LoweredPose)
	{
		TestTrue(TEXT("The pelvis moved down"), GetStoredBonePosition(*Section, *LoweredPose, TEXT("pelvis")).Equals(InitialPelvis + FVector(0.0, 0.0, -20.0), 0.01));
		TestTrue(TEXT("The hand follows the pelvis"), GetStoredBonePosition(*Section, *LoweredPose, TEXT("hand_l")).Equals(InitialHand + FVector(0.0, 0.0, -20.0), 0.01));
		TestTrue(TEXT("A pinned foot stays in place"), GetStoredBonePosition(*Section, *LoweredPose, TEXT("foot_l")).Equals(InitialFoot, 0.01));
	}

	Subsystem->AimTargetPoseBones(Section, 30, {FName("upperarm_l"), FName("lowerarm_l")},
		{FVector(1.0, 0.0, 0.0), FVector(1.0, 0.0, 0.0)}, {}, EAnimGenOfflineTargetSpace::World);
	const FAnimGenOfflineTargetPoseKeyframe* AimedPose = FindStoredPose(*Section, 30);
	if (TestNotNull(TEXT("The aimed pose is stored"), AimedPose) && AimedPose)
	{
		const FVector Shoulder = GetStoredBonePosition(*Section, *AimedPose, TEXT("upperarm_l"));
		const FVector Elbow = GetStoredBonePosition(*Section, *AimedPose, TEXT("lowerarm_l"));
		const FVector Wrist = GetStoredBonePosition(*Section, *AimedPose, TEXT("hand_l"));
		TestTrue(TEXT("The upper arm points along the direction"), (Elbow - Shoulder).GetSafeNormal().Equals(FVector::ForwardVector, 0.01));
		TestTrue(TEXT("The lower arm points along the direction"), (Wrist - Elbow).GetSafeNormal().Equals(FVector::ForwardVector, 0.01));
	}

	const FTransform HeadTarget(FRotator(0.0, 45.0, 0.0), FVector(10.0, 20.0, 170.0));
	Subsystem->SetTargetPoseBoneTransforms(Section, 30, {FName("head")}, {HeadTarget}, {});
	const FAnimGenOfflineTargetPoseKeyframe* PlacedPose = FindStoredPose(*Section, 30);
	TestTrue(TEXT("A placed bone is stored at its transform"),
		PlacedPose && GetStoredBonePosition(*Section, *PlacedPose, TEXT("head")).Equals(HeadTarget.GetLocation(), 0.01));

	AddExpectedMessagePlain(TEXT("has no bone named no_such_bone"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	Subsystem->OffsetTargetPoseBones(Section, 30, {FName("no_such_bone")}, {}, {FVector::UpVector}, {}, EAnimGenOfflineTargetSpace::World);
	AddExpectedMessagePlain(TEXT("there is no target pose key at frame 45"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	Subsystem->OffsetTargetPoseBones(Section, 45, {FName("pelvis")}, {}, {FVector::UpVector}, {}, EAnimGenOfflineTargetSpace::World);
	AddExpectedMessagePlain(TEXT("has no child bone"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	Subsystem->AimTargetPoseBones(Section, 30, {FName("ball_l")}, {FVector::ForwardVector}, {}, EAnimGenOfflineTargetSpace::World);

	const TSharedPtr<FJsonObject> CopiedTargets = ParseJson(Subsystem->CopyTargetPose(Section, 30, 90, false, FVector(100.0, 0.0, 0.0)));
	TestEqual(TEXT("CopyTargetPose creates the destination key"), GetNumJsonEntries(CopiedTargets, TEXT("pose_keyframes")), 4);
	const FAnimGenOfflineTargetPoseKeyframe* SourcePose = FindStoredPose(*Section, 30);
	const FAnimGenOfflineTargetPoseKeyframe* CopiedPose = FindStoredPose(*Section, 90);
	if (TestTrue(TEXT("Source and copy are stored"), SourcePose && CopiedPose) && SourcePose && CopiedPose)
	{
		TestTrue(TEXT("The copy is the source pose moved by the offset"), GetStoredBonePosition(*Section, *CopiedPose, TEXT("hand_r"))
			.Equals(GetStoredBonePosition(*Section, *SourcePose, TEXT("hand_r")) + FVector(100.0, 0.0, 0.0), 0.01));
	}

	const TSharedPtr<FJsonObject> RemainingTargets = ParseJson(Subsystem->RemoveTargetKeys(Section, {30, 60}, true, true));
	TestEqual(TEXT("RemoveTargetKeys reports the removed keys"),
		RemainingTargets.IsValid() ? static_cast<int32>(RemainingTargets->GetNumberField(TEXT("num_removed_keys"))) : INDEX_NONE, 2);
	TestEqual(TEXT("The stored poses of removed keys are gone"), Section->GetTargetPoseData().PoseKeyframes.Num(), 2);
	const UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	const FMovieSceneAudioTriggerChannel* PoseChannel = Generator ? const_cast<UAnimGenOfflinePoseGenerator*>(Generator)->GetTargetPoseChannel() : nullptr;
	TestTrue(TEXT("The channel keys of removed keys are gone"), PoseChannel && PoseChannel->GetTimes().Num() == 2);
	const TSharedPtr<FJsonObject> ReadTargets = ParseJson(Subsystem->GetTargets(Section, true));
	TestTrue(TEXT("GetTargets returns bone names and the remaining keys"), GetNumJsonEntries(ReadTargets, TEXT("pose_keyframes")) == 2
		&& GetNumJsonEntries(ReadTargets, TEXT("bone_names")) > 10);

	// Features the test generator lacks must be refused with a reason.
	AddExpectedMessagePlain(TEXT("does not support target transforms"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Target transforms need a generator that supports them"),
		Subsystem->AddTargetLocationKeys(Section, {30}, {FVector::ZeroVector}, {0.0f}).IsEmpty());
	AddExpectedMessagePlain(TEXT("does not support end effector targets"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Effector targets need a generator that supports them"),
		Subsystem->AddEffectorTargetKeys(Section, {EAnimGenOfflineEffector::LeftHand}, {30}).IsEmpty());
	AddExpectedMessagePlain(TEXT("has no selectable movement source"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	Subsystem->SetMovementSource(Section, EAnimGenOfflineMovementSource::GeneratedAnimation);
	AddExpectedMessagePlain(TEXT("the section has no text channel"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Text keys need a text channel"), Subsystem->GetTextChannelKeys(Section, NAME_None).IsEmpty());
	AddExpectedMessagePlain(TEXT("has no property named"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("An unknown generator property changes nothing"),
		Subsystem->SetPoseGeneratorProperties(Section, TEXT("{\"NoSuchProperty\": 1}")).IsEmpty());
	AddExpectedMessagePlain(TEXT("PropertiesJson is not a JSON object"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Invalid JSON changes nothing"), Subsystem->SetPoseGeneratorProperties(Section, TEXT("not json")).IsEmpty());
	const TSharedPtr<FJsonObject> GeneratorProperties = ParseJson(Subsystem->GetPoseGeneratorProperties(Section));
	TestTrue(TEXT("GetPoseGeneratorProperties describes the generator"), GeneratorProperties.IsValid() && GeneratorProperties->HasField(TEXT("properties"))
		&& GeneratorProperties->HasField(TEXT("info")));
	const TSharedPtr<FJsonObject> CompactProperties = ParseJson(Subsystem->GetPoseGeneratorProperties(Section, false));
	TestTrue(TEXT("GetPoseGeneratorProperties without info leaves out only the info block"), CompactProperties.IsValid() && GeneratorProperties.IsValid()
		&& !CompactProperties->HasField(TEXT("info")) && CompactProperties->Values.Num() == GeneratorProperties->Values.Num() - 1
		&& UE::AnimGenOffline::Scripting::JsonToString(GetJsonObject(CompactProperties, TEXT("properties")))
		== UE::AnimGenOffline::Scripting::JsonToString(GetJsonObject(GeneratorProperties, TEXT("properties"))));
	Subsystem->SetRetargeters(Section, nullptr, nullptr);
	TestTrue(TEXT("The retargeters stay automatic"), Section->GetRetargeter().IsNull() && Section->GetReverseRetargeter().IsNull());
	AddExpectedMessagePlain(TEXT("the character needs no retargeters"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A character on the generation skeleton has no retargeters to create"),
		Subsystem->CreateRetargeterAssets(Section, TEXT("/AnimGenOffline/Tests/ScriptingRetargeters")).IsEmpty());
	AddExpectedMessagePlain(TEXT("the section has no generated animation"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Capturing needs a generated animation"), Subsystem->AddKeysFromGeneratedPose(Section, {0}).IsEmpty());

	// Trajectory generators and the character path, on a character that has a spline.
	UAnimGenOfflineGeneratorSection* PathSection = Subsystem->AddCharacter(
		LevelSequence, nullptr, UAnimGenOfflineRegressionGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Enabled,
		EAnimGenOfflineCharacterFeature::Enabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr);
	if (TestNotNull(TEXT("A character with a spline is added"), PathSection) && PathSection)
	{
		AddExpectedMessagePlain(TEXT("the section has no trajectory generator"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		TestTrue(TEXT("Generating a trajectory needs a trajectory generator"), Subsystem->GenerateTrajectory(PathSection, nullptr, FString()).IsEmpty());
		const TSharedPtr<FJsonObject> StraightPath = ParseJson(Subsystem->GenerateTrajectory(PathSection,
			UAnimGenOfflineStraightTrajectoryGenerator::StaticClass(),
			TEXT("{\"Mode\": \"Distance\", \"Distance\": 300, \"SpeedProfile\": {\"Speed\": 100}}")));
		if (TestTrue(TEXT("GenerateTrajectory returns the path"), StraightPath.IsValid()))
		{
			TestTrue(TEXT("The straight path has the requested length"), FMath::IsNearlyEqual(StraightPath->GetNumberField(TEXT("path_length")), 300.0, 5.0));
			TestTrue(TEXT("The section lasts as long as the path"), FMath::IsNearlyEqual(StraightPath->GetNumberField(TEXT("duration_seconds")), 3.0, 0.1));
		}
		TestTrue(TEXT("The trajectory generator is stored on the section"), PathSection->GetTrajectoryGenerator()
			&& PathSection->GetTrajectoryGenerator()->GetClass() == UAnimGenOfflineStraightTrajectoryGenerator::StaticClass());
		const TSharedPtr<FJsonObject> TrajectoryProperties = ParseJson(Subsystem->SetTrajectoryGeneratorProperties(PathSection, TEXT("{\"Distance\": 400}")));
		TestEqual(TEXT("SetTrajectoryGeneratorProperties reports the change"), GetNumJsonEntries(TrajectoryProperties, TEXT("changed")), 1);
		TestTrue(TEXT("SetTrajectoryGeneratorProperties reports the named property as applied with its value before"),
			GetNumJsonEntries(TrajectoryProperties, TEXT("applied")) == 1
			&& FMath::IsNearlyEqual(GetJsonNumber(GetJsonObject(TrajectoryProperties, TEXT("previous")), TEXT("Distance")), 300.0, 0.01));
		TestTrue(TEXT("GetTrajectoryGeneratorProperties describes the generator"),
			!Subsystem->GetTrajectoryGeneratorProperties(PathSection).IsEmpty());
		const TSharedPtr<FJsonObject> CompactTrajectory = ParseJson(Subsystem->GetTrajectoryGeneratorProperties(PathSection, false));
		TestTrue(TEXT("GetTrajectoryGeneratorProperties without info leaves out only the info block"), CompactTrajectory.IsValid()
			&& CompactTrajectory->HasField(TEXT("properties")) && !CompactTrajectory->HasField(TEXT("info")));

		const TSharedPtr<FJsonObject> WaypointPath = ParseJson(Subsystem->SetCharacterPath(PathSection,
			{FVector(0.0, 0.0, 0.0), FVector(300.0, 0.0, 0.0), FVector(300.0, 300.0, 0.0)}, 100.0f, true, 0.0f, 50.0f, 0.0f, 0.0f, 1.0f));
		if (TestTrue(TEXT("SetCharacterPath returns the path"), WaypointPath.IsValid()))
		{
			const TSharedPtr<FJsonObject>* EndPoint = nullptr;
			const TSharedPtr<FJsonObject>* EndLocation = nullptr;
			// Two legs of 300 cm with one corner rounded at a radius of 50 cm.
			const double ExpectedLength = 600.0 - 2.0 * 50.0 + UE_DOUBLE_HALF_PI * 50.0;
			TestTrue(TEXT("The path has the length of the rounded polyline"), FMath::IsNearlyEqual(WaypointPath->GetNumberField(TEXT("path_length")), ExpectedLength, 5.0));
			TestTrue(TEXT("The section lasts the travel time plus the hold"),
				FMath::IsNearlyEqual(WaypointPath->GetNumberField(TEXT("duration_seconds")), ExpectedLength / 100.0 + 1.0, 0.1));
			if (TestTrue(TEXT("The path has an end point"), WaypointPath->TryGetObjectField(TEXT("end"), EndPoint) && EndPoint && EndPoint->IsValid()
				&& (*EndPoint)->TryGetObjectField(TEXT("location"), EndLocation) && EndLocation && EndLocation->IsValid()))
			{
				TestTrue(TEXT("The path ends at the last world point"), FMath::IsNearlyEqual((*EndLocation)->GetNumberField(TEXT("x")), 300.0, 1.0)
					&& FMath::IsNearlyEqual((*EndLocation)->GetNumberField(TEXT("y")), 300.0, 1.0));
			}
			TestTrue(TEXT("The path turns by a quarter"), FMath::IsNearlyEqual(WaypointPath->GetNumberField(TEXT("net_heading_change")), 90.0, 2.0));
		}
		const TSharedPtr<FJsonObject> ReadPath = ParseJson(Subsystem->GetCharacterPath(PathSection, 10));
		TestTrue(TEXT("GetCharacterPath samples the path"), GetNumJsonEntries(ReadPath, TEXT("samples")) > 5);
		AddExpectedMessagePlain(TEXT("WorldPoints needs at least two different world locations"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		TestTrue(TEXT("A path needs two points"),
			Subsystem->SetCharacterPath(PathSection, {FVector::ZeroVector}, 100.0f, true, 0.0f, 50.0f, 0.0f, 0.0f, 0.0f).IsEmpty());
		TestNull(TEXT("SetTrajectoryGenerator removes the trajectory generator"), Subsystem->SetTrajectoryGenerator(PathSection, nullptr));

		// Swapping the pose generator to none and back.
		const TSharedPtr<FJsonObject> RemovedJson = ParseJson(Subsystem->SetPoseGenerator(PathSection, nullptr));
		TestTrue(TEXT("SetPoseGenerator removes the pose generator"), IsJsonNull(RemovedJson, TEXT("pose_generator")));
		TestTrue(TEXT("A generator without an anim description leaves none held"), IsJsonNull(RemovedJson, TEXT("held_anim_description")));
		const TSharedPtr<FJsonObject> EmptyDescription = ParseJson(Subsystem->DescribeSection(PathSection));
		TestTrue(TEXT("DescribeSection of a section without a generator reports the held anim description field"), EmptyDescription.IsValid()
			&& IsJsonNull(EmptyDescription, TEXT("pose_generator")) && IsJsonNull(EmptyDescription, TEXT("held_anim_description")));
		TestNull(TEXT("The section has no pose generator"), PathSection->GetPoseGenerator());
		AddExpectedMessagePlain(TEXT("is not a registered pose generator class"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		TestTrue(TEXT("An abstract class is refused"), Subsystem->SetPoseGenerator(PathSection, UAnimGenOfflinePoseGenerator::StaticClass()).IsEmpty());
		const TSharedPtr<FJsonObject> NewGeneratorJson = ParseJson(Subsystem->SetPoseGenerator(PathSection, UAnimGenOfflineRegressionGenerator::StaticClass()));
		const UAnimGenOfflinePoseGenerator* NewGenerator = PathSection->GetPoseGenerator();
		TestTrue(TEXT("SetPoseGenerator instances the class on the section"), NewGenerator
			&& NewGenerator->GetClass() == UAnimGenOfflineRegressionGenerator::StaticClass()
			&& GetSwitchedGeneratorClass(NewGeneratorJson) == UAnimGenOfflineRegressionGenerator::StaticClass()->GetPathName());
	}

	// Generating gives the section an animation to capture, and leaves it up to date for the export setting check.
	State->Generate(false);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			if (!Subsystem)
			{
				AddError(TEXT("The scripting subsystem was removed while the test ran."));
				return true;
			}
			UAnimGenOfflineGeneratorSection* GeneratedSection = State->Section.Get();
			if (!GeneratedSection)
			{
				AddError(TEXT("The test section was deleted while the test ran."));
				return true;
			}
			if (FPlatformTime::Seconds() - State->PhaseStartTimeSeconds > 90.0)
			{
				AddError(TEXT("The generation of the sections test timed out."));
				Subsystem->CancelGeneration(nullptr);
				return true;
			}
			const TSharedPtr<FJsonObject> SectionReport = State->FindFinishedSectionReport();
			if (!SectionReport.IsValid())
			{
				return false;
			}
			if (!TestTrue(TEXT("The section generates"), SectionReport->HasField(TEXT("status")) && SectionReport->GetStringField(TEXT("status")) == TEXT("generated")))
			{
				return true;
			}

			// Each call changes only the settings it names, so the flags set first must survive the call that sets the path.
			const TSharedPtr<FJsonObject> ExportFlags = ParseJson(Subsystem->SetExportSettings(
				GeneratedSection, TEXT("{\"include_in_batch_export\": false, \"start_at_origin\": false}")));
			TestTrue(TEXT("SetExportSettings stores the flags"), ExportFlags.IsValid() && !ExportFlags->GetBoolField(TEXT("include_in_batch_export"))
				&& !ExportFlags->GetBoolField(TEXT("start_at_origin")));
			const TSharedPtr<FJsonObject> ExportSettings = ParseJson(Subsystem->SetExportSettings(GeneratedSection,
				FString::Printf(TEXT("{\"output_asset_path\": \"%s\"}"), *(State->ExportFolder / TEXT("SectionsExport")))));
			TestTrue(TEXT("Setting the output asset keeps the flags"), ExportSettings.IsValid() && !ExportSettings->GetBoolField(TEXT("include_in_batch_export"))
				&& !ExportSettings->GetBoolField(TEXT("start_at_origin")) && ExportSettings->GetStringField(TEXT("output_asset_name")) == TEXT("SectionsExport"));
			TestEqual(TEXT("Output asset and output asset path stay in sync"), GeneratedSection->GetOutputAssetPath(), GeneratedSection->GetExportOutputAssetPath().ToString());
			TestFalse(TEXT("Export settings do not outdate the animation"), GeneratedSection->GetNeedsRegenerate());
			TestFalse(TEXT("The settings SetExportSettings returns pass back unchanged"),
				Subsystem->SetExportSettings(GeneratedSection, Subsystem->SetExportSettings(GeneratedSection, TEXT("{}"))).IsEmpty());
			AddExpectedMessagePlain(TEXT("SetExportSettings:"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 4);
			TestTrue(TEXT("An invalid output path is refused"),
				Subsystem->SetExportSettings(GeneratedSection, TEXT("{\"output_asset_path\": \"NotAPackagePath\"}")).IsEmpty());
			TestTrue(TEXT("An unknown export setting is refused"), Subsystem->SetExportSettings(GeneratedSection, TEXT("{\"start_at_orign\": true}")).IsEmpty());
			TestTrue(TEXT("A flag of the wrong type is refused"), Subsystem->SetExportSettings(GeneratedSection, TEXT("{\"start_at_origin\": 1}")).IsEmpty());
			TestTrue(TEXT("Text that is no JSON object is refused"), Subsystem->SetExportSettings(GeneratedSection, TEXT("true")).IsEmpty());
			TestFalse(TEXT("Refused calls change no export setting"), GeneratedSection->GetExportStartAtOrigin() || GeneratedSection->GetIncludeInBatchExport());
			const TSharedPtr<FJsonObject> ClearedExport = ParseJson(Subsystem->SetExportSettings(GeneratedSection, TEXT("{\"output_asset_path\": null}")));
			TestTrue(TEXT("A null path clears the output asset"), ClearedExport.IsValid() && ClearedExport->GetStringField(TEXT("output_asset")).IsEmpty()
				&& GeneratedSection->GetOutputAssetPath().IsEmpty());

			const TSharedPtr<FJsonObject> CapturedTargets = ParseJson(Subsystem->AddKeysFromGeneratedPose(GeneratedSection, {1}));
			TestTrue(TEXT("AddKeysFromGeneratedPose adds a key"), GetNumJsonEntries(CapturedTargets, TEXT("pose_keyframes")) == 3
				&& !CapturedTargets->GetBoolField(TEXT("control_rig_keyed")));
			TestTrue(TEXT("A new target outdates the animation"), GeneratedSection->GetNeedsRegenerate());

			// The test worker moves the root bone along X, so the captured root must sit where the generated one does.
			const TSharedPtr<FJsonObject> Generated = ParseJson(Subsystem->GetGeneratedBoneTransforms(GeneratedSection, {1}, {FName("root")}, true));
			const TArray<TSharedPtr<FJsonValue>>* FrameValues = nullptr;
			const FAnimGenOfflineTargetPoseKeyframe* CapturedPose = FindStoredPose(*GeneratedSection, 1);
			if (TestTrue(TEXT("The generated frame and the captured pose are readable"), CapturedPose && Generated.IsValid()
				&& Generated->TryGetArrayField(TEXT("frames"), FrameValues) && FrameValues && FrameValues->Num() == 1) && CapturedPose && FrameValues)
			{
				const TSharedPtr<FJsonObject>* FrameJson = nullptr;
				const TSharedPtr<FJsonObject>* BonesJson = nullptr;
				const TSharedPtr<FJsonObject>* RootJson = nullptr;
				const TSharedPtr<FJsonObject>* LocationJson = nullptr;
				if (TestTrue(TEXT("The generated root bone is reported"), (*FrameValues)[0]->TryGetObject(FrameJson) && FrameJson
					&& (*FrameJson)->TryGetObjectField(TEXT("bones"), BonesJson) && BonesJson && (*BonesJson)->TryGetObjectField(TEXT("root"), RootJson) && RootJson
					&& (*RootJson)->TryGetObjectField(TEXT("location"), LocationJson) && LocationJson) && LocationJson)
				{
					const FVector GeneratedRoot((*LocationJson)->GetNumberField(TEXT("x")), (*LocationJson)->GetNumberField(TEXT("y")), (*LocationJson)->GetNumberField(TEXT("z")));
					TestTrue(TEXT("The captured pose is the generated pose"), GetStoredBonePosition(*GeneratedSection, *CapturedPose, TEXT("root")).Equals(GeneratedRoot, 0.1));
				}
			}
			return true;
		}));
	return true;
}

namespace UE::AnimGenOffline::Tests::Scripting
{
	// The entry of an array of JSON objects whose field KeyName holds KeyValue, or null when there is none.
	TSharedPtr<FJsonObject> FindJsonEntry(const TSharedPtr<FJsonObject>& Json, const TCHAR* ArrayName, const TCHAR* KeyName, const FString& KeyValue)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Json.IsValid() || !Json->TryGetArrayField(ArrayName, Values) || !Values)
		{
			return nullptr;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			FString FoundValue;
			if (Value.IsValid() && Value->TryGetObject(Entry) && Entry && Entry->IsValid() && (*Entry)->TryGetStringField(KeyName, FoundValue)
				&& FoundValue == KeyValue)
			{
				return *Entry;
			}
		}
		return nullptr;
	}

	// The warning with a code in the status of a section, or null when the status does not list it.
	TSharedPtr<FJsonObject> FindStatusWarning(UAnimGenOfflineScriptingSubsystem& Subsystem, UAnimGenOfflineGeneratorSection* Section, const TCHAR* Code)
	{
		return FindJsonEntry(ParseJson(Subsystem.GetGenerationStatus(Section)), TEXT("warnings"), TEXT("code"), Code);
	}

	// Whether a result states its frame range in the three shared fields, with end_frame as the exclusive end of a section.
	bool HasSectionFrameRange(const TSharedPtr<FJsonObject>& Json)
	{
		const double EndFrame = GetJsonNumber(Json, TEXT("end_frame"));
		return Json.IsValid() && Json->HasField(TEXT("start_frame")) && EndFrame == GetJsonNumber(Json, TEXT("end_frame_exclusive"))
			&& GetJsonNumber(Json, TEXT("last_frame")) == EndFrame - 1.0 && EndFrame > GetJsonNumber(Json, TEXT("start_frame"));
	}
}

// 1. Create a character with the scripting test generator and verify DescribeSection states the frame range of the section.
// 2. Set section options and verify only the named options change, each call is one undo step that leaves the animation up to date, bad input is refused and a mixer target struct can be set and undone.
// 3. Set the auto key channels and verify the track keys exactly the listed channels in one undo step and refuses an unknown channel.
// 4. Verify the status warnings with codes: no path in Sequencer movement, a generator warning that names a channel, and ignored target transforms.
// 5. Register scripting info for a superclass of the generator, verify the generator finds it and a registration for no class or the base class is refused, and verify the reported skill, guide, choice fields, variation count and seed. A guide file under Saved/Automation is written and deleted.
// 6. Key a text channel by name, add a Generated Animation track on the binding by guid and by name with one undo step each, refuse bad bindings, and verify a section without a generator blocks generation.
// 7. The scripting info is unregistered on scope exit and the fixture tears down the sequence and the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingSectionOptionsTest, "Animation.AnimGenOffline.Core.Scripting.SectionOptions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingSectionOptionsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem || !TestNotNull(TEXT("The module is loaded"), Module) || !Module || !GEditor)
	{
		return false;
	}
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);

	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	ULevelSequence* LevelSequence = State->Sequence.IsValid() ? State->Sequence->GetLevelSequence() : nullptr;
	UMovieScene* MovieScene = State->Sequence.IsValid() ? State->Sequence->GetMovieScene() : nullptr;
	UAnimGenOfflineGeneratorTrack* Track = Section ? Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>() : nullptr;
	UAnimGenOfflineScriptingTestGenerator* Generator = Section ? Cast<UAnimGenOfflineScriptingTestGenerator>(Section->GetPoseGenerator()) : nullptr;
	if (!Section || !LevelSequence || !MovieScene || !Track || !Generator)
	{
		AddError(TEXT("The test character has no section, sequence, generator track or scripting test generator."));
		return false;
	}

	// The frame range of a section is stated the same way in every result.
	const TSharedPtr<FJsonObject> Description = ParseJson(Subsystem->DescribeSection(Section));
	TestTrue(TEXT("DescribeSection states the exclusive end and the last frame"), HasSectionFrameRange(Description));
	TestTrue(TEXT("The range covers the duration of the section"), FMath::IsNearlyEqual(
		GetJsonNumber(Description, TEXT("end_frame_exclusive")) - GetJsonNumber(Description, TEXT("start_frame")),
		GetJsonNumber(Description, TEXT("duration_seconds")) * GetJsonNumber(Description, TEXT("display_rate")), 0.01));
	TestTrue(TEXT("A character on the generation mesh has no pending mesh"), Description.IsValid() && Description->HasTypedField<EJson::Null>(TEXT("pending_character_mesh")));

	// Options: only the named ones change, in one undo step, and the animation stays up to date.
	Section->SetNeedsRegenerate(false);
	const TSharedPtr<FJsonObject> InitialOptions = ParseJson(Subsystem->SetSectionOptions(Section, TEXT("{}")));
	TestTrue(TEXT("A new section has the default options"), GetJsonBool(InitialOptions, TEXT("auto_generate_on_change"))
		&& GetJsonBool(InitialOptions, TEXT("show_foot_contacts")) && !GetJsonBool(InitialOptions, TEXT("show_retarget_debug"), true)
		&& GetJsonNumber(InitialOptions, TEXT("mixed_animation_priority")) == 0.0);
	const TSharedPtr<FJsonObject> ChangedOptions = ParseJson(Subsystem->SetSectionOptions(Section,
		TEXT("{\"auto_generate_on_change\": false, \"show_foot_contacts\": false, \"show_retarget_debug\": true, \"mixed_animation_priority\": 7}")));
	TestTrue(TEXT("The section holds the options that were set"),
		!Section->GetAutoGenerateOnChange() && !Section->ShouldShowFootContacts() && Section->ShouldShowRetargetDebug());
	TestTrue(TEXT("The result reports the options that were set"), !GetJsonBool(ChangedOptions, TEXT("auto_generate_on_change"), true)
		&& !GetJsonBool(ChangedOptions, TEXT("show_foot_contacts"), true) && GetJsonBool(ChangedOptions, TEXT("show_retarget_debug"))
		&& GetJsonNumber(ChangedOptions, TEXT("mixed_animation_priority")) == 7.0);
	TestEqual(TEXT("DescribeSection reports the same options"),
		GetJsonNumber(GetJsonObject(ParseJson(Subsystem->DescribeSection(Section)), TEXT("options")), TEXT("mixed_animation_priority")), 7.0);
	TestFalse(TEXT("Options do not outdate the animation"), Section->GetNeedsRegenerate());
	TestFalse(TEXT("SetSectionOptions leaves no transaction open"), GEditor->IsTransactionActive());

	const TSharedPtr<FJsonObject> OneOption = ParseJson(Subsystem->SetSectionOptions(Section, TEXT("{\"show_foot_contacts\": true}")));
	TestTrue(TEXT("A call changes only the option it names"), Section->ShouldShowFootContacts() && !Section->GetAutoGenerateOnChange()
		&& Section->ShouldShowRetargetDebug() && GetJsonNumber(OneOption, TEXT("mixed_animation_priority")) == 7.0);
	TestTrue(TEXT("The second call can be undone"), GEditor->UndoTransaction());
	TestFalse(TEXT("Undo takes back the one option of the second call"), Section->ShouldShowFootContacts());
	TestTrue(TEXT("The first call can be undone"), GEditor->UndoTransaction());
	TestTrue(TEXT("One undo takes back all four options of the first call"), Section->GetAutoGenerateOnChange() && Section->ShouldShowFootContacts()
		&& !Section->ShouldShowRetargetDebug()
		&& GetJsonNumber(GetJsonObject(ParseJson(Subsystem->DescribeSection(Section)), TEXT("options")), TEXT("mixed_animation_priority")) == 0.0);
	TestFalse(TEXT("The options a call returns pass back unchanged, the mixer target included"),
		Subsystem->SetSectionOptions(Section, Subsystem->SetSectionOptions(Section, TEXT("{}"))).IsEmpty());

	AddExpectedMessagePlain(TEXT("SetSectionOptions: the section is null"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A null section has no options"), Subsystem->SetSectionOptions(nullptr, TEXT("{}")).IsEmpty());
	AddExpectedMessagePlain(TEXT("there is no section option named show_feet"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("An unknown option is refused"), Subsystem->SetSectionOptions(Section, TEXT("{\"show_feet\": false}")).IsEmpty());
	AddExpectedMessagePlain(TEXT("show_foot_contacts expects true or false"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A flag of the wrong type is refused"), Subsystem->SetSectionOptions(Section, TEXT("{\"show_foot_contacts\": 0}")).IsEmpty());
	AddExpectedMessagePlain(TEXT("mixed_animation_priority expects a whole number"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A priority that is no whole number is refused"), Subsystem->SetSectionOptions(Section, TEXT("{\"mixed_animation_priority\": 1.5}")).IsEmpty());
	AddExpectedMessagePlain(TEXT("mixed_animation_target expects a JSON object"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A mixer target that is no object is refused"), Subsystem->SetSectionOptions(Section, TEXT("{\"mixed_animation_target\": 3}")).IsEmpty());
	AddExpectedMessagePlain(TEXT("OptionsJson is not a JSON object"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Text that is no JSON object is refused"), Subsystem->SetSectionOptions(Section, TEXT("not json")).IsEmpty());
	AddExpectedMessagePlain(TEXT("Add _structType"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Members for a mixer target whose struct has none are refused"),
		Subsystem->SetSectionOptions(Section, TEXT("{\"mixed_animation_target\": {\"Foo\": 1}}")).IsEmpty());
	TestTrue(TEXT("Refused calls change no option"), Section->ShouldShowFootContacts() && Section->GetAutoGenerateOnChange());

	// A mixer target of another struct type is named by _structType, reads back and leaves the animation up to date.
	const FString BusTargetPath = TEXT("/Script/MovieSceneAnimMixer.MovieSceneAnimBusTarget");
	const FString TargetTypeBefore = GetJsonString(GetJsonObject(ParseJson(Subsystem->SetSectionOptions(Section, TEXT("{}"))),
		TEXT("mixed_animation_target")), TEXT("_structType"));
	Section->SetNeedsRegenerate(false);
	const TSharedRef<FJsonObject> BusTarget = GetJsonObject(ParseJson(Subsystem->SetSectionOptions(Section, FString::Printf(
		TEXT("{\"mixed_animation_target\": {\"_structType\": \"%s\", \"BusName\": \"ScriptingTestBus\"}}"), *BusTargetPath))), TEXT("mixed_animation_target"));
	TestTrue(TEXT("The mixer target holds the struct type and the member that were set"),
		GetJsonString(BusTarget, TEXT("_structType")) == BusTargetPath && GetJsonString(BusTarget, TEXT("BusName")) == TEXT("ScriptingTestBus"));
	TestFalse(TEXT("A mixer target does not outdate the animation"), Section->GetNeedsRegenerate());
	TestTrue(TEXT("The mixer target can be undone"), GEditor->UndoTransaction());
	const TSharedRef<FJsonObject> TargetAfterUndo = GetJsonObject(ParseJson(Subsystem->SetSectionOptions(Section, TEXT("{}"))), TEXT("mixed_animation_target"));
	TestTrue(TEXT("Undo gives the mixer target the struct it held before"), TargetTypeBefore != BusTargetPath
		&& GetJsonString(TargetAfterUndo, TEXT("_structType")) == TargetTypeBefore && !TargetAfterUndo->HasField(TEXT("BusName")));

	// Auto key channels: exactly the listed channels are keyed automatically afterwards.
	const FName FullBodyId = GetFullBodyTargetChannelId();
	const FName LeftHandId = GetEffectorTargetChannelId(EAnimGenOfflineEffector::LeftHand);
	const FName HipsId = GetEffectorTargetChannelId(EAnimGenOfflineEffector::Hips);
	const TSharedPtr<FJsonObject> DescribedChannels = ParseJson(Subsystem->DescribeSection(Section));
	TestEqual(TEXT("The full body channel and the five effectors can be keyed automatically"), GetNumJsonEntries(DescribedChannels, TEXT("auto_key_channels")), 6);
	TestTrue(TEXT("A new track keys the full body channel automatically"), Track->ShouldAutoKeyChannel(FullBodyId)
		&& GetJsonBool(FindJsonEntry(DescribedChannels, TEXT("auto_key_channels"), TEXT("id"), FullBodyId.ToString()), TEXT("enabled")));
	TestEqual(TEXT("A channel is listed with the name Sequencer shows"),
		GetJsonString(FindJsonEntry(DescribedChannels, TEXT("auto_key_channels"), TEXT("id"), LeftHandId.ToString()), TEXT("display_name")), FString(TEXT("Left Hand")));

	Section->SetNeedsRegenerate(false);
	const TSharedPtr<FJsonObject> AutoKeyed = ParseJson(Subsystem->SetAutoKeyChannels(Section, {LeftHandId, HipsId}));
	TestTrue(TEXT("The track keys exactly the listed channels"), Track->ShouldAutoKeyChannel(LeftHandId) && Track->ShouldAutoKeyChannel(HipsId)
		&& !Track->ShouldAutoKeyChannel(FullBodyId) && !Track->ShouldAutoKeyChannel(GetEffectorTargetChannelId(EAnimGenOfflineEffector::RightHand)));
	TestTrue(TEXT("The result reports the channels"), GetJsonBool(AutoKeyed, TEXT("changed"))
		&& GetJsonBool(FindJsonEntry(AutoKeyed, TEXT("auto_key_channels"), TEXT("id"), HipsId.ToString()), TEXT("enabled"))
		&& !GetJsonBool(FindJsonEntry(AutoKeyed, TEXT("auto_key_channels"), TEXT("id"), FullBodyId.ToString()), TEXT("enabled"), true));
	TestFalse(TEXT("Auto key channels do not outdate the animation"), Section->GetNeedsRegenerate());
	TestFalse(TEXT("The same channels again change nothing"), GetJsonBool(ParseJson(Subsystem->SetAutoKeyChannels(Section, {HipsId, LeftHandId})), TEXT("changed"), true));
	TestTrue(TEXT("The auto key channels can be undone"), GEditor->UndoTransaction());
	TestTrue(TEXT("One undo restores every channel"), Track->ShouldAutoKeyChannel(FullBodyId) && !Track->ShouldAutoKeyChannel(LeftHandId)
		&& !Track->ShouldAutoKeyChannel(HipsId));
	AddExpectedMessagePlain(TEXT("is not a pose target channel"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("An unknown channel is refused"), Subsystem->SetAutoKeyChannels(Section, {LeftHandId, FName("NoSuchChannel")}).IsEmpty());
	TestTrue(TEXT("A refused call changes no channel"), Track->ShouldAutoKeyChannel(FullBodyId) && !Track->ShouldAutoKeyChannel(LeftHandId));
	TestFalse(TEXT("An empty list turns every channel off"), Subsystem->SetAutoKeyChannels(Section, {}).IsEmpty() || Track->ShouldAutoKeyChannel(FullBodyId));

	// Warnings: the character follows Sequencer and has neither a path nor transform keys, so it would stay in place.
	const TSharedPtr<FJsonObject> NoPathWarning = FindStatusWarning(*Subsystem, Section, TEXT("AnimGenOffline.NoPathInSequencerMode"));
	TestTrue(TEXT("A character without a path in Sequencer movement is warned about"), NoPathWarning.IsValid()
		&& !GetJsonBool(NoPathWarning, TEXT("blocks_generation"), true) && GetJsonString(NoPathWarning, TEXT("message")).Contains(TEXT("SetCharacterPath")));
	TestTrue(TEXT("Advice does not block the generation"), GetJsonBool(ParseJson(Subsystem->GetGenerationStatus(Section)), TEXT("can_generate")));
	TestTrue(TEXT("DescribeSection carries the same warning"), FindJsonEntry(GetJsonObject(ParseJson(Subsystem->DescribeSection(Section)), TEXT("generation")),
		TEXT("warnings"), TEXT("code"), TEXT("AnimGenOffline.NoPathInSequencerMode")).IsValid());
	// A warning of the generator that names a channel reports that channel and its key count, and only that channel has its text.
	FMovieSceneAudioTriggerChannel* WarningChannel = Generator->GetEffectorTargetChannel(EAnimGenOfflineEffector::LeftHand);
	if (TestNotNull(TEXT("The test generator has a left hand channel"), WarningChannel) && WarningChannel)
	{
		const FName WarningChannelName("LeftHandChannel");
		Generator->TestWarningChannelName = WarningChannelName;
		const TSharedPtr<FJsonObject> ChannelWarning = FindStatusWarning(*Subsystem, Section, TEXT("Test.ChannelWarning"));
		TestTrue(TEXT("A warning that names a channel reports the channel and its key count"), ChannelWarning.IsValid()
			&& GetJsonString(ChannelWarning, TEXT("channel")) == WarningChannelName.ToString()
			&& GetJsonNumber(ChannelWarning, TEXT("num_keys")) == static_cast<double>(WarningChannel->GetNumKeys()));
		TestTrue(TEXT("A warning about the whole section names no channel"), NoPathWarning.IsValid()
			&& NoPathWarning->HasTypedField<EJson::Null>(TEXT("channel")) && NoPathWarning->HasTypedField<EJson::Null>(TEXT("num_keys")));
		TestFalse(TEXT("The named channel has the warning text"), Section->GetChannelWarningText(WarningChannelName).IsEmpty());
		TestTrue(TEXT("Another channel has no warning text"), Section->GetChannelWarningText(FName("RightHandChannel")).IsEmpty());
		TestTrue(TEXT("No channel name finds no warning text"), Section->GetChannelWarningText(NAME_None).IsEmpty());
		Generator->TestWarningChannelName = NAME_None;
		TestFalse(TEXT("Without the warning the status no longer lists it"), FindStatusWarning(*Subsystem, Section, TEXT("Test.ChannelWarning")).IsValid());
		TestTrue(TEXT("Without the warning the channel has no warning text"), Section->GetChannelWarningText(WarningChannelName).IsEmpty());
	}

	// Target transform keys only steer generated movement, so in Sequencer movement the status says they are ignored.
	FMovieSceneAudioTriggerChannel* TransformChannel = Generator->GetTargetTransformChannel();
	if (TestNotNull(TEXT("The test generator has a target transform channel"), TransformChannel) && TransformChannel)
	{
		const FFrameNumber SectionStart = Section->GetInclusiveStartFrame();
		TransformChannel->GetData().UpdateOrAddKey(SectionStart + MovieScene->GetTickResolution().AsFrameNumber(0.25), true);
		TransformChannel->GetData().UpdateOrAddKey(SectionStart + MovieScene->GetTickResolution().AsFrameNumber(0.5), true);
		const TSharedPtr<FJsonObject> IgnoredWarning = FindStatusWarning(*Subsystem, Section, TEXT("AnimGenOffline.TargetTransformsIgnored"));
		TestTrue(TEXT("Target transform keys that Sequencer movement ignores are warned about"), IgnoredWarning.IsValid()
			&& !GetJsonBool(IgnoredWarning, TEXT("blocks_generation"), true) && GetJsonString(IgnoredWarning, TEXT("message")).Contains(TEXT("2 target transform keys")));
		Subsystem->SetMovementSource(Section, EAnimGenOfflineMovementSource::GeneratedAnimation);
		TestFalse(TEXT("Generated movement needs no path"), FindStatusWarning(*Subsystem, Section, TEXT("AnimGenOffline.NoPathInSequencerMode")).IsValid());
		TestFalse(TEXT("Target transforms that are used raise no warning"), FindStatusWarning(*Subsystem, Section, TEXT("AnimGenOffline.TargetTransformsIgnored")).IsValid());
		TransformChannel->Reset();
	}

	// The scripting info a generator plugin registers: skill and guide paths, and the properties that hold its variation count and seed.
	FAnimGenOfflineRegistry& Registry = Module->GetRegistry();
	const FName TextChannelName("TextChannel");
	FAnimGenOfflinePoseGeneratorScriptingInfo ScriptingInfo;
	ScriptingInfo.AgentSkillPath = TEXT("/Script/Test.TestSkill");
	ScriptingInfo.AgentGuidePath = TEXT("Test/Documentation/TestGuide.md");
	ScriptingInfo.VariationCountPropertyName = GET_MEMBER_NAME_CHECKED(UAnimGenOfflineScriptingTestGenerator, TestValue);
	ScriptingInfo.SeedPropertyName = GET_MEMBER_NAME_CHECKED(UAnimGenOfflineScriptingTestGenerator, TestSeed);
	Registry.RegisterPoseGeneratorScriptingInfo(UAnimGenOfflineMovementSourceTestGenerator::StaticClass(), ScriptingInfo);
	ON_SCOPE_EXIT
	{
		Registry.UnregisterPoseGeneratorScriptingInfo(UAnimGenOfflineMovementSourceTestGenerator::StaticClass());
	};
	const FAnimGenOfflinePoseGeneratorScriptingInfo* FoundInfo = Registry.FindPoseGeneratorScriptingInfo(UAnimGenOfflineScriptingTestGenerator::StaticClass());
	TestTrue(TEXT("A generator class finds the scripting info of its superclass"), FoundInfo && FoundInfo->AgentSkillPath == TEXT("/Script/Test.TestSkill")
		&& FoundInfo->AgentGuidePath == TEXT("Test/Documentation/TestGuide.md"));

	// Info for no class or for the base class would speak for every generator, so both registrations are refused with a log line.
	AddExpectedMessagePlain(TEXT("Scripting info was not registered"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
	Registry.RegisterPoseGeneratorScriptingInfo(nullptr, ScriptingInfo);
	Registry.RegisterPoseGeneratorScriptingInfo(UAnimGenOfflinePoseGenerator::StaticClass(), ScriptingInfo);
	TestNull(TEXT("A class above the registered one has no scripting info"), Registry.FindPoseGeneratorScriptingInfo(UAnimGenOfflineRegressionGenerator::StaticClass()));

	// The skill and the guide are reported as registered, with whether the class and the file they name exist.
	const TSharedRef<FJsonObject> MissingAgentInfo = MakeShared<FJsonObject>();
	UE::AnimGenOffline::Scripting::SectionHelpers::SetAgentInfoFields(*MissingAgentInfo, *UAnimGenOfflineScriptingTestGenerator::StaticClass());
	TestTrue(TEXT("A skill and a guide that do not exist are reported as registered and as missing"),
		GetJsonString(MissingAgentInfo, TEXT("agent_skill")) == TEXT("/Script/Test.TestSkill") && !GetJsonBool(MissingAgentInfo, TEXT("agent_skill_exists"), true)
		&& GetJsonString(MissingAgentInfo, TEXT("agent_guide")) == TEXT("Test/Documentation/TestGuide.md")
		&& !GetJsonBool(MissingAgentInfo, TEXT("agent_guide_exists"), true));
	ScriptingInfo.AgentSkillPath = UAnimGenOfflineScriptingTestGenerator::StaticClass()->GetPathName();
	ScriptingInfo.AgentGuidePath = TEXT("Experimental/Animation/AnimGenOffline/AnimGenOffline.uplugin");
	Registry.RegisterPoseGeneratorScriptingInfo(UAnimGenOfflineMovementSourceTestGenerator::StaticClass(), ScriptingInfo);
	const TSharedRef<FJsonObject> FoundAgentInfo = MakeShared<FJsonObject>();
	UE::AnimGenOffline::Scripting::SectionHelpers::SetAgentInfoFields(*FoundAgentInfo, *UAnimGenOfflineScriptingTestGenerator::StaticClass());
	TestTrue(TEXT("A loaded skill class and a guide file below the engine plugins directory are reported as existing"),
		GetJsonBool(FoundAgentInfo, TEXT("agent_skill_exists")) && GetJsonBool(FoundAgentInfo, TEXT("agent_guide_exists")));
	TestTrue(TEXT("The guide that exists is reported with its full path and the missing one with none"),
		FPaths::FileExists(GetJsonString(FoundAgentInfo, TEXT("agent_guide_file"))) && !FPaths::IsRelative(GetJsonString(FoundAgentInfo, TEXT("agent_guide_file")))
		&& GetJsonString(MissingAgentInfo, TEXT("agent_guide_file")).IsEmpty());

	// What a plugin registers for choosing between generators is reported as given, and as empty or null where the plugin says nothing.
	const TSharedRef<FJsonObject> UnstatedChoice = MakeShared<FJsonObject>();
	UE::AnimGenOffline::Scripting::SectionHelpers::SetGeneratorChoiceFields(*UnstatedChoice, *UAnimGenOfflineScriptingTestGenerator::StaticClass());
	TestTrue(TEXT("A plugin that says nothing about the choice gives an empty summary and null values"),
		GetJsonString(UnstatedChoice, TEXT("strengths")).IsEmpty() && IsJsonNull(UnstatedChoice, TEXT("recommended_max_duration_seconds"))
		&& IsJsonNull(UnstatedChoice, TEXT("follows_path")) && IsJsonNull(UnstatedChoice, TEXT("can_strafe")));
	ScriptingInfo.StrengthsSummary = TEXT("Test strengths");
	ScriptingInfo.RecommendedMaxDurationSeconds = 6.5;
	ScriptingInfo.bFollowsPath = true;
	ScriptingInfo.bCanStrafe = false;
	Registry.RegisterPoseGeneratorScriptingInfo(UAnimGenOfflineMovementSourceTestGenerator::StaticClass(), ScriptingInfo);
	const TSharedRef<FJsonObject> StatedChoice = MakeShared<FJsonObject>();
	UE::AnimGenOffline::Scripting::SectionHelpers::SetGeneratorChoiceFields(*StatedChoice, *UAnimGenOfflineScriptingTestGenerator::StaticClass());
	TestTrue(TEXT("The choice fields a plugin registers are reported as given"),
		GetJsonString(StatedChoice, TEXT("strengths")) == TEXT("Test strengths") && GetJsonNumber(StatedChoice, TEXT("recommended_max_duration_seconds")) == 6.5
		&& GetJsonBool(StatedChoice, TEXT("follows_path")) && StatedChoice->HasTypedField<EJson::Boolean>(TEXT("can_strafe"))
		&& !GetJsonBool(StatedChoice, TEXT("can_strafe"), true));
	const TSharedRef<FJsonObject> DescribedChoice = GetJsonObject(ParseJson(Subsystem->DescribeSection(Section)), TEXT("pose_generator"));
	TestTrue(TEXT("DescribeSection reports the choice fields with the pose generator"),
		GetJsonString(DescribedChoice, TEXT("strengths")) == TEXT("Test strengths") && GetJsonNumber(DescribedChoice, TEXT("recommended_max_duration_seconds")) == 6.5);

	// The guide of a generator plugin of the project lies below the project plugins directory. A second directory stands in for it.
	{
		using UE::AnimGenOffline::Scripting::SectionHelpers::FindAgentGuideFile;
		const FString GuideDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation"), TEXT("AnimGenOfflineAgentGuide")));
		const FString GuidePath = TEXT("TestPlugin/Documentation/TestGuide.md");
		const FString GuideFile = FPaths::Combine(GuideDirectory, GuidePath);
		ON_SCOPE_EXIT
		{
			IFileManager::Get().DeleteDirectory(*GuideDirectory, false, true);
		};
		if (TestTrue(TEXT("The guide file of the test is written"), FFileHelper::SaveStringToFile(FStringView(TEXT("Test guide")), *GuideFile)))
		{
			const FString BothDirectories[] = {FPaths::EnginePluginsDir(), GuideDirectory};
			const FString EngineDirectory[] = {FPaths::EnginePluginsDir()};
			TestTrue(TEXT("A guide below the second plugin directory is found with its full path"),
				FPaths::IsSamePath(FindAgentGuideFile(GuidePath, BothDirectories), GuideFile));
			TestTrue(TEXT("The same guide is missing when only the engine plugins directory is searched"),
				FindAgentGuideFile(GuidePath, EngineDirectory).IsEmpty());
			TestTrue(TEXT("A guide path that leaves the plugin directory names no guide"),
				FindAgentGuideFile(TEXT("TestPlugin/../TestPlugin/Documentation/TestGuide.md"), BothDirectories).IsEmpty());
			TestTrue(TEXT("A guide path that is not relative names no guide"), FindAgentGuideFile(GuideFile, BothDirectories).IsEmpty());
		}
	}

	// The variation count hook: the registered property is reported with the value it has on the generator that is asked about.
	const TSharedRef<FJsonObject> DescribedGenerator = GetJsonObject(ParseJson(Subsystem->DescribeSection(Section)), TEXT("pose_generator"));
	TestTrue(TEXT("DescribeSection reports the variation count property and its value"),
		GetJsonString(DescribedGenerator, TEXT("variation_count_property")) == TEXT("TestValue")
		&& GetJsonNumber(DescribedGenerator, TEXT("variation_count")) == static_cast<double>(Generator->TestValue));
	TestFalse(TEXT("The variation count is set like any generator property"), Subsystem->SetPoseGeneratorProperties(Section, TEXT("{\"TestValue\": 3}")).IsEmpty());
	TestEqual(TEXT("DescribeSection reports the new variation count"),
		GetJsonNumber(GetJsonObject(ParseJson(Subsystem->DescribeSection(Section)), TEXT("pose_generator")), TEXT("variation_count")), 3.0);
	const UAnimGenOfflineScriptingTestGenerator* DefaultTestGenerator = GetDefault<UAnimGenOfflineScriptingTestGenerator>();
	const UAnimGenOfflineRegressionGenerator* DefaultPlainGenerator = GetDefault<UAnimGenOfflineRegressionGenerator>();
	if (TestTrue(TEXT("The test generator classes have default objects"), DefaultTestGenerator && DefaultPlainGenerator)
		&& DefaultTestGenerator && DefaultPlainGenerator)
	{
		const TSharedRef<FJsonObject> ClassCount = MakeShared<FJsonObject>();
		const TSharedRef<FJsonObject> PlainCount = MakeShared<FJsonObject>();
		UE::AnimGenOffline::Scripting::SectionHelpers::SetVariationCountFields(*ClassCount, *DefaultTestGenerator);
		UE::AnimGenOffline::Scripting::SectionHelpers::SetVariationCountFields(*PlainCount, *DefaultPlainGenerator);
		TestTrue(TEXT("A class is listed with the variation count a new generator starts with"),
			GetJsonString(ClassCount, TEXT("variation_count_property")) == TEXT("TestValue")
			&& GetJsonNumber(ClassCount, TEXT("variation_count")) == static_cast<double>(DefaultTestGenerator->TestValue));
		TestTrue(TEXT("A generator without the hook makes one animation"),
			GetJsonString(PlainCount, TEXT("variation_count_property")).IsEmpty() && GetJsonNumber(PlainCount, TEXT("variation_count")) == 1.0);

		// The seed hook: a class lists the seed a new generator starts with, a generator without the hook lists no seed.
		const TSharedRef<FJsonObject> ClassSeed = MakeShared<FJsonObject>();
		const TSharedRef<FJsonObject> PlainSeed = MakeShared<FJsonObject>();
		UE::AnimGenOffline::Scripting::SectionHelpers::SetSeedFields(*ClassSeed, *DefaultTestGenerator);
		UE::AnimGenOffline::Scripting::SectionHelpers::SetSeedFields(*PlainSeed, *DefaultPlainGenerator);
		TestTrue(TEXT("A class is listed with its seed property and the seed a new generator starts with"),
			GetJsonString(ClassSeed, TEXT("seed_property")) == TEXT("TestSeed") && GetJsonNumber(ClassSeed, TEXT("seed")) == 7.0);
		TestTrue(TEXT("A generator without the seed hook lists no seed property and a null seed"),
			GetJsonString(PlainSeed, TEXT("seed_property")).IsEmpty() && PlainSeed->HasTypedField<EJson::Null>(TEXT("seed")));
	}

	// The seed is reported on the section generator and set like any generator property under the name it reports.
	TestTrue(TEXT("DescribeSection reports the seed property and its value"),
		GetJsonString(GetJsonObject(ParseJson(Subsystem->DescribeSection(Section)), TEXT("pose_generator")), TEXT("seed_property")) == TEXT("TestSeed"));
	TestFalse(TEXT("The seed is set through the property it names"), Subsystem->SetPoseGeneratorProperties(Section, TEXT("{\"TestSeed\": 42}")).IsEmpty());
	TestEqual(TEXT("DescribeSection reports the new seed"),
		GetJsonNumber(GetJsonObject(ParseJson(Subsystem->DescribeSection(Section)), TEXT("pose_generator")), TEXT("seed")), 42.0);
	{
		FAnimGenOfflinePoseGeneratorScriptingInfo NameSeedInfo = ScriptingInfo;
		NameSeedInfo.SeedPropertyName = GET_MEMBER_NAME_CHECKED(UAnimGenOfflineScriptingTestGenerator, TestName);
		Registry.RegisterPoseGeneratorScriptingInfo(UAnimGenOfflineMovementSourceTestGenerator::StaticClass(), NameSeedInfo);
		const TSharedRef<FJsonObject> NameSeedGenerator = GetJsonObject(ParseJson(Subsystem->DescribeSection(Section)), TEXT("pose_generator"));
		TestTrue(TEXT("A seed property that holds no whole number is reported as no seed"),
			GetJsonString(NameSeedGenerator, TEXT("seed_property")).IsEmpty() && NameSeedGenerator->HasTypedField<EJson::Null>(TEXT("seed")));
		Registry.RegisterPoseGeneratorScriptingInfo(UAnimGenOfflineMovementSourceTestGenerator::StaticClass(), ScriptingInfo);
	}

	// A text channel the generator registers itself is keyed by name. A text property of the generator is nothing the channel knows of.
	TestFalse(TEXT("The text channel is keyed"), Subsystem->SetTextChannelKeys(Section, TextChannelName, {0}, {TEXT("walk")}).IsEmpty());
	Generator->AnimDescriptionOverride = TEXT("run");
	const TSharedPtr<FJsonObject> TextChannelJson = FindJsonEntry(ParseJson(Subsystem->DescribeSection(Section)), TEXT("channels"), TEXT("name"), TextChannelName.ToString());
	TestTrue(TEXT("A text channel lists its key and no override fields"), TextChannelJson.IsValid() && GetNumJsonEntries(TextChannelJson, TEXT("values")) == 1
		&& !TextChannelJson->HasField(TEXT("is_overridden")) && !TextChannelJson->HasField(TEXT("overridden_by_property")));
	TestFalse(TEXT("A generator without the shared anim description raises no ignored keys notice"),
		FindStatusWarning(*Subsystem, Section, TEXT("AnimGenOffline.AnimDescriptionKeysIgnored")).IsValid());
	Generator->AnimDescriptionOverride.Reset();

	// A Generated Animation track on an existing binding, as the add track menu of the binding adds it.
	const FGuid BindingGuid = Section->GetBindingGuid();
	const FMovieSceneBinding* Binding = MovieScene->FindBinding(BindingGuid);
	const int32 NumTracksBefore = Binding ? Binding->GetTracks().Num() : INDEX_NONE;
	UAnimGenOfflineGeneratorSection* AddedSection = Subsystem->AddGeneratedAnimationTrack(LevelSequence,
		BindingGuid.ToString(EGuidFormats::DigitsWithHyphens), UAnimGenOfflineScriptingTestGenerator::StaticClass());
	if (TestNotNull(TEXT("AddGeneratedAnimationTrack returns the new section"), AddedSection) && AddedSection)
	{
		const TRange<FFrameNumber> PlaybackRange = MovieScene->GetPlaybackRange();
		const FFrameNumber ExpectedStart = PlaybackRange.IsEmpty() || PlaybackRange.IsDegenerate() ? FFrameNumber(0) : PlaybackRange.GetLowerBoundValue();
		const UAnimGenOfflinePoseGenerator* AddedGenerator = AddedSection->GetPoseGenerator();
		Binding = MovieScene->FindBinding(BindingGuid);
		TestTrue(TEXT("The section is on a new track of the binding"), AddedSection != Section && AddedSection->GetBindingGuid() == BindingGuid
			&& AddedSection->GetTypedOuter<UAnimGenOfflineGeneratorTrack>() != Track && Binding && Binding->GetTracks().Num() == NumTracksBefore + 1);
		TestTrue(TEXT("The section lasts five seconds from the playback start"), AddedSection->HasStartFrame() && AddedSection->HasEndFrame()
			&& AddedSection->GetInclusiveStartFrame() == ExpectedStart
			&& AddedSection->GetExclusiveEndFrame() == ExpectedStart + MovieScene->GetTickResolution().AsFrameNumber(DefaultGeneratorSectionDurationSeconds));
		TestTrue(TEXT("The section has a generator of the class that was asked for"),
			AddedGenerator && AddedGenerator->GetClass() == UAnimGenOfflineScriptingTestGenerator::StaticClass());
		TestFalse(TEXT("AddGeneratedAnimationTrack leaves no transaction open"), GEditor->IsTransactionActive());
		TestTrue(TEXT("The new track can be undone"), GEditor->UndoTransaction());
		Binding = MovieScene->FindBinding(BindingGuid);
		TestTrue(TEXT("One undo removes the track with its section"), Binding && Binding->GetTracks().Num() == NumTracksBefore);
	}
	FString BindingName = MovieScene->GetObjectDisplayName(BindingGuid).ToString();
	if (BindingName.IsEmpty())
	{
		// A binding without a display name gets one here, so the lookup by name is never passed over.
		BindingName = TEXT("Scripting Test Character");
		MovieScene->SetObjectDisplayName(BindingGuid, FText::FromString(BindingName));
	}
	const UAnimGenOfflineGeneratorSection* NamedSection = Subsystem->AddGeneratedAnimationTrack(LevelSequence, BindingName,
		UAnimGenOfflineScriptingTestGenerator::StaticClass());
	TestTrue(TEXT("A binding is also found by its display name"), NamedSection && NamedSection->GetBindingGuid() == BindingGuid);
	TestTrue(TEXT("The track added by name can be undone"), NamedSection && GEditor->UndoTransaction());

	AddExpectedMessagePlain(TEXT("AddGeneratedAnimationTrack: the level sequence is null"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("A null sequence gets no track"),
		Subsystem->AddGeneratedAnimationTrack(nullptr, BindingGuid.ToString(), UAnimGenOfflineScriptingTestGenerator::StaticClass()));
	AddExpectedMessagePlain(TEXT("no object binding with the guid or the display name No Such Binding For Scripting Tests"), ELogVerbosity::Error,
		EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("An unknown binding gets no track"),
		Subsystem->AddGeneratedAnimationTrack(LevelSequence, TEXT("No Such Binding For Scripting Tests"), UAnimGenOfflineScriptingTestGenerator::StaticClass()));
	AddExpectedMessagePlain(TEXT("which cannot take a Generated Animation track"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	const FGuid ObjectBindingGuid = MovieScene->AddPossessable(TEXT("Scripting test object"), UObject::StaticClass());
	TestNull(TEXT("A binding that is neither an actor nor a skeletal mesh component gets no track"), Subsystem->AddGeneratedAnimationTrack(LevelSequence,
		ObjectBindingGuid.ToString(EGuidFormats::DigitsWithHyphens), UAnimGenOfflineScriptingTestGenerator::StaticClass()));
	MovieScene->RemovePossessable(ObjectBindingGuid);
	Binding = MovieScene->FindBinding(BindingGuid);
	TestTrue(TEXT("Refused calls add no track"), Binding && Binding->GetTracks().Num() == NumTracksBefore);

	// A section without a pose generator says so with a blocking warning that has a code.
	TestTrue(TEXT("The pose generator is removed"), IsJsonNull(ParseJson(Subsystem->SetPoseGenerator(Section, nullptr)), TEXT("pose_generator")));
	const TSharedPtr<FJsonObject> EmptyStatus = ParseJson(Subsystem->GetGenerationStatus(Section));
	const TSharedRef<FJsonObject> NoGeneratorWarning = GetJsonArrayObject(EmptyStatus, TEXT("warnings"), 0);
	TestTrue(TEXT("A section without a pose generator reports a blocking warning"),
		GetJsonString(NoGeneratorWarning, TEXT("code")) == TEXT("AnimGenOffline.NoPoseGenerator") && GetJsonBool(NoGeneratorWarning, TEXT("blocks_generation"))
		&& !GetJsonBool(EmptyStatus, TEXT("can_generate"), true));
	TestEqual(TEXT("A section without a pose generator lists no auto key channels"),
		GetNumJsonEntries(ParseJson(Subsystem->DescribeSection(Section)), TEXT("auto_key_channels")), 0);
	return true;
}

// 1. Create a character with the scripting test generator and verify paths beyond the limits of the waypoint, straight and circular generators are refused by every function, with no change and no undo step.
// 2. Verify a trajectory generator whose run fails is rolled back and leaves the character attached to nothing, and SetCharacterPath refuses a speed up time beyond the limit.
// 3. Add target keys of every kind and verify a path that ends the section before them is refused unless it clears them, which removes the keys and reports their frames.
// 4. Verify the path warnings in Sequencer and generated movement, also for a second character whose generated root motion is keyed onto its transform track.
// 5. Move the section, change its length and set its duration, and verify only a move takes the attachment and rail keys along, ranges over the limits are refused and a path shared with a second section stays.
// 6. The fixture removes the spline actors the paths spawned, closes the sequence and resets the undo history on teardown.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingSectionPathsTest, "Animation.AnimGenOffline.Core.Scripting.SectionPaths",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingSectionPathsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem || !GEditor)
	{
		return false;
	}
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);

	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	UMovieScene* MovieScene = State->Sequence.IsValid() ? State->Sequence->GetMovieScene() : nullptr;
	UAnimGenOfflinePoseGenerator* Generator = Section ? Section->GetPoseGenerator() : nullptr;
	if (!Section || !MovieScene || !Generator)
	{
		AddError(TEXT("The test character has no section, movie scene or pose generator."));
		return false;
	}

	// A path beyond the limits is refused before anything is built, through the properties as through SetCharacterPath.
	const TRange<FFrameNumber> InitialRange = Section->GetRange();
	const FString FarWaypoints = TEXT("{\"Waypoints\": [{\"X\": 0, \"Y\": 0, \"Z\": 0}, {\"X\": 1000000000, \"Y\": 0, \"Z\": 0}]}");
	const FString LongWaypoints = TEXT("{\"Waypoints\": [{\"X\": -900000, \"Y\": 0, \"Z\": 0}, {\"X\": 900000, \"Y\": 0, \"Z\": 0}]}");
	// A message counts for the first expectation it matches, so the reason of the Straight and Circular refusals further down comes first.
	AddExpectedMessagePlain(TEXT("A trajectory may take at most"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 3);
	AddExpectedMessagePlain(TEXT("cannot build this path"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 4);
	TestTrue(TEXT("A waypoint a billion cm away is refused by GenerateTrajectory"),
		Subsystem->GenerateTrajectory(Section, UAnimGenOfflineWaypointTrajectoryGenerator::StaticClass(), FarWaypoints).IsEmpty());
	TestTrue(TEXT("A path longer than the limit is refused by GenerateTrajectory"),
		Subsystem->GenerateTrajectory(Section, UAnimGenOfflineWaypointTrajectoryGenerator::StaticClass(), LongWaypoints).IsEmpty());
	TestTrue(TEXT("A refused trajectory leaves the section as it was"), Section->GetTrajectoryGenerator() == nullptr && Section->GetRange() == InitialRange);
	TestNotNull(TEXT("The waypoint generator is set"), Subsystem->SetTrajectoryGenerator(Section, UAnimGenOfflineWaypointTrajectoryGenerator::StaticClass()));
	TestTrue(TEXT("A waypoint a billion cm away is refused by SetTrajectoryGeneratorProperties"),
		Subsystem->SetTrajectoryGeneratorProperties(Section, FarWaypoints).IsEmpty());
	TestEqual(TEXT("The refused waypoints are not stored"),
		GetNumJsonEntries(GetJsonObject(ParseJson(Subsystem->GetTrajectoryGeneratorProperties(Section)), TEXT("properties")), TEXT("Waypoints")), 0);
	AddExpectedMessagePlain(TEXT("A path may be at most"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("SetCharacterPath refuses a path longer than the limit"),
		Subsystem->SetCharacterPath(Section, {FVector(-900000.0, 0.0, 0.0), FVector(900000.0, 0.0, 0.0)}, 100.0f).IsEmpty());
	TestNull(TEXT("The trajectory generator is removed again"), Subsystem->SetTrajectoryGenerator(Section, nullptr));

	// The Straight and Circular generators have limits too, which hold before the section changes whichever function reaches them.
	UTransactor* Transactor = GEditor->Trans;
	if (!TestNotNull(TEXT("The editor has an undo buffer"), Transactor) || !Transactor)
	{
		return false;
	}
	const FGuid PathBindingGuid = Section->GetBindingGuid();
	const int32 NumPossessablesBefore = MovieScene->GetPossessableCount();
	const UMovieScene3DAttachTrack* AttachTrackBefore = FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DAttachTrack>(MovieScene, PathBindingGuid);
	const auto IsSectionUntouched = [Section, MovieScene, Transactor, PathBindingGuid, NumPossessablesBefore, AttachTrackBefore, InitialRange](const FGuid& NewestTransaction)
		{
			return Section->GetRange() == InitialRange && MovieScene->GetPossessableCount() == NumPossessablesBefore
				&& FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DAttachTrack>(MovieScene, PathBindingGuid) == AttachTrackBefore
				&& Transactor->GetUndoContext(false).TransactionId == NewestTransaction && !GEditor->IsTransactionActive();
		};
	FGuid NewestTransaction = Transactor->GetUndoContext(false).TransactionId;
	TestTrue(TEXT("A straight trajectory longer than the limit is refused by GenerateTrajectory"), Subsystem->GenerateTrajectory(Section,
		UAnimGenOfflineStraightTrajectoryGenerator::StaticClass(),
		TEXT("{\"Mode\": \"Duration\", \"Duration\": 5000, \"SpeedProfile\": {\"Speed\": 100}}")).IsEmpty());
	TestTrue(TEXT("A circle longer than the limit is refused by GenerateTrajectory"), Subsystem->GenerateTrajectory(Section,
		UAnimGenOfflineCircularTrajectoryGenerator::StaticClass(), TEXT("{\"Radius\": 1000000, \"ArcAngle\": 360}")).IsEmpty());
	TestTrue(TEXT("The refused trajectories leave no generator, no spline actor and no undo step"),
		Section->GetTrajectoryGenerator() == nullptr && IsSectionUntouched(NewestTransaction));

	const UAnimGenOfflineTrajectoryGenerator* StraightGenerator = Subsystem->SetTrajectoryGenerator(Section, UAnimGenOfflineStraightTrajectoryGenerator::StaticClass());
	const double DurationBefore = GetJsonNumber(GetJsonObject(ParseJson(Subsystem->GetTrajectoryGeneratorProperties(Section)), TEXT("properties")), TEXT("Duration"));
	NewestTransaction = Transactor->GetUndoContext(false).TransactionId;
	TestTrue(TEXT("A duration beyond the limit is refused by SetTrajectoryGeneratorProperties"),
		Subsystem->SetTrajectoryGeneratorProperties(Section, TEXT("{\"Mode\": \"Duration\", \"Duration\": 5000}")).IsEmpty());
	TestTrue(TEXT("The same duration is refused by GenerateTrajectory for the generator the section has"),
		Subsystem->GenerateTrajectory(Section, nullptr, TEXT("{\"Mode\": \"Duration\", \"Duration\": 5000}")).IsEmpty());
	TestTrue(TEXT("The refused values leave the generator and its properties as they were"), StraightGenerator
		&& Section->GetTrajectoryGenerator() == StraightGenerator && DurationBefore > 0.0 && IsSectionUntouched(NewestTransaction)
		&& GetJsonNumber(GetJsonObject(ParseJson(Subsystem->GetTrajectoryGeneratorProperties(Section)), TEXT("properties")), TEXT("Duration")) == DurationBefore);
	TestNull(TEXT("The straight generator is removed again"), Subsystem->SetTrajectoryGenerator(Section, nullptr));

	// A generator that passes every check can still fail once it runs, after the first write. The call is then rolled back.
	NewestTransaction = Transactor->GetUndoContext(false).TransactionId;
	AddExpectedMessagePlain(TEXT("The call was undone, so nothing changed"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A trajectory generator that passes the checks fails when it runs"), Subsystem->GenerateTrajectory(Section,
		UAnimGenOfflineScriptingFailingTrajectoryGenerator::StaticClass(), FString()).IsEmpty());
	TestTrue(TEXT("The failed run leaves no generator, no spline actor and no undo step"),
		Section->GetTrajectoryGenerator() == nullptr && IsSectionUntouched(NewestTransaction));

	// The failed run attached the character to its spline actor, which the undo removed. The character must have let go of it.
	const TSharedPtr<ISequencer> PathSequencer = State->Sequence.IsValid() ? State->Sequence->GetSequencer() : nullptr;
	int32 NumBoundCharacters = 0;
	int32 NumAttachedCharacters = 0;
	if (PathSequencer.IsValid())
	{
		for (const TWeakObjectPtr<UObject>& WeakObject : PathSequencer->FindBoundObjects(PathBindingGuid, PathSequencer->GetFocusedTemplateID()))
		{
			const AActor* BoundActor = Cast<AActor>(WeakObject.Get());
			const USceneComponent* RootComponent = BoundActor ? BoundActor->GetRootComponent() : nullptr;
			if (RootComponent)
			{
				++NumBoundCharacters;
				NumAttachedCharacters += RootComponent->GetAttachParent() ? 1 : 0;
			}
		}
	}
	TestTrue(TEXT("The character is attached to nothing that the undone run made"), NumBoundCharacters > 0 && NumAttachedCharacters == 0);

	// SetCharacterPath asks the generator for its limits before it changes anything.
	NewestTransaction = Transactor->GetUndoContext(false).TransactionId;
	AddExpectedMessagePlain(TEXT("at most 3600 seconds each"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("SetCharacterPath refuses a time to speed up beyond the limit"),
		Subsystem->SetCharacterPath(Section, {FVector::ZeroVector, FVector(500.0, 0.0, 0.0)}, 138.889f, true, 0.0f, 50.0f, 4000.0f).IsEmpty());
	TestTrue(TEXT("The refused path leaves no spline actor, no undo step and no change"), IsSectionUntouched(NewestTransaction));

	// Targets of every kind, then a path that ends the section before two of them.
	Subsystem->SetMovementSource(Section, EAnimGenOfflineMovementSource::GeneratedAnimation);
	TestFalse(TEXT("Target transform keys are added"),
		Subsystem->AddTargetLocationKeys(Section, {10, 20}, {FVector::ZeroVector, FVector(50.0, 0.0, 0.0)}, {0.0f, 0.0f}).IsEmpty());
	TestFalse(TEXT("A full body key is added"), Subsystem->AddTargetPoseKeys(Section, {60}).IsEmpty());
	TestFalse(TEXT("An effector key is added"), Subsystem->AddEffectorTargetKeys(Section, {EAnimGenOfflineEffector::LeftHand}, {120}).IsEmpty());
	TestEqual(TEXT("Both pose keys have a stored pose"), Section->GetTargetPoseData().PoseKeyframes.Num(), 2);

	const TArray<FVector> PathPoints = {FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0)};
	AddExpectedMessagePlain(TEXT("target keys lie behind that"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A path that would end the section before its target keys is refused"),
		Subsystem->SetCharacterPath(Section, PathPoints, 100.0f, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false).IsEmpty());
	TestEqual(TEXT("The refused path removes no target"), Section->GetTargetPoseData().PoseKeyframes.Num(), 2);

	const TSharedPtr<FJsonObject> ClearedPath = ParseJson(Subsystem->SetCharacterPath(Section, PathPoints, 100.0f, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true));
	if (TestTrue(TEXT("The same path is set when it clears the target keys"), ClearedPath.IsValid()) && ClearedPath.IsValid())
	{
		const TArray<TSharedPtr<FJsonValue>>* PoseFrames = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* TransformFrames = nullptr;
		TestEqual(TEXT("Two target transform keys, the full body key and the effector key are reported as removed"),
			GetJsonNumber(ClearedPath, TEXT("num_removed_target_keys")), 4.0);
		TestEqual(TEXT("A character without a Control Rig has no rig keys to remove"), GetJsonNumber(ClearedPath, TEXT("num_removed_control_rig_keys")), 0.0);
		TestTrue(TEXT("The frames of the removed pose targets are listed"), ClearedPath->TryGetArrayField(TEXT("removed_pose_target_frames"), PoseFrames)
			&& PoseFrames && PoseFrames->Num() == 2 && (*PoseFrames)[0]->AsNumber() == 60.0 && (*PoseFrames)[1]->AsNumber() == 120.0);
		TestTrue(TEXT("The frames of the removed target transforms are listed"), ClearedPath->TryGetArrayField(TEXT("removed_transform_target_frames"), TransformFrames)
			&& TransformFrames && TransformFrames->Num() == 2 && (*TransformFrames)[0]->AsNumber() == 10.0 && (*TransformFrames)[1]->AsNumber() == 20.0);
		TestTrue(TEXT("The path result states the frame range"), HasSectionFrameRange(ClearedPath));
		TestTrue(TEXT("The path result says which rate its numbers use"), GetJsonString(ClearedPath, TEXT("frame_rate_is")) == TEXT("model")
			&& GetJsonNumber(ClearedPath, TEXT("model_frame_rate")) == GetJsonNumber(ClearedPath, TEXT("frame_rate"))
			&& GetJsonNumber(ClearedPath, TEXT("model_frame_rate")) == Generator->GetModelFrameRate().AsDecimal()
			&& GetJsonNumber(ClearedPath, TEXT("display_rate")) == MovieScene->GetDisplayRate().AsDecimal()
			&& GetJsonNumber(ClearedPath, TEXT("num_model_frames")) == GetJsonNumber(ClearedPath, TEXT("num_frames"))
			&& GetJsonNumber(ClearedPath, TEXT("num_model_frames")) > 1.0);
		// The length is measured between the frames of the section, so it misses the travel of the last frame.
		AddInfo(FString::Printf(TEXT("The cleared path lasts %.3f seconds over %.2f cm"), GetJsonNumber(ClearedPath, TEXT("duration_seconds")),
			GetJsonNumber(ClearedPath, TEXT("path_length"))));
		TestTrue(TEXT("The path lasts one second at 100 cm per second"), FMath::IsNearlyEqual(GetJsonNumber(ClearedPath, TEXT("duration_seconds")), 1.0, 0.05)
			&& FMath::IsNearlyEqual(GetJsonNumber(ClearedPath, TEXT("path_length")), 100.0, 4.0));
		TestEqual(TEXT("The section follows the path"), GetJsonString(ClearedPath, TEXT("movement_source")), FString(TEXT("Sequencer")));
	}
	const FMovieSceneAudioTriggerChannel* PoseChannel = Generator->GetTargetPoseChannel();
	const FMovieSceneAudioTriggerChannel* HandChannel = Generator->GetEffectorTargetChannel(EAnimGenOfflineEffector::LeftHand);
	const FMovieSceneAudioTriggerChannel* TransformChannel = Generator->GetTargetTransformChannel();
	TestTrue(TEXT("The stored targets are gone"), Section->GetTargetPoseData().PoseKeyframes.IsEmpty() && Section->GetTargetPoseData().TransformKeyframes.IsEmpty());
	TestTrue(TEXT("The keys on the target channels are gone"), PoseChannel && HandChannel && TransformChannel && PoseChannel->GetNumKeys() == 0
		&& HandChannel->GetNumKeys() == 0 && TransformChannel->GetNumKeys() == 0);
	TestFalse(TEXT("A character with a path is not warned about standing still"),
		FindStatusWarning(*Subsystem, Section, TEXT("AnimGenOffline.NoPathInSequencerMode")).IsValid());

	// In generated movement the generator moves the character itself, so a path it has is reported as ignored, and only then.
	TestFalse(TEXT("A path the character follows is not reported as ignored"),
		FindStatusWarning(*Subsystem, Section, TEXT("AnimGenOffline.PathIgnoredInGeneratedMode")).IsValid());
	if (TestTrue(TEXT("The test generator can choose its movement source"), Generator->GetSupportsMovementSource()))
	{
		Subsystem->SetMovementSource(Section, EAnimGenOfflineMovementSource::GeneratedAnimation);
		const TSharedPtr<FJsonObject> IgnoredPath = FindStatusWarning(*Subsystem, Section, TEXT("AnimGenOffline.PathIgnoredInGeneratedMode"));
		TestTrue(TEXT("A path in generated movement is reported as ignored and never blocks"), IgnoredPath.IsValid()
			&& !GetJsonBool(IgnoredPath, TEXT("blocks_generation"), true) && GetJsonString(IgnoredPath, TEXT("message")).Contains(TEXT("SetMovementSource with Sequencer")));
		Subsystem->SetMovementSource(Section, EAnimGenOfflineMovementSource::Sequencer);
		TestFalse(TEXT("Back in Sequencer movement the path is followed and not reported"),
			FindStatusWarning(*Subsystem, Section, TEXT("AnimGenOffline.PathIgnoredInGeneratedMode")).IsValid());
	}

	// A generation that moves a character without a path keys its root motion onto the transform track, which is no path.
	ULevelSequence* PathLevelSequence = State->Sequence.IsValid() ? State->Sequence->GetLevelSequence() : nullptr;
	const TSharedPtr<ISequencer> MovedSequencer = State->Sequence.IsValid() ? State->Sequence->GetSequencer() : nullptr;
	UAnimGenOfflineGeneratorSection* MovedSection = PathLevelSequence ? Subsystem->AddCharacter(PathLevelSequence, nullptr, Generator->GetClass(),
		EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Enabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr) : nullptr;
	if (TestNotNull(TEXT("A character without a path is added"), MovedSection) && MovedSection
		&& TestTrue(TEXT("The test sequence has a Sequencer"), MovedSequencer.IsValid()) && MovedSequencer.IsValid())
	{
		Subsystem->SetMovementSource(MovedSection, EAnimGenOfflineMovementSource::GeneratedAnimation);
		TestFalse(TEXT("Generated movement without a path raises no ignored path warning"),
			FindStatusWarning(*Subsystem, MovedSection, TEXT("AnimGenOffline.PathIgnoredInGeneratedMode")).IsValid());
		const UAnimGenOfflineGeneratorTrack* MovedTrack = MovedSection->GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
		TestTrue(TEXT("The character has a single transform track and no generated one"), MovedTrack && !MovedTrack->GeneratedTransformTrack);

		// Transform keys a user authored over the section are a path the generated movement ignores.
		UMovieScene3DTransformTrack* MovedTransformTrack = FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DTransformTrack>(MovieScene, MovedSection->GetBindingGuid());
		UMovieSceneSection* MovedTransformSection = MovedTransformTrack
			? FAnimGenOfflineHelpers::FindActiveSectionAtFrame(MovedTransformTrack, MovedSection->GetInclusiveStartFrame()) : nullptr;
		FMovieSceneDoubleChannel* MovedLocationX = MovedTransformSection ? MovedTransformSection->GetChannelProxy().GetChannel<FMovieSceneDoubleChannel>(0) : nullptr;
		if (TestNotNull(TEXT("The transform track has a location channel"), MovedLocationX) && MovedLocationX)
		{
			MovedLocationX->AddLinearKey(MovedSection->GetInclusiveStartFrame(), 0.0);
			MovedLocationX->AddLinearKey(MovedSection->GetExclusiveEndFrame() - 1, 200.0);
			TestTrue(TEXT("Authored transform keys in generated movement are reported as ignored"),
				FindStatusWarning(*Subsystem, MovedSection, TEXT("AnimGenOffline.PathIgnoredInGeneratedMode")).IsValid());
		}
		const FFrameRate GeneratedFrameRate(30, 1);
		const int32 NumGeneratedFrames = FAnimGenOfflineHelpers::CalcNumFramesForRange(MovieScene, MovedSection->GetRange(), GeneratedFrameRate);
		FAnimGenOfflineFrameData GeneratedData(NumGeneratedFrames, {FName("root")}, GeneratedFrameRate);
		TArray<FTransform> GeneratedTrajectory;
		GeneratedTrajectory.Reserve(NumGeneratedFrames);
		for (int32 FrameIndex = 0; FrameIndex < NumGeneratedFrames; ++FrameIndex)
		{
			GeneratedTrajectory.Add(FTransform(FVector(5.0 * FrameIndex, 0.0, 0.0)));
		}
		GeneratedData.SetTrajectoryTransforms(GeneratedTrajectory);
		GeneratedData.SetTrajectoryDrivesActor(true);
		MovedSection->SetFrameData(MoveTemp(GeneratedData));
		TestTrue(TEXT("The generated root motion is keyed onto the transform track of the character"),
			FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*MovedSection, *MovedSequencer));
		TestTrue(TEXT("The keyed root motion moves the character through Sequencer"), UE::AnimGenOffline::Scripting::SectionHelpers::HasSequencerPath(*MovedSection, *MovieScene));
		TestFalse(TEXT("Root motion a generation keyed is not reported as an ignored path"),
			FindStatusWarning(*Subsystem, MovedSection, TEXT("AnimGenOffline.PathIgnoredInGeneratedMode")).IsValid());
		Subsystem->SetMovementSource(MovedSection, EAnimGenOfflineMovementSource::Sequencer);
		Subsystem->SetMovementSource(MovedSection, EAnimGenOfflineMovementSource::GeneratedAnimation);
		TestFalse(TEXT("The generated root motion stays no path after a switch to Sequencer movement and back"),
			FindStatusWarning(*Subsystem, MovedSection, TEXT("AnimGenOffline.PathIgnoredInGeneratedMode")).IsValid());

		// A spline path the character gets afterwards is authored, so generated movement reports it as ignored.
		TestFalse(TEXT("The character gets a spline path"), Subsystem->SetCharacterPath(MovedSection, {FVector::ZeroVector, FVector(300.0, 0.0, 0.0)}, 100.0f).IsEmpty());
		Subsystem->SetMovementSource(MovedSection, EAnimGenOfflineMovementSource::GeneratedAnimation);
		TestTrue(TEXT("An authored spline path in generated movement is reported as ignored"),
			FindStatusWarning(*Subsystem, MovedSection, TEXT("AnimGenOffline.PathIgnoredInGeneratedMode")).IsValid());
	}

	// Moving the section moves the attachment to the spline and the rail keys with it, so the character stays on its path.
	const FGuid BindingGuid = Section->GetBindingGuid();
	const UMovieScene3DAttachTrack* AttachTrack = FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DAttachTrack>(MovieScene, BindingGuid);
	const UMovieScene3DAttachSection* AttachSection = AttachTrack
		? Cast<UMovieScene3DAttachSection>(FAnimGenOfflineHelpers::FindActiveSectionAtFrame(AttachTrack, Section->GetInclusiveStartFrame()))
		: nullptr;
	const UMovieSceneFloatTrack* RailTrack = AttachSection
		? FAnimGenOfflineHelpers::FindFloatTrack(MovieScene, AttachSection->GetConstraintBindingID().GetGuid(), FName("CurrentPositionOnRail"))
		: nullptr;
	const UMovieSceneSection* RailSection = RailTrack ? FAnimGenOfflineHelpers::FindActiveSectionAtFrame(RailTrack, Section->GetInclusiveStartFrame()) : nullptr;
	const FMovieSceneFloatChannel* RailChannel = RailSection ? RailSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0) : nullptr;
	if (!TestTrue(TEXT("The path made an attachment and rail keys for the section"), AttachSection && RailSection && RailChannel
		&& RailChannel->GetTimes().Num() >= 2 && AttachSection->GetRange() == Section->GetRange()) || !AttachSection || !RailSection || !RailChannel)
	{
		return false;
	}
	const FFrameNumber StartTickBefore = Section->GetInclusiveStartFrame();
	const FFrameNumber FirstRailKeyBefore = RailChannel->GetTimes()[0];
	const FFrameNumber LastRailKeyBefore = RailChannel->GetTimes().Last();
	int32 StartFrame = 0;
	int32 EndFrame = 0;
	FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(MovieScene, *Section, StartFrame, EndFrame);
	const TSharedPtr<FJsonObject> MovedRange = ParseJson(Subsystem->SetSectionRange(Section, StartFrame + 10, EndFrame + 10));
	const FFrameNumber MovedTicks = Section->GetInclusiveStartFrame() - StartTickBefore;
	TestTrue(TEXT("SetSectionRange reports the move of the section and of its path"), GetJsonBool(MovedRange, TEXT("path_moved"))
		&& GetJsonNumber(MovedRange, TEXT("moved_frames")) == 10.0 && HasSectionFrameRange(MovedRange)
		&& GetJsonNumber(MovedRange, TEXT("start_frame")) == static_cast<double>(StartFrame + 10) && MovedTicks > FFrameNumber(0));
	TestFalse(TEXT("A path that is the section's alone is not reported as shared"), GetJsonBool(MovedRange, TEXT("path_shared"), true));
	TestTrue(TEXT("The attachment covers the moved section"), AttachSection->GetRange() == Section->GetRange());
	TestTrue(TEXT("The rail section covers the moved section"), RailSection->GetRange() == Section->GetRange());
	TestTrue(TEXT("The rail keys moved with the section and keep their timing"), RailChannel->GetTimes().Num() >= 2
		&& RailChannel->GetTimes()[0] == FirstRailKeyBefore + MovedTicks && RailChannel->GetTimes().Last() == LastRailKeyBefore + MovedTicks);

	// A range longer than a path may take, or far from frame zero, is refused before the section changes.
	const TRange<FFrameNumber> MovedSectionRange = Section->GetRange();
	const int32 NumFramesOverAnHour = FMath::CeilToInt32(3600.0 * MovieScene->GetDisplayRate().AsDecimal()) + 2;
	AddExpectedMessagePlain(TEXT("cannot be set"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
	TestTrue(TEXT("A section of more than an hour is refused"), Subsystem->SetSectionRange(Section, 0, NumFramesOverAnHour).IsEmpty());
	TestTrue(TEXT("A section far from frame zero is refused"), Subsystem->SetSectionRange(Section, 900000, 900030).IsEmpty());
	TestTrue(TEXT("A refused range leaves the section where it was"), Section->GetRange() == MovedSectionRange);

	// A section that ends before the last rail key still travels part of its path, so it is not warned about standing still.
	const TSharedPtr<FJsonObject> ShortenedRange = ParseJson(Subsystem->SetSectionRange(Section, StartFrame + 10, StartFrame + 20));
	TestTrue(TEXT("The section ends before the last rail key"), GetJsonBool(ShortenedRange, TEXT("changed"))
		&& RailChannel->GetTimes().Num() >= 2 && RailChannel->GetTimes().Last() >= Section->GetExclusiveEndFrame());
	TestFalse(TEXT("A character that travels part of its path is not warned about standing still"),
		FindStatusWarning(*Subsystem, Section, TEXT("AnimGenOffline.NoPathInSequencerMode")).IsValid());
	TestTrue(TEXT("A new length alone leaves the path where it is, as dragging the section end does"), !GetJsonBool(ShortenedRange, TEXT("path_moved"), true)
		&& !GetJsonBool(ShortenedRange, TEXT("path_shared"), true) && AttachSection->GetRange() == MovedSectionRange
		&& RailSection->GetRange() == MovedSectionRange);

	// The length in seconds keeps the start and has the checks, the effects and the result of SetSectionRange.
	const FFrameNumber StartTickBeforeDuration = Section->GetInclusiveStartFrame();
	const TSharedPtr<FJsonObject> DurationRange = ParseJson(Subsystem->SetSectionDuration(Section, 0.5f));
	TestTrue(TEXT("SetSectionDuration sets the length and keeps the start"), GetJsonBool(DurationRange, TEXT("changed")) && HasSectionFrameRange(DurationRange)
		&& FMath::IsNearlyEqual(GetJsonNumber(DurationRange, TEXT("duration_seconds")), 0.5, 0.001) && Section->GetInclusiveStartFrame() == StartTickBeforeDuration
		&& GetJsonNumber(DurationRange, TEXT("start_frame")) == static_cast<double>(StartFrame + 10) && GetJsonNumber(DurationRange, TEXT("moved_frames")) == 0.0
		&& !GetJsonBool(DurationRange, TEXT("path_moved"), true) && GetJsonBool(DurationRange, TEXT("needs_regenerate")));
	TestFalse(TEXT("The same duration again changes nothing"), GetJsonBool(ParseJson(Subsystem->SetSectionDuration(Section, 0.5f)), TEXT("changed"), true));
	const TRange<FFrameNumber> DurationSectionRange = Section->GetRange();
	AddExpectedMessagePlain(TEXT("DurationSeconds must be a number above zero"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
	TestTrue(TEXT("A duration of zero is refused"), Subsystem->SetSectionDuration(Section, 0.0f).IsEmpty());
	TestTrue(TEXT("A duration of more than an hour is refused"), Subsystem->SetSectionDuration(Section, 4000.0f).IsEmpty());
	AddExpectedMessagePlain(TEXT("SetSectionDuration: the section is null"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A null section has no duration to set"), Subsystem->SetSectionDuration(nullptr, 1.0f).IsEmpty());
	TestTrue(TEXT("A refused duration leaves the section as it was"), Section->GetRange() == DurationSectionRange);

	// A second section of the character plays over the same attachment, so a move of the first leaves the path and says so.
	ULevelSequence* LevelSequence = State->Sequence.IsValid() ? State->Sequence->GetLevelSequence() : nullptr;
	UAnimGenOfflineGeneratorSection* SharingSection = LevelSequence
		? Subsystem->AddGeneratedAnimationTrack(LevelSequence, BindingGuid.ToString(EGuidFormats::DigitsWithHyphens), UAnimGenOfflineScriptingTestGenerator::StaticClass())
		: nullptr;
	if (TestNotNull(TEXT("The character gets a second Generated Animation section"), SharingSection) && SharingSection)
	{
		const TRange<FFrameNumber> SharedAttachRange = AttachSection->GetRange();
		SharingSection->SetRange(SharedAttachRange);
		const TSharedPtr<FJsonObject> SharedMove = ParseJson(Subsystem->SetSectionRange(Section, StartFrame + 12, StartFrame + 27));
		TestTrue(TEXT("A path that another section shares stays where it is and is reported as shared"), GetJsonBool(SharedMove, TEXT("changed"))
			&& GetJsonNumber(SharedMove, TEXT("moved_frames")) == 2.0 && GetJsonBool(SharedMove, TEXT("path_shared"))
			&& !GetJsonBool(SharedMove, TEXT("path_moved"), true) && AttachSection->GetRange() == SharedAttachRange);
	}
	return true;
}

// 1. Create a character with the scripting test generator and verify it starts free of any parent.
// 2. Set a path that starts two meters away, then undo, redo and undo it again, and verify the character is attached only while the path exists and is back at its location after the first undo.
// 3. Set a second path and undo it, and verify the character is attached and then free.
// 4. Run a failing trajectory generator inside a transaction of the caller, undo that transaction, and verify the character is free and back at its location.
// 5. The fixture removes the spline actors the paths spawned, closes the sequence and resets the undo history on teardown.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingSectionPathUndoTest, "Animation.AnimGenOffline.Core.Scripting.SectionPathUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingSectionPathUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem || !GEditor)
	{
		return false;
	}
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);

	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	const TSharedPtr<ISequencer> Sequencer = State->Sequence.IsValid() ? State->Sequence->GetSequencer() : nullptr;
	if (!TestNotNull(TEXT("The test section exists"), Section) || !Section || !TestTrue(TEXT("The test Sequencer exists"), Sequencer.IsValid())
		|| !Sequencer.IsValid())
	{
		return false;
	}
	const FGuid BindingGuid = Section->GetBindingGuid();

	// The root component of the character, found again after every undo because a spawned actor can be replaced.
	const auto FindRootComponent = [&Sequencer, &BindingGuid]() -> USceneComponent*
		{
			for (const TWeakObjectPtr<UObject>& WeakObject : Sequencer->FindBoundObjects(BindingGuid, Sequencer->GetFocusedTemplateID()))
			{
				const AActor* BoundActor = Cast<AActor>(WeakObject.Get());
				if (BoundActor && BoundActor->GetRootComponent())
				{
					return BoundActor->GetRootComponent();
				}
			}
			return nullptr;
		};

	// 0 for a free character, 1 for one its parent holds, 2 for a parent that is gone or does not hold it.
	const auto GetAttachState = [&FindRootComponent]() -> int32
		{
			USceneComponent* RootComponent = FindRootComponent();
			if (!RootComponent)
			{
				return INDEX_NONE;
			}
			const USceneComponent* Parent = RootComponent->GetAttachParent();
			if (!Parent)
			{
				return 0;
			}
			const AActor* ParentOwner = Parent->GetOwner();
			const bool bHolds = IsValid(Parent) && ParentOwner && IsValid(ParentOwner) && Parent->GetAttachChildren().Contains(RootComponent);
			return bHolds ? 1 : 2;
		};

	USceneComponent* InitialRootComponent = FindRootComponent();
	if (!TestNotNull(TEXT("The character has a root component"), InitialRootComponent) || !InitialRootComponent)
	{
		return false;
	}
	TestEqual(TEXT("The character starts free"), GetAttachState(), 0);
	Sequencer->ForceEvaluate();
	const FVector HomeLocation = InitialRootComponent->GetComponentLocation();

	// The path starts two meters from the character, so a character that stays on the dead spline actor is told apart.
	const TArray<FVector> PathPoints = {HomeLocation + FVector(200.0, 0.0, 0.0), HomeLocation + FVector(500.0, 0.0, 0.0)};
	const auto GetLocationError = [&FindRootComponent, &HomeLocation]() -> double
		{
			const USceneComponent* RootComponent = FindRootComponent();
			return RootComponent ? FVector::Dist(RootComponent->GetComponentLocation(), HomeLocation) : TNumericLimits<double>::Max();
		};

	// A path, then its undo.
	TestFalse(TEXT("A path is set"), Subsystem->SetCharacterPath(Section, PathPoints, 100.0f).IsEmpty());
	TestEqual(TEXT("The path attaches the character to its spline actor"), GetAttachState(), 1);
	TestTrue(TEXT("The path can be undone"), GEditor->UndoTransaction());
	TestEqual(TEXT("The undone path leaves the character free"), GetAttachState(), 0);
	Sequencer->ForceEvaluate();
	const double LocationErrorAfterUndo = GetLocationError();
	if (!TestTrue(TEXT("The undone path leaves the character where it was before the path"), LocationErrorAfterUndo < 0.01))
	{
		AddInfo(FString::Printf(TEXT("The character is %.3f cm from where it was."), LocationErrorAfterUndo));
	}
	Sequencer->ForceEvaluate();
	TestEqual(TEXT("The character is still free after Sequencer evaluated"), GetAttachState(), 0);

	// Redo brings the spline actor and the attachment back, and a second undo frees the character again.
	TestTrue(TEXT("The path can be redone"), GEditor->RedoTransaction());
	TestNotEqual(TEXT("The redone path leaves no parent that does not hold the character"), GetAttachState(), 2);
	Sequencer->ForceEvaluate();
	TestEqual(TEXT("The redone path attaches the character again"), GetAttachState(), 1);
	TestTrue(TEXT("The redone path can be undone"), GEditor->UndoTransaction());
	TestEqual(TEXT("The second undo leaves the character free"), GetAttachState(), 0);
	Sequencer->ForceEvaluate();
	TestEqual(TEXT("The character is free after the second undo and an evaluation"), GetAttachState(), 0);

	// A new path after the undo works and attaches the character.
	TestFalse(TEXT("A second path is set after the undo"), Subsystem->SetCharacterPath(Section, PathPoints, 100.0f).IsEmpty());
	TestEqual(TEXT("The second path attaches the character"), GetAttachState(), 1);
	TestTrue(TEXT("The second path can be undone"), GEditor->UndoTransaction());
	TestEqual(TEXT("The undone second path leaves the character free"), GetAttachState(), 0);

	// A failed call inside a transaction of the caller keeps its edits there. The undo of that transaction frees the character.
	AddExpectedMessagePlain(TEXT("could not be undone here"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	{
		FScopedTransaction CallerTransaction(FText::FromString(TEXT("Scripting caller transaction")));
		TestTrue(TEXT("A trajectory generator whose run fails does so inside the transaction of the caller"),
			Subsystem->GenerateTrajectory(Section, UAnimGenOfflineScriptingFailingTrajectoryGenerator::StaticClass(), FString()).IsEmpty());
	}
	TestNotEqual(TEXT("The failed call leaves no parent that does not hold the character"), GetAttachState(), 2);
	TestTrue(TEXT("The transaction of the caller can be undone"), GEditor->UndoTransaction());
	TestEqual(TEXT("The undone transaction of the caller leaves the character free"), GetAttachState(), 0);
	const double LocationErrorAfterCallerUndo = GetLocationError();
	if (!TestTrue(TEXT("The undone transaction of the caller leaves the character where it was"), LocationErrorAfterCallerUndo < 0.01))
	{
		AddInfo(FString::Printf(TEXT("The character is %.3f cm from where it was."), LocationErrorAfterCallerUndo));
	}
	return true;
}

// 1. Create a character with the scripting test generator, give the section four seconds and generate a straight path with a turn at its start.
// 2. Generate the path again with a hold and the opposite turn, and verify the section range stays while the rail and turn keys of the spline actor change.
// 3. Undo and verify the rail and turn keys of the first path come back.
// 4. The fixture removes the spline actors the paths spawned, closes the sequence and resets the undo history on teardown.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingRegeneratePathUndoTest, "Animation.AnimGenOffline.Core.Scripting.RegeneratePathUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingRegeneratePathUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem || !GEditor)
	{
		return false;
	}

	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	const UMovieScene* MovieScene = Section ? Section->GetTypedOuter<UMovieScene>() : nullptr;
	if (!TestNotNull(TEXT("The test section exists"), Section) || !Section || !TestNotNull(TEXT("The section is inside a movie scene"), MovieScene)
		|| !MovieScene)
	{
		return false;
	}

	// The keys of one float property of the spline actor the section is attached to, empty when there are none.
	const auto GetSplineActorKeys = [Section, MovieScene](const TCHAR* PropertyName, TArray<FFrameNumber>& OutTimes, TArray<float>& OutValues)
		{
			OutTimes.Reset();
			OutValues.Reset();
			const UMovieScene3DAttachTrack* AttachTrack = FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DAttachTrack>(MovieScene, Section->GetBindingGuid());
			const UMovieScene3DAttachSection* AttachSection = AttachTrack
				? Cast<UMovieScene3DAttachSection>(FAnimGenOfflineHelpers::FindActiveSectionAtFrame(AttachTrack, Section->GetInclusiveStartFrame()))
				: nullptr;
			const UMovieSceneFloatTrack* FloatTrack = AttachSection
				? FAnimGenOfflineHelpers::FindFloatTrack(MovieScene, AttachSection->GetConstraintBindingID().GetGuid(), FName(PropertyName))
				: nullptr;
			const UMovieSceneSection* FloatSection = FloatTrack ? FAnimGenOfflineHelpers::FindActiveSectionAtFrame(FloatTrack, Section->GetInclusiveStartFrame()) : nullptr;
			const FMovieSceneFloatChannel* Channel = FloatSection ? FloatSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0) : nullptr;
			if (!Channel)
			{
				return;
			}
			OutTimes = Channel->GetTimes();
			OutValues.Reserve(Channel->GetValues().Num());
			for (const FMovieSceneFloatValue& Value : Channel->GetValues())
			{
				OutValues.Add(Value.Value);
			}
		};

	TestFalse(TEXT("The section gets a length of four seconds"), Subsystem->SetSectionDuration(Section, 4.0f).IsEmpty());
	TestFalse(TEXT("A straight path with a turn at its start is generated over the section"), Subsystem->GenerateTrajectory(Section,
		UAnimGenOfflineStraightTrajectoryGenerator::StaticClass(),
		TEXT("{\"Mode\": \"SectionLength\", \"TurnAngleAtStart\": 90, \"SpeedProfile\": {\"HoldDurationAtStart\": 0}}")).IsEmpty());
	TArray<FFrameNumber> FirstRailTimes;
	TArray<float> FirstRailValues;
	TArray<FFrameNumber> FirstTurnTimes;
	TArray<float> FirstTurnValues;
	GetSplineActorKeys(TEXT("CurrentPositionOnRail"), FirstRailTimes, FirstRailValues);
	GetSplineActorKeys(TEXT("FacingYawOffset"), FirstTurnTimes, FirstTurnValues);
	const TRange<FFrameNumber> FirstRange = Section->GetRange();
	if (!TestTrue(TEXT("The first path keys the rail position and the turn"), FirstRailTimes.Num() >= 2 && FirstTurnTimes.Num() >= 2))
	{
		return false;
	}

	TestFalse(TEXT("The path is generated again with a hold and a turn the other way"), Subsystem->GenerateTrajectory(Section, nullptr,
		TEXT("{\"TurnAngleAtStart\": -90, \"SpeedProfile\": {\"HoldDurationAtStart\": 0.5}}")).IsEmpty());
	TArray<FFrameNumber> SecondRailTimes;
	TArray<float> SecondRailValues;
	TArray<FFrameNumber> SecondTurnTimes;
	TArray<float> SecondTurnValues;
	GetSplineActorKeys(TEXT("CurrentPositionOnRail"), SecondRailTimes, SecondRailValues);
	GetSplineActorKeys(TEXT("FacingYawOffset"), SecondTurnTimes, SecondTurnValues);
	TestTrue(TEXT("The second path keeps the range of the section"), Section->GetRange() == FirstRange);
	TestTrue(TEXT("The second path has other rail and turn keys"), (SecondRailTimes != FirstRailTimes || SecondRailValues != FirstRailValues)
		&& SecondTurnValues != FirstTurnValues);

	TestTrue(TEXT("The second path can be undone"), GEditor->UndoTransaction());
	TArray<FFrameNumber> UndoneRailTimes;
	TArray<float> UndoneRailValues;
	TArray<FFrameNumber> UndoneTurnTimes;
	TArray<float> UndoneTurnValues;
	GetSplineActorKeys(TEXT("CurrentPositionOnRail"), UndoneRailTimes, UndoneRailValues);
	GetSplineActorKeys(TEXT("FacingYawOffset"), UndoneTurnTimes, UndoneTurnValues);
	TestTrue(TEXT("The undo brings back the rail keys of the first path"), UndoneRailTimes == FirstRailTimes && UndoneRailValues == FirstRailValues);
	TestTrue(TEXT("The undo brings back the turn keys of the first path"), UndoneTurnTimes == FirstTurnTimes && UndoneTurnValues == FirstTurnValues);
	return true;
}

// 1. Create a character with the scripting test generator, set up an FK authoring rig and add two left hand target keys that key the rig.
// 2. Set a one second path that clears the target keys, and verify the section ends earlier, no rig key is left behind the new end and the removed rig and target keys are reported.
// 3. Undo and verify the range, the rig keys behind the new end and both stored poses come back.
// 4. The fixture removes the spline actors the path spawned, closes the sequence and resets the undo history on teardown.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingSectionPathRigTest, "Animation.AnimGenOffline.Core.Scripting.SectionPathRig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingSectionPathRigTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem || !GEditor)
	{
		return false;
	}
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	const TSharedPtr<ISequencer> Sequencer = State->Sequence.IsValid() ? State->Sequence->GetSequencer() : nullptr;
	const TSharedPtr<FJsonObject> Description = Section ? ParseJson(Subsystem->DescribeSection(Section)) : nullptr;
	if (!TestNotNull(TEXT("The test section exists"), Section) || !Section || !Sequencer.IsValid() || !Description.IsValid())
	{
		return false;
	}
	TArray<FFrameNumber> GridTicks;
	if (!TestTrue(TEXT("The section has a target frame grid"), FAnimGenOfflineTargetPoseKeyingDriver::GetTargetFrameGridTicks(*Sequencer, *Section, GridTicks))
		|| !TestTrue(TEXT("The section is long enough for the test keys"), GridTicks.Num() > 120))
	{
		return false;
	}
	const int32 StartFrame = static_cast<int32>(GetJsonNumber(Description, TEXT("start_frame")));
	const FGuid BindingGuid = Section->GetBindingGuid();

	// An empty rig path sets up the FK rig. A target key on a character with a rig keys the rig at the frame of the key.
	FText SetupError;
	if (!TestTrue(TEXT("The character gets an FK authoring rig"), FAnimGenOfflineControlRigAuthoring::Setup(*Sequencer, BindingGuid, FSoftObjectPath(), SetupError, true)))
	{
		AddError(FString::Printf(TEXT("The rig setup reported: %s"), *SetupError.ToString()));
		return false;
	}
	const UMovieSceneControlRigParameterTrack* RigTrack = FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, BindingGuid);
	if (!TestNotNull(TEXT("The rig is the authoring rig of the character"), RigTrack) || !RigTrack)
	{
		return false;
	}
	const TSharedPtr<FJsonObject> KeyedTargets = ParseJson(Subsystem->AddEffectorTargetKeys(Section, {EAnimGenOfflineEffector::LeftHand},
		{StartFrame + 10, StartFrame + 100}));
	TestTrue(TEXT("The target keys key the rig"), GetJsonBool(KeyedTargets, TEXT("control_rig_keyed")));

	// The number of keys the rig track holds from a tick on, over every channel of every section.
	const auto CountRigKeysFrom = [RigTrack](FFrameNumber FirstTick)
		{
			int32 NumKeys = 0;
			TArray<FFrameNumber> KeyTimes;
			const TRange<FFrameNumber> KeyRange = TRange<FFrameNumber>::AtLeast(FirstTick);
			for (const UMovieSceneSection* RigSection : RigTrack->GetAllSections())
			{
				if (!RigSection)
				{
					continue;
				}
				for (const FMovieSceneChannelEntry& Entry : RigSection->GetChannelProxy().GetAllEntries())
				{
					for (FMovieSceneChannel* Channel : Entry.GetChannels())
					{
						if (!Channel)
						{
							continue;
						}
						KeyTimes.Reset();
						Channel->GetKeys(KeyRange, &KeyTimes, nullptr);
						NumKeys += KeyTimes.Num();
					}
				}
			}
			return NumKeys;
		};

	// The path lasts one second, so the key at frame 100 and its rig keys lie behind the new end of the section.
	const FFrameNumber BehindNewEndTick = GridTicks[60];
	const FFrameNumber EndTickBefore = Section->GetExclusiveEndFrame();
	const int32 NumRigKeysBehindBefore = CountRigKeysFrom(BehindNewEndTick);
	TestTrue(TEXT("The rig has keys at the frame of the later target key"), NumRigKeysBehindBefore > 0);
	const TSharedPtr<FJsonObject> ClearedPath = ParseJson(Subsystem->SetCharacterPath(Section, {FVector::ZeroVector, FVector(100.0, 0.0, 0.0)}, 100.0f,
		true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true));
	if (!TestTrue(TEXT("The path is set and ends the section before the later target key"), ClearedPath.IsValid()
		&& Section->GetExclusiveEndFrame() < EndTickBefore && Section->GetExclusiveEndFrame() <= BehindNewEndTick))
	{
		return false;
	}
	TestEqual(TEXT("No rig key is left behind the new end of the section"), CountRigKeysFrom(BehindNewEndTick), 0);
	TestTrue(TEXT("The result counts the rig keys of the old range as removed"),
		GetJsonNumber(ClearedPath, TEXT("num_removed_control_rig_keys")) >= static_cast<double>(NumRigKeysBehindBefore));
	TestEqual(TEXT("Both target keys are reported as removed"), GetJsonNumber(ClearedPath, TEXT("num_removed_target_keys")), 2.0);
	TestTrue(TEXT("The stored targets went with their keys"), Section->GetTargetPoseData().PoseKeyframes.IsEmpty());

	// One undo brings the section range, the target keys and the rig keys back together.
	TestTrue(TEXT("The path can be undone"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undo restores the range and the rig keys behind the new end"), Section->GetExclusiveEndFrame() == EndTickBefore
		&& CountRigKeysFrom(BehindNewEndTick) == NumRigKeysBehindBefore && Section->GetTargetPoseData().PoseKeyframes.Num() == 2);
	return true;
}

// 1. Create a character with the scripting test generator, add a left hand key and offset its stored hand.
// 2. Add a right hand key and a full body key on that frame, undo the full body key and add it again, and verify the scripted pose is never sampled again.
// 3. Verify a hips offset with pinned feet keeps the leg bone lengths, and an unreachable pinned foot or a value that is not a number is refused.
// 4. In generated movement, add, edit and remove target transforms and set text keys, and verify refused input adds nothing.
// 5. Move the section and set paths and a trajectory, and verify keys move with the section, ranges and paths that leave keys outside are refused, path facing follows the world axes, and a trajectory removes the keys behind its new end.
// 6. Verify SetPoseGenerator announces the change with dialogs suppressed and an open range is refused. After a generation, verify replacing the generator removes the animation and keeps the stored targets.
// 7. The fixture removes the spline actors, closes the sequence and resets the undo history on teardown.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingTargetsTest, "Animation.AnimGenOffline.Core.Scripting.Targets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingTargetsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem || !GEditor)
	{
		return false;
	}
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);

	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	UAnimGenOfflineScriptingTestGenerator* Generator = Section ? Cast<UAnimGenOfflineScriptingTestGenerator>(Section->GetPoseGenerator()) : nullptr;
	const TSharedPtr<FJsonObject> Description = Section ? ParseJson(Subsystem->DescribeSection(Section)) : nullptr;
	if (!TestNotNull(TEXT("The section has the scripting test generator"), Generator) || !Section || !Generator || !Description.IsValid())
	{
		return false;
	}
	const int32 StartFrame = static_cast<int32>(GetJsonNumber(Description, TEXT("start_frame")));
	const int32 EndFrame = static_cast<int32>(GetJsonNumber(Description, TEXT("end_frame")));
	if (!TestTrue(TEXT("The section is long enough for the test keys"), EndFrame - StartFrame >= 120))
	{
		return false;
	}
	const float NotANumber = std::numeric_limits<float>::quiet_NaN();

	// An effector key stores the pose of its frame. A script then shapes that pose.
	const TSharedPtr<FJsonObject> FirstKey = ParseJson(Subsystem->AddEffectorTargetKeys(Section, {EAnimGenOfflineEffector::LeftHand}, {StartFrame + 60}));
	TestTrue(TEXT("An effector key stores the pose of its frame"), GetNumJsonEntries(FirstKey, TEXT("pose_keyframes")) == 1 && !GetJsonBool(FirstKey, TEXT("is_stale"), true));
	const FAnimGenOfflineTargetPoseKeyframe* CapturedPose = FindStoredPose(*Section, 60);
	if (!TestNotNull(TEXT("The key has a stored pose"), CapturedPose) || !CapturedPose)
	{
		return false;
	}
	const FVector CapturedHand = GetStoredBonePosition(*Section, *CapturedPose, TEXT("hand_l"));
	const FVector CapturedPelvis = GetStoredBonePosition(*Section, *CapturedPose, TEXT("pelvis"));
	const FVector CapturedFoot = GetStoredBonePosition(*Section, *CapturedPose, TEXT("foot_l"));
	const double ThighLength = FVector::Dist(GetStoredBonePosition(*Section, *CapturedPose, TEXT("thigh_l")), GetStoredBonePosition(*Section, *CapturedPose, TEXT("calf_l")));
	const double CalfLength = FVector::Dist(GetStoredBonePosition(*Section, *CapturedPose, TEXT("calf_l")), CapturedFoot);
	const double LowerArmLength = FVector::Dist(GetStoredBonePosition(*Section, *CapturedPose, TEXT("lowerarm_l")), CapturedHand);

	Subsystem->OffsetTargetPoseBones(Section, StartFrame + 60, {FName("LeftHand")}, {}, {FVector(0.0, 0.0, 15.0)}, {}, EAnimGenOfflineTargetSpace::World);
	const FAnimGenOfflineTargetPoseKeyframe* ScriptedPose = FindStoredPose(*Section, 60);
	const FVector ScriptedHand = ScriptedPose ? GetStoredBonePosition(*Section, *ScriptedPose, TEXT("hand_l")) : FVector::ZeroVector;
	if (TestTrue(TEXT("The hand moved by the offset"), ScriptedPose && ScriptedHand.Equals(CapturedHand + FVector(0.0, 0.0, 15.0), 0.01)) && ScriptedPose)
	{
		TestTrue(TEXT("The lower arm still ends at the hand"), FMath::IsNearlyEqual(
			FVector::Dist(GetStoredBonePosition(*Section, *ScriptedPose, TEXT("lowerarm_l")), ScriptedHand), LowerArmLength, 0.05));
	}

	// A second kind of key on that frame joins the stored pose. It must not sample the frame again.
	const TSharedPtr<FJsonObject> SecondKey = ParseJson(Subsystem->AddEffectorTargetKeys(Section, {EAnimGenOfflineEffector::RightHand}, {StartFrame + 60}));
	const FAnimGenOfflineTargetPoseKeyframe* SecondKeyPose = FindStoredPose(*Section, 60);
	TestTrue(TEXT("A second effector key on the frame keeps the scripted pose"), SecondKeyPose
		&& GetStoredBonePosition(*Section, *SecondKeyPose, TEXT("hand_l")).Equals(ScriptedHand, 0.01));
	TestTrue(TEXT("The frame now constrains both hands"), SecondKeyPose && EnumHasAllFlags(SecondKeyPose->Effectors,
		EAnimGenOfflineEffector::LeftHand | EAnimGenOfflineEffector::RightHand) && GetNumJsonEntries(SecondKey, TEXT("pose_keyframes")) == 1);
	Subsystem->AddTargetPoseKeys(Section, {StartFrame + 60});
	const FAnimGenOfflineTargetPoseKeyframe* FullBodyPose = FindStoredPose(*Section, 60);
	TestTrue(TEXT("A full body key on the frame keeps the scripted pose"), FullBodyPose && FullBodyPose->bIsFullBodyTarget
		&& GetStoredBonePosition(*Section, *FullBodyPose, TEXT("hand_l")).Equals(ScriptedHand, 0.01));

	// Undo takes the full body key back and leaves the scripted pose. The memory of known keys is gone after an undo,
	// so adding the key again runs the other path and must keep the pose as well.
	TestTrue(TEXT("The full body key can be undone"), GEditor->UndoTransaction());
	const FAnimGenOfflineTargetPoseKeyframe* UndonePose = FindStoredPose(*Section, 60);
	TestTrue(TEXT("Undo keeps the scripted pose and drops the full body key"), UndonePose && !UndonePose->bIsFullBodyTarget
		&& GetStoredBonePosition(*Section, *UndonePose, TEXT("hand_l")).Equals(ScriptedHand, 0.01));
	Subsystem->AddTargetPoseKeys(Section, {StartFrame + 60});
	const FAnimGenOfflineTargetPoseKeyframe* ReaddedPose = FindStoredPose(*Section, 60);
	TestTrue(TEXT("Adding the key again after the undo keeps the scripted pose"), ReaddedPose && ReaddedPose->bIsFullBodyTarget
		&& GetStoredBonePosition(*Section, *ReaddedPose, TEXT("hand_l")).Equals(ScriptedHand, 0.01));
	const TSharedPtr<FJsonObject> ReadTargets = ParseJson(Subsystem->GetTargets(Section, false));
	TestTrue(TEXT("Reading the targets reports them as current"), GetNumJsonEntries(ReadTargets, TEXT("pose_keyframes")) == 1 && !GetJsonBool(ReadTargets, TEXT("is_stale"), true));

	// A pinned foot that the leg cannot reach is refused. Within reach the leg bends and keeps its bone lengths.
	AddExpectedMessagePlain(TEXT("out of reach of its limb"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	Subsystem->OffsetTargetPoseBones(Section, StartFrame + 60, {FName("Hips")}, {}, {FVector(0.0, 0.0, 60.0)}, {FName("LeftFoot"), FName("RightFoot")},
		EAnimGenOfflineTargetSpace::World);
	const FAnimGenOfflineTargetPoseKeyframe* RefusedPose = FindStoredPose(*Section, 60);
	TestTrue(TEXT("A refused pose edit changes nothing"), RefusedPose && GetStoredBonePosition(*Section, *RefusedPose, TEXT("pelvis")).Equals(CapturedPelvis, 0.01));
	Subsystem->OffsetTargetPoseBones(Section, StartFrame + 60, {FName("Hips")}, {}, {FVector(0.0, 0.0, -20.0)}, {FName("LeftFoot"), FName("RightFoot")},
		EAnimGenOfflineTargetSpace::World);
	const FAnimGenOfflineTargetPoseKeyframe* CrouchedPose = FindStoredPose(*Section, 60);
	if (TestNotNull(TEXT("The crouched pose is stored"), CrouchedPose) && CrouchedPose)
	{
		const FVector Thigh = GetStoredBonePosition(*Section, *CrouchedPose, TEXT("thigh_l"));
		const FVector Calf = GetStoredBonePosition(*Section, *CrouchedPose, TEXT("calf_l"));
		const FVector Foot = GetStoredBonePosition(*Section, *CrouchedPose, TEXT("foot_l"));
		TestTrue(TEXT("The hips moved down"), GetStoredBonePosition(*Section, *CrouchedPose, TEXT("pelvis")).Equals(CapturedPelvis + FVector(0.0, 0.0, -20.0), 0.01));
		TestTrue(TEXT("The pinned foot stays in place"), Foot.Equals(CapturedFoot, 0.01));
		TestTrue(TEXT("The leg stays connected with its bone lengths"), FMath::IsNearlyEqual(FVector::Dist(Thigh, Calf), ThighLength, 0.05)
			&& FMath::IsNearlyEqual(FVector::Dist(Calf, Foot), CalfLength, 0.05));
	}
	AddExpectedMessagePlain(TEXT("is not a valid number"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	Subsystem->OffsetTargetPoseBones(Section, StartFrame + 60, {FName("Hips")}, {}, {FVector(NotANumber, 0.0, 0.0)}, {}, EAnimGenOfflineTargetSpace::World);
	const FAnimGenOfflineTargetPoseKeyframe* PoseAfterBadNumber = FindStoredPose(*Section, 60);
	TestTrue(TEXT("A bad number changes no pose"), PoseAfterBadNumber && !PoseAfterBadNumber->BonePositions.IsEmpty()
		&& !FVector(PoseAfterBadNumber->BonePositions[0]).ContainsNaN());

	// Target transforms steer the character in the generated movement mode.
	Subsystem->SetMovementSource(Section, EAnimGenOfflineMovementSource::GeneratedAnimation);
	TestEqual(TEXT("SetMovementSource switches the generator"), Generator->GetMovementSource(), EAnimGenOfflineMovementSource::GeneratedAnimation);
	const TSharedPtr<FJsonObject> LocationKeys = ParseJson(Subsystem->AddTargetLocationKeys(Section, {StartFrame + 30, StartFrame + 90},
		{FVector(100.0, 50.0, 0.0), FVector(300.0, 0.0, 0.0)}, {90.0f, 0.0f}));
	const TSharedRef<FJsonObject> FirstLocationKey = GetJsonArrayObject(LocationKeys, TEXT("transform_keyframes"), 0);
	TestEqual(TEXT("AddTargetLocationKeys stores a transform per key"), GetNumJsonEntries(LocationKeys, TEXT("transform_keyframes")), 2);
	TestTrue(TEXT("The stored transform has the location and the facing yaw that were given"),
		FMath::IsNearlyEqual(GetJsonVector(FirstLocationKey, TEXT("location")).X, 100.0, 0.01) && FMath::IsNearlyEqual(GetJsonVector(FirstLocationKey, TEXT("location")).Y, 50.0, 0.01)
		&& FMath::IsNearlyEqual(GetJsonNumber(FirstLocationKey, TEXT("facing_yaw")), 90.0, 0.01)
		&& static_cast<int32>(GetJsonNumber(FirstLocationKey, TEXT("frame"))) == StartFrame + 30);
	AddExpectedMessagePlain(TEXT("is not usable"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 3);
	TestTrue(TEXT("A location that is not a number adds nothing"),
		Subsystem->AddTargetLocationKeys(Section, {StartFrame + 45}, {FVector(NotANumber, 0.0, 0.0)}, {0.0f}).IsEmpty());
	TestTrue(TEXT("A facing yaw that is not a number adds nothing"),
		Subsystem->AddTargetLocationKeys(Section, {StartFrame + 45}, {FVector::ZeroVector}, {NotANumber}).IsEmpty());
	Subsystem->SetTargetTransform(Section, StartFrame + 30, FTransform(FQuat::Identity, FVector(NotANumber, 0.0, 0.0)));
	TestEqual(TEXT("Refused calls add no target transform"), Section->GetTargetPoseData().TransformKeyframes.Num(), 2);
	Subsystem->SetTargetTransform(Section, StartFrame + 30, FTransform(FRotator(0.0, 45.0, 0.0), FVector(10.0, 20.0, 999.0)));
	const FAnimGenOfflineTargetTransformKeyframe* EditedTransform = Section->GetTargetPoseData().TransformKeyframes.FindByPredicate(
		[](const FAnimGenOfflineTargetTransformKeyframe& Keyframe)
		{
			return Keyframe.FrameIndex == 30;
		});
	TestTrue(TEXT("SetTargetTransform rewrites the location and the yaw and keeps the height"), EditedTransform
		&& FMath::IsNearlyEqual(EditedTransform->Transform.GetLocation().X, 10.0, 0.01) && FMath::IsNearlyEqual(EditedTransform->Transform.GetLocation().Y, 20.0, 0.01)
		&& !FMath::IsNearlyEqual(EditedTransform->Transform.GetLocation().Z, 999.0, 1.0) && FMath::IsNearlyEqual(EditedTransform->Transform.Rotator().Yaw, 45.0, 0.01));
	const TSharedPtr<FJsonObject> RemovedTransform = ParseJson(Subsystem->RemoveTargetKeys(Section, {StartFrame + 30}, false, true));
	TestTrue(TEXT("RemoveTargetKeys removes the one target transform"), static_cast<int32>(GetJsonNumber(RemovedTransform, TEXT("num_removed_keys"))) == 1
		&& Section->GetTargetPoseData().TransformKeyframes.Num() == 1 && Section->GetTargetPoseData().PoseKeyframes.Num() == 1);

	// Text keys.
	const TSharedPtr<FJsonObject> TextKeys = ParseJson(Subsystem->SetTextChannelKeys(Section, NAME_None, {StartFrame, StartFrame + 60}, {TEXT("walk"), TEXT("run")}));
	TestTrue(TEXT("SetTextChannelKeys stores the texts at their frames"), GetNumJsonEntries(TextKeys, TEXT("keys")) == 2
		&& GetJsonString(GetJsonArrayObject(TextKeys, TEXT("keys"), 1), TEXT("text")) == TEXT("run")
		&& static_cast<int32>(GetJsonNumber(GetJsonArrayObject(TextKeys, TEXT("keys"), 1), TEXT("frame"))) == StartFrame + 60);
	TestEqual(TEXT("GetTextChannelKeys reads them back"), GetNumJsonEntries(ParseJson(Subsystem->GetTextChannelKeys(Section, NAME_None)), TEXT("keys")), 2);

	// The range: the keys move with the section, and a range that would leave a target key outside is refused.
	const FAnimGenOfflineTargetPoseKeyframe* PoseBeforeMove = FindStoredPose(*Section, 60);
	const FVector HandBeforeMove = PoseBeforeMove ? GetStoredBonePosition(*Section, *PoseBeforeMove, TEXT("hand_l")) : FVector::ZeroVector;
	const TSharedPtr<FJsonObject> MovedRange = ParseJson(Subsystem->SetSectionRange(Section, StartFrame + 10, EndFrame + 10));
	TestTrue(TEXT("SetSectionRange moves the section"), GetJsonBool(MovedRange, TEXT("changed")) && static_cast<int32>(GetJsonNumber(MovedRange, TEXT("start_frame"))) == StartFrame + 10
		&& static_cast<int32>(GetJsonNumber(MovedRange, TEXT("end_frame"))) == EndFrame + 10 && static_cast<int32>(GetJsonNumber(MovedRange, TEXT("moved_frames"))) == 10
		&& GetJsonBool(MovedRange, TEXT("needs_regenerate")));
	const TSharedPtr<FJsonObject> MovedTargets = ParseJson(Subsystem->GetTargets(Section, false));
	TestTrue(TEXT("The target keys moved with the section"), static_cast<int32>(GetJsonNumber(GetJsonArrayObject(MovedTargets, TEXT("pose_keyframes"), 0), TEXT("frame"))) == StartFrame + 70
		&& static_cast<int32>(GetJsonNumber(GetJsonArrayObject(MovedTargets, TEXT("transform_keyframes"), 0), TEXT("frame"))) == StartFrame + 100
		&& !GetJsonBool(MovedTargets, TEXT("is_stale"), true));
	const FAnimGenOfflineTargetPoseKeyframe* MovedPose = FindStoredPose(*Section, 60);
	TestTrue(TEXT("The scripted pose moved with its key"), PoseBeforeMove && MovedPose
		&& GetStoredBonePosition(*Section, *MovedPose, TEXT("hand_l")).Equals(HandBeforeMove, 0.01));
	AddExpectedMessagePlain(TEXT("would fall outside the range"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A range that leaves a target key outside is refused"), Subsystem->SetSectionRange(Section, StartFrame + 10, StartFrame + 60).IsEmpty());
	AddExpectedMessagePlain(TEXT("must lie after StartFrame"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("An empty range is refused"), Subsystem->SetSectionRange(Section, StartFrame + 10, StartFrame + 10).IsEmpty());
	TestTrue(TEXT("Refused ranges leave the section and its targets alone"), Section->GetTargetPoseData().PoseKeyframes.Num() == 1
		&& static_cast<int32>(GetJsonNumber(ParseJson(Subsystem->DescribeSection(Section)), TEXT("end_frame"))) == EndFrame + 10);

	// The character path. A speed resizes the section, which must never leave a target key behind the new end.
	AddExpectedMessagePlain(TEXT("target keys lie behind that"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A path that would end the section before its target keys is refused"),
		Subsystem->SetCharacterPath(Section, {FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0)}, 100.0f).IsEmpty());
	AddExpectedMessagePlain(TEXT("is not a usable location"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A world point that is not a number is refused"),
		Subsystem->SetCharacterPath(Section, {FVector(NotANumber, 0.0, 0.0), FVector(100.0, 0.0, 0.0)}, 140.0f).IsEmpty());
	AddExpectedMessagePlain(TEXT("must be numbers"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A facing yaw that is not a number is refused"),
		Subsystem->SetCharacterPath(Section, {FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0)}, 0.0f, false, NotANumber).IsEmpty());
	AddExpectedMessagePlain(TEXT("A path may be at most"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A path of ten thousand km is refused"),
		Subsystem->SetCharacterPath(Section, {FVector(0.0, 0.0, 0.0), FVector(9.0e6, 0.0, 0.0), FVector(9.0e6, 9.0e6, 0.0)}, 0.0f).IsEmpty());
	TestTrue(TEXT("Refused paths leave the range and the targets alone"), Section->GetTargetPoseData().PoseKeyframes.Num() == 1
		&& static_cast<int32>(GetJsonNumber(ParseJson(Subsystem->DescribeSection(Section)), TEXT("end_frame"))) == EndFrame + 10);
	const TSharedPtr<FJsonObject> KeptPath = ParseJson(Subsystem->SetCharacterPath(Section, {FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0)}, 0.0f));
	TestTrue(TEXT("A path with speed zero keeps the duration and the targets"), KeptPath.IsValid()
		&& FMath::IsNearlyEqual(GetJsonNumber(KeptPath, TEXT("path_length")), 100.0, 1.0)
		&& static_cast<int32>(GetJsonNumber(KeptPath, TEXT("num_removed_target_keys"))) == 0 && Section->GetTargetPoseData().PoseKeyframes.Num() == 1);

	// The facing yaw of a path means the same as every other facing yaw, whatever axis the model of the generator faces.
	Generator->TestFacingAxis = FVector::YAxisVector;
	const TSharedPtr<FJsonObject> FixedFacing = ParseJson(Subsystem->SetCharacterPath(Section, {FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0)}, 0.0f, false, 0.0f));
	const TSharedPtr<FJsonObject> TurnedFacing = ParseJson(Subsystem->SetCharacterPath(Section, {FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0)}, 0.0f, false, 90.0f));
	const TSharedPtr<FJsonObject> PathFacing = ParseJson(Subsystem->SetCharacterPath(Section, {FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0)}, 0.0f, true, 0.0f));
	TestTrue(TEXT("A fixed facing yaw of zero faces world X"), FixedFacing.IsValid()
		&& FMath::Abs(FMath::FindDeltaAngleDegrees(GetJsonNumber(GetJsonObject(FixedFacing, TEXT("start")), TEXT("facing_yaw")), 0.0)) < 1.0);
	TestTrue(TEXT("A fixed facing yaw of 90 faces world Y"), TurnedFacing.IsValid()
		&& FMath::Abs(FMath::FindDeltaAngleDegrees(GetJsonNumber(GetJsonObject(TurnedFacing, TEXT("start")), TEXT("facing_yaw")), 90.0)) < 1.0);
	TestTrue(TEXT("Facing along a path that runs along X faces world X"), PathFacing.IsValid()
		&& FMath::Abs(FMath::FindDeltaAngleDegrees(GetJsonNumber(GetJsonObject(PathFacing, TEXT("end")), TEXT("facing_yaw")), 0.0)) < 1.0);
	Generator->TestFacingAxis = FVector::ForwardVector;

	// A trajectory generator decides the new range itself. The target keys it leaves outside are removed and reported.
	const TSharedPtr<FJsonObject> ShrunkPath = ParseJson(Subsystem->GenerateTrajectory(Section, UAnimGenOfflineStraightTrajectoryGenerator::StaticClass(),
		TEXT("{\"Mode\": \"Distance\", \"Distance\": 100, \"SpeedProfile\": {\"Speed\": 100}}")));
	if (TestTrue(TEXT("GenerateTrajectory returns the path"), ShrunkPath.IsValid()))
	{
		TestTrue(TEXT("The trajectory resized the section"), FMath::IsNearlyEqual(GetJsonNumber(ShrunkPath, TEXT("duration_seconds")), 1.0, 0.1));
		TestTrue(TEXT("The target keys behind the new end are reported as removed"), static_cast<int32>(GetJsonNumber(ShrunkPath, TEXT("num_removed_target_keys"))) == 4
			&& GetNumJsonEntries(ShrunkPath, TEXT("removed_pose_target_frames")) == 1 && GetNumJsonEntries(ShrunkPath, TEXT("removed_transform_target_frames")) == 1);
		FMovieSceneAudioTriggerChannel* PoseChannel = Generator->GetTargetPoseChannel();
		FMovieSceneAudioTriggerChannel* TransformChannel = Generator->GetTargetTransformChannel();
		TestTrue(TEXT("No target key and no stored target is left behind the new end"), PoseChannel && TransformChannel && PoseChannel->GetTimes().IsEmpty()
			&& TransformChannel->GetTimes().IsEmpty() && Section->GetTargetPoseData().PoseKeyframes.IsEmpty() && Section->GetTargetPoseData().TransformKeyframes.IsEmpty());
	}
	AddExpectedMessagePlain(TEXT("has no property named"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	const UAnimGenOfflineTrajectoryGenerator* TrajectoryBefore = Section->GetTrajectoryGenerator();
	const FString TrajectoryPropertiesBefore = Subsystem->GetTrajectoryGeneratorProperties(Section);
	TestTrue(TEXT("A trajectory with an unknown property generates nothing"),
		Subsystem->GenerateTrajectory(Section, nullptr, TEXT("{\"Distance\": 250, \"NoSuchProperty\": 1}")).IsEmpty());
	TestTrue(TEXT("A refused trajectory leaves the trajectory generator as it was"), Section->GetTrajectoryGenerator() == TrajectoryBefore
		&& Subsystem->GetTrajectoryGeneratorProperties(Section) == TrajectoryPropertiesBefore);

	// Replacing the pose generator makes Sequencer ask about the character mesh in some setups. A script never sees a dialog.
	bool bSawGeneratorChange = false;
	bool bWasUnattended = false;
	const UAnimGenOfflinePoseGenerator* GeneratorBefore = Section->GetPoseGenerator();
	const FDelegateHandle ChangeHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda(
		[Section, &bSawGeneratorChange, &bWasUnattended](UObject* Object, FPropertyChangedEvent& ChangedEvent)
		{
			if (Object == Section && ChangedEvent.GetPropertyName() == UAnimGenOfflineGeneratorSection::GetPoseGeneratorPropertyName())
			{
				bSawGeneratorChange = true;
				bWasUnattended = GIsRunningUnattendedScript;
			}
		});
	const TSharedPtr<FJsonObject> ReplacedJson = ParseJson(Subsystem->SetPoseGenerator(Section, UAnimGenOfflineScriptingTestGenerator::StaticClass()));
	const UAnimGenOfflinePoseGenerator* ReplacedGenerator = Section->GetPoseGenerator();
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ChangeHandle);
	TestTrue(TEXT("SetPoseGenerator replaces the generator"), ReplacedGenerator && ReplacedGenerator != GeneratorBefore
		&& GetSwitchedGeneratorClass(ReplacedJson) == UAnimGenOfflineScriptingTestGenerator::StaticClass()->GetPathName());
	TestTrue(TEXT("The generator change is announced while dialogs are suppressed"), bSawGeneratorChange && bWasUnattended);
	TestFalse(TEXT("Dialogs are not left suppressed after the call"), GIsRunningUnattendedScript);

	// A section without an end frame makes the engine assert when its range is read, so the functions refuse it first.
	Section->SetEndFrame(TRangeBound<FFrameNumber>::Open());
	AddExpectedMessagePlain(TEXT("the section has no closed range"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 3);
	TestTrue(TEXT("A section with an open range describes nothing"), Subsystem->DescribeSection(Section).IsEmpty());
	TestTrue(TEXT("A section with an open range reads no targets"), Subsystem->GetTargets(Section, false).IsEmpty());
	TestTrue(TEXT("A section with an open range adds no keys"), Subsystem->AddTargetPoseKeys(Section, {StartFrame + 20}).IsEmpty());
	const TSharedPtr<FJsonObject> RepairedRange = ParseJson(Subsystem->SetSectionRange(Section, StartFrame, StartFrame + 60));
	TestTrue(TEXT("SetSectionRange gives the section a closed range again"), GetJsonBool(RepairedRange, TEXT("changed"))
		&& static_cast<int32>(GetJsonNumber(RepairedRange, TEXT("end_frame"))) == StartFrame + 60 && !Subsystem->DescribeSection(Section).IsEmpty());

	// With an animation on the section, replacing the generator has to remove that animation.
	State->Generate(false);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			UAnimGenOfflineGeneratorSection* GeneratedSection = State->Section.Get();
			if (!Subsystem || !GeneratedSection)
			{
				AddError(TEXT("The scripting subsystem or the test section went away while the test ran."));
				return true;
			}
			if (FPlatformTime::Seconds() - State->PhaseStartTimeSeconds > 90.0)
			{
				AddError(TEXT("The generation of the targets test timed out."));
				Subsystem->CancelGeneration(nullptr);
				return true;
			}
			const TSharedPtr<FJsonObject> SectionReport = State->FindFinishedSectionReport();
			if (!SectionReport.IsValid())
			{
				return false;
			}
			if (!TestEqual(TEXT("The section generates"), GetJsonString(SectionReport, TEXT("status")), FString(TEXT("generated"))))
			{
				AddError(FString::Printf(TEXT("The generation reported: %s"), *GetJsonString(SectionReport, TEXT("error"))));
				return true;
			}
			TestTrue(TEXT("The section has an animation"), GeneratedSection->GetFrameData().IsValid());
			Subsystem->AddTargetPoseKeys(GeneratedSection, {static_cast<int32>(GetJsonNumber(ParseJson(Subsystem->DescribeSection(GeneratedSection)), TEXT("start_frame")))});
			TestEqual(TEXT("The section has a target"), GeneratedSection->GetTargetPoseData().PoseKeyframes.Num(), 1);
			const TArray<FVector3f> BonesBefore = GeneratedSection->GetTargetPoseData().PoseKeyframes.IsEmpty()
				? TArray<FVector3f>()
				: GeneratedSection->GetTargetPoseData().PoseKeyframes[0].BonePositions;
			const TSharedPtr<FJsonObject> ReplacedJson = ParseJson(Subsystem->SetPoseGenerator(GeneratedSection, UAnimGenOfflineScriptingTestGenerator::StaticClass()));
			const TArray<FAnimGenOfflineTargetPoseKeyframe>& PosesAfter = GeneratedSection->GetTargetPoseData().PoseKeyframes;
			TestFalse(TEXT("Replacing the generator removes the animation it made"), GeneratedSection->GetFrameData().IsValid());
			TestTrue(TEXT("Replacing the generator keeps the stored targets"), PosesAfter.Num() == 1 && !BonesBefore.IsEmpty()
				&& PosesAfter[0].BonePositions == BonesBefore
				&& static_cast<int32>(GetJsonNumber(GetJsonObject(ReplacedJson, TEXT("carried")), TEXT("target_poses"))) == 1
				&& GetNumJsonEntries(ReplacedJson, TEXT("dropped")) == 0);
			TestTrue(TEXT("The section is outdated"), GeneratedSection->GetNeedsRegenerate());
			return true;
		}));
	return true;
}

// 1. Create a character with the scripting test generator, add a left hand key and offset its stored hand.
// 2. Verify a full body key keeps the scripted pose, bRecapture captures the frame again, also with an effector key, and bRecapture with bFromGeneratedPose is refused.
// 3. Verify GetTargets lists the pose target channels and the frame range, then key channels by id, and verify an unknown or empty id, a channel without a stored pose and a rig write without a Control Rig are refused.
// 4. Verify limb edits that would detach a hand or foot are refused, and a key moved on its channel carries its pose when a key is added on its new frame.
// 5. Move keys with their stored pose and target transform and undo the move, then verify a keyed destination blocks a move unless it is overwritten and bad moves are refused.
// 6. The fixture closes the sequence, shuts down the test worker and resets the undo history on teardown.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingTargetKeysTest, "Animation.AnimGenOffline.Core.Scripting.TargetKeys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingTargetKeysTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem || !GEditor)
	{
		return false;
	}
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);

	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	UAnimGenOfflineScriptingTestGenerator* Generator = Section ? Cast<UAnimGenOfflineScriptingTestGenerator>(Section->GetPoseGenerator()) : nullptr;
	const TSharedPtr<ISequencer> Sequencer = State->Sequence.IsValid() ? State->Sequence->GetSequencer() : nullptr;
	const TSharedPtr<FJsonObject> Description = Section ? ParseJson(Subsystem->DescribeSection(Section)) : nullptr;
	if (!TestNotNull(TEXT("The section has the scripting test generator"), Generator) || !Section || !Generator || !Sequencer.IsValid() || !Description.IsValid())
	{
		return false;
	}
	TArray<FFrameNumber> GridTicks;
	if (!TestTrue(TEXT("The section has a target frame grid"), FAnimGenOfflineTargetPoseKeyingDriver::GetTargetFrameGridTicks(*Sequencer, *Section, GridTicks))
		|| !TestTrue(TEXT("The section is long enough for the test keys"), GridTicks.Num() > 120))
	{
		return false;
	}
	const int32 StartFrame = static_cast<int32>(GetJsonNumber(Description, TEXT("start_frame")));
	const auto ArePosesEqual = [](const TArray<FVector3f>& FirstBones, const TArray<FVector3f>& SecondBones)
	{
		bool bEqual = FirstBones.Num() == SecondBones.Num() && !FirstBones.IsEmpty();
		for (int32 BoneIndex = 0; bEqual && BoneIndex < FirstBones.Num(); ++BoneIndex)
		{
			bEqual = FVector(FirstBones[BoneIndex]).Equals(FVector(SecondBones[BoneIndex]), 0.01);
		}
		return bEqual;
	};
	const auto FindStoredTransform = [Section](int32 FrameIndex)
	{
		return Section->GetTargetPoseData().TransformKeyframes.FindByPredicate([FrameIndex](const FAnimGenOfflineTargetTransformKeyframe& Keyframe)
			{
				return Keyframe.FrameIndex == FrameIndex;
			});
	};

	// A scripted pose stays when a key is added on its frame, and is captured again only on request.
	Subsystem->AddEffectorTargetKeys(Section, {EAnimGenOfflineEffector::LeftHand}, {StartFrame + 60});
	const FAnimGenOfflineTargetPoseKeyframe* CapturedPose = FindStoredPose(*Section, 60);
	if (!TestNotNull(TEXT("The key has a stored pose"), CapturedPose) || !CapturedPose)
	{
		return false;
	}
	const FVector CapturedHand = GetStoredBonePosition(*Section, *CapturedPose, TEXT("hand_l"));
	const FVector ScriptedHand = CapturedHand + FVector(0.0, 0.0, 15.0);
	Subsystem->OffsetTargetPoseBones(Section, StartFrame + 60, {FName("LeftHand")}, {}, {FVector(0.0, 0.0, 15.0)}, {}, EAnimGenOfflineTargetSpace::World);

	const TSharedPtr<FJsonObject> KeptTargets = ParseJson(Subsystem->AddTargetPoseKeys(Section, {StartFrame + 60}));
	const FAnimGenOfflineTargetPoseKeyframe* KeptPose = FindStoredPose(*Section, 60);
	TestTrue(TEXT("Without bRecapture the frame keeps its scripted pose"), KeptPose && KeptPose->bIsFullBodyTarget
		&& GetStoredBonePosition(*Section, *KeptPose, TEXT("hand_l")).Equals(ScriptedHand, 0.01) && GetNumJsonEntries(KeptTargets, TEXT("recaptured_frames")) == 0);

	const TSharedPtr<FJsonObject> RecapturedTargets = ParseJson(Subsystem->AddTargetPoseKeys(Section, {StartFrame + 60}, true));
	const FAnimGenOfflineTargetPoseKeyframe* RecapturedPose = FindStoredPose(*Section, 60);
	TestTrue(TEXT("bRecapture stores the pose the character shows now"), RecapturedPose
		&& GetStoredBonePosition(*Section, *RecapturedPose, TEXT("hand_l")).Equals(CapturedHand, 0.01));
	const TArray<TSharedPtr<FJsonValue>>* RecapturedFrames = nullptr;
	TestTrue(TEXT("The result names the recaptured frame"), RecapturedTargets.IsValid() && RecapturedTargets->TryGetArrayField(TEXT("recaptured_frames"), RecapturedFrames)
		&& RecapturedFrames && RecapturedFrames->Num() == 1 && (*RecapturedFrames)[0].IsValid()
		&& static_cast<int32>((*RecapturedFrames)[0]->AsNumber()) == StartFrame + 60);
	TestTrue(TEXT("A recapture outdates the animation and leaves no capture pending"), Section->GetNeedsRegenerate()
		&& Section->GetTargetPoseData().PoseKeyframes.Num() == 1 && Section->GetTargetPoseData().PendingRecaptureTicks.IsEmpty());

	Subsystem->OffsetTargetPoseBones(Section, StartFrame + 60, {FName("LeftHand")}, {}, {FVector(0.0, 0.0, 15.0)}, {}, EAnimGenOfflineTargetSpace::World);
	const TSharedPtr<FJsonObject> EffectorRecapture = ParseJson(Subsystem->AddEffectorTargetKeys(Section, {EAnimGenOfflineEffector::RightHand},
		{StartFrame + 60, StartFrame + 20}, false, true));
	const FAnimGenOfflineTargetPoseKeyframe* EffectorRecapturedPose = FindStoredPose(*Section, 60);
	TestTrue(TEXT("An effector key with bRecapture captures the frame again"), EffectorRecapturedPose
		&& GetStoredBonePosition(*Section, *EffectorRecapturedPose, TEXT("hand_l")).Equals(CapturedHand, 0.01)
		&& EnumHasAllFlags(EffectorRecapturedPose->Effectors, EAnimGenOfflineEffector::LeftHand | EAnimGenOfflineEffector::RightHand));
	TestTrue(TEXT("A frame without a stored pose is a new capture, not a recapture"), FindStoredPose(*Section, 20) != nullptr
		&& GetNumJsonEntries(EffectorRecapture, TEXT("recaptured_frames")) == 1);
	AddExpectedMessagePlain(TEXT("name two different sources"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("bRecapture together with bFromGeneratedPose is refused"),
		Subsystem->AddEffectorTargetKeys(Section, {EAnimGenOfflineEffector::LeftHand}, {StartFrame + 60}, true, true).IsEmpty());
	Subsystem->OffsetTargetPoseBones(Section, StartFrame + 60, {FName("LeftHand")}, {}, {FVector(0.0, 0.0, 15.0)}, {}, EAnimGenOfflineTargetSpace::World);

	// Channels by id, which is what the Add Key menu of the viewport lists.
	const TSharedPtr<FJsonObject> ChannelTargets = ParseJson(Subsystem->GetTargets(Section, false));
	const int32 NumChannels = GetNumJsonEntries(ChannelTargets, TEXT("pose_target_channels"));
	int32 LeftFootChannelIndex = INDEX_NONE;
	for (int32 ChannelIndex = 0; ChannelIndex < NumChannels; ++ChannelIndex)
	{
		if (GetJsonString(GetJsonArrayObject(ChannelTargets, TEXT("pose_target_channels"), ChannelIndex), TEXT("id")) == TEXT("LeftFoot"))
		{
			LeftFootChannelIndex = ChannelIndex;
		}
	}
	TestTrue(TEXT("GetTargets lists the pose target channels with id and display name"), NumChannels == 6 && LeftFootChannelIndex != INDEX_NONE
		&& GetJsonString(GetJsonArrayObject(ChannelTargets, TEXT("pose_target_channels"), LeftFootChannelIndex), TEXT("display_name")) == TEXT("Left Foot")
		&& GetJsonString(GetJsonArrayObject(ChannelTargets, TEXT("pose_target_channels"), 0), TEXT("id")) == TEXT("FullBody"));
	const int32 EndFrame = static_cast<int32>(GetJsonNumber(Description, TEXT("end_frame")));
	TestTrue(TEXT("GetTargets names the exclusive end and the last frame of the section"), EndFrame > StartFrame
		&& static_cast<int32>(GetJsonNumber(ChannelTargets, TEXT("start_frame"))) == StartFrame
		&& static_cast<int32>(GetJsonNumber(ChannelTargets, TEXT("end_frame_exclusive"))) == EndFrame
		&& static_cast<int32>(GetJsonNumber(ChannelTargets, TEXT("last_frame"))) == EndFrame - 1
		&& static_cast<int32>(GetJsonNumber(ChannelTargets, TEXT("end_frame"))) == EndFrame);
	TestEqual(TEXT("A character without a Control Rig reports none"), GetJsonString(ChannelTargets, TEXT("rig")), FString(TEXT("none")));

	const TSharedPtr<FJsonObject> ByChannel = ParseJson(Subsystem->AddPoseTargetChannelKeys(Section, {FName("LeftFoot")}, {StartFrame + 90}));
	const FMovieSceneAudioTriggerChannel* LeftFootChannel = Generator->GetEffectorTargetChannel(EAnimGenOfflineEffector::LeftFoot);
	const FMovieSceneAudioTriggerChannel* RightFootChannel = Generator->GetEffectorTargetChannel(EAnimGenOfflineEffector::RightFoot);
	const FAnimGenOfflineTargetPoseKeyframe* FootPose = FindStoredPose(*Section, 90);
	TestTrue(TEXT("A channel id keys that channel only"), LeftFootChannel && RightFootChannel && LeftFootChannel->GetTimes().Num() == 1
		&& LeftFootChannel->GetTimes()[0] == GridTicks[90] && RightFootChannel->GetTimes().IsEmpty()
		&& FootPose && FootPose->Effectors == EAnimGenOfflineEffector::LeftFoot && !FootPose->bIsFullBodyTarget);
	const TSharedRef<FJsonObject> LeftFootChannelJson = GetJsonArrayObject(ByChannel, TEXT("pose_target_channels"), LeftFootChannelIndex);
	const TArray<TSharedPtr<FJsonValue>>* LeftFootKeyFrames = nullptr;
	TestTrue(TEXT("The result lists the key under its channel"), LeftFootChannelJson->TryGetArrayField(TEXT("key_frames"), LeftFootKeyFrames) && LeftFootKeyFrames
		&& LeftFootKeyFrames->Num() == 1 && (*LeftFootKeyFrames)[0].IsValid() && static_cast<int32>((*LeftFootKeyFrames)[0]->AsNumber()) == StartFrame + 90);
	Subsystem->AddPoseTargetChannelKeys(Section, {FName("FullBody")}, {StartFrame + 90});
	const FAnimGenOfflineTargetPoseKeyframe* FullBodyByIdPose = FindStoredPose(*Section, 90);
	TestTrue(TEXT("The full body channel is keyed by its id"), FullBodyByIdPose && FullBodyByIdPose->bIsFullBodyTarget
		&& FullBodyByIdPose->Effectors == EAnimGenOfflineEffector::LeftFoot);
	AddExpectedMessagePlain(TEXT("is not a pose target channel of this generator"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("An unknown channel id adds nothing"), Subsystem->AddPoseTargetChannelKeys(Section, {FName("NoSuchChannel")}, {StartFrame + 100}).IsEmpty()
		&& !FindStoredPose(*Section, 100));
	AddExpectedMessagePlain(TEXT("ChannelIds is empty"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("No channel id adds nothing"), Subsystem->AddPoseTargetChannelKeys(Section, {}, {StartFrame + 100}).IsEmpty());

	// A channel that a generator lists beyond full body and the effectors takes no stored pose, so a key on it is refused.
	Generator->bTestExtraPoseTargetChannel = true;
	const TSharedPtr<FJsonObject> ExtraChannelTargets = ParseJson(Subsystem->GetTargets(Section, false));
	TestTrue(TEXT("GetTargets lists a channel without a stored pose as not keyable"), GetNumJsonEntries(ExtraChannelTargets, TEXT("pose_target_channels")) == 7
		&& !GetJsonBool(FindJsonEntry(ExtraChannelTargets, TEXT("pose_target_channels"), TEXT("id"), TEXT("TestExtra")), TEXT("keyable"), true)
		&& GetJsonBool(FindJsonEntry(ExtraChannelTargets, TEXT("pose_target_channels"), TEXT("id"), TEXT("LeftFoot")), TEXT("keyable"))
		&& GetJsonBool(FindJsonEntry(ExtraChannelTargets, TEXT("pose_target_channels"), TEXT("id"), TEXT("FullBody")), TEXT("keyable")));
	AddExpectedMessagePlain(TEXT("takes no stored target pose"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A channel without a stored pose is refused"), Subsystem->AddPoseTargetChannelKeys(Section, {FName("TestExtra")}, {StartFrame + 100}).IsEmpty()
		&& !FindStoredPose(*Section, 100) && Generator->GetNumTestExtraPoseTargetKeys() == 0);
	Generator->bTestExtraPoseTargetChannel = false;
	AddExpectedMessagePlain(TEXT("has no Control Rig to write the stored target poses to"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A character without a Control Rig has no rig to write to"), Subsystem->ApplyTargetPoseToControlRig(Section, {}).IsEmpty());

	// A hand or foot must stay on its limb, also when the caller holds the limb bones in place itself.
	const FAnimGenOfflineTargetPoseKeyframe* PoseBeforeReach = FindStoredPose(*Section, 60);
	const TArray<FVector3f> BonesBeforeReach = PoseBeforeReach ? PoseBeforeReach->BonePositions : TArray<FVector3f>();
	AddExpectedMessagePlain(TEXT("out of reach of its limb"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
	TestTrue(TEXT("A hand that leaves the lower arm that is edited with it is refused"), Subsystem->OffsetTargetPoseBones(Section, StartFrame + 60,
		{FName("LeftHand"), FName("lowerarm_l")}, {FRotator::ZeroRotator, FRotator(0.0, 10.0, 0.0)}, {FVector(40.0, 0.0, 0.0), FVector::ZeroVector}, {},
		EAnimGenOfflineTargetSpace::Character).IsEmpty());
	TestTrue(TEXT("A foot that leaves its pinned calf is refused"), Subsystem->OffsetTargetPoseBones(Section, StartFrame + 60, {FName("LeftFoot")}, {},
		{FVector(0.0, 0.0, 20.0)}, {FName("calf_l")}, EAnimGenOfflineTargetSpace::World).IsEmpty());
	const FAnimGenOfflineTargetPoseKeyframe* PoseAfterReach = FindStoredPose(*Section, 60);
	TestTrue(TEXT("Refused limb edits change nothing"), PoseAfterReach && ArePosesEqual(PoseAfterReach->BonePositions, BonesBeforeReach));

	// A key that was moved without these functions carries its pose along before another key is added on its new frame.
	Subsystem->AddEffectorTargetKeys(Section, {EAnimGenOfflineEffector::LeftHand}, {StartFrame + 30});
	Subsystem->OffsetTargetPoseBones(Section, StartFrame + 30, {FName("LeftHand")}, {}, {FVector(0.0, 0.0, 12.0)}, {}, EAnimGenOfflineTargetSpace::World);
	const FAnimGenOfflineTargetPoseKeyframe* PoseAtThirty = FindStoredPose(*Section, 30);
	const FVector ScriptedHandAtThirty = PoseAtThirty ? GetStoredBonePosition(*Section, *PoseAtThirty, TEXT("hand_l")) : FVector::ZeroVector;
	FMovieSceneAudioTriggerChannel* LeftHandChannel = Generator->GetEffectorTargetChannel(EAnimGenOfflineEffector::LeftHand);
	if (!TestNotNull(TEXT("The generator has a left hand channel"), LeftHandChannel) || !LeftHandChannel || !PoseAtThirty)
	{
		return false;
	}
	TArray<FFrameNumber> LeftHandKeyTimes;
	TArray<FKeyHandle> LeftHandKeyHandles;
	LeftHandChannel->GetKeys(TRange<FFrameNumber>::All(), &LeftHandKeyTimes, &LeftHandKeyHandles);
	const int32 MovedKeyIndex = LeftHandKeyTimes.IndexOfByKey(GridTicks[30]);
	if (TestTrue(TEXT("The left hand channel keys frame 30"), LeftHandKeyHandles.IsValidIndex(MovedKeyIndex)))
	{
		LeftHandChannel->SetKeyTimes(MakeArrayView(&LeftHandKeyHandles[MovedKeyIndex], 1), MakeArrayView(&GridTicks[45], 1));
		TestTrue(TEXT("The targets read as stale after a key moved elsewhere"), GetJsonBool(ParseJson(Subsystem->GetTargets(Section, false)), TEXT("is_stale")));
		Subsystem->AddEffectorTargetKeys(Section, {EAnimGenOfflineEffector::RightHand}, {StartFrame + 45});
		const FAnimGenOfflineTargetPoseKeyframe* MigratedPose = FindStoredPose(*Section, 45);
		TestTrue(TEXT("The moved key kept its scripted pose when a key was added on its new frame"), MigratedPose && !FindStoredPose(*Section, 30)
			&& GetStoredBonePosition(*Section, *MigratedPose, TEXT("hand_l")).Equals(ScriptedHandAtThirty, 0.01)
			&& EnumHasAllFlags(MigratedPose->Effectors, EAnimGenOfflineEffector::LeftHand | EAnimGenOfflineEffector::RightHand));
	}

	// Moving keys in time takes the stored pose and the stored target transform along.
	Subsystem->SetMovementSource(Section, EAnimGenOfflineMovementSource::GeneratedAnimation);
	Subsystem->AddTargetLocationKeys(Section, {StartFrame + 60}, {FVector(100.0, 50.0, 0.0)}, {90.0f});
	const FAnimGenOfflineTargetPoseKeyframe* PoseBeforeMove = FindStoredPose(*Section, 60);
	const FAnimGenOfflineTargetTransformKeyframe* TransformBeforeMove = FindStoredTransform(60);
	if (!TestTrue(TEXT("The frame has a pose and a transform to move"), PoseBeforeMove && TransformBeforeMove) || !PoseBeforeMove || !TransformBeforeMove)
	{
		return false;
	}
	const TArray<FVector3f> BonesBeforeMove = PoseBeforeMove->BonePositions;
	const FTransform StoredTransformBeforeMove = TransformBeforeMove->Transform;

	const TSharedPtr<FJsonObject> MovedTargets = ParseJson(Subsystem->MoveTargetKeys(Section, {StartFrame + 60}, {StartFrame + 75}));
	const FAnimGenOfflineTargetPoseKeyframe* MovedPose = FindStoredPose(*Section, 75);
	const FAnimGenOfflineTargetTransformKeyframe* MovedTransform = FindStoredTransform(75);
	TestTrue(TEXT("The stored pose moved with its keys"), MovedPose && !FindStoredPose(*Section, 60) && ArePosesEqual(MovedPose->BonePositions, BonesBeforeMove));
	TestTrue(TEXT("The stored target transform moved with its key"), MovedTransform && !FindStoredTransform(60)
		&& MovedTransform->Transform.Equals(StoredTransformBeforeMove, 0.01));
	TestTrue(TEXT("The channel keys sit on the destination frame"), LeftHandChannel->GetTimes().Contains(GridTicks[75]) && !LeftHandChannel->GetTimes().Contains(GridTicks[60]));
	TestTrue(TEXT("The result lists the move"), GetNumJsonEntries(MovedTargets, TEXT("moved")) == 1 && GetNumJsonEntries(MovedTargets, TEXT("blocked_moves")) == 0
		&& static_cast<int32>(GetJsonNumber(GetJsonArrayObject(MovedTargets, TEXT("moved"), 0), TEXT("from"))) == StartFrame + 60
		&& static_cast<int32>(GetJsonNumber(GetJsonArrayObject(MovedTargets, TEXT("moved"), 0), TEXT("to"))) == StartFrame + 75
		&& !GetJsonBool(MovedTargets, TEXT("is_stale"), true));

	TestTrue(TEXT("The move can be undone"), GEditor->UndoTransaction());
	const FAnimGenOfflineTargetPoseKeyframe* UndonePose = FindStoredPose(*Section, 60);
	const FAnimGenOfflineTargetTransformKeyframe* UndoneTransform = FindStoredTransform(60);
	TestTrue(TEXT("Undo puts the keys and their stored targets back"), UndonePose && !FindStoredPose(*Section, 75) && ArePosesEqual(UndonePose->BonePositions, BonesBeforeMove)
		&& UndoneTransform && !FindStoredTransform(75) && UndoneTransform->Transform.Equals(StoredTransformBeforeMove, 0.01)
		&& LeftHandChannel->GetTimes().Contains(GridTicks[60]));

	// A destination that is keyed blocks the move, unless it may be overwritten.
	const FAnimGenOfflineTargetPoseKeyframe* DestinationBefore = FindStoredPose(*Section, 90);
	const TArray<FVector3f> DestinationBonesBefore = DestinationBefore ? DestinationBefore->BonePositions : TArray<FVector3f>();
	const TSharedPtr<FJsonObject> BlockedTargets = ParseJson(Subsystem->MoveTargetKeys(Section, {StartFrame + 60}, {StartFrame + 90}));
	const FAnimGenOfflineTargetPoseKeyframe* BlockedSource = FindStoredPose(*Section, 60);
	const FAnimGenOfflineTargetPoseKeyframe* BlockedDestination = FindStoredPose(*Section, 90);
	TestTrue(TEXT("A keyed destination blocks the move"), GetNumJsonEntries(BlockedTargets, TEXT("moved")) == 0 && GetNumJsonEntries(BlockedTargets, TEXT("blocked_moves")) == 1
		&& static_cast<int32>(GetJsonNumber(GetJsonArrayObject(BlockedTargets, TEXT("blocked_moves"), 0), TEXT("to"))) == StartFrame + 90);
	TestTrue(TEXT("A blocked move changes nothing"), BlockedSource && BlockedDestination && ArePosesEqual(BlockedSource->BonePositions, BonesBeforeMove)
		&& ArePosesEqual(BlockedDestination->BonePositions, DestinationBonesBefore) && EnumHasAnyFlags(BlockedDestination->Effectors, EAnimGenOfflineEffector::LeftFoot)
		&& FindStoredTransform(60) != nullptr);
	const TSharedPtr<FJsonObject> OverwrittenTargets = ParseJson(Subsystem->MoveTargetKeys(Section, {StartFrame + 60}, {StartFrame + 90}, true, true, true));
	const FAnimGenOfflineTargetPoseKeyframe* OverwrittenPose = FindStoredPose(*Section, 90);
	TestTrue(TEXT("bOverwrite replaces the pose of the destination"), GetNumJsonEntries(OverwrittenTargets, TEXT("moved")) == 1 && OverwrittenPose && !FindStoredPose(*Section, 60)
		&& ArePosesEqual(OverwrittenPose->BonePositions, BonesBeforeMove) && !EnumHasAnyFlags(OverwrittenPose->Effectors, EAnimGenOfflineEffector::LeftFoot)
		&& FindStoredTransform(90) != nullptr && !FindStoredTransform(60));

	// The destination gave up the keys it held, the keys of the source sit there now, and the stored targets match the keys.
	const FMovieSceneAudioTriggerChannel* FullBodyChannel = Generator->GetTargetPoseChannel();
	int32 NumFullBodyKeysOnDestination = 0;
	if (FullBodyChannel)
	{
		for (const FFrameNumber& KeyTime : FullBodyChannel->GetTimes())
		{
			NumFullBodyKeysOnDestination += KeyTime == GridTicks[90] ? 1 : 0;
		}
	}
	TestTrue(TEXT("The destination holds the keys of the source and none of its own"), FullBodyChannel && NumFullBodyKeysOnDestination == 1
		&& !FullBodyChannel->GetTimes().Contains(GridTicks[60]) && LeftHandChannel->GetTimes().Contains(GridTicks[90])
		&& !LeftHandChannel->GetTimes().Contains(GridTicks[60]) && LeftFootChannel && !LeftFootChannel->GetTimes().Contains(GridTicks[90]));
	TestTrue(TEXT("The overwrite leaves the stored targets in step with the keys"), !GetJsonBool(OverwrittenTargets, TEXT("is_stale"), true)
		&& GetNumJsonEntries(OverwrittenTargets, TEXT("blocked_moves")) == 0 && GetJsonString(OverwrittenTargets, TEXT("rig")) == TEXT("none")
		&& !GetJsonBool(OverwrittenTargets, TEXT("control_rig_keyed"), true));

	const int32 NumPosesBeforeErrors = Section->GetTargetPoseData().PoseKeyframes.Num();
	AddExpectedMessagePlain(TEXT("there is no target key to move at frame"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A source frame without a key is refused"), Subsystem->MoveTargetKeys(Section, {StartFrame + 10}, {StartFrame + 11}).IsEmpty());
	AddExpectedMessagePlain(TEXT("Pass one destination frame per source frame"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Frame lists of different length are refused"), Subsystem->MoveTargetKeys(Section, {StartFrame + 90}, {}).IsEmpty());
	AddExpectedMessagePlain(TEXT("is listed more than once in ToFrames"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Two keys cannot move onto one frame"), Subsystem->MoveTargetKeys(Section, {StartFrame + 20, StartFrame + 45}, {StartFrame + 100, StartFrame + 100}).IsEmpty());
	AddExpectedMessagePlain(TEXT("would move onto itself"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A move onto the same frame is refused"), Subsystem->MoveTargetKeys(Section, {StartFrame + 90}, {StartFrame + 90}).IsEmpty());
	AddExpectedMessagePlain(TEXT("frame 100000 is outside the section"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A destination outside the section is refused"), Subsystem->MoveTargetKeys(Section, {StartFrame + 90}, {100000}).IsEmpty());
	TestEqual(TEXT("Refused moves change no stored pose"), Section->GetTargetPoseData().PoseKeyframes.Num(), NumPosesBeforeErrors);
	return true;
}

namespace UE::AnimGenOffline::Tests::Scripting
{
	// A scripting test character for the target tests, by default with an FK authoring rig whose backward solve takes any pose exactly.
	struct FTargetRigFixture
	{
		TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
		UAnimGenOfflineScriptingSubsystem* Subsystem = nullptr;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		TWeakPtr<ISequencer> WeakSequencer;
		TArray<FFrameNumber> GridTicks;
		int32 StartFrame = 0;
		FGuid BindingGuid;

		// A latent test keeps the fixture over many ticks, and Sequencer allows no second strong reference to itself for that long.
		TSharedPtr<ISequencer> GetSequencer() const
		{
			return WeakSequencer.Pin();
		}

		bool Initialize(FAutomationTestBase& Test, bool bSetupRig = true)
		{
			Subsystem = FindScriptingSubsystem();
			if (!Test.TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem || !GEditor || !State->Initialize(Test, true))
			{
				return false;
			}
			Section = State->Section.Get();
			const TSharedPtr<ISequencer> Sequencer = State->Sequence.IsValid() ? State->Sequence->GetSequencer() : nullptr;
			WeakSequencer = Sequencer;
			const TSharedPtr<FJsonObject> Description = Section ? ParseJson(Subsystem->DescribeSection(Section)) : nullptr;
			if (!Test.TestNotNull(TEXT("The test section exists"), Section) || !Section || !Sequencer.IsValid() || !Description.IsValid())
			{
				return false;
			}
			if (!Test.TestTrue(TEXT("The section has a target frame grid"), FAnimGenOfflineTargetPoseKeyingDriver::GetTargetFrameGridTicks(*Sequencer, *Section, GridTicks))
				|| !Test.TestTrue(TEXT("The section is long enough for the test keys"), GridTicks.Num() > 120))
			{
				return false;
			}
			StartFrame = static_cast<int32>(GetJsonNumber(Description, TEXT("start_frame")));
			BindingGuid = Section->GetBindingGuid();
			if (!bSetupRig)
			{
				return true;
			}

			// An empty rig path sets up the FK rig.
			FText SetupError;
			const bool bRigSetUp = FAnimGenOfflineControlRigAuthoring::Setup(*Sequencer, BindingGuid, FSoftObjectPath(), SetupError, true);
			if (!Test.TestTrue(TEXT("The character gets an FK authoring rig"), bRigSetUp)
				|| !Test.TestTrue(TEXT("The rig is the authoring rig of the character"), FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, BindingGuid) != nullptr))
			{
				Test.AddError(FString::Printf(TEXT("The rig setup reported: %s"), *SetupError.ToString()));
				return false;
			}
			return true;
		}

		// The bone positions of the stored pose of a grid frame, or none when the frame has no stored pose.
		TArray<FVector3f> GetStoredBones(int32 FrameIndex) const
		{
			const FAnimGenOfflineTargetPoseKeyframe* Pose = Section ? FindStoredPose(*Section, FrameIndex) : nullptr;
			return Pose ? Pose->BonePositions : TArray<FVector3f>();
		}

		// The world transform of a bone in the stored pose of a grid frame, or identity when there is none.
		FTransform GetStoredBone(int32 FrameIndex, FName BoneName) const
		{
			const FAnimGenOfflineTargetPoseKeyframe* Pose = Section ? FindStoredPose(*Section, FrameIndex) : nullptr;
			const int32 BoneIndex = Section ? Section->GetTargetPoseData().BoneNames.IndexOfByKey(BoneName) : INDEX_NONE;
			if (!Pose || !Pose->BonePositions.IsValidIndex(BoneIndex) || !Pose->BoneRotations.IsValidIndex(BoneIndex))
			{
				return FTransform::Identity;
			}
			return FTransform(FQuat(Pose->BoneRotations[BoneIndex]), FVector(Pose->BonePositions[BoneIndex]));
		}

		// Reads the pose the rig holds on a grid frame: in edit mode a capture with bRecapture stores what the rig shows.
		// Nothing that writes the rig runs in between. The character is back in view mode afterwards.
		TArray<FVector3f> CaptureFromRig(FAutomationTestBase& Test, int32 FrameIndex)
		{
			TArray<FVector3f> RigBones;
			if (!Subsystem || !Section)
			{
				return RigBones;
			}
			Subsystem->SetCharacterEditing(Section, true);
			if (Test.TestTrue(TEXT("The character is in edit mode for the capture from the rig"), Subsystem->IsCharacterEditing(Section)))
			{
				Subsystem->AddTargetPoseKeys(Section, {StartFrame + FrameIndex}, true);
				RigBones = GetStoredBones(FrameIndex);
			}
			Subsystem->SetCharacterEditing(Section, false);
			Test.TestFalse(TEXT("The character is back in view mode after the capture from the rig"), Subsystem->IsCharacterEditing(Section));
			return RigBones;
		}

		// Whether the authoring rig has a key on the tick of a grid frame.
		bool HasRigKeyOnFrame(int32 FrameIndex) const
		{
			TArray<FFrameNumber> RigKeyTicks;
			const TSharedPtr<ISequencer> Sequencer = GetSequencer();
			if (Sequencer.IsValid() && GridTicks.IsValidIndex(FrameIndex))
			{
				FAnimGenOfflineTargetPoseKeyingDriver::GetControlRigKeyTicks(*Sequencer, BindingGuid, RigKeyTicks);
				return RigKeyTicks.Contains(GridTicks[FrameIndex]);
			}
			return false;
		}
	};

	// Largest distance in cm between the bones of two poses, or the largest number when they do not have the same bones.
	double GetMaxBoneDistance(const TArray<FVector3f>& FirstBones, const TArray<FVector3f>& SecondBones)
	{
		if (FirstBones.IsEmpty() || FirstBones.Num() != SecondBones.Num())
		{
			return TNumericLimits<double>::Max();
		}
		double MaxDistance = 0.0;
		for (int32 BoneIndex = 0; BoneIndex < FirstBones.Num(); ++BoneIndex)
		{
			MaxDistance = FMath::Max(MaxDistance, FVector::Dist(FVector(FirstBones[BoneIndex]), FVector(SecondBones[BoneIndex])));
		}
		return MaxDistance;
	}

	// The body bones an authoring rig drives. The helper bones of the mesh follow its post process animation, which moves them
	// up to 4.5 cm away from a stored pose on the forearm, so a pose read back from the shown mesh is not compared there.
	const FName RigDrivenBoneNames[] = {
		TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_03"), TEXT("spine_05"), TEXT("neck_01"), TEXT("head"),
		TEXT("clavicle_l"), TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("index_03_l"),
		TEXT("clavicle_r"), TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), TEXT("index_03_r"),
		TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), TEXT("ball_l"), TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"), TEXT("ball_r")};

	// Largest distance in cm between two poses over the bones a rig drives, or the largest number when a pose or a bone is missing.
	double GetMaxRigBoneDistance(const UAnimGenOfflineGeneratorSection* Section, const TArray<FVector3f>& FirstBones, const TArray<FVector3f>& SecondBones)
	{
		if (!Section || FirstBones.IsEmpty() || FirstBones.Num() != SecondBones.Num())
		{
			return TNumericLimits<double>::Max();
		}
		const TArray<FName>& BoneNames = Section->GetTargetPoseData().BoneNames;
		double MaxDistance = 0.0;
		for (const FName& BoneName : RigDrivenBoneNames)
		{
			const int32 BoneIndex = BoneNames.IndexOfByKey(BoneName);
			if (!FirstBones.IsValidIndex(BoneIndex))
			{
				return TNumericLimits<double>::Max();
			}
			MaxDistance = FMath::Max(MaxDistance, FVector::Dist(FVector(FirstBones[BoneIndex]), FVector(SecondBones[BoneIndex])));
		}
		return MaxDistance;
	}

	// Whether a result reports max_position_error as a number of cm below the limit. A null, which means nothing was written, fails.
	bool HasPositionErrorBelow(const TSharedPtr<FJsonObject>& Json, double LimitInCm)
	{
		double PositionError = 0.0;
		return Json.IsValid() && Json->TryGetNumberField(TEXT("max_position_error"), PositionError) && PositionError >= 0.0 && PositionError < LimitInCm;
	}

	// Whether a result reports that the rig was keyed with the stored pose, without a warning and within 1 cm.
	bool ReportsRigKeyed(const TSharedPtr<FJsonObject>& Json)
	{
		return GetJsonString(Json, TEXT("rig")) == TEXT("managed") && GetJsonBool(Json, TEXT("control_rig_keyed"))
			&& GetJsonString(Json, TEXT("control_rig_warning")).IsEmpty() && HasPositionErrorBelow(Json, 1.0);
	}

	// Polls the generation a state started. Returns true once the wait is over, with bOutGenerated set when the section generated.
	bool IsGenerationFinished(FAutomationTestBase& Test, FGenerationState& State, bool& bOutGenerated)
	{
		bOutGenerated = false;
		UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
		if (!Subsystem || !State.Section.IsValid())
		{
			Test.AddError(TEXT("The scripting subsystem or the test section went away while the test ran."));
			return true;
		}
		if (FPlatformTime::Seconds() - State.PhaseStartTimeSeconds > 90.0)
		{
			Test.AddError(TEXT("The generation of the target test timed out."));
			Subsystem->CancelGeneration(nullptr);
			return true;
		}
		const TSharedPtr<FJsonObject> SectionReport = State.FindFinishedSectionReport();
		if (!SectionReport.IsValid())
		{
			return false;
		}
		bOutGenerated = Test.TestEqual(TEXT("The section generates"), GetJsonString(SectionReport, TEXT("status")), FString(TEXT("generated")));
		if (!bOutGenerated)
		{
			Test.AddError(FString::Printf(TEXT("The generation reported: %s"), *GetJsonString(SectionReport, TEXT("error"))));
		}
		return true;
	}

	// Number of keys a channel holds on a tick.
	int32 GetNumKeysOnTick(const FMovieSceneAudioTriggerChannel* Channel, FFrameNumber Tick)
	{
		int32 NumKeys = 0;
		if (Channel)
		{
			for (const FFrameNumber& KeyTime : Channel->GetTimes())
			{
				NumKeys += KeyTime == Tick ? 1 : 0;
			}
		}
		return NumKeys;
	}
}

// 1. Create a character with the scripting test generator and an FK authoring Control Rig, and check that a rig write without a stored pose is refused.
// 2. Store poses with AddTargetPoseKeys, OffsetTargetPoseBones, SetTargetPoseBoneTransforms, AimTargetPoseBones and CopyTargetPose, and undo one offset.
// 3. After each edit read the pose back from the rig in edit mode, and expect the stored pose, a keyed rig result and the reported aim directions and warnings.
// 4. Replace a stored pose through the section and expect ApplyTargetPoseToControlRig to write it to the rig and to refuse a frame without a stored pose. Move a full body key by hand and expect the rig keyed on the frame the key moved to.
// 5. Move a rig control in edit mode and recapture, and expect the scripted hand to stay. The fixture closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingTargetRigTest, "Animation.AnimGenOffline.Core.Scripting.TargetRig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingTargetRigTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	FTargetRigFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	UAnimGenOfflineScriptingSubsystem* Subsystem = Fixture.Subsystem;
	UAnimGenOfflineGeneratorSection* Section = Fixture.Section;
	const TSharedPtr<ISequencer> SequencerPtr = Fixture.GetSequencer();
	if (!Subsystem || !Section || !SequencerPtr.IsValid() || !GEditor)
	{
		return false;
	}
	ISequencer& Sequencer = *SequencerPtr;
	const int32 StartFrame = Fixture.StartFrame;
	const int32 Frame = StartFrame + 60;

	TestEqual(TEXT("GetTargets reports the managed rig"), GetJsonString(ParseJson(Subsystem->GetTargets(Section, false)), TEXT("rig")), FString(TEXT("managed")));
	AddExpectedMessagePlain(TEXT("the section has no stored target pose to write"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Without a stored pose there is nothing to write to the rig"), Subsystem->ApplyTargetPoseToControlRig(Section, {}).IsEmpty());

	// AddTargetPoseKeys on a new frame in view mode stores the pose the character shows and puts that pose on the rig.
	const TSharedPtr<FJsonObject> KeyedTargets = ParseJson(Subsystem->AddTargetPoseKeys(Section, {Frame}));
	const TArray<FVector3f> CapturedBones = Fixture.GetStoredBones(60);
	if (!TestFalse(TEXT("The new key has a stored pose"), CapturedBones.IsEmpty()))
	{
		return false;
	}
	TestTrue(TEXT("A new key reports the rig keys it wrote and how closely the rig reproduces the pose"), ReportsRigKeyed(KeyedTargets));
	TestTrue(TEXT("A new key reports that it pinned the rig"), GetJsonBool(KeyedTargets, TEXT("control_rig_pinned")));
	TestTrue(TEXT("The rig holds the pose of the new key"), GetMaxRigBoneDistance(Section, Fixture.CaptureFromRig(*this, 60), CapturedBones) < 0.1);

	// OffsetTargetPoseBones.
	const FVector HandBeforeOffset = Fixture.GetStoredBone(60, TEXT("hand_l")).GetLocation();
	const TSharedPtr<FJsonObject> OffsetResult = ParseJson(Subsystem->OffsetTargetPoseBones(Section, Frame, {FName("LeftHand")}, {},
		{FVector(0.0, 0.0, 15.0)}, {}, EAnimGenOfflineTargetSpace::World));
	const TArray<FVector3f> OffsetBones = Fixture.GetStoredBones(60);
	TestTrue(TEXT("The offset is stored exactly"), Fixture.GetStoredBone(60, TEXT("hand_l")).GetLocation().Equals(HandBeforeOffset + FVector(0.0, 0.0, 15.0), 0.01));
	TestTrue(TEXT("The offset reports the rig keys it wrote"), ReportsRigKeyed(OffsetResult)
		&& static_cast<int32>(GetJsonNumber(OffsetResult, TEXT("frame"))) == Frame);
	const TArray<FVector3f> RigBonesAfterOffset = Fixture.CaptureFromRig(*this, 60);
	TestTrue(TEXT("The rig holds the offset pose"), GetMaxRigBoneDistance(Section, RigBonesAfterOffset, OffsetBones) < 0.1);
	TestTrue(TEXT("The rig no longer holds the pose from before the offset"), GetMaxRigBoneDistance(Section, RigBonesAfterOffset, CapturedBones) > 5.0);

	// Undo takes the stored pose and the rig keys back together.
	const TArray<FVector3f> BonesBeforeUndoneEdit = Fixture.GetStoredBones(60);
	Subsystem->OffsetTargetPoseBones(Section, Frame, {FName("LeftHand")}, {}, {FVector(0.0, 0.0, -10.0)}, {}, EAnimGenOfflineTargetSpace::World);
	TestTrue(TEXT("The offset changed the stored pose"), GetMaxBoneDistance(Fixture.GetStoredBones(60), BonesBeforeUndoneEdit) > 5.0);
	TestTrue(TEXT("The pose edit can be undone"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undo restores the stored pose"), GetMaxBoneDistance(Fixture.GetStoredBones(60), BonesBeforeUndoneEdit) < 0.01);
	TestTrue(TEXT("Undo restores the rig keys as well"), GetMaxRigBoneDistance(Section, Fixture.CaptureFromRig(*this, 60), BonesBeforeUndoneEdit) < 0.1);

	// SetTargetPoseBoneTransforms, with the hand given by its effector name.
	const TArray<FVector3f> BonesBeforePlace = Fixture.GetStoredBones(60);
	const FTransform HandBeforePlace = Fixture.GetStoredBone(60, TEXT("hand_l"));
	const FTransform HandTarget(HandBeforePlace.GetRotation(), HandBeforePlace.GetLocation() + FVector(0.0, 0.0, -8.0));
	const TSharedPtr<FJsonObject> PlaceResult = ParseJson(Subsystem->SetTargetPoseBoneTransforms(Section, Frame, {FName("LeftHand")}, {HandTarget}, {}));
	const TArray<FVector3f> PlacedBones = Fixture.GetStoredBones(60);
	TestTrue(TEXT("The placed hand is stored at its transform"), Fixture.GetStoredBone(60, TEXT("hand_l")).GetLocation().Equals(HandTarget.GetLocation(), 0.01));
	TestTrue(TEXT("The placement reports the rig keys it wrote"), ReportsRigKeyed(PlaceResult));
	const TArray<FVector3f> RigBonesAfterPlace = Fixture.CaptureFromRig(*this, 60);
	TestTrue(TEXT("The rig holds the placed pose"), GetMaxRigBoneDistance(Section, RigBonesAfterPlace, PlacedBones) < 0.1);
	TestTrue(TEXT("The rig no longer holds the pose from before the placement"), GetMaxRigBoneDistance(Section, RigBonesAfterPlace, BonesBeforePlace) > 5.0);

	// AimTargetPoseBones.
	const TArray<FVector3f> BonesBeforeAim = Fixture.GetStoredBones(60);
	const TSharedPtr<FJsonObject> AimResult = ParseJson(Subsystem->AimTargetPoseBones(Section, Frame, {FName("upperarm_r"), FName("lowerarm_r")},
		{FVector(1.0, 0.0, 0.0), FVector(1.0, 0.0, 0.0)}, {}, EAnimGenOfflineTargetSpace::World));
	const TArray<FVector3f> AimedBones = Fixture.GetStoredBones(60);
	const FVector AimedArm = Fixture.GetStoredBone(60, TEXT("hand_r")).GetLocation() - Fixture.GetStoredBone(60, TEXT("lowerarm_r")).GetLocation();
	TestTrue(TEXT("The aimed lower arm points along the direction"), AimedArm.GetSafeNormal().Equals(FVector::ForwardVector, 0.01));
	TestTrue(TEXT("The aim reports the rig keys it wrote"), ReportsRigKeyed(AimResult));
	const TArray<FVector3f> RigBonesAfterAim = Fixture.CaptureFromRig(*this, 60);
	TestTrue(TEXT("The rig holds the aimed pose"), GetMaxRigBoneDistance(Section, RigBonesAfterAim, AimedBones) < 0.1);
	TestTrue(TEXT("The rig no longer holds the pose from before the aim"), GetMaxRigBoneDistance(Section, RigBonesAfterAim, BonesBeforeAim) > 5.0);

	// The aim reports each direction in both spaces. A character space vector along the world facing of a character that does not face
	// world X is flagged, because it was most likely meant in world space.
	const TSharedRef<FJsonObject> AimedUpperArm = GetJsonArrayObject(AimResult, TEXT("aimed"), 0);
	TestTrue(TEXT("The aim reports the space and each bone with its world direction"), GetJsonString(AimResult, TEXT("space")) == TEXT("World")
		&& GetNumJsonEntries(AimResult, TEXT("aimed")) == 2 && GetJsonString(AimedUpperArm, TEXT("bone")) == TEXT("upperarm_r")
		&& GetJsonVector(AimedUpperArm, TEXT("world_direction")).Equals(FVector::ForwardVector, 0.001)
		&& GetNumJsonEntries(AimResult, TEXT("direction_warnings")) == 0);
	const TSharedPtr<FJsonObject> FacingXAim = ParseJson(Subsystem->AimTargetPoseBones(Section, Frame, {FName("upperarm_r")},
		{GetJsonVector(AimResult, TEXT("character_forward"))}, {}, EAnimGenOfflineTargetSpace::Character));
	TestTrue(TEXT("The pose of the fixture faces world X"), FVector::DotProduct(GetJsonVector(AimResult, TEXT("character_forward")), FVector::ForwardVector) >= 0.985);
	TestEqual(TEXT("A pose that faces world X reads the same in both spaces and is never flagged"), GetNumJsonEntries(FacingXAim, TEXT("direction_warnings")), 0);

	// With the hips turned a quarter the pose faces along world Y.
	Subsystem->OffsetTargetPoseBones(Section, Frame, {FName("pelvis")}, {FRotator(0.0, 90.0, 0.0)}, {}, {}, EAnimGenOfflineTargetSpace::World);
	const TSharedPtr<FJsonObject> ForwardAim = ParseJson(Subsystem->AimTargetPoseBones(Section, Frame, {FName("upperarm_r")},
		{FVector::ForwardVector}, {}, EAnimGenOfflineTargetSpace::Character));
	const FVector PoseForward = GetJsonVector(ForwardAim, TEXT("character_forward"));
	if (TestTrue(TEXT("The turned pose does not face world X"), FVector::DotProduct(PoseForward, FVector::ForwardVector) < 0.985))
	{
		const TSharedRef<FJsonObject> ForwardArm = GetJsonArrayObject(ForwardAim, TEXT("aimed"), 0);
		TestTrue(TEXT("Character space forward is the facing of the character in world space"), GetJsonString(ForwardAim, TEXT("space")) == TEXT("Character")
			&& GetJsonVector(ForwardArm, TEXT("character_direction")).Equals(FVector::ForwardVector, 0.001)
			&& GetJsonVector(ForwardArm, TEXT("world_direction")).Equals(PoseForward, 0.001) && GetNumJsonEntries(ForwardAim, TEXT("direction_warnings")) == 0);
		const TSharedPtr<FJsonObject> WorldLikeAim = ParseJson(Subsystem->AimTargetPoseBones(Section, Frame, {FName("upperarm_r")},
			{PoseForward}, {}, EAnimGenOfflineTargetSpace::Character));
		const TSharedRef<FJsonObject> WorldLikeWarning = GetJsonArrayObject(WorldLikeAim, TEXT("direction_warnings"), 0);
		TestTrue(TEXT("A character space vector along the world facing is flagged as likely meant in world space"),
			GetNumJsonEntries(WorldLikeAim, TEXT("direction_warnings")) == 1
			&& GetJsonString(WorldLikeWarning, TEXT("code")) == TEXT("AnimGenOffline.DirectionLooksLikeWorldSpace")
			&& GetJsonString(WorldLikeWarning, TEXT("bone")) == TEXT("upperarm_r") && GetJsonString(WorldLikeWarning, TEXT("message")).Contains(TEXT("Space World")));
	}

	// CopyTargetPose onto a frame without a key. The pin of the new key puts the shown pose on the rig, the copy must replace it.
	const TArray<FVector3f> SourceBones = Fixture.GetStoredBones(60);
	const TSharedPtr<FJsonObject> CopyResult = ParseJson(Subsystem->CopyTargetPose(Section, Frame, StartFrame + 100, false, FVector::ZeroVector));
	const TArray<FVector3f> CopiedBones = Fixture.GetStoredBones(100);
	TestTrue(TEXT("The copy stores the source pose on the destination"), GetMaxBoneDistance(CopiedBones, SourceBones) < 0.01);
	TestTrue(TEXT("The copy reports the rig keys it wrote and the pin of its new key"), ReportsRigKeyed(CopyResult)
		&& GetJsonBool(CopyResult, TEXT("control_rig_pinned")));
	const TArray<FVector3f> RigBonesAfterCopy = Fixture.CaptureFromRig(*this, 100);
	TestTrue(TEXT("The rig holds the copied pose"), GetMaxRigBoneDistance(Section, RigBonesAfterCopy, CopiedBones) < 0.1);
	TestTrue(TEXT("The rig does not hold the pose the character showed on the destination"), GetMaxRigBoneDistance(Section, RigBonesAfterCopy, CapturedBones) > 5.0);

	// ApplyTargetPoseToControlRig starts from a rig that is out of step on purpose: the stored pose of the frame is replaced
	// through the section, every bone 20 cm higher, which no scripting function does. The rig keeps the pose it had.
	FAnimGenOfflineTargetPoseData RaisedData = Section->GetTargetPoseData();
	FAnimGenOfflineTargetPoseKeyframe* RaisedKeyframe = RaisedData.PoseKeyframes.FindByPredicate([](const FAnimGenOfflineTargetPoseKeyframe& Keyframe)
		{
			return Keyframe.FrameIndex == 60;
		});
	if (!TestNotNull(TEXT("The frame has a stored pose to replace"), RaisedKeyframe) || !RaisedKeyframe)
	{
		return false;
	}
	for (FVector3f& BonePosition : RaisedKeyframe->BonePositions)
	{
		BonePosition.Z += 20.0f;
	}
	const TArray<FVector3f> RaisedBones = RaisedKeyframe->BonePositions;
	Section->Modify();
	Section->SetTargetPoseData(RaisedData);
	TestTrue(TEXT("The rig is out of step with the replaced stored pose"), GetMaxRigBoneDistance(Section, Fixture.CaptureFromRig(*this, 60), RaisedBones) > 15.0);

	// The capture above stored what the rig shows, so the replaced pose goes in once more before it is written to the rig.
	Section->Modify();
	Section->SetTargetPoseData(RaisedData);
	const TSharedPtr<FJsonObject> Applied = ParseJson(Subsystem->ApplyTargetPoseToControlRig(Section, {Frame}));
	TestTrue(TEXT("ApplyTargetPoseToControlRig writes the stored pose of the frame"), ReportsRigKeyed(Applied) && GetNumJsonEntries(Applied, TEXT("frames")) == 1
		&& static_cast<int32>(GetJsonNumber(GetJsonArrayObject(Applied, TEXT("frames"), 0), TEXT("frame"))) == Frame
		&& HasPositionErrorBelow(GetJsonArrayObject(Applied, TEXT("frames"), 0), 1.0));
	TestTrue(TEXT("Writing to the rig leaves the stored pose as it was"), Fixture.GetStoredBones(60) == RaisedBones);
	TestTrue(TEXT("The rig holds the stored pose after ApplyTargetPoseToControlRig"), GetMaxRigBoneDistance(Section, Fixture.CaptureFromRig(*this, 60), RaisedBones) < 0.1);
	AddExpectedMessagePlain(TEXT("there is no stored target pose at frame"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A frame without a stored pose is refused"), Subsystem->ApplyTargetPoseToControlRig(Section, {StartFrame + 10}).IsEmpty());

	// A key that moved without these functions leaves the stored targets stale. ApplyTargetPoseToControlRig brings them up to
	// date first, so it keys the rig on the frame the key sits on now.
	UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	FMovieSceneAudioTriggerChannel* FullBodyChannel = Generator ? Generator->GetTargetPoseChannel() : nullptr;
	if (!TestNotNull(TEXT("The generator has a full body channel"), FullBodyChannel) || !FullBodyChannel)
	{
		return false;
	}
	TArray<FFrameNumber> FullBodyKeyTimes;
	TArray<FKeyHandle> FullBodyKeyHandles;
	FullBodyChannel->GetKeys(TRange<FFrameNumber>::All(), &FullBodyKeyTimes, &FullBodyKeyHandles);
	const int32 MovedKeyIndex = FullBodyKeyTimes.IndexOfByKey(Fixture.GridTicks[100]);
	if (TestTrue(TEXT("The full body channel keys frame 100"), FullBodyKeyHandles.IsValidIndex(MovedKeyIndex)))
	{
		const TArray<FVector3f> BonesBeforeKeyMove = Fixture.GetStoredBones(100);
		FullBodyChannel->SetKeyTimes(MakeArrayView(&FullBodyKeyHandles[MovedKeyIndex], 1), MakeArrayView(&Fixture.GridTicks[110], 1));
		TestTrue(TEXT("The targets read as stale after the key moved"), GetJsonBool(ParseJson(Subsystem->GetTargets(Section, false)), TEXT("is_stale")));
		const TSharedPtr<FJsonObject> AppliedAfterMove = ParseJson(Subsystem->ApplyTargetPoseToControlRig(Section, {StartFrame + 110}));
		TestTrue(TEXT("ApplyTargetPoseToControlRig finds the pose on the frame its key moved to"), ReportsRigKeyed(AppliedAfterMove)
			&& static_cast<int32>(GetJsonNumber(GetJsonArrayObject(AppliedAfterMove, TEXT("frames"), 0), TEXT("frame"))) == StartFrame + 110);
		TestTrue(TEXT("The stored pose followed its key"), !FindStoredPose(*Section, 100) && GetMaxBoneDistance(Fixture.GetStoredBones(110), BonesBeforeKeyMove) < 0.01
			&& !GetJsonBool(ParseJson(Subsystem->GetTargets(Section, false)), TEXT("is_stale"), true));
		TestTrue(TEXT("The rig holds the pose on the frame the key moved to"), GetMaxRigBoneDistance(Section, Fixture.CaptureFromRig(*this, 110), BonesBeforeKeyMove) < 0.1);
	}

	// A person moves a rig control on the key frame, after which the frame is captured from the rig again. The capture still
	// holds the scripted hand relative to the hips, and the pose of the other frame stays as it was.
	Subsystem->SetCharacterEditing(Section, true);
	if (!TestTrue(TEXT("The character is in edit mode"), Subsystem->IsCharacterEditing(Section)))
	{
		return false;
	}
	const FVector HandToHipsBefore = Fixture.GetStoredBone(60, TEXT("hand_l")).GetLocation() - Fixture.GetStoredBone(60, TEXT("pelvis")).GetLocation();
	const TArray<FVector3f> OtherBonesBefore = Fixture.GetStoredBones(110);
	FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(Sequencer, Fixture.GridTicks[60]);
	FString EditError;
	if (TestTrue(TEXT("A rig control can be moved like a gizmo drag"),
		FAnimGenOfflineTargetPoseKeyingDriver::EditControlRigControl(Sequencer, Fixture.BindingGuid, FVector(0.0, 0.0, 5.0), EditError)))
	{
		Subsystem->AddTargetPoseKeys(Section, {Frame}, true);
		const FVector HandToHipsAfter = Fixture.GetStoredBone(60, TEXT("hand_l")).GetLocation() - Fixture.GetStoredBone(60, TEXT("pelvis")).GetLocation();
		TestTrue(TEXT("The capture after the rig edit still holds the scripted hand"), FMath::IsNearlyEqual(HandToHipsAfter.Z, HandToHipsBefore.Z, 0.5));
		TestTrue(TEXT("A rig edit on one frame leaves the stored pose of another frame alone"),
			!OtherBonesBefore.IsEmpty() && GetMaxBoneDistance(Fixture.GetStoredBones(110), OtherBonesBefore) < 0.01);
	}
	else if (!EditError.IsEmpty())
	{
		AddError(FString::Printf(TEXT("The rig edit reported: %s"), *EditError));
	}
	Subsystem->SetCharacterEditing(Section, false);
	return true;
}

// 1. Create a character with an FK authoring Control Rig and store three poses that differ in the height of the left hand.
// 2. Move keys with MoveTargetKeys onto keyed frames as an overwrite, a swap and a chain.
// 3. After each move expect the stored poses on their destinations, rig keys on the right frames, and the rig holding the moved pose when read back in edit mode.
// 4. Move a key onto a free frame and expect the rig keys to move along with no measured error. Then undo, and expect the pose and its rig keys back.
// 5. The fixture closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingTargetRigMovesTest, "Animation.AnimGenOffline.Core.Scripting.TargetRigMoves",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingTargetRigMovesTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	FTargetRigFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	UAnimGenOfflineScriptingSubsystem* Subsystem = Fixture.Subsystem;
	UAnimGenOfflineGeneratorSection* Section = Fixture.Section;
	if (!Subsystem || !Section || !GEditor)
	{
		return false;
	}
	const int32 StartFrame = Fixture.StartFrame;

	// Three poses that differ in the height of the left hand, so each can be told from the other two.
	Subsystem->AddTargetPoseKeys(Section, {StartFrame + 30, StartFrame + 60, StartFrame + 90});
	Subsystem->OffsetTargetPoseBones(Section, StartFrame + 30, {FName("LeftHand")}, {}, {FVector(0.0, 0.0, 8.0)}, {}, EAnimGenOfflineTargetSpace::World);
	Subsystem->OffsetTargetPoseBones(Section, StartFrame + 60, {FName("LeftHand")}, {}, {FVector(0.0, 0.0, 16.0)}, {}, EAnimGenOfflineTargetSpace::World);
	Subsystem->OffsetTargetPoseBones(Section, StartFrame + 90, {FName("LeftHand")}, {}, {FVector(0.0, 0.0, 24.0)}, {}, EAnimGenOfflineTargetSpace::World);
	const TArray<FVector3f> LowPose = Fixture.GetStoredBones(30);
	const TArray<FVector3f> MiddlePose = Fixture.GetStoredBones(60);
	const TArray<FVector3f> HighPose = Fixture.GetStoredBones(90);
	if (!TestTrue(TEXT("The three poses are stored and differ"), GetMaxBoneDistance(LowPose, MiddlePose) > 5.0 && GetMaxBoneDistance(MiddlePose, HighPose) > 5.0
		&& GetMaxBoneDistance(LowPose, HighPose) > 5.0 && GetMaxBoneDistance(LowPose, HighPose) < 100.0))
	{
		return false;
	}

	// Overwrite: the middle pose moves onto the frame of the high pose, which holds rig keys of its own.
	const TSharedPtr<FJsonObject> Overwritten = ParseJson(Subsystem->MoveTargetKeys(Section, {StartFrame + 60}, {StartFrame + 90}, true, true, true));
	TestTrue(TEXT("The overwrite stores the moved pose on the destination"), GetNumJsonEntries(Overwritten, TEXT("moved")) == 1 && !FindStoredPose(*Section, 60)
		&& GetMaxBoneDistance(Fixture.GetStoredBones(90), MiddlePose) < 0.01 && !GetJsonBool(Overwritten, TEXT("is_stale"), true));
	TestTrue(TEXT("The overwrite reports the rig keys it wrote"), ReportsRigKeyed(Overwritten));
	TestTrue(TEXT("The rig keys left the source frame and sit on the destination"), !Fixture.HasRigKeyOnFrame(60) && Fixture.HasRigKeyOnFrame(90));
	const TArray<FVector3f> RigBonesAfterOverwrite = Fixture.CaptureFromRig(*this, 90);
	TestTrue(TEXT("The rig holds the moved pose on the overwritten frame"), GetMaxRigBoneDistance(Section, RigBonesAfterOverwrite, MiddlePose) < 0.1);
	TestTrue(TEXT("The overwritten pose does not come back from the rig"), GetMaxRigBoneDistance(Section, RigBonesAfterOverwrite, HighPose) > 5.0);

	// Swap: frame 30 holds the low pose and frame 90 the middle pose, and they trade places.
	const TArray<FVector3f> FirstBeforeSwap = Fixture.GetStoredBones(30);
	const TArray<FVector3f> SecondBeforeSwap = Fixture.GetStoredBones(90);
	const TSharedPtr<FJsonObject> Swapped = ParseJson(Subsystem->MoveTargetKeys(Section, {StartFrame + 30, StartFrame + 90}, {StartFrame + 90, StartFrame + 30},
		true, true, true));
	TestTrue(TEXT("The swap exchanges the stored poses"), GetNumJsonEntries(Swapped, TEXT("moved")) == 2 && GetNumJsonEntries(Swapped, TEXT("blocked_moves")) == 0
		&& GetMaxBoneDistance(Fixture.GetStoredBones(30), SecondBeforeSwap) < 0.01 && GetMaxBoneDistance(Fixture.GetStoredBones(90), FirstBeforeSwap) < 0.01);
	TestTrue(TEXT("The swap reports the rig keys it wrote"), ReportsRigKeyed(Swapped));
	const TArray<FVector3f> RigBonesOnFirstSwapped = Fixture.CaptureFromRig(*this, 30);
	const TArray<FVector3f> RigBonesOnSecondSwapped = Fixture.CaptureFromRig(*this, 90);
	TestTrue(TEXT("The rig holds the swapped pose on the first frame"), GetMaxRigBoneDistance(Section, RigBonesOnFirstSwapped, SecondBeforeSwap) < 0.1
		&& GetMaxRigBoneDistance(Section, RigBonesOnFirstSwapped, FirstBeforeSwap) > 5.0);
	TestTrue(TEXT("The rig holds the swapped pose on the second frame"), GetMaxRigBoneDistance(Section, RigBonesOnSecondSwapped, FirstBeforeSwap) < 0.1
		&& GetMaxRigBoneDistance(Section, RigBonesOnSecondSwapped, SecondBeforeSwap) > 5.0);

	// Chain: the pose of frame 30 moves onto frame 90, whose own pose moves on to the free frame 110 in the same call.
	const TArray<FVector3f> FirstBeforeChain = Fixture.GetStoredBones(30);
	const TArray<FVector3f> SecondBeforeChain = Fixture.GetStoredBones(90);
	const TSharedPtr<FJsonObject> Chained = ParseJson(Subsystem->MoveTargetKeys(Section, {StartFrame + 30, StartFrame + 90}, {StartFrame + 90, StartFrame + 110},
		true, true, true));
	TestTrue(TEXT("The chain passes each stored pose on"), GetNumJsonEntries(Chained, TEXT("moved")) == 2 && !FindStoredPose(*Section, 30)
		&& GetMaxBoneDistance(Fixture.GetStoredBones(90), FirstBeforeChain) < 0.01 && GetMaxBoneDistance(Fixture.GetStoredBones(110), SecondBeforeChain) < 0.01);
	TestTrue(TEXT("The chain reports the rig keys it wrote"), ReportsRigKeyed(Chained));
	TestTrue(TEXT("The frame the chain left holds no rig keys"), !Fixture.HasRigKeyOnFrame(30) && Fixture.HasRigKeyOnFrame(90) && Fixture.HasRigKeyOnFrame(110));
	const TArray<FVector3f> RigBonesOnChainMiddle = Fixture.CaptureFromRig(*this, 90);
	const TArray<FVector3f> RigBonesOnChainEnd = Fixture.CaptureFromRig(*this, 110);
	TestTrue(TEXT("The rig holds the arriving pose on the frame in the middle of the chain"), GetMaxRigBoneDistance(Section, RigBonesOnChainMiddle, FirstBeforeChain) < 0.1
		&& GetMaxRigBoneDistance(Section, RigBonesOnChainMiddle, SecondBeforeChain) > 5.0);
	TestTrue(TEXT("The rig holds the passed on pose at the end of the chain"), GetMaxRigBoneDistance(Section, RigBonesOnChainEnd, SecondBeforeChain) < 0.1
		&& GetMaxRigBoneDistance(Section, RigBonesOnChainEnd, FirstBeforeChain) > 5.0);

	// A move onto a free frame takes the rig keys along, so nothing is written and no error is measured. One undo takes
	// the keys, the stored pose and the rig keys back.
	const TArray<FVector3f> BonesBeforeFreeMove = Fixture.GetStoredBones(110);
	const TSharedPtr<FJsonObject> MovedFree = ParseJson(Subsystem->MoveTargetKeys(Section, {StartFrame + 110}, {StartFrame + 45}));
	TestTrue(TEXT("A move onto a free frame reports rig keys that moved along"), GetNumJsonEntries(MovedFree, TEXT("moved")) == 1
		&& GetJsonBool(MovedFree, TEXT("control_rig_keyed")) && GetJsonString(MovedFree, TEXT("control_rig_warning")).IsEmpty()
		&& MovedFree.IsValid() && MovedFree->HasTypedField<EJson::Null>(TEXT("max_position_error")));
	TestTrue(TEXT("The rig keys moved with the pose"), Fixture.HasRigKeyOnFrame(45) && !Fixture.HasRigKeyOnFrame(110)
		&& GetMaxBoneDistance(Fixture.GetStoredBones(45), BonesBeforeFreeMove) < 0.01);
	TestTrue(TEXT("The move can be undone"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undo puts the pose and its rig keys back"), !FindStoredPose(*Section, 45) && Fixture.HasRigKeyOnFrame(110) && !Fixture.HasRigKeyOnFrame(45)
		&& GetMaxBoneDistance(Fixture.GetStoredBones(110), BonesBeforeFreeMove) < 0.01);
	TestTrue(TEXT("The rig holds the pose again after the undo"), GetMaxRigBoneDistance(Section, Fixture.CaptureFromRig(*this, 110), BonesBeforeFreeMove) < 0.1);
	return true;
}

// 1. Create a character with an FK authoring Control Rig and lock every rig section.
// 2. Add a target pose key and unlock the rig. Expect the stored pose kept but reported as neither pinned nor keyed, with a warning, a null position error and no rig key.
// 3. Add a key on the unlocked rig and expect it pinned and keyed.
// 4. Add a left hand key on that frame and expect no rig write reported. The fixture closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingTargetRigRefusalTest, "Animation.AnimGenOffline.Core.Scripting.TargetRigRefusal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingTargetRigRefusalTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	FTargetRigFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	UAnimGenOfflineScriptingSubsystem* Subsystem = Fixture.Subsystem;
	UAnimGenOfflineGeneratorSection* Section = Fixture.Section;
	const TSharedPtr<ISequencer> Sequencer = Fixture.GetSequencer();
	UMovieSceneControlRigParameterTrack* RigTrack = Sequencer.IsValid()
		? FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, Fixture.BindingGuid) : nullptr;
	if (!Subsystem || !Section || !TestNotNull(TEXT("The character has an authoring rig track"), RigTrack) || !RigTrack)
	{
		return false;
	}
	const int32 StartFrame = Fixture.StartFrame;

	// The rig keying logs why it could not key, once for the pin and once for the stored pose.
	AddExpectedMessagePlain(TEXT("KeyAllControlRigControls found no authoring Control Rig section"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	AddExpectedMessagePlain(TEXT("Could not pin generated Control Rig poses"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	for (UMovieSceneSection* RigSection : RigTrack->GetAllSections())
	{
		if (RigSection)
		{
			RigSection->SetIsLocked(true);
		}
	}
	const TSharedPtr<FJsonObject> Refused = ParseJson(Subsystem->AddTargetPoseKeys(Section, {StartFrame + 60}));
	for (UMovieSceneSection* RigSection : RigTrack->GetAllSections())
	{
		if (RigSection)
		{
			RigSection->SetIsLocked(false);
		}
	}
	TestTrue(TEXT("The key and its stored pose are kept when the rig cannot be written"), Refused.IsValid() && FindStoredPose(*Section, 60) != nullptr);
	TestTrue(TEXT("A stored pose that did not reach the rig is not reported as keyed"), GetJsonString(Refused, TEXT("rig")) == TEXT("managed")
		&& !GetJsonBool(Refused, TEXT("control_rig_keyed"), true) && !GetJsonBool(Refused, TEXT("control_rig_pinned"), true));
	TestTrue(TEXT("The warning says that the rig was not written"),
		GetJsonString(Refused, TEXT("control_rig_warning")).Contains(TEXT("could not be written to the Control Rig")));
	TestTrue(TEXT("No position error is reported for a rig that was not written"),
		Refused.IsValid() && Refused->HasTypedField<EJson::Null>(TEXT("max_position_error")));
	TestFalse(TEXT("The locked rig got no key"), Fixture.HasRigKeyOnFrame(60));

	// The same call on the unlocked rig pins it and writes the stored pose.
	const TSharedPtr<FJsonObject> Keyed = ParseJson(Subsystem->AddTargetPoseKeys(Section, {StartFrame + 90}));
	TestTrue(TEXT("A new key on a writable rig is pinned and keyed"), ReportsRigKeyed(Keyed) && GetJsonBool(Keyed, TEXT("control_rig_pinned"))
		&& Fixture.HasRigKeyOnFrame(90));

	// A key on another channel of that frame keeps the stored pose, so the call captures nothing and writes nothing to the rig.
	const TSharedPtr<FJsonObject> JoinedKey = ParseJson(Subsystem->AddEffectorTargetKeys(Section, {EAnimGenOfflineEffector::LeftHand}, {StartFrame + 90}));
	TestTrue(TEXT("A key that joins a stored pose reports no rig write"), JoinedKey.IsValid() && !GetJsonBool(JoinedKey, TEXT("control_rig_keyed"), true)
		&& GetJsonString(JoinedKey, TEXT("control_rig_warning")).IsEmpty() && JoinedKey->HasTypedField<EJson::Null>(TEXT("max_position_error")));
	return true;
}

// 1. Create a character with the scripting test generator and no Control Rig, and generate its animation with the test worker.
// 2. Capture a frame with AddKeysFromGeneratedPose and expect a full body key and stored pose, no fallback flag and no rig keys.
// 3. Turn on the left hand and hips Auto Key Channels, capture another frame, and expect keys and a stored pose on exactly those effectors.
// 4. Turn every channel off, capture a third frame, and expect a full body key with full_body_fallback set.
// 5. Restore the full body Auto Key Channel. The fixture closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingTargetAutoKeyTest, "Animation.AnimGenOffline.Core.Scripting.TargetAutoKey",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingTargetAutoKeyTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	const TSharedRef<FTargetRigFixture> Fixture = MakeShared<FTargetRigFixture>();
	if (!Fixture->Initialize(*this, false))
	{
		return false;
	}
	Fixture->State->Generate(false);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Fixture]()
		{
			bool bGenerated = false;
			if (!IsGenerationFinished(*this, Fixture->State.Get(), bGenerated))
			{
				return false;
			}
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			UAnimGenOfflineGeneratorSection* Section = Fixture->State->Section.Get();
			UAnimGenOfflinePoseGenerator* Generator = Section ? Section->GetPoseGenerator() : nullptr;
			const TSharedPtr<ISequencer> Sequencer = Fixture->State->Sequence.IsValid() ? Fixture->State->Sequence->GetSequencer() : nullptr;
			if (!bGenerated || !Subsystem || !Section || !Generator || !Sequencer.IsValid())
			{
				return true;
			}
			TArray<FFrameNumber> GridTicks;
			if (!TestTrue(TEXT("The generated section has a target frame grid"),
				FAnimGenOfflineTargetPoseKeyingDriver::GetTargetFrameGridTicks(*Sequencer, *Section, GridTicks) && GridTicks.Num() > 20))
			{
				return true;
			}
			const int32 StartFrame = static_cast<int32>(GetJsonNumber(ParseJson(Subsystem->DescribeSection(Section)), TEXT("start_frame")));
			const FName FullBodyId = GetFullBodyTargetChannelId();
			const FName LeftHandId = GetEffectorTargetChannelId(EAnimGenOfflineEffector::LeftHand);
			const FName HipsId = GetEffectorTargetChannelId(EAnimGenOfflineEffector::Hips);
			const FMovieSceneAudioTriggerChannel* FullBodyChannel = Generator->GetTargetPoseChannel();
			const FMovieSceneAudioTriggerChannel* LeftHandChannel = Generator->GetEffectorTargetChannel(EAnimGenOfflineEffector::LeftHand);
			const FMovieSceneAudioTriggerChannel* HipsChannel = Generator->GetEffectorTargetChannel(EAnimGenOfflineEffector::Hips);
			TArray<FString> KeyedChannels;

			// A new track keys the full body channel automatically, so the capture keys that channel.
			const TSharedPtr<FJsonObject> DefaultCapture = ParseJson(Subsystem->AddKeysFromGeneratedPose(Section, {StartFrame + 5}));
			const FAnimGenOfflineTargetPoseKeyframe* DefaultPose = FindStoredPose(*Section, 5);
			TestTrue(TEXT("By default the capture reports the full body channel"), DefaultCapture.IsValid()
				&& DefaultCapture->TryGetStringArrayField(TEXT("keyed_channels"), KeyedChannels) && KeyedChannels.Num() == 1
				&& KeyedChannels[0] == FullBodyId.ToString() && !GetJsonBool(DefaultCapture, TEXT("full_body_fallback"), true));
			TestTrue(TEXT("By default the capture keys the full body channel only"), GetNumKeysOnTick(FullBodyChannel, GridTicks[5]) == 1
				&& GetNumKeysOnTick(LeftHandChannel, GridTicks[5]) == 0 && DefaultPose && DefaultPose->bIsFullBodyTarget
				&& DefaultPose->Effectors == EAnimGenOfflineEffector::None);
			TestTrue(TEXT("A character without a Control Rig reports no rig keys"), GetJsonString(DefaultCapture, TEXT("rig")) == TEXT("none")
				&& !GetJsonBool(DefaultCapture, TEXT("control_rig_keyed"), true));

			// With two effector channels turned on the capture keys exactly those.
			Subsystem->SetAutoKeyChannels(Section, {LeftHandId, HipsId});
			const TSharedPtr<FJsonObject> EffectorCapture = ParseJson(Subsystem->AddKeysFromGeneratedPose(Section, {StartFrame + 10}));
			const FAnimGenOfflineTargetPoseKeyframe* EffectorPose = FindStoredPose(*Section, 10);
			KeyedChannels.Reset();
			TestTrue(TEXT("The capture reports the channels that Auto Key Channels turns on"), EffectorCapture.IsValid()
				&& EffectorCapture->TryGetStringArrayField(TEXT("keyed_channels"), KeyedChannels) && KeyedChannels.Num() == 2
				&& KeyedChannels.Contains(LeftHandId.ToString()) && KeyedChannels.Contains(HipsId.ToString())
				&& !GetJsonBool(EffectorCapture, TEXT("full_body_fallback"), true));
			TestTrue(TEXT("The capture keys the channels that Auto Key Channels turns on"), GetNumKeysOnTick(LeftHandChannel, GridTicks[10]) == 1
				&& GetNumKeysOnTick(HipsChannel, GridTicks[10]) == 1 && GetNumKeysOnTick(FullBodyChannel, GridTicks[10]) == 0
				&& EffectorPose && !EffectorPose->bIsFullBodyTarget
				&& EffectorPose->Effectors == (EAnimGenOfflineEffector::LeftHand | EAnimGenOfflineEffector::Hips));

			// With no channel turned on the capture keys the full body channel and says that it fell back to it.
			Subsystem->SetAutoKeyChannels(Section, {});
			const TSharedPtr<FJsonObject> FallbackCapture = ParseJson(Subsystem->AddKeysFromGeneratedPose(Section, {StartFrame + 15}));
			const FAnimGenOfflineTargetPoseKeyframe* FallbackPose = FindStoredPose(*Section, 15);
			KeyedChannels.Reset();
			TestTrue(TEXT("Without an auto key channel the capture reports the fallback to the full body channel"), FallbackCapture.IsValid()
				&& FallbackCapture->TryGetStringArrayField(TEXT("keyed_channels"), KeyedChannels) && KeyedChannels.Num() == 1
				&& KeyedChannels[0] == FullBodyId.ToString() && GetJsonBool(FallbackCapture, TEXT("full_body_fallback")));
			TestTrue(TEXT("Without an auto key channel the capture keys the full body channel"), GetNumKeysOnTick(FullBodyChannel, GridTicks[15]) == 1
				&& GetNumKeysOnTick(LeftHandChannel, GridTicks[15]) == 0 && FallbackPose && FallbackPose->bIsFullBodyTarget);
			Subsystem->SetAutoKeyChannels(Section, {FullBodyId});
			return true;
		}));
	return true;
}

// 1. Create a character with an FK authoring Control Rig and generate its animation with the test worker.
// 2. Capture a frame with AddKeysFromGeneratedPose. Expect a full body stored pose, a keyed rig on that frame, and the rig holding the pose when read back in edit mode.
// 3. Turn on only the left hand Auto Key Channel and capture another frame. Expect a left hand stored pose and the rig holding the whole generated pose.
// 4. Restore the full body Auto Key Channel. The fixture closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingTargetRigGeneratedPoseTest, "Animation.AnimGenOffline.Core.Scripting.TargetRigGeneratedPose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingTargetRigGeneratedPoseTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	const TSharedRef<FTargetRigFixture> Fixture = MakeShared<FTargetRigFixture>();
	if (!Fixture->Initialize(*this))
	{
		return false;
	}
	Fixture->State->Generate(false);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Fixture]()
		{
			bool bGenerated = false;
			if (!IsGenerationFinished(*this, Fixture->State.Get(), bGenerated))
			{
				return false;
			}
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			UAnimGenOfflineGeneratorSection* Section = Fixture->State->Section.Get();
			const TSharedPtr<ISequencer> Sequencer = Fixture->GetSequencer();
			if (!bGenerated || !Subsystem || !Section || !Sequencer.IsValid())
			{
				return true;
			}

			// The generation can change the section, so the fixture reads its frames again.
			Fixture->Section = Section;
			Fixture->StartFrame = static_cast<int32>(GetJsonNumber(ParseJson(Subsystem->DescribeSection(Section)), TEXT("start_frame")));
			if (!TestTrue(TEXT("The generated section has a target frame grid"),
				FAnimGenOfflineTargetPoseKeyingDriver::GetTargetFrameGridTicks(*Sequencer, *Section, Fixture->GridTicks) && Fixture->GridTicks.Num() > 20))
			{
				return true;
			}
			const int32 StartFrame = Fixture->StartFrame;
			TestEqual(TEXT("The character still has its managed rig"), GetJsonString(ParseJson(Subsystem->GetTargets(Section, false)), TEXT("rig")), FString(TEXT("managed")));

			// The capture button path keys the rig with the generated pose and stores that pose as the target.
			const TSharedPtr<FJsonObject> Captured = ParseJson(Subsystem->AddKeysFromGeneratedPose(Section, {StartFrame + 5}));
			const TArray<FVector3f> GeneratedBones = Fixture->GetStoredBones(5);
			const FAnimGenOfflineTargetPoseKeyframe* CapturedPose = FindStoredPose(*Section, 5);
			TArray<FString> KeyedChannels;
			TestTrue(TEXT("The capture stores a full body pose and reports the rig as keyed"), CapturedPose && CapturedPose->bIsFullBodyTarget
				&& GetJsonString(Captured, TEXT("rig")) == TEXT("managed") && GetJsonBool(Captured, TEXT("control_rig_keyed"))
				&& GetJsonString(Captured, TEXT("control_rig_warning")).IsEmpty() && Fixture->HasRigKeyOnFrame(5));
			TestTrue(TEXT("The capture reports the full body channel"), Captured.IsValid() && Captured->TryGetStringArrayField(TEXT("keyed_channels"), KeyedChannels)
				&& KeyedChannels.Num() == 1 && KeyedChannels[0] == GetFullBodyTargetChannelId().ToString()
				&& !GetJsonBool(Captured, TEXT("full_body_fallback"), true));
			TestTrue(TEXT("The rig holds the captured generated pose"), !GeneratedBones.IsEmpty()
				&& GetMaxRigBoneDistance(Section, Fixture->CaptureFromRig(*this, 5), GeneratedBones) < 0.1);

			// With only an effector channel turned on, the rig path keys that channel and the rig still holds the whole pose.
			Subsystem->SetAutoKeyChannels(Section, {GetEffectorTargetChannelId(EAnimGenOfflineEffector::LeftHand)});
			const TSharedPtr<FJsonObject> EffectorCapture = ParseJson(Subsystem->AddKeysFromGeneratedPose(Section, {StartFrame + 12}));
			const TArray<FVector3f> EffectorGeneratedBones = Fixture->GetStoredBones(12);
			const FAnimGenOfflineTargetPoseKeyframe* EffectorPose = FindStoredPose(*Section, 12);
			TestTrue(TEXT("On a rig character the capture keys the auto key channel only"), EffectorPose && !EffectorPose->bIsFullBodyTarget
				&& EffectorPose->Effectors == EAnimGenOfflineEffector::LeftHand && GetJsonBool(EffectorCapture, TEXT("control_rig_keyed"))
				&& !GetJsonBool(EffectorCapture, TEXT("full_body_fallback"), true));
			TestTrue(TEXT("The rig holds the generated pose of the effector capture"), !EffectorGeneratedBones.IsEmpty()
				&& GetMaxRigBoneDistance(Section, Fixture->CaptureFromRig(*this, 12), EffectorGeneratedBones) < 0.1);
			Subsystem->SetAutoKeyChannels(Section, {GetFullBodyTargetChannelId()});
			return true;
		}));
	return true;
}

// 1. Create a character with the scripting test generator, and load the engine skeletal cube, whose skeleton the character cannot play.
// 2. Set the generator on the other skeleton without bUpdateCharacterMesh. Expect the mesh kept, a warning, the pending mesh in the result and in DescribeSection, and no dialog suppression left.
// 3. Set it again with bUpdateCharacterMesh and expect the character to get the skeletal cube with no mesh pending.
// 4. The fixture closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingGeneratorMeshTest, "Animation.AnimGenOffline.Core.Scripting.GeneratorMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingGeneratorMeshTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem || !TestNotNull(TEXT("The module is loaded"), Module) || !Module)
	{
		return false;
	}
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	const TSharedPtr<ISequencer> Sequencer = State->Sequence.IsValid() ? State->Sequence->GetSequencer() : nullptr;
	if (!TestNotNull(TEXT("The test section exists"), Section) || !Section || !Sequencer.IsValid())
	{
		return false;
	}

	UClass* OtherSkeletonClass = UAnimGenOfflineScriptingOtherSkeletonGenerator::StaticClass();
	FAnimGenOfflineRegistry& Registry = Module->GetRegistry();
	const bool bRegisteredOtherGenerator = !Registry.HasPoseGeneratorFactory(OtherSkeletonClass);
	if (bRegisteredOtherGenerator)
	{
		Registry.RegisterPoseGenerator(OtherSkeletonClass, &UAnimGenOfflineScriptingTestEditor::MakeInstance);
	}
	ON_SCOPE_EXIT
	{
		FAnimGenOfflineModule* LoadedModule = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		if (LoadedModule && bRegisteredOtherGenerator)
		{
			LoadedModule->GetRegistry().UnregisterPoseGenerator(UAnimGenOfflineScriptingOtherSkeletonGenerator::StaticClass());
		}
	};

	const USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(Section, *Sequencer);
	USkeletalMesh* CharacterMesh = MeshComponent ? MeshComponent->GetSkeletalMeshAsset() : nullptr;
	USkeletalMesh* OtherMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestNotNull(TEXT("The character has a skeletal mesh"), CharacterMesh) || !CharacterMesh
		|| !TestNotNull(TEXT("The engine mesh with another skeleton loads"), OtherMesh) || !OtherMesh)
	{
		return false;
	}

	// Without bUpdateCharacterMesh the character keeps its mesh, the call returns and the mismatch is reported.
	AddExpectedMessagePlain(TEXT("which the character mesh cannot play"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	const TSharedPtr<FJsonObject> KeptMeshJson = ParseJson(Subsystem->SetPoseGenerator(Section, OtherSkeletonClass, false));
	const UAnimGenOfflinePoseGenerator* KeptMeshGenerator = Section->GetPoseGenerator();
	TestTrue(TEXT("The generator on another skeleton is set"), KeptMeshGenerator && KeptMeshGenerator->GetClass() == OtherSkeletonClass
		&& GetSwitchedGeneratorClass(KeptMeshJson) == OtherSkeletonClass->GetPathName());
	TestTrue(TEXT("The result names the mesh that is still pending"), GetJsonString(KeptMeshJson, TEXT("pending_character_mesh")) == OtherMesh->GetPathName()
		&& !GetJsonBool(KeptMeshJson, TEXT("character_mesh_updated"), true));
	TestFalse(TEXT("Dialogs are not left suppressed after the call"), GIsRunningUnattendedScript);
	TestTrue(TEXT("The new generator asks for another character mesh"),
		FAnimGenOfflineEditorHelpers::GetPendingCharacterMeshForGenerator(*Sequencer, *Section) == OtherMesh);
	const USkeletalMeshComponent* KeptComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(Section, *Sequencer);
	TestTrue(TEXT("Without bUpdateCharacterMesh the character keeps its mesh"), KeptComponent && KeptComponent->GetSkeletalMeshAsset() == CharacterMesh);
	const TSharedPtr<FJsonObject> Description = ParseJson(Subsystem->DescribeSection(Section));
	TestEqual(TEXT("DescribeSection names the mesh the generator needs"), GetJsonString(Description, TEXT("pending_character_mesh")), OtherMesh->GetPathName());

	// With bUpdateCharacterMesh the character gets the mesh of the generator.
	const TSharedPtr<FJsonObject> SwappedMeshJson = ParseJson(Subsystem->SetPoseGenerator(Section, OtherSkeletonClass, true));
	const UAnimGenOfflinePoseGenerator* SwappedMeshGenerator = Section->GetPoseGenerator();
	const USkeletalMeshComponent* SwappedComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(Section, *Sequencer);
	TestTrue(TEXT("The generator is set again"), SwappedMeshGenerator && SwappedMeshGenerator->GetClass() == OtherSkeletonClass
		&& GetJsonBool(SwappedMeshJson, TEXT("character_mesh_updated")) && IsJsonNull(SwappedMeshJson, TEXT("pending_character_mesh")));
	TestTrue(TEXT("With bUpdateCharacterMesh the character gets the mesh of the generator"), SwappedComponent && SwappedComponent->GetSkeletalMeshAsset() == OtherMesh);
	TestTrue(TEXT("No other mesh is pending after the swap"), FAnimGenOfflineEditorHelpers::GetPendingCharacterMeshForGenerator(*Sequencer, *Section) == nullptr);
	return true;
}

// 1. Add two characters with the regression generator in cancel mode and generate both, so one job runs and one waits.
// 2. Call ShutdownWorkers and expect both jobs reported as canceled, the queue idle for a second, and the test worker stopped.
// 3. Switch both to success mode and start a generation whose completion starts the generation of the second character.
// 4. Expect the completion to run once and both generations to report generated. The fixture closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingWorkersTest, "Animation.AnimGenOffline.Core.Scripting.Workers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingWorkersTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
	{
		return false;
	}
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	UAnimGenOfflineRegressionGenerator* Generator = State->GetGenerator();
	ULevelSequence* LevelSequence = State->Sequence.IsValid() ? State->Sequence->GetLevelSequence() : nullptr;
	UAnimGenOfflineGeneratorSection* OtherSection = LevelSequence ? Subsystem->AddCharacter(LevelSequence, nullptr, UAnimGenOfflineRegressionGenerator::StaticClass(),
		EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Enabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr) : nullptr;
	UAnimGenOfflineRegressionGenerator* OtherGenerator = OtherSection ? Cast<UAnimGenOfflineRegressionGenerator>(OtherSection->GetPoseGenerator()) : nullptr;
	if (!TestNotNull(TEXT("A second character is added"), OtherGenerator) || !Section || !Generator || !OtherSection || !OtherGenerator)
	{
		return false;
	}
	State->OtherSection = OtherSection;

	// The cancel mode keeps the worker busy with the first job, so the second job waits in the queue.
	Generator->WorkerMode = TEXT("cancel");
	OtherGenerator->WorkerMode = TEXT("cancel");
	State->Result.Reset(Subsystem->GenerateAnimationsAsync({Section, OtherSection}, true, 60.0f));
	State->PhaseStartTimeSeconds = FPlatformTime::Seconds();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
			UAnimGenOfflineGeneratorSection* OtherSection = State->OtherSection.Get();
			UAnimGenOfflineRegressionGenerator* Generator = State->GetGenerator();
			UAnimGenOfflineRegressionGenerator* OtherGenerator = OtherSection ? Cast<UAnimGenOfflineRegressionGenerator>(OtherSection->GetPoseGenerator()) : nullptr;
			if (!Subsystem || !Section || !OtherSection || !Generator || !OtherGenerator)
			{
				AddError(TEXT("The scripting subsystem or a test section went away while the test ran."));
				return true;
			}
			const double PhaseSeconds = FPlatformTime::Seconds() - State->PhaseStartTimeSeconds;
			if (PhaseSeconds > 60.0)
			{
				AddError(FString::Printf(TEXT("Phase %d of the workers test timed out."), State->Phase));
				Subsystem->CancelGeneration(nullptr);
				return true;
			}
			const TSharedPtr<FJsonObject> QueueStatus = ParseJson(Subsystem->GetGenerationStatus(nullptr));
			if (State->Phase == 0)
			{
				if (GetJsonString(QueueStatus, TEXT("state")) != TEXT("running") || GetNumJsonEntries(QueueStatus, TEXT("queued_sections")) != 1)
				{
					return false;
				}
				Subsystem->ShutdownWorkers();
				State->Phase = 1;
				State->PhaseStartTimeSeconds = FPlatformTime::Seconds();
				return false;
			}
			if (State->Phase == 1)
			{
				// A job that was left in the queue would start the worker again in its cancel mode and never end.
				const UAsyncFunctionResultString* PendingResult = State->Result.Get();
				if (!PendingResult || !PendingResult->bIsComplete)
				{
					if (PhaseSeconds > 20.0)
					{
						AddError(TEXT("ShutdownWorkers left a generation running or queued."));
						Subsystem->CancelGeneration(nullptr);
						return true;
					}
					return false;
				}
				const TSharedPtr<FJsonObject> Report = ParseJson(PendingResult->Value);
				TestEqual(TEXT("ShutdownWorkers cancels the running and the queued job"), static_cast<int32>(GetJsonNumber(Report, TEXT("num_canceled"))), 2);
				TestEqual(TEXT("The running job reports canceled"), GetJsonString(GetJsonArrayObject(Report, TEXT("sections"), 0), TEXT("status")), FString(TEXT("canceled")));
				TestEqual(TEXT("The queued job reports canceled"), GetJsonString(GetJsonArrayObject(Report, TEXT("sections"), 1), TEXT("status")), FString(TEXT("canceled")));
				State->Phase = 2;
				State->PhaseStartTimeSeconds = FPlatformTime::Seconds();
				return false;
			}
			if (State->Phase == 2)
			{
				// Nothing may start again on its own, so the queue has to be idle now and still a second later.
				TestEqual(TEXT("The queue stays idle after ShutdownWorkers"), GetJsonString(QueueStatus, TEXT("state")), FString(TEXT("idle")));
				if (PhaseSeconds < 1.0)
				{
					return false;
				}
				const TSharedPtr<FJsonObject> WorkerStatus = ParseJson(Subsystem->GetWorkerStatus());
				TestFalse(TEXT("No worker generates after ShutdownWorkers"), GetJsonBool(WorkerStatus, TEXT("is_generating"), true));
				const TArray<TSharedPtr<FJsonValue>>* WorkerValues = nullptr;
				if (WorkerStatus.IsValid() && WorkerStatus->TryGetArrayField(TEXT("workers"), WorkerValues) && WorkerValues)
				{
					for (int32 WorkerIndex = 0; WorkerIndex < WorkerValues->Num(); ++WorkerIndex)
					{
						const TSharedRef<FJsonObject> Worker = GetJsonArrayObject(WorkerStatus, TEXT("workers"), WorkerIndex);
						if (GetJsonString(Worker, TEXT("script")).Contains(TEXT("animgenoffline_test_worker")))
						{
							TestFalse(TEXT("The test worker is stopped"), GetJsonBool(Worker, TEXT("is_running"), true));
						}
					}
				}

				// A script continues from the completion of one generation by starting the next one.
				Generator->WorkerMode = TEXT("success");
				OtherGenerator->WorkerMode = TEXT("success");
				State->Result.Reset();
				State->Listener.Reset(NewObject<UAnimGenOfflineScriptingTestListener>(GetTransientPackage()));
				State->OtherResult.Reset(Subsystem->GenerateAnimationsAsync({Section}, true, 60.0f));
				UAnimGenOfflineScriptingTestListener* Listener = State->Listener.Get();
				UAsyncFunctionResultString* FirstResult = State->OtherResult.Get();
				if (!TestNotNull(TEXT("The first generation returns a result"), FirstResult) || !FirstResult || !Listener)
				{
					return true;
				}
				const TWeakPtr<FGenerationState> WeakState = State;
				Listener->Callback = [WeakState]()
					{
						const TSharedPtr<FGenerationState> PinnedState = WeakState.Pin();
						UAnimGenOfflineScriptingSubsystem* CallbackSubsystem = FindScriptingSubsystem();
						UAnimGenOfflineGeneratorSection* NextSection = PinnedState.IsValid() ? PinnedState->OtherSection.Get() : nullptr;
						if (PinnedState.IsValid() && CallbackSubsystem && NextSection)
						{
							PinnedState->Result.Reset(CallbackSubsystem->GenerateAnimationsAsync({NextSection}, true, 60.0f));
						}
					};
				FirstResult->OnCompleted.AddDynamic(Listener, &UAnimGenOfflineScriptingTestListener::HandleCompleted);
				State->Phase = 3;
				State->PhaseStartTimeSeconds = FPlatformTime::Seconds();
				return false;
			}

			const UAnimGenOfflineScriptingTestListener* Listener = State->Listener.Get();
			const UAsyncFunctionResultString* FirstResult = State->OtherResult.Get();
			const TSharedPtr<FJsonObject> SecondReport = State->FindFinishedSectionReport();
			if (!Listener || !FirstResult || !FirstResult->bIsComplete || !SecondReport.IsValid())
			{
				return false;
			}
			TestEqual(TEXT("The completion of the first generation ran once"), Listener->NumCompletions, 1);
			TestEqual(TEXT("The first generation generated"), GetJsonString(GetJsonArrayObject(ParseJson(FirstResult->Value), TEXT("sections"), 0), TEXT("status")),
				FString(TEXT("generated")));
			TestEqual(TEXT("The generation started from the completion generated"), GetJsonString(SecondReport, TEXT("status")), FString(TEXT("generated")));
			return true;
		}));
	return true;
}

// 1. Create a character with the regression generator in cancel mode, and a second subsystem instance the editor does not own.
// 2. Expect that instance to refuse to generate and to report no status, and expect no job to start.
// 3. Allow other instances for the test, start a generation on the second instance, and deinitialize it while the job is pending.
// 4. Expect the pending result to complete at once, with the section reported as canceled and an error that names the shutdown.
// 5. Cancel the job and wait until the queue is idle. The fixture closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingTeardownTest, "Animation.AnimGenOffline.Core.Scripting.Teardown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingTeardownTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
	{
		return false;
	}
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	UAnimGenOfflineRegressionGenerator* Generator = State->GetGenerator();
	if (!Section || !Generator)
	{
		return false;
	}

	// The cancel mode keeps the worker busy until it is canceled, so the job is still pending at the teardown.
	Generator->WorkerMode = TEXT("cancel");
	const TStrongObjectPtr<UAnimGenOfflineScriptingSubsystem> SecondInstance(NewObject<UAnimGenOfflineScriptingSubsystem>(GetTransientPackage()));
	UAnimGenOfflineScriptingSubsystem* SecondSubsystem = SecondInstance.Get();
	if (!TestNotNull(TEXT("A second subsystem instance is created"), SecondSubsystem) || !SecondSubsystem)
	{
		return false;
	}

	// A script can only reach the instance the editor owns, and any other instance refuses to generate or report.
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("is not the scripting subsystem of the editor"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	const UAsyncFunctionResultString* RefusedResult = SecondSubsystem->GenerateAnimationsAsync({Section}, true, 60.0f);
	TestTrue(TEXT("An instance the editor does not own refuses to generate"), RefusedResult && RefusedResult->bIsComplete
		&& RefusedResult->Error.Contains(TEXT("is not the scripting subsystem of the editor")));
	TestTrue(TEXT("An instance the editor does not own reports no status"), SecondSubsystem->GetGenerationStatus(nullptr).IsEmpty());
	TestEqual(TEXT("The refused call started no job"), GetJsonString(ParseJson(Subsystem->GetGenerationStatus(Section)), TEXT("state")), FString(TEXT("idle")));

	// The test stands in for the editor from here on, which is the only way to see the teardown of an instance end its results.
	const TGuardValue<bool> AllowSecondInstance(UE::AnimGenOffline::Scripting::GenerationHelpers::bAllowOtherSubsystemInstancesForTests, true);
	State->Result.Reset(SecondSubsystem->GenerateAnimationsAsync({Section}, true, 60.0f));
	const UAsyncFunctionResultString* PendingResult = State->Result.Get();
	if (!TestNotNull(TEXT("The generation returns a pending result"), PendingResult) || !PendingResult)
	{
		Subsystem->CancelGeneration(nullptr);
		return false;
	}
	TestFalse(TEXT("The generation is pending before the teardown"), PendingResult->bIsComplete);

	SecondSubsystem->Deinitialize();
	TestTrue(TEXT("Deinitialize completes the pending result"), PendingResult->bIsComplete);
	const TSharedPtr<FJsonObject> SectionReport = State->FindFinishedSectionReport();
	if (TestTrue(TEXT("The completed result holds a report"), SectionReport.IsValid() && SectionReport->HasField(TEXT("status"))
		&& SectionReport->HasField(TEXT("error"))))
	{
		TestEqual(TEXT("The pending section is reported as canceled"), SectionReport->GetStringField(TEXT("status")), FString(TEXT("canceled")));
		TestTrue(TEXT("The error names the shutdown"), SectionReport->GetStringField(TEXT("error")).Contains(TEXT("shut down")));
	}

	// The job itself still runs in the generation manager. It has to end before the fixture shuts its worker down.
	Subsystem->CancelGeneration(nullptr);
	State->PhaseStartTimeSeconds = FPlatformTime::Seconds();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			if (!Subsystem)
			{
				AddError(TEXT("The scripting subsystem was removed while the test ran."));
				return true;
			}
			const TSharedPtr<FJsonObject> QueueStatus = ParseJson(Subsystem->GetGenerationStatus(nullptr));
			const bool bIdle = QueueStatus.IsValid() && QueueStatus->HasField(TEXT("state")) && QueueStatus->GetStringField(TEXT("state")) == TEXT("idle");
			if (!bIdle && FPlatformTime::Seconds() - State->PhaseStartTimeSeconds > 30.0)
			{
				AddError(TEXT("The canceled generation of the teardown test did not end."));
				return true;
			}
			return bIdle;
		}));
	return true;
}

namespace UE::AnimGenOffline::Tests::Scripting
{
	/** Registers the anim description fixture generators for a test and takes the ones it registered out again. */
	struct FDescriptionFixtureClasses
	{
		FDescriptionFixtureClasses()
		{
			Register(UAnimGenOfflineKeyedDescriptionTestGenerator::StaticClass(), &UAnimGenOfflineScriptingTestEditor::MakeInstance);
			Register(UAnimGenOfflineTextDescriptionTestGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
			Register(UAnimGenOfflinePlainTestGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
			Register(UAnimGenOfflineOwnDescriptionTestGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
		}

		~FDescriptionFixtureClasses()
		{
			FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
			if (!Module)
			{
				return;
			}
			for (UClass* RegisteredClass : RegisteredClasses)
			{
				Module->GetRegistry().UnregisterPoseGenerator(RegisteredClass);
			}
		}

	private:
		void Register(UClass* GeneratorClass, FMakePoseGeneratorEditor MakeEditor)
		{
			FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
			if (Module && GeneratorClass && !Module->GetRegistry().HasPoseGeneratorFactory(GeneratorClass))
			{
				Module->GetRegistry().RegisterPoseGenerator(GeneratorClass, MoveTemp(MakeEditor));
				RegisteredClasses.Add(GeneratorClass);
			}
		}

		TArray<UClass*> RegisteredClasses;
	};

	// Whether two sets of stored targets hold the same keys with the same captured bones, anchors and transforms.
	bool HasSameStoredTargets(const FAnimGenOfflineTargetPoseData& First, const FAnimGenOfflineTargetPoseData& Second)
	{
		if (First.BoneNames != Second.BoneNames || First.PoseKeyframes.Num() != Second.PoseKeyframes.Num()
			|| First.TransformKeyframes.Num() != Second.TransformKeyframes.Num())
		{
			return false;
		}
		for (int32 PoseIndex = 0; PoseIndex < First.PoseKeyframes.Num(); ++PoseIndex)
		{
			const FAnimGenOfflineTargetPoseKeyframe& FirstPose = First.PoseKeyframes[PoseIndex];
			const FAnimGenOfflineTargetPoseKeyframe& SecondPose = Second.PoseKeyframes[PoseIndex];
			if (FirstPose.KeyTick != SecondPose.KeyTick || FirstPose.FrameIndex != SecondPose.FrameIndex
				|| FirstPose.BonePositions != SecondPose.BonePositions || FirstPose.BoneRotations != SecondPose.BoneRotations
				|| !FirstPose.ActorTransform.Equals(SecondPose.ActorTransform, 0.0))
			{
				return false;
			}
		}
		for (int32 TransformIndex = 0; TransformIndex < First.TransformKeyframes.Num(); ++TransformIndex)
		{
			const FAnimGenOfflineTargetTransformKeyframe& FirstTransform = First.TransformKeyframes[TransformIndex];
			const FAnimGenOfflineTargetTransformKeyframe& SecondTransform = Second.TransformKeyframes[TransformIndex];
			if (FirstTransform.KeyTick != SecondTransform.KeyTick || !FirstTransform.Transform.Equals(SecondTransform.Transform, 0.0))
			{
				return false;
			}
		}
		return true;
	}
}

// 1. Register the description fixture generators, create a character with the scripting test generator, switch it to the generator that takes a text with keys, and expect the default as one segment over the section.
// 2. Set a text and then keys. Expect trimmed values, one undo step each, segments at the keys, refused bad keys, undo and redo, and a non blocking notice when a text hides keys.
// 3. Expect DescribeSection and ListPoseGeneratorClasses to report the description. Clear the text and the keys, and key another text channel by name.
// 4. Switch to the text only generator, to no generator and back, and expect keys refused and the held text reported and taken back.
// 5. Switch to the generator without a description and to the one with its own, and expect refusals that name the class while its own channel and property stay reachable. The fixture cleans up and unregisters.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingAnimDescriptionTest, "Animation.AnimGenOffline.Core.Scripting.AnimDescription",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingAnimDescriptionTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem || !GEditor)
	{
		return false;
	}

	// A script error raised outside a script also logs the script call stack as an error line of its own.
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);

	// The fixture classes stay registered until the state is gone, which reads the generator of the section when it ends.
	const FDescriptionFixtureClasses FixtureClasses;
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	const UTransactor* Transactor = GEditor->Trans;
	if (!TestNotNull(TEXT("The test section exists"), Section) || !Section || !TestNotNull(TEXT("The editor has an undo buffer"), Transactor) || !Transactor)
	{
		return false;
	}
	UClass* KeyedClass = UAnimGenOfflineKeyedDescriptionTestGenerator::StaticClass();
	UClass* TextClass = UAnimGenOfflineTextDescriptionTestGenerator::StaticClass();
	UClass* PlainClass = UAnimGenOfflinePlainTestGenerator::StaticClass();
	UClass* OwnClass = UAnimGenOfflineOwnDescriptionTestGenerator::StaticClass();
	const FString KeysChannelName = UAnimGenOfflinePoseGenerator::GetAnimDescriptionChannelName().ToString();
	const TCHAR* IgnoredKeysCode = TEXT("AnimGenOffline.AnimDescriptionKeysIgnored");

	// A generator with a text and keys starts on its default description.
	TestEqual(TEXT("The keyed fixture is set"), GetSwitchedGeneratorClass(ParseJson(Subsystem->SetPoseGenerator(Section, KeyedClass))), KeyedClass->GetPathName());
	UAnimGenOfflineKeyedDescriptionTestGenerator* Generator = Cast<UAnimGenOfflineKeyedDescriptionTestGenerator>(Section->GetPoseGenerator());
	const TSharedPtr<FJsonObject> SectionJson = ParseJson(Subsystem->DescribeSection(Section));
	const int32 StartFrame = static_cast<int32>(GetJsonNumber(SectionJson, TEXT("start_frame")));
	const int32 EndFrame = static_cast<int32>(GetJsonNumber(SectionJson, TEXT("end_frame")));
	if (!TestNotNull(TEXT("The section has the keyed fixture generator"), Generator) || !Generator
		|| !TestTrue(TEXT("The section is long enough for the test keys"), EndFrame - StartFrame >= 120))
	{
		return false;
	}
	TSharedPtr<FJsonObject> Description = ParseJson(Subsystem->GetAnimDescription(Section));
	TestTrue(TEXT("The keyed fixture supports a text and keys"), GetJsonBool(Description, TEXT("supported")) && GetJsonBool(Description, TEXT("supports_keys")));
	TestEqual(TEXT("Without a text and keys the default applies"), GetJsonString(Description, TEXT("source")), FString(TEXT("default")));
	TestTrue(TEXT("The result names the default, the property and the keys channel"),
		GetJsonString(Description, TEXT("default_text")) == TEXT("Test Default")
		&& GetJsonString(Description, TEXT("text_property")) == GET_MEMBER_NAME_CHECKED(UAnimGenOfflineMovementSourceTestGenerator, AnimDescriptionOverride).ToString()
		&& GetJsonString(Description, TEXT("keys_channel")) == KeysChannelName && GetJsonString(Description, TEXT("section")) == Section->GetPathName());
	TestTrue(TEXT("The default is one segment over the whole section"), GetNumJsonEntries(Description, TEXT("segments")) == 1
		&& GetJsonString(GetJsonArrayObject(Description, TEXT("segments"), 0), TEXT("text")) == TEXT("Test Default")
		&& static_cast<int32>(GetJsonNumber(GetJsonArrayObject(Description, TEXT("segments"), 0), TEXT("start_frame"))) == StartFrame
		&& static_cast<int32>(GetJsonNumber(GetJsonArrayObject(Description, TEXT("segments"), 0), TEXT("end_frame"))) == EndFrame
		&& HasSectionFrameRange(Description) && !GetJsonBool(Description, TEXT("keys_ignored"), true));

	// One text for the whole section: trimmed, one undo step, the section is outdated, and the same text again changes nothing.
	Section->SetNeedsRegenerate(false);
	const int32 NumTransactionsBeforeText = Transactor->GetQueueLength();
	Description = ParseJson(Subsystem->SetAnimDescription(Section, TEXT("  A person walks. \n")));
	TestEqual(TEXT("A text makes the text the source"), GetJsonString(Description, TEXT("source")), FString(TEXT("text")));
	TestEqual(TEXT("SetAnimDescription stores the trimmed text"), Generator->GetAnimDescription(), FString(TEXT("A person walks.")));
	TestEqual(TEXT("SetAnimDescription is one undo step"), Transactor->GetQueueLength(), NumTransactionsBeforeText + 1);
	TestTrue(TEXT("A new text outdates the section"), Section->GetNeedsRegenerate());
	Subsystem->SetAnimDescription(Section, TEXT("A person walks."));
	TestEqual(TEXT("The same text again adds no undo step"), Transactor->GetQueueLength(), NumTransactionsBeforeText + 1);

	// Keys switch the text at their frames and clear the text that would hide them, in one undo step.
	const int32 NumTransactionsBeforeKeys = Transactor->GetQueueLength();
	Description = ParseJson(Subsystem->SetAnimDescriptionKeys(Section, {StartFrame + 60, StartFrame}, {TEXT(" A person runs. "), TEXT("A person walks.")}));
	const TSharedRef<FJsonObject> FirstSegment = GetJsonArrayObject(Description, TEXT("segments"), 0);
	const TSharedRef<FJsonObject> SecondSegment = GetJsonArrayObject(Description, TEXT("segments"), 1);
	TestEqual(TEXT("Keys make the keys the source"), GetJsonString(Description, TEXT("source")), FString(TEXT("keys")));
	TestTrue(TEXT("SetAnimDescriptionKeys clears the text that would hide the keys"), Generator->GetAnimDescription().IsEmpty()
		&& GetJsonString(Description, TEXT("text")).IsEmpty() && !GetJsonBool(Description, TEXT("keys_ignored"), true));
	TestEqual(TEXT("SetAnimDescriptionKeys is one undo step"), Transactor->GetQueueLength(), NumTransactionsBeforeKeys + 1);
	TestTrue(TEXT("The keys are listed in time order with trimmed texts"), GetNumJsonEntries(Description, TEXT("keys")) == 2
		&& static_cast<int32>(GetJsonNumber(GetJsonArrayObject(Description, TEXT("keys"), 0), TEXT("frame"))) == StartFrame
		&& GetJsonString(GetJsonArrayObject(Description, TEXT("keys"), 1), TEXT("text")) == TEXT("A person runs."));
	TestTrue(TEXT("The first segment runs to the second key"), GetNumJsonEntries(Description, TEXT("segments")) == 2
		&& GetJsonString(FirstSegment, TEXT("text")) == TEXT("A person walks.")
		&& static_cast<int32>(GetJsonNumber(FirstSegment, TEXT("start_frame"))) == StartFrame
		&& static_cast<int32>(GetJsonNumber(FirstSegment, TEXT("end_frame"))) == StartFrame + 60);
	TestTrue(TEXT("The second segment runs to the end of the section"), GetJsonString(SecondSegment, TEXT("text")) == TEXT("A person runs.")
		&& static_cast<int32>(GetJsonNumber(SecondSegment, TEXT("start_frame"))) == StartFrame + 60
		&& static_cast<int32>(GetJsonNumber(SecondSegment, TEXT("end_frame"))) == EndFrame
		&& GetJsonNumber(FirstSegment, TEXT("num_model_frames")) + GetJsonNumber(SecondSegment, TEXT("num_model_frames"))
			== GetJsonNumber(Description, TEXT("num_model_frames")));

	// Refused keys change nothing.
	const FString DescriptionBeforeErrors = Subsystem->GetAnimDescription(Section);
	AddExpectedMessagePlain(TEXT("SetAnimDescriptionKeys: Frames has 2 entries and Texts has 1"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Mismatched arrays are refused"), Subsystem->SetAnimDescriptionKeys(Section, {StartFrame, StartFrame + 30}, {TEXT("Walk")}).IsEmpty());
	AddExpectedMessagePlain(TEXT("is empty, give every key a text"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("An empty text is refused"), Subsystem->SetAnimDescriptionKeys(Section, {StartFrame, StartFrame + 90}, {TEXT("Walk"), TEXT("  ")}).IsEmpty());
	AddExpectedMessagePlain(TEXT("is outside the section"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A frame outside the section is refused"), Subsystem->SetAnimDescriptionKeys(Section, {StartFrame, EndFrame + 100}, {TEXT("Walk"), TEXT("Jump")}).IsEmpty());
	AddExpectedMessagePlain(TEXT("is listed more than once"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A repeated frame is refused"), Subsystem->SetAnimDescriptionKeys(Section, {StartFrame + 30, StartFrame + 30}, {TEXT("Walk"), TEXT("Jump")}).IsEmpty());
	TestEqual(TEXT("Refused calls change no description"), Subsystem->GetAnimDescription(Section), DescriptionBeforeErrors);

	// Undo takes the keys out and brings the text back, redo does the opposite.
	TestTrue(TEXT("The keys can be undone"), GEditor->UndoTransaction());
	Description = ParseJson(Subsystem->GetAnimDescription(Section));
	TestTrue(TEXT("Undo restores the text and removes the keys"), GetJsonString(Description, TEXT("source")) == TEXT("text")
		&& Generator->GetAnimDescription() == TEXT("A person walks.") && GetNumJsonEntries(Description, TEXT("keys")) == 0);
	TestTrue(TEXT("The undone keys can be redone"), GEditor->RedoTransaction());
	Description = ParseJson(Subsystem->GetAnimDescription(Section));
	TestTrue(TEXT("Redo restores the keys and clears the text"), GetJsonString(Description, TEXT("source")) == TEXT("keys")
		&& Generator->GetAnimDescription().IsEmpty() && GetNumJsonEntries(Description, TEXT("keys")) == 2);

	// A text over keys hides them, which the result says as a flag and as a notice that names the channel and its keys.
	Description = ParseJson(Subsystem->SetAnimDescription(Section, TEXT("A person stands.")));
	const TSharedPtr<FJsonObject> IgnoredNotice = FindJsonEntry(Description, TEXT("warnings"), TEXT("code"), IgnoredKeysCode);
	TestTrue(TEXT("A text over keys keeps the keys and reports them as ignored"), GetJsonString(Description, TEXT("source")) == TEXT("text")
		&& GetJsonBool(Description, TEXT("keys_ignored")) && GetNumJsonEntries(Description, TEXT("keys")) == 2);
	TestTrue(TEXT("The notice about ignored keys never blocks and names the channel and its keys"), IgnoredNotice.IsValid()
		&& !GetJsonBool(IgnoredNotice, TEXT("blocks_generation"), true) && GetJsonString(IgnoredNotice, TEXT("channel")) == KeysChannelName
		&& static_cast<int32>(GetJsonNumber(IgnoredNotice, TEXT("num_keys"))) == 2);
	TestTrue(TEXT("The generation status lists the notice too"), FindStatusWarning(*Subsystem, Section, IgnoredKeysCode).IsValid());
	TestTrue(TEXT("The notice is no warning of the section itself"), Section->GetGenerationWarnings().IsEmpty());

	// DescribeSection reports the same description without the section and the warnings, and no override fields on the channel.
	const TSharedPtr<FJsonObject> Described = ParseJson(Subsystem->DescribeSection(Section));
	const TSharedRef<FJsonObject> DescribedDescription = GetJsonObject(Described, TEXT("anim_description"));
	const TSharedPtr<FJsonObject> DescribedChannel = FindJsonEntry(Described, TEXT("channels"), TEXT("name"), KeysChannelName);
	TestTrue(TEXT("DescribeSection reports the support of the generator"),
		GetJsonBool(GetJsonObject(Described, TEXT("pose_generator")), TEXT("supports_anim_description"))
		&& GetJsonBool(GetJsonObject(Described, TEXT("pose_generator")), TEXT("supports_anim_description_keys")));
	TestTrue(TEXT("DescribeSection reports the anim description"), GetJsonString(DescribedDescription, TEXT("text")) == TEXT("A person stands.")
		&& GetJsonBool(DescribedDescription, TEXT("keys_ignored")) && !DescribedDescription->HasField(TEXT("section"))
		&& !DescribedDescription->HasField(TEXT("warnings")));
	TestTrue(TEXT("The keys channel is listed without override fields"), DescribedChannel.IsValid()
		&& static_cast<int32>(GetJsonNumber(DescribedChannel, TEXT("num_keys"))) == 2 && !DescribedChannel->HasField(TEXT("is_overridden"))
		&& !DescribedChannel->HasField(TEXT("overridden_by_property")));
	const TSharedPtr<FJsonObject> ListedClasses = ParseJson(Subsystem->ListPoseGeneratorClasses());
	if (GetNumJsonEntries(ListedClasses, TEXT("pose_generator_classes")) > 0)
	{
		const TSharedRef<FJsonObject> ListedClass = GetJsonArrayObject(ListedClasses, TEXT("pose_generator_classes"), 0);
		TestTrue(TEXT("A listed class reports its anim description support"), ListedClass->HasField(TEXT("supports_anim_description"))
			&& ListedClass->HasField(TEXT("supports_anim_description_keys")) && ListedClass->HasField(TEXT("default_anim_description")));
	}

	// Clearing the text makes the keys count again, and empty arrays remove the keys.
	Description = ParseJson(Subsystem->SetAnimDescription(Section, FString()));
	TestTrue(TEXT("An empty text makes the keys the source again"), GetJsonString(Description, TEXT("source")) == TEXT("keys")
		&& !GetJsonBool(Description, TEXT("keys_ignored"), true) && !FindJsonEntry(Description, TEXT("warnings"), TEXT("code"), IgnoredKeysCode).IsValid());
	Description = ParseJson(Subsystem->SetAnimDescriptionKeys(Section, {}, {}));
	TestTrue(TEXT("Empty arrays remove every key"), GetJsonString(Description, TEXT("source")) == TEXT("default") && GetNumJsonEntries(Description, TEXT("keys")) == 0);

	// A text channel the generator registers itself is still keyed by name and is no anim description key.
	const FName OwnTextChannelName("TextChannel");
	TestFalse(TEXT("SetTextChannelKeys keys another text channel by name"), Subsystem->SetTextChannelKeys(Section, OwnTextChannelName, {StartFrame}, {TEXT("walk")}).IsEmpty());
	Description = ParseJson(Subsystem->GetAnimDescription(Section));
	TestTrue(TEXT("A key on another text channel is no anim description key"), GetNumJsonEntries(Description, TEXT("keys")) == 0
		&& GetJsonString(Description, TEXT("source")) == TEXT("default"));

	// A generator with a text that cannot be keyed.
	TestEqual(TEXT("The text fixture is set"), GetSwitchedGeneratorClass(ParseJson(Subsystem->SetPoseGenerator(Section, TextClass))), TextClass->GetPathName());
	Description = ParseJson(Subsystem->SetAnimDescription(Section, TEXT("A person waves.")));
	TestTrue(TEXT("A text without keys is supported and names its own property"), GetJsonBool(Description, TEXT("supported"))
		&& !GetJsonBool(Description, TEXT("supports_keys"), true) && GetJsonString(Description, TEXT("source")) == TEXT("text")
		&& GetJsonString(Description, TEXT("text_property")) == GET_MEMBER_NAME_CHECKED(UAnimGenOfflineTextDescriptionTestGenerator, TestDescription).ToString()
		&& GetJsonString(Description, TEXT("keys_channel")).IsEmpty() && GetNumJsonEntries(Description, TEXT("segments")) == 1);
	AddExpectedMessagePlain(TEXT("takes one anim description for the whole section and cannot key it"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Keys are refused on a generator that cannot key its description"), Subsystem->SetAnimDescriptionKeys(Section, {StartFrame}, {TEXT("Walk")}).IsEmpty());
	AddExpectedMessagePlain(TEXT("the section has no text channel"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A generator without keys has no text channel"), Subsystem->SetTextChannelKeys(Section, NAME_None, {StartFrame}, {TEXT("Walk")}).IsEmpty());

	// Without a generator the section holds the text for the next one, and DescribeSection reports it while nothing else can read it.
	Subsystem->SetPoseGenerator(Section, nullptr);
	const TSharedPtr<FJsonObject> HoldingDescription = ParseJson(Subsystem->DescribeSection(Section));
	const TSharedRef<FJsonObject> HeldDescription = GetJsonObject(HoldingDescription, TEXT("held_anim_description"));
	TestTrue(TEXT("DescribeSection reports the anim description a section without a generator holds"), IsJsonNull(HoldingDescription, TEXT("anim_description"))
		&& GetJsonString(HeldDescription, TEXT("text")) == TEXT("A person waves.") && GetJsonNumber(HeldDescription, TEXT("num_keys")) == 0.0);
	TestEqual(TEXT("The text fixture takes the held text back"), GetSwitchedGeneratorClass(ParseJson(Subsystem->SetPoseGenerator(Section, TextClass))), TextClass->GetPathName());
	TestTrue(TEXT("With a generator again nothing is held"), IsJsonNull(ParseJson(Subsystem->DescribeSection(Section)), TEXT("held_anim_description")));

	// A generator without any description, and one that keeps a description of its own outside the shared functions.
	// The refusal says the generator does not support anim descriptions and names its class, so a script can stop there.
	AddExpectedMessagePlain(FString::Printf(TEXT("the pose generator %s (%s) does not support anim descriptions"), *PlainClass->GetName(), *PlainClass->GetPathName()),
		ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
	AddExpectedMessagePlain(FString::Printf(TEXT("the pose generator %s (%s) does not support anim descriptions"), *OwnClass->GetName(), *OwnClass->GetPathName()),
		ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
	TestEqual(TEXT("The plain fixture is set"), GetSwitchedGeneratorClass(ParseJson(Subsystem->SetPoseGenerator(Section, PlainClass))), PlainClass->GetPathName());
	Description = ParseJson(Subsystem->GetAnimDescription(Section));
	TestTrue(TEXT("A generator without a description reports no support"), Description.IsValid() && !GetJsonBool(Description, TEXT("supported"), true)
		&& !GetJsonBool(Description, TEXT("supports_keys"), true) && GetJsonString(Description, TEXT("source")) == TEXT("none")
		&& GetJsonString(Description, TEXT("text")).IsEmpty() && GetNumJsonEntries(Description, TEXT("segments")) == 0
		&& GetNumJsonEntries(Description, TEXT("keys")) == 0 && !GetJsonBool(Description, TEXT("keys_ignored"), true));
	TestTrue(TEXT("A text is refused without description support"), Subsystem->SetAnimDescription(Section, TEXT("Walk")).IsEmpty());
	TestTrue(TEXT("Keys are refused without description support"), Subsystem->SetAnimDescriptionKeys(Section, {StartFrame}, {TEXT("Walk")}).IsEmpty());

	TestEqual(TEXT("The fixture with its own description is set"), GetSwitchedGeneratorClass(ParseJson(Subsystem->SetPoseGenerator(Section, OwnClass))), OwnClass->GetPathName());
	const UAnimGenOfflineOwnDescriptionTestGenerator* OwnGenerator = Cast<UAnimGenOfflineOwnDescriptionTestGenerator>(Section->GetPoseGenerator());
	if (!TestNotNull(TEXT("The section has the generator with its own description"), OwnGenerator) || !OwnGenerator)
	{
		return false;
	}
	Description = ParseJson(Subsystem->GetAnimDescription(Section));
	TestTrue(TEXT("A description outside the shared functions is reported as unsupported"), Description.IsValid()
		&& !GetJsonBool(Description, TEXT("supported"), true) && GetJsonString(Description, TEXT("source")) == TEXT("none"));
	TestTrue(TEXT("The shared text function refuses it"), Subsystem->SetAnimDescription(Section, TEXT("Walk")).IsEmpty());
	TestTrue(TEXT("The shared keys function refuses it"), Subsystem->SetAnimDescriptionKeys(Section, {StartFrame}, {TEXT("Walk")}).IsEmpty());
	TestFalse(TEXT("The text channel functions reach its own channel"), Subsystem->SetTextChannelKeys(Section, FName(*KeysChannelName), {StartFrame}, {TEXT("Own text")}).IsEmpty());
	TestTrue(TEXT("Its own channel holds the key"), OwnGenerator->GetAnimDescriptionChannel().GetNumKeys() == 1
		&& GetNumJsonEntries(ParseJson(Subsystem->GetTextChannelKeys(Section, FName(*KeysChannelName))), TEXT("keys")) == 1);
	TestFalse(TEXT("The property functions reach its own property"),
		Subsystem->SetPoseGeneratorProperties(Section, TEXT("{\"AnimDescriptionOverride\": \"Own property\"}")).IsEmpty());
	TestEqual(TEXT("Its own property holds the text"), OwnGenerator->AnimDescriptionOverride, FString(TEXT("Own property")));
	TestFalse(TEXT("A description outside the shared functions raises no ignored keys notice"), FindStatusWarning(*Subsystem, Section, IgnoredKeysCode).IsValid());
	return true;
}

// 1. Register the description fixture generators, and create a character with an FK authoring Control Rig, a full body target and a left hand target.
// 2. Switch to the keyed generator. Expect everything reported as carried, one undo step, unchanged stored targets that are not stale, and untouched rig keys. Undo and redo the switch.
// 3. Switch to the text only generator. Expect the left hand target dropped with a report, the full body target kept and the rig keys untouched, then undo.
// 4. Generate and expect the carried poses stored unchanged and no new rig key. The fixture closes the sequence, clears the undo history and unregisters the fixture generators.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingGeneratorSwitchTest, "Animation.AnimGenOffline.Core.Scripting.GeneratorSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingGeneratorSwitchTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	const TSharedRef<FDescriptionFixtureClasses> FixtureClasses = MakeShared<FDescriptionFixtureClasses>();
	const TSharedRef<FTargetRigFixture> Fixture = MakeShared<FTargetRigFixture>();
	if (!Fixture->Initialize(*this))
	{
		return false;
	}
	UAnimGenOfflineScriptingSubsystem* Subsystem = Fixture->Subsystem;
	UAnimGenOfflineGeneratorSection* Section = Fixture->Section;
	const TSharedPtr<ISequencer> Sequencer = Fixture->GetSequencer();
	if (!Subsystem || !Section || !Sequencer.IsValid() || !GEditor)
	{
		return false;
	}
	const UTransactor* Transactor = GEditor->Trans;
	if (!TestNotNull(TEXT("The editor has an undo buffer"), Transactor) || !Transactor)
	{
		return false;
	}
	const int32 StartFrame = Fixture->StartFrame;
	const FGuid BindingGuid = Fixture->BindingGuid;
	UClass* PreviousClass = UAnimGenOfflineScriptingTestGenerator::StaticClass();
	UClass* KeyedClass = UAnimGenOfflineKeyedDescriptionTestGenerator::StaticClass();
	UClass* TextClass = UAnimGenOfflineTextDescriptionTestGenerator::StaticClass();
	const FString FullBodyId = GetFullBodyTargetChannelId().ToString();
	const FString LeftHandId = GetEffectorTargetChannelId(EAnimGenOfflineEffector::LeftHand).ToString();

	// A full body target and an effector target, each with rig keys on its frame.
	Subsystem->AddTargetPoseKeys(Section, {StartFrame + 30});
	Subsystem->AddEffectorTargetKeys(Section, {EAnimGenOfflineEffector::LeftHand}, {StartFrame + 60});
	const FAnimGenOfflineTargetPoseData TargetsBefore = Section->GetTargetPoseData();
	TArray<FFrameNumber> RigKeyTicksBefore;
	TArray<FFrameNumber> RigKeyTicksAfter;
	FAnimGenOfflineTargetPoseKeyingDriver::GetControlRigKeyTicks(*Sequencer, BindingGuid, RigKeyTicksBefore);
	if (!TestTrue(TEXT("The section has two stored target poses and rig keys"), TargetsBefore.PoseKeyframes.Num() == 2 && !RigKeyTicksBefore.IsEmpty()))
	{
		return false;
	}

	// A switch to a generator that authors the same targets carries all of them and reports that.
	const int32 NumTransactionsBefore = Transactor->GetQueueLength();
	const TSharedPtr<FJsonObject> SwitchJson = ParseJson(Subsystem->SetPoseGenerator(Section, KeyedClass));
	const TSharedRef<FJsonObject> Carried = GetJsonObject(SwitchJson, TEXT("carried"));
	const TSharedRef<FJsonObject> CarriedPoseKeys = GetJsonObject(Carried, TEXT("pose_target_keys"));
	TestEqual(TEXT("SetPoseGenerator reports the new class"), GetSwitchedGeneratorClass(SwitchJson), KeyedClass->GetPathName());
	TestEqual(TEXT("SetPoseGenerator reports the previous class"), GetJsonString(SwitchJson, TEXT("previous_pose_generator")), PreviousClass->GetPathName());
	TestTrue(TEXT("The keys of both channels and both stored poses are reported as carried"),
		static_cast<int32>(GetJsonNumber(CarriedPoseKeys, *FullBodyId)) == 1 && static_cast<int32>(GetJsonNumber(CarriedPoseKeys, *LeftHandId)) == 1
		&& static_cast<int32>(GetJsonNumber(Carried, TEXT("target_poses"))) == 2
		&& GetJsonString(Carried, TEXT("movement_source")) == TEXT("Sequencer"));
	TestTrue(TEXT("Nothing is reported as dropped"), GetNumJsonEntries(SwitchJson, TEXT("dropped")) == 0 && GetJsonNumber(SwitchJson, TEXT("num_dropped")) == 0.0
		&& GetJsonString(SwitchJson, TEXT("control_rig_keys")) == TEXT("kept") && IsJsonNull(SwitchJson, TEXT("pending_character_mesh"))
		&& !GetJsonBool(SwitchJson, TEXT("character_mesh_updated"), true) && GetJsonBool(SwitchJson, TEXT("needs_regenerate")));
	TestEqual(TEXT("The switch is one undo step"), Transactor->GetQueueLength(), NumTransactionsBefore + 1);
	TestTrue(TEXT("The stored targets are the ones captured before the switch"), HasSameStoredTargets(TargetsBefore, Section->GetTargetPoseData()));
	TestTrue(TEXT("The section is outdated and has no animation"), Section->GetNeedsRegenerate() && !Section->GetFrameData().IsValid());

	// The carried targets are in line with the carried keys right away, so reading them reports none of them as stale.
	const TSharedPtr<FJsonObject> ReadTargets = ParseJson(Subsystem->GetTargets(Section, true));
	TestTrue(TEXT("The targets are current after the switch"), ReadTargets.IsValid() && !GetJsonBool(ReadTargets, TEXT("is_stale"), true));
	FAnimGenOfflineTargetPoseKeyingDriver::GetControlRigKeyTicks(*Sequencer, BindingGuid, RigKeyTicksAfter);
	TestTrue(TEXT("A switch that carries the targets leaves the rig keys alone"), RigKeyTicksAfter == RigKeyTicksBefore);

	// One undo restores the previous generator with everything it had, redo the new one with what it carried.
	TestTrue(TEXT("The switch can be undone"), GEditor->UndoTransaction());
	const UAnimGenOfflinePoseGenerator* RestoredGenerator = Section->GetPoseGenerator();
	TestTrue(TEXT("Undo restores the previous generator and its targets"), RestoredGenerator && RestoredGenerator->GetClass() == PreviousClass
		&& HasSameStoredTargets(TargetsBefore, Section->GetTargetPoseData()));
	TestTrue(TEXT("The undone switch can be redone"), GEditor->RedoTransaction());
	const UAnimGenOfflinePoseGenerator* RedoneGenerator = Section->GetPoseGenerator();
	TestTrue(TEXT("Redo restores the new generator with the carried targets"), RedoneGenerator && RedoneGenerator->GetClass() == KeyedClass
		&& HasSameStoredTargets(TargetsBefore, Section->GetTargetPoseData()));

	// A generator without effector channels drops the effector target with a report and keeps the full body target.
	const TSharedPtr<FJsonObject> DropJson = ParseJson(Subsystem->SetPoseGenerator(Section, TextClass));
	const TSharedPtr<FJsonObject> DroppedKeys = FindJsonEntry(DropJson, TEXT("dropped"), TEXT("item"), TEXT("pose_target_keys"));
	const TSharedPtr<FJsonObject> DroppedPoses = FindJsonEntry(DropJson, TEXT("dropped"), TEXT("item"), TEXT("target_poses"));
	TestTrue(TEXT("The effector keys are reported as dropped with their channel and frame"), DroppedKeys.IsValid()
		&& GetJsonString(DroppedKeys, TEXT("channel")) == LeftHandId && GetJsonString(DroppedKeys, TEXT("reason")) == TEXT("not_supported")
		&& static_cast<int32>(GetJsonNumber(DroppedKeys, TEXT("num"))) == 1 && GetNumJsonEntries(DroppedKeys, TEXT("frames")) == 1);
	TestTrue(TEXT("The stored pose of the effector key is reported as dropped"), DroppedPoses.IsValid() && IsJsonNull(DroppedPoses, TEXT("channel"))
		&& GetJsonString(DroppedPoses, TEXT("reason")) == TEXT("not_supported") && static_cast<int32>(GetJsonNumber(DroppedPoses, TEXT("num"))) == 1);
	TestTrue(TEXT("The full body target stays"), Section->GetTargetPoseData().PoseKeyframes.Num() == 1
		&& static_cast<int32>(GetJsonNumber(GetJsonObject(GetJsonObject(DropJson, TEXT("carried")), TEXT("pose_target_keys")), *FullBodyId)) == 1
		&& static_cast<int32>(GetJsonNumber(GetJsonObject(DropJson, TEXT("carried")), TEXT("target_poses"))) == 1);
	RigKeyTicksAfter.Reset();
	FAnimGenOfflineTargetPoseKeyingDriver::GetControlRigKeyTicks(*Sequencer, BindingGuid, RigKeyTicksAfter);
	TestTrue(TEXT("A switch that drops a target leaves the rig keys alone"), RigKeyTicksAfter == RigKeyTicksBefore);
	TestTrue(TEXT("The dropping switch can be undone"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undo brings the dropped target back"), HasSameStoredTargets(TargetsBefore, Section->GetTargetPoseData()));

	// A generation after the switch gathers the carried targets as they are stored.
	Fixture->State->Generate(false);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, FixtureClasses, Fixture, TargetsBefore, RigKeyTicksBefore]()
		{
			bool bGenerated = false;
			if (!IsGenerationFinished(*this, Fixture->State.Get(), bGenerated))
			{
				return false;
			}
			const UAnimGenOfflineGeneratorSection* GeneratedSection = Fixture->State->Section.Get();
			const TSharedPtr<ISequencer> LatentSequencer = Fixture->GetSequencer();
			if (!bGenerated || !GeneratedSection || !LatentSequencer.IsValid())
			{
				return true;
			}
			const TArray<FAnimGenOfflineTargetPoseKeyframe>& PosesAfter = GeneratedSection->GetTargetPoseData().PoseKeyframes;
			bool bSamePoses = PosesAfter.Num() == TargetsBefore.PoseKeyframes.Num();
			for (int32 PoseIndex = 0; bSamePoses && PoseIndex < PosesAfter.Num(); ++PoseIndex)
			{
				bSamePoses = PosesAfter[PoseIndex].KeyTick == TargetsBefore.PoseKeyframes[PoseIndex].KeyTick
					&& GetMaxBoneDistance(PosesAfter[PoseIndex].BonePositions, TargetsBefore.PoseKeyframes[PoseIndex].BonePositions) < 0.01;
			}
			TArray<FFrameNumber> RigKeyTicksAfterGeneration;
			FAnimGenOfflineTargetPoseKeyingDriver::GetControlRigKeyTicks(*LatentSequencer, Fixture->BindingGuid, RigKeyTicksAfterGeneration);
			TestTrue(TEXT("The generation after a switch captures no carried target again"), bSamePoses);
			TestTrue(TEXT("The generation after a switch adds no rig key"), RigKeyTicksAfterGeneration == RigKeyTicksBefore);
			return true;
		}));
	return true;
}

// 1. Create a character with the scripting test generator, generated movement, one stored target pose and one stored target transform.
// 2. Switch to the generator on another skeleton without bUpdateCharacterMesh. Expect every target and the movement source carried, and the mesh reported as pending.
// 3. Switch again with bUpdateCharacterMesh. Expect the mesh swapped, the pose keys and stored poses dropped for the mesh change, and the target transforms kept.
// 4. The fixture closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingGeneratorSwitchMeshTest, "Animation.AnimGenOffline.Core.Scripting.GeneratorSwitchMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingGeneratorSwitchMeshTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem || !TestNotNull(TEXT("The module is loaded"), Module) || !Module)
	{
		return false;
	}
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	if (!TestNotNull(TEXT("The test section exists"), Section) || !Section)
	{
		return false;
	}

	UClass* OtherSkeletonClass = UAnimGenOfflineScriptingOtherSkeletonGenerator::StaticClass();
	FAnimGenOfflineRegistry& Registry = Module->GetRegistry();
	const bool bRegisteredOtherGenerator = !Registry.HasPoseGeneratorFactory(OtherSkeletonClass);
	if (bRegisteredOtherGenerator)
	{
		Registry.RegisterPoseGenerator(OtherSkeletonClass, &UAnimGenOfflineScriptingTestEditor::MakeInstance);
	}
	ON_SCOPE_EXIT
	{
		FAnimGenOfflineModule* LoadedModule = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		if (LoadedModule && bRegisteredOtherGenerator)
		{
			LoadedModule->GetRegistry().UnregisterPoseGenerator(UAnimGenOfflineScriptingOtherSkeletonGenerator::StaticClass());
		}
	};
	const USkeletalMesh* OtherMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestNotNull(TEXT("The engine mesh with another skeleton loads"), OtherMesh) || !OtherMesh)
	{
		return false;
	}

	// One stored target pose and one stored target transform.
	const int32 StartFrame = static_cast<int32>(GetJsonNumber(ParseJson(Subsystem->DescribeSection(Section)), TEXT("start_frame")));
	const FString FullBodyId = GetFullBodyTargetChannelId().ToString();
	Subsystem->SetMovementSource(Section, EAnimGenOfflineMovementSource::GeneratedAnimation);
	Subsystem->AddTargetPoseKeys(Section, {StartFrame + 30});
	Subsystem->AddTargetLocationKeys(Section, {StartFrame + 45}, {FVector(100.0, 0.0, 0.0)}, {0.0f});
	const FAnimGenOfflineTargetPoseData TargetsBefore = Section->GetTargetPoseData();
	if (!TestTrue(TEXT("The section has a stored target pose and a stored target transform"),
		TargetsBefore.PoseKeyframes.Num() == 1 && TargetsBefore.TransformKeyframes.Num() == 1))
	{
		return false;
	}

	// Without the mesh swap the character keeps its skeleton, so every target is carried and the mesh is reported as pending.
	AddExpectedMessagePlain(TEXT("which the character mesh cannot play"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	const TSharedPtr<FJsonObject> KeptJson = ParseJson(Subsystem->SetPoseGenerator(Section, OtherSkeletonClass, false));
	const TSharedRef<FJsonObject> KeptCarried = GetJsonObject(KeptJson, TEXT("carried"));
	TestTrue(TEXT("Without the mesh swap the targets and the movement source are carried"),
		static_cast<int32>(GetJsonNumber(KeptCarried, TEXT("target_poses"))) == 1 && static_cast<int32>(GetJsonNumber(KeptCarried, TEXT("target_transforms"))) == 1
		&& GetJsonString(KeptCarried, TEXT("movement_source")) == TEXT("GeneratedAnimation") && GetNumJsonEntries(KeptJson, TEXT("dropped")) == 0
		&& HasSameStoredTargets(TargetsBefore, Section->GetTargetPoseData()));
	TestTrue(TEXT("The mesh the generator needs is reported as pending"), GetJsonString(KeptJson, TEXT("pending_character_mesh")) == OtherMesh->GetPathName()
		&& !GetJsonBool(KeptJson, TEXT("character_mesh_updated"), true));

	// With the mesh swap the pose targets go, since they hold bones of the mesh that was replaced. The target transforms stay.
	const TSharedPtr<FJsonObject> SwappedJson = ParseJson(Subsystem->SetPoseGenerator(Section, OtherSkeletonClass, true));
	const TSharedRef<FJsonObject> SwappedCarried = GetJsonObject(SwappedJson, TEXT("carried"));
	const TSharedPtr<FJsonObject> DroppedKeys = FindJsonEntry(SwappedJson, TEXT("dropped"), TEXT("item"), TEXT("pose_target_keys"));
	const TSharedPtr<FJsonObject> DroppedPoses = FindJsonEntry(SwappedJson, TEXT("dropped"), TEXT("item"), TEXT("target_poses"));
	UAnimGenOfflinePoseGenerator* SwappedGenerator = Section->GetPoseGenerator();
	const FMovieSceneAudioTriggerChannel* SwappedPoseChannel = SwappedGenerator ? SwappedGenerator->GetTargetPoseChannel() : nullptr;
	TestTrue(TEXT("The mesh was swapped"), GetJsonBool(SwappedJson, TEXT("character_mesh_updated")) && IsJsonNull(SwappedJson, TEXT("pending_character_mesh")));
	TestTrue(TEXT("The pose target keys are dropped for the mesh change"), DroppedKeys.IsValid() && GetJsonString(DroppedKeys, TEXT("channel")) == FullBodyId
		&& GetJsonString(DroppedKeys, TEXT("reason")) == TEXT("character_mesh_changed") && SwappedPoseChannel && SwappedPoseChannel->GetNumKeys() == 0);
	TestTrue(TEXT("The stored poses are dropped for the mesh change"), DroppedPoses.IsValid()
		&& GetJsonString(DroppedPoses, TEXT("reason")) == TEXT("character_mesh_changed") && Section->GetTargetPoseData().PoseKeyframes.IsEmpty()
		&& static_cast<int32>(GetJsonNumber(SwappedCarried, TEXT("target_poses"))) == 0);
	TestTrue(TEXT("The target transforms stay"), Section->GetTargetPoseData().TransformKeyframes.Num() == 1
		&& static_cast<int32>(GetJsonNumber(SwappedCarried, TEXT("target_transforms"))) == 1
		&& static_cast<int32>(GetJsonNumber(SwappedCarried, TEXT("target_transform_keys"))) == 1);
	return true;
}

namespace UE::AnimGenOffline::Tests::Scripting
{
	// Collects the log lines that report a pose generator switch while it is added to the log. The log calls it on the thread that
	// logs, so a line is there when its call returns. Only the game thread logs and reads these lines.
	struct FGeneratorSwitchLogCapture : public FOutputDevice
	{
		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (Message != nullptr && FCString::Strstr(Message, TEXT("Pose generator of section")) != nullptr)
			{
				const FScopeLock Lock(&LinesLock);
				Lines.Emplace(Message);
			}
		}

		virtual bool CanBeUsedOnMultipleThreads() const override
		{
			return true;
		}

		FCriticalSection LinesLock;
		TArray<FString> Lines;
	};

	// The property handle of a property among the rows of the details panel, searched depth first. Null when no row shows it.
	TSharedPtr<IPropertyHandle> FindDetailsPropertyHandle(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, FName PropertyName)
	{
		TArray<TSharedRef<IDetailTreeNode>> Children;
		for (const TSharedRef<IDetailTreeNode>& Node : Nodes)
		{
			const TSharedPtr<IPropertyHandle> Handle = Node->CreatePropertyHandle();
			if (Handle.IsValid() && Handle->GetProperty() != nullptr && Handle->GetProperty()->GetFName() == PropertyName)
			{
				return Handle;
			}
			Children.Reset();
			Node->GetChildren(Children);
			const TSharedPtr<IPropertyHandle> ChildHandle = FindDetailsPropertyHandle(Children, PropertyName);
			if (ChildHandle.IsValid())
			{
				return ChildHandle;
			}
		}
		return nullptr;
	}

	// Whether a spline holds the points of another one: the same number at the same places with the same rotations and rail positions.
	bool HasSameSplinePoints(const UCineSplineComponent* First, const UCineSplineComponent* Second)
	{
		if (First == nullptr || Second == nullptr || First == Second || First->GetNumberOfSplinePoints() != Second->GetNumberOfSplinePoints())
		{
			return false;
		}
		for (int32 PointIndex = 0; PointIndex < First->GetNumberOfSplinePoints(); ++PointIndex)
		{
			const FVector FirstLocation = First->GetLocationAtSplinePoint(PointIndex, ESplineCoordinateSpace::Local);
			const FVector SecondLocation = Second->GetLocationAtSplinePoint(PointIndex, ESplineCoordinateSpace::Local);
			const float InputKey = static_cast<float>(PointIndex);
			if (!FirstLocation.Equals(SecondLocation, 0.01) || !First->GetPointRotationAtSplinePoint(PointIndex).Equals(Second->GetPointRotationAtSplinePoint(PointIndex), 1.0e-4)
				|| !FMath::IsNearlyEqual(First->GetPositionAtInputKey(InputKey), Second->GetPositionAtInputKey(InputKey), 1.0e-3f))
			{
				return false;
			}
		}
		return FMath::IsNearlyEqual(First->GetSplineLength(), Second->GetSplineLength(), 0.01f);
	}
}

// 1. Add a character whose spline actor Sequencer spawns from a template of its own.
// 2. Set a waypoint path and expect it in the spawned spline and in the template. Undo and expect the template as before, then redo and expect the path again.
// 3. Generate a straight trajectory and expect it in the spawned spline and in the template.
// 4. Destroy the spawned spline actor, evaluate again, and expect the new actor to hold the path. The fixture closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingSectionPathTemplateTest, "Animation.AnimGenOffline.Core.Scripting.SectionPathTemplate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingSectionPathTemplateTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem || !GEditor)
	{
		return false;
	}
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	ULevelSequence* LevelSequence = State->Sequence.IsValid() ? State->Sequence->GetLevelSequence() : nullptr;
	const TSharedPtr<ISequencer> Sequencer = State->Sequence.IsValid() ? State->Sequence->GetSequencer() : nullptr;
	if (!TestNotNull(TEXT("The test level sequence exists"), LevelSequence) || !LevelSequence
		|| !TestTrue(TEXT("The test Sequencer exists"), Sequencer.IsValid()) || !Sequencer.IsValid())
	{
		return false;
	}

	// A character with a spline actor of its own, which Sequencer spawns from a template in the sequence.
	UAnimGenOfflineGeneratorSection* PathSection = Subsystem->AddCharacter(
		LevelSequence, nullptr, UAnimGenOfflineScriptingTestGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Enabled,
		EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr);
	if (!TestNotNull(TEXT("A character with a spline is added"), PathSection) || !PathSection)
	{
		return false;
	}
	FGuid SplineGuid;
	const TSharedPtr<FJsonObject> Character = ParseJson(Subsystem->DescribeCharacter(PathSection));
	if (!TestTrue(TEXT("The character has a spline binding"), Character.IsValid()
		&& FGuid::Parse(GetJsonString(Character, TEXT("spline_binding_guid")), SplineGuid)))
	{
		return false;
	}
	const auto FindSpawnedSpline = [&Sequencer, &SplineGuid]() -> UCineSplineComponent*
		{
			for (const TWeakObjectPtr<UObject>& WeakObject : Sequencer->FindBoundObjects(SplineGuid, Sequencer->GetFocusedTemplateID()))
			{
				if (ACineCameraRigRail* SpawnedRail = Cast<ACineCameraRigRail>(WeakObject.Get()))
				{
					return SpawnedRail->GetCineSplineComponent();
				}
			}
			return nullptr;
		};
	const auto FindTemplateSpline = [&Sequencer, LevelSequence, &SplineGuid]() -> UCineSplineComponent*
		{
			ACineCameraRigRail* TemplateRail = Cast<ACineCameraRigRail>(
				MovieSceneHelpers::GetObjectTemplate(LevelSequence, SplineGuid, Sequencer->GetSharedPlaybackState(), 0));
			return TemplateRail != nullptr ? TemplateRail->GetCineSplineComponent() : nullptr;
		};
	const UCineSplineComponent* TemplateSplineAtStart = FindTemplateSpline();
	if (!TestTrue(TEXT("The spline actor is spawned from a template of its own"), FindSpawnedSpline() != nullptr && TemplateSplineAtStart != nullptr
		&& FindSpawnedSpline() != TemplateSplineAtStart) || TemplateSplineAtStart == nullptr)
	{
		return false;
	}
	const int32 NumPointsAtStart = TemplateSplineAtStart->GetNumberOfSplinePoints();
	const float LengthAtStart = TemplateSplineAtStart->GetSplineLength();

	// A waypoint path of five meters reaches the template, so the path is still there when the sequence is opened the next time.
	const TSharedPtr<FJsonObject> WaypointPath = ParseJson(Subsystem->SetCharacterPath(PathSection, {FVector(0.0, 0.0, 0.0), FVector(0.0, 500.0, 0.0)}, 100.0f));
	const UCineSplineComponent* SpawnedSpline = FindSpawnedSpline();
	const UCineSplineComponent* TemplateSpline = FindTemplateSpline();
	TestTrue(TEXT("SetCharacterPath returns the path"), WaypointPath.IsValid());
	TestTrue(TEXT("The spawned spline holds the path"), SpawnedSpline != nullptr && FMath::IsNearlyEqual(SpawnedSpline->GetSplineLength(), 500.0f, 1.0f));
	TestTrue(TEXT("The template of the spline actor holds the path of SetCharacterPath"), HasSameSplinePoints(SpawnedSpline, TemplateSpline));
	TestTrue(TEXT("The template spline is five meters long"), TemplateSpline != nullptr && FMath::IsNearlyEqual(TemplateSpline->GetSplineLength(), 500.0f, 1.0f));

	// The undo of the path restores the spline of before in the spawned actor and in the template.
	TestTrue(TEXT("The path can be undone"), GEditor->UndoTransaction());
	const UCineSplineComponent* UndoneTemplateSpline = FindTemplateSpline();
	TestTrue(TEXT("Undo takes the path out of the template again"), UndoneTemplateSpline != nullptr
		&& UndoneTemplateSpline->GetNumberOfSplinePoints() == NumPointsAtStart && FMath::IsNearlyEqual(UndoneTemplateSpline->GetSplineLength(), LengthAtStart, 0.01f));
	TestTrue(TEXT("Redo writes the path to the template again"), GEditor->RedoTransaction() && HasSameSplinePoints(FindSpawnedSpline(), FindTemplateSpline()));

	// A trajectory generator writes its path to the template in the same way.
	const TSharedPtr<FJsonObject> StraightPath = ParseJson(Subsystem->GenerateTrajectory(PathSection, UAnimGenOfflineStraightTrajectoryGenerator::StaticClass(),
		TEXT("{\"Mode\": \"Distance\", \"Distance\": 400, \"SpeedProfile\": {\"Speed\": 100}}")));
	const UCineSplineComponent* StraightTemplateSpline = FindTemplateSpline();
	TestTrue(TEXT("GenerateTrajectory returns the path"), StraightPath.IsValid());
	TestTrue(TEXT("The template of the spline actor holds the path of GenerateTrajectory"), HasSameSplinePoints(FindSpawnedSpline(), StraightTemplateSpline)
		&& StraightTemplateSpline != nullptr && FMath::IsNearlyEqual(StraightTemplateSpline->GetSplineLength(), 400.0f, 1.0f));

	// A sequence that is closed and opened destroys the spline actor and spawns it again from the template. The new actor has the path.
	const TWeakObjectPtr<const UCineSplineComponent> SplineBeforeRespawn = FindSpawnedSpline();
	Sequencer->GetSpawnRegister().DestroySpawnedObject(SplineGuid, Sequencer->GetFocusedTemplateID(), Sequencer->GetSharedPlaybackState(), 0);
	Sequencer->ForceEvaluate();
	const UCineSplineComponent* RespawnedSpline = FindSpawnedSpline();
	TestTrue(TEXT("The spline actor is spawned again"), RespawnedSpline != nullptr && RespawnedSpline != SplineBeforeRespawn.Get());
	TestTrue(TEXT("The spline actor that is spawned again has the path"), RespawnedSpline != nullptr
		&& FMath::IsNearlyEqual(RespawnedSpline->GetSplineLength(), 400.0f, 1.0f) && HasSameSplinePoints(RespawnedSpline, FindTemplateSpline()));
	return true;
}

// 1. Register the description fixture generators, and give a character the keyed generator with description keys, generated movement, a stored pose and a stored transform.
// 2. Pick the same class through the Pose Generator row of a property row generator. Expect all inputs carried, one log line, one undo step and the new keys channel in the proxy. Undo and redo.
// 3. Pick the text only class. Expect the first key adopted as text and the rest dropped with a log line, then undo.
// 4. Paste another generator onto the row and expect a copy in the section with the replaced inputs, then undo. Reset the row to default and expect every input dropped, then undo.
// 5. Remove the log capture. The fixture closes the sequence, clears the undo history and unregisters the fixture generators.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingGeneratorSwitchDetailsPanelTest, "Animation.AnimGenOffline.Core.Scripting.GeneratorSwitchDetailsPanel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingGeneratorSwitchDetailsPanelTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem || !GEditor)
	{
		return false;
	}
	const TSharedRef<FDescriptionFixtureClasses> FixtureClasses = MakeShared<FDescriptionFixtureClasses>();
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	const UTransactor* Transactor = GEditor->Trans;
	if (!TestNotNull(TEXT("The test section exists"), Section) || !Section || !TestNotNull(TEXT("The editor has an undo buffer"), Transactor) || !Transactor)
	{
		return false;
	}
	UClass* KeyedClass = UAnimGenOfflineKeyedDescriptionTestGenerator::StaticClass();
	UClass* TextClass = UAnimGenOfflineTextDescriptionTestGenerator::StaticClass();

	// A keyed generator with description keys, a stored target pose and a stored target transform.
	const int32 StartFrame = static_cast<int32>(GetJsonNumber(ParseJson(Subsystem->DescribeSection(Section)), TEXT("start_frame")));
	TestFalse(TEXT("The section takes the keyed generator"), Subsystem->SetPoseGenerator(Section, KeyedClass).IsEmpty());
	Subsystem->SetMovementSource(Section, EAnimGenOfflineMovementSource::GeneratedAnimation);
	TestFalse(TEXT("Two description keys are set"), Subsystem->SetAnimDescriptionKeys(Section, {StartFrame, StartFrame + 30}, {TEXT("Walk"), TEXT("Run")}).IsEmpty());
	Subsystem->AddTargetPoseKeys(Section, {StartFrame + 30});
	Subsystem->AddTargetLocationKeys(Section, {StartFrame + 45}, {FVector(100.0, 0.0, 0.0)}, {0.0f});
	const FAnimGenOfflineTargetPoseData TargetsBefore = Section->GetTargetPoseData();
	if (!TestTrue(TEXT("The section has a stored target pose and a stored target transform"),
		TargetsBefore.PoseKeyframes.Num() == 1 && TargetsBefore.TransformKeyframes.Num() == 1))
	{
		return false;
	}

	// The rows of the details panel of the section, and the handle of the Pose Generator row.
	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	const TSharedRef<IPropertyRowGenerator> RowGenerator = PropertyEditorModule.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	RowGenerator->SetObjects({Section});
	const FName GeneratorPropertyName = UAnimGenOfflineGeneratorSection::GetPoseGeneratorPropertyName();
	if (!TestTrue(TEXT("The details panel has a Pose Generator row"), FindDetailsPropertyHandle(RowGenerator->GetRootTreeNodes(), GeneratorPropertyName).IsValid()))
	{
		return false;
	}

	FGeneratorSwitchLogCapture LogCapture;
	GLog->AddOutputDevice(&LogCapture);
	ON_SCOPE_EXIT
	{
		GLog->RemoveOutputDevice(&LogCapture);
	};

	// What the class picker of the row does when a class is picked.
	const auto PickClass = [Section, &RowGenerator, GeneratorPropertyName](UClass* NewClass) -> UAnimGenOfflinePoseGenerator*
		{
			const TSharedPtr<IPropertyHandle> Handle = FindDetailsPropertyHandle(RowGenerator->GetRootTreeNodes(), GeneratorPropertyName);
			if (!Handle.IsValid() || NewClass == nullptr)
			{
				return nullptr;
			}
			UAnimGenOfflinePoseGenerator* ReplacedGenerator = Section->GetPoseGenerator();
			GEditor->BeginTransaction(TEXT("PropertyEditor"), FText::FromString(TEXT("Set Class")), nullptr);
			const EObjectFlags NewObjectFlags = Section->GetMaskedFlags(RF_PropagateToSubObjects) | RF_Transactional;
			UAnimGenOfflinePoseGenerator* NewGenerator = NewObject<UAnimGenOfflinePoseGenerator>(Section, NewClass, NAME_None, NewObjectFlags);
			if (NewGenerator != nullptr)
			{
				const TArray<FString> NewValues = {NewGenerator->GetPathName()};
				Handle->SetPerObjectValues(NewValues);
				if (ReplacedGenerator != nullptr)
				{
					ReplacedGenerator->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
				}
			}
			GEditor->EndTransaction();
			return NewGenerator;
		};
	const auto HasKeysChannelInProxy = [Section](UAnimGenOfflinePoseGenerator* Generator) -> bool
		{
			const FMovieSceneStringChannel* Keys = Generator != nullptr ? Generator->GetAnimDescriptionKeys() : nullptr;
			return Keys != nullptr && Section->GetChannelProxy().GetChannels<FMovieSceneStringChannel>().Contains(Keys);
		};

	// Picking the same class makes a new generator that gets every input of the one it replaces.
	UAnimGenOfflinePoseGenerator* ReplacedGenerator = Section->GetPoseGenerator();
	const int32 NumTransactionsBefore = Transactor->GetQueueLength();
	UAnimGenOfflinePoseGenerator* PickedGenerator = PickClass(KeyedClass);
	const FMovieSceneStringChannel* PickedKeys = PickedGenerator != nullptr ? PickedGenerator->GetAnimDescriptionKeys() : nullptr;
	const FAnimGenOfflineGeneratorChangeReport& PickReport = Section->GetLastGeneratorChangeReport();
	TestTrue(TEXT("The section has the generator that was picked"), PickedGenerator != nullptr && PickedGenerator != ReplacedGenerator
		&& Section->GetPoseGenerator() == PickedGenerator);
	TestTrue(TEXT("The description keys arrive on the picked generator"), PickedKeys != nullptr && PickedKeys->GetNumKeys() == 2);
	TestTrue(TEXT("The movement source arrives on the picked generator"), PickedGenerator != nullptr
		&& PickedGenerator->GetMovementSource() == EAnimGenOfflineMovementSource::GeneratedAnimation);
	TestTrue(TEXT("The stored targets stay as they were captured"), HasSameStoredTargets(TargetsBefore, Section->GetTargetPoseData()));
	TestTrue(TEXT("The switch is reported with nothing dropped"), !PickReport.Entries.IsEmpty() && PickReport.GetNumDropped() == 0
		&& PickReport.PreviousClass.Get() == KeyedClass && PickReport.NewClass.Get() == KeyedClass);
	TestEqual(TEXT("The track editor writes one log line for the switch"), LogCapture.Lines.Num(), 1);
	TestEqual(TEXT("The switch in the details panel is one undo step"), Transactor->GetQueueLength(), NumTransactionsBefore + 1);
	TestTrue(TEXT("The channel rows show the keys of the picked generator"), HasKeysChannelInProxy(PickedGenerator));
	TestTrue(TEXT("The section is outdated after the switch"), Section->GetNeedsRegenerate());

	// Undo brings the replaced generator back with its keys and its channel rows, redo the picked one.
	TestTrue(TEXT("The switch in the details panel can be undone"), GEditor->UndoTransaction());
	const FMovieSceneStringChannel* RestoredKeys = ReplacedGenerator != nullptr ? ReplacedGenerator->GetAnimDescriptionKeys() : nullptr;
	TestTrue(TEXT("Undo restores the replaced generator inside the section"), Section->GetPoseGenerator() == ReplacedGenerator
		&& ReplacedGenerator != nullptr && ReplacedGenerator->GetOuter() == Section);
	TestTrue(TEXT("The replaced generator still has its keys and its movement source"), RestoredKeys != nullptr && RestoredKeys->GetNumKeys() == 2
		&& ReplacedGenerator != nullptr && ReplacedGenerator->GetMovementSource() == EAnimGenOfflineMovementSource::GeneratedAnimation);
	TestTrue(TEXT("Undo restores the stored targets"), HasSameStoredTargets(TargetsBefore, Section->GetTargetPoseData()));
	TestTrue(TEXT("The channel rows show the keys of the replaced generator after undo"), HasKeysChannelInProxy(ReplacedGenerator));
	TestTrue(TEXT("The undone switch can be redone"), GEditor->RedoTransaction());
	TestTrue(TEXT("Redo restores the picked generator with what it carried"), Section->GetPoseGenerator() == PickedGenerator && PickedKeys != nullptr
		&& PickedKeys->GetNumKeys() == 2 && HasSameStoredTargets(TargetsBefore, Section->GetTargetPoseData()) && HasKeysChannelInProxy(PickedGenerator));

	// Picking a generator that takes one text and only full body targets drops the rest, reports it and takes the first key as its text.
	LogCapture.Lines.Reset();
	UAnimGenOfflineTextDescriptionTestGenerator* TextGenerator = Cast<UAnimGenOfflineTextDescriptionTestGenerator>(PickClass(TextClass));
	const FAnimGenOfflineGeneratorChangeReport& DropReport = Section->GetLastGeneratorChangeReport();
	TestTrue(TEXT("The text generator takes the text of the key at the section start"), TextGenerator != nullptr
		&& Section->GetPoseGenerator() == TextGenerator && TextGenerator->TestDescription == TEXT("Walk"));
	TestTrue(TEXT("The dropped inputs are reported and the full body pose stays"), DropReport.GetNumDropped() > 0
		&& Section->GetTargetPoseData().PoseKeyframes.Num() == 1 && Section->GetTargetPoseData().TransformKeyframes.IsEmpty());
	TestEqual(TEXT("The track editor writes one log line for the switch that drops"), LogCapture.Lines.Num(), 1);
	TestTrue(TEXT("The log line names what was dropped"), !LogCapture.Lines.IsEmpty() && LogCapture.Lines[0].Contains(TEXT("adopted_as_text")));
	TestTrue(TEXT("The switch that drops can be undone"), GEditor->UndoTransaction() && Section->GetPoseGenerator() == PickedGenerator
		&& HasSameStoredTargets(TargetsBefore, Section->GetTargetPoseData()) && HasKeysChannelInProxy(PickedGenerator));

	// A paste on the row replaces the generator by a copy of the pasted one, which then gets the inputs of the one it replaces.
	const TStrongObjectPtr<UAnimGenOfflineKeyedDescriptionTestGenerator> PastedSource(
		NewObject<UAnimGenOfflineKeyedDescriptionTestGenerator>(GetTransientPackage(), NAME_None, RF_Transactional));
	UAnimGenOfflineKeyedDescriptionTestGenerator* PastedSourcePtr = PastedSource.Get();
	const TSharedPtr<IPropertyHandle> PasteHandle = FindDetailsPropertyHandle(RowGenerator->GetRootTreeNodes(), GeneratorPropertyName);
	if (TestTrue(TEXT("The pasted generator and the row exist"), PastedSourcePtr != nullptr && PasteHandle.IsValid()) && PastedSourcePtr != nullptr)
	{
		PastedSourcePtr->SetAnimDescription(TEXT("Pasted text"));
		PastedSourcePtr->TestValue = 77;
		LogCapture.Lines.Reset();
		{
			const FScopedTransaction PasteTransaction(FText::FromString(TEXT("Paste Property")));
			PasteHandle->SetValueFromFormattedString(PastedSourcePtr->GetPathName(), EPropertyValueSetFlags::InstanceObjects);
		}
		UAnimGenOfflineKeyedDescriptionTestGenerator* PastedGenerator = Cast<UAnimGenOfflineKeyedDescriptionTestGenerator>(Section->GetPoseGenerator());
		const FMovieSceneStringChannel* PastedKeys = PastedGenerator != nullptr ? PastedGenerator->GetAnimDescriptionKeys() : nullptr;
		TestTrue(TEXT("The paste puts a copy of the pasted generator into the section"), PastedGenerator != nullptr && PastedGenerator != PastedSourcePtr
			&& PastedGenerator != PickedGenerator && PastedGenerator->GetOuter() == Section && PastedGenerator->TestValue == 77);
		TestTrue(TEXT("The pasted generator gets the description of the generator it replaces"), PastedGenerator != nullptr
			&& PastedGenerator->GetAnimDescription().IsEmpty() && PastedKeys != nullptr && PastedKeys->GetNumKeys() == 2);
		TestTrue(TEXT("The stored targets stay across the paste"), HasSameStoredTargets(TargetsBefore, Section->GetTargetPoseData()));
		const TSharedPtr<FJsonObject> PastedTargets = ParseJson(Subsystem->GetTargets(Section, false));
		TestTrue(TEXT("The targets are current after the paste"), PastedTargets.IsValid() && !GetJsonBool(PastedTargets, TEXT("is_stale"), true));
		TestEqual(TEXT("The paste is reported with one log line"), LogCapture.Lines.Num(), 1);
		TestTrue(TEXT("The paste can be undone"), GEditor->UndoTransaction() && Section->GetPoseGenerator() == PickedGenerator
			&& HasSameStoredTargets(TargetsBefore, Section->GetTargetPoseData()));
	}

	// A reset to default on the row leaves the section without a generator, which drops every input with a report, as a switch to none does.
	const TSharedPtr<IPropertyHandle> ResetHandle = FindDetailsPropertyHandle(RowGenerator->GetRootTreeNodes(), GeneratorPropertyName);
	if (TestTrue(TEXT("The Pose Generator row offers a reset to default"), ResetHandle.IsValid() && ResetHandle->CanResetToDefault()))
	{
		ResetHandle->ResetToDefault();
		const FAnimGenOfflineTargetPoseData& ResetTargets = Section->GetTargetPoseData();
		const FAnimGenOfflineGeneratorChangeReport& ResetReport = Section->GetLastGeneratorChangeReport();
		TestNull(TEXT("A reset to default leaves the section without a pose generator"), Section->GetPoseGenerator());
		TestTrue(TEXT("The stored targets are dropped with a report"), ResetTargets.PoseKeyframes.IsEmpty() && ResetTargets.TransformKeyframes.IsEmpty()
			&& ResetReport.GetNumDropped() > 0 && ResetReport.PreviousClass.Get() == KeyedClass && ResetReport.NewClass.Get() == nullptr);
		TestTrue(TEXT("The reset to default can be undone"), GEditor->UndoTransaction() && Section->GetPoseGenerator() == PickedGenerator
			&& HasSameStoredTargets(TargetsBefore, Section->GetTargetPoseData()) && HasKeysChannelInProxy(PickedGenerator));
	}
	return true;
}

namespace UE::AnimGenOffline::Tests::Scripting
{
	// The codes of the warnings a result lists in a field, in their order.
	TArray<FString> GetWarningCodes(const TSharedPtr<FJsonObject>& Json, const TCHAR* FieldName = TEXT("warnings"))
	{
		TArray<FString> Codes;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Json.IsValid() || !Json->TryGetArrayField(FieldName, Values) || !Values)
		{
			return Codes;
		}
		Codes.Reserve(Values->Num());
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			if (Value.IsValid() && Value->TryGetObject(Entry) && Entry && Entry->IsValid())
			{
				Codes.Add((*Entry)->GetStringField(TEXT("code")));
			}
		}
		return Codes;
	}

	// Whether an edit result lists the warnings GetGenerationStatus gives for the section right after it.
	bool HasStatusWarnings(UAnimGenOfflineScriptingSubsystem& Subsystem, UAnimGenOfflineGeneratorSection* Section, const TSharedPtr<FJsonObject>& Result)
	{
		return Result.IsValid() && Result->HasTypedField<EJson::Array>(TEXT("warnings"))
			&& GetWarningCodes(Result) == GetWarningCodes(ParseJson(Subsystem.GetGenerationStatus(Section)));
	}
}

// 1. Create a character with the scripting test generator.
// 2. Set generator properties. Expect clamped values with both numbers, applied and changed names with previous values, and the section warnings, also from the target key and range functions.
// 3. Expect a gated value to be refused with the setting it needs, and a refused call to be undone as a whole.
// 4. Add a character with a spline and generate paths. Expect clamped trajectory values, path length, travel time and peak speed, Mode hints on refusal, and turn and curve quality warnings.
// 5. Add a character that faces Y. Expect a straight path to face its travel, and a strafe and a backward path to warn with their side. The fixture closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingEditResultsTest, "Animation.AnimGenOffline.Core.Scripting.EditResults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingEditResultsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
	{
		return false;
	}
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	ULevelSequence* LevelSequence = State->Sequence.IsValid() ? State->Sequence->GetLevelSequence() : nullptr;
	const UAnimGenOfflineScriptingTestGenerator* Generator = Section ? Cast<UAnimGenOfflineScriptingTestGenerator>(Section->GetPoseGenerator()) : nullptr;
	if (!TestNotNull(TEXT("The section exists"), Section) || !Section || !TestNotNull(TEXT("The sequence exists"), LevelSequence) || !LevelSequence
		|| !TestNotNull(TEXT("The section has the scripting test generator"), Generator) || !Generator)
	{
		return false;
	}
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);

	// A number beyond its range is clamped as the details panel does, and the result names it with the asked and the applied value.
	const TSharedPtr<FJsonObject> Changed = ParseJson(Subsystem->SetPoseGeneratorProperties(Section, TEXT("{\"TestStruct\": {\"Weight\": 5}, \"TestValue\": 7}")));
	const TSharedRef<FJsonObject> ClampedWeight = GetJsonArrayObject(Changed, TEXT("clamped"), 0);
	TestTrue(TEXT("SetPoseGeneratorProperties lists the clamped struct member with both values"), GetNumJsonEntries(Changed, TEXT("clamped")) == 1
		&& GetJsonString(ClampedWeight, TEXT("property")) == TEXT("TestStruct.Weight") && GetJsonNumber(ClampedWeight, TEXT("requested")) == 5.0
		&& GetJsonNumber(ClampedWeight, TEXT("applied")) == 1.0 && Generator->TestStruct.Weight == 1.0f && Generator->TestValue == 7);
	TestTrue(TEXT("SetPoseGeneratorProperties lists the warnings of the section"), HasStatusWarnings(*Subsystem, Section, Changed)
		&& !GetWarningCodes(Changed).IsEmpty());
	TestEqual(TEXT("A number inside its range is not listed as clamped"),
		GetNumJsonEntries(ParseJson(Subsystem->SetPoseGeneratorProperties(Section, TEXT("{\"TestStruct\": {\"Weight\": 0.5}}"))), TEXT("clamped")), 0);

	// Every named property is listed as applied under its declared name with the value it had before, also one that already held the value.
	const int32 SeedBefore = Generator->TestSeed;
	const TSharedPtr<FJsonObject> Applied = ParseJson(Subsystem->SetPoseGeneratorProperties(Section,
		FString::Printf(TEXT("{\"TestValue\": 7, \"testseed\": %d}"), SeedBefore + 1)));
	TArray<FString> AppliedNames;
	TArray<FString> ChangedNames;
	if (Applied.IsValid())
	{
		Applied->TryGetStringArrayField(TEXT("applied"), AppliedNames);
		Applied->TryGetStringArrayField(TEXT("changed"), ChangedNames);
	}
	const TSharedRef<FJsonObject> PreviousValues = GetJsonObject(Applied, TEXT("previous"));
	TestTrue(TEXT("SetPoseGeneratorProperties lists every named property as applied and only the new value as changed"),
		AppliedNames.Num() == 2 && AppliedNames.Contains(TEXT("TestValue")) && AppliedNames.Contains(TEXT("TestSeed"))
		&& ChangedNames.Num() == 1 && ChangedNames.Contains(TEXT("TestSeed")) && Generator->TestSeed == SeedBefore + 1);
	TestTrue(TEXT("SetPoseGeneratorProperties reports the value each named property had before the call"),
		PreviousValues->Values.Num() == 2 && GetJsonNumber(PreviousValues, TEXT("TestValue")) == 7.0
		&& GetJsonNumber(PreviousValues, TEXT("TestSeed")) == static_cast<double>(SeedBefore)
		&& GetJsonNumber(GetJsonObject(Applied, TEXT("properties")), TEXT("TestSeed")) == static_cast<double>(SeedBefore + 1));

	// The target key functions and the section range functions return the same warnings.
	TestTrue(TEXT("AddTargetPoseKeys lists the warnings of the section"), HasStatusWarnings(*Subsystem, Section, ParseJson(Subsystem->AddTargetPoseKeys(Section, {0, 30}))));
	TestTrue(TEXT("MoveTargetKeys lists the warnings of the section"), HasStatusWarnings(*Subsystem, Section, ParseJson(Subsystem->MoveTargetKeys(Section, {30}, {45}))));
	TestTrue(TEXT("RemoveTargetKeys lists the warnings of the section"), HasStatusWarnings(*Subsystem, Section, ParseJson(Subsystem->RemoveTargetKeys(Section, {45}))));
	TestTrue(TEXT("SetSectionDuration lists the warnings of the section"), HasStatusWarnings(*Subsystem, Section, ParseJson(Subsystem->SetSectionDuration(Section, 2.0f))));

	// A value whose edit condition fails names the value of the setting the condition needs.
	AddExpectedMessagePlain(TEXT("TestGatedValue needs bTestGate to be true, and bTestGate is false once the values of this call are applied. Send \"bTestGate\": true in the same call"),
		ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
	TestTrue(TEXT("A gated value without its gate is refused"), Subsystem->SetPoseGeneratorProperties(Section, TEXT("{\"TestGatedValue\": 3}")).IsEmpty());

	// A refused call is undone as a whole, also the values the generator changed itself when a value of the call was applied first.
	const int32 ValueBeforeRefusal = Generator->TestValue;
	const int32 ModeBeforeRefusal = Generator->TestMode;
	TestTrue(TEXT("A gated value is refused after the mode of the same call applied"), Subsystem->SetPoseGeneratorProperties(Section,
		FString::Printf(TEXT("{\"TestMode\": %d, \"TestGatedValue\": 3}"), ModeBeforeRefusal + 1)).IsEmpty());
	TestTrue(TEXT("The refused call keeps the value a new mode resets"), ValueBeforeRefusal != 0 && Generator->TestValue == ValueBeforeRefusal
		&& Generator->TestMode == ModeBeforeRefusal);

	UAnimGenOfflineGeneratorSection* PathSection = Subsystem->AddCharacter(LevelSequence, nullptr, UAnimGenOfflineScriptingTestGenerator::StaticClass(),
		EAnimGenOfflineCharacterFeature::Enabled, EAnimGenOfflineCharacterFeature::Enabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr);
	if (!TestNotNull(TEXT("A character with a spline is added"), PathSection) || !PathSection)
	{
		return false;
	}

	// The trajectory property JSON reports a clamped turn angle and a clamped struct member, and a full turn on the spot is warned about.
	const TSharedPtr<FJsonObject> ClampedPath = ParseJson(Subsystem->GenerateTrajectory(PathSection, UAnimGenOfflineStraightTrajectoryGenerator::StaticClass(),
		TEXT("{\"Mode\": \"Distance\", \"Distance\": 400, \"TurnAngleAtStart\": 3000, \"TurnDurationAtStart\": 10, \"SpeedProfile\": {\"Speed\": 100, \"AccelerationDuration\": -2}}")));
	const TSharedPtr<FJsonObject> ClampedTurn = FindJsonEntry(ClampedPath, TEXT("clamped"), TEXT("property"), TEXT("TurnAngleAtStart"));
	const TSharedPtr<FJsonObject> ClampedRamp = FindJsonEntry(ClampedPath, TEXT("clamped"), TEXT("property"), TEXT("SpeedProfile.AccelerationDuration"));
	TestTrue(TEXT("GenerateTrajectory reports the turn angle it clamped to a full turn"), ClampedTurn.IsValid()
		&& GetJsonNumber(ClampedTurn, TEXT("requested")) == 3000.0 && GetJsonNumber(ClampedTurn, TEXT("applied")) == 360.0);
	TestTrue(TEXT("GenerateTrajectory reports a clamped member of a struct by its path"), ClampedRamp.IsValid()
		&& GetJsonNumber(ClampedRamp, TEXT("requested")) == -2.0 && GetJsonNumber(ClampedRamp, TEXT("applied")) == 0.0);
	const TSharedPtr<FJsonObject> FullTurnWarning = FindJsonEntry(ClampedPath, TEXT("path_warnings"), TEXT("code"), TEXT("AnimGenOffline.PathTurnOnSpotQuality"));
	TestTrue(TEXT("A full turn on the spot gets a quality warning that does not block"), FullTurnWarning.IsValid()
		&& FMath::IsNearlyEqual(FMath::Abs(GetJsonNumber(FullTurnWarning, TEXT("degrees"))), 360.0, 2.0) && !GetJsonBool(FullTurnWarning, TEXT("blocks_generation"), true)
		&& GetJsonString(FullTurnWarning, TEXT("message")).Contains(TEXT("GetPathErrors")));
	const TSharedPtr<FJsonObject> TurnProperties = ParseJson(Subsystem->SetTrajectoryGeneratorProperties(PathSection, TEXT("{\"TurnAngleAtStart\": -720}")));
	const TSharedRef<FJsonObject> ClampedLeftTurn = GetJsonArrayObject(TurnProperties, TEXT("clamped"), 0);
	TestTrue(TEXT("SetTrajectoryGeneratorProperties reports a clamped turn angle"), GetJsonString(ClampedLeftTurn, TEXT("property")) == TEXT("TurnAngleAtStart")
		&& GetJsonNumber(ClampedLeftTurn, TEXT("requested")) == -720.0 && GetJsonNumber(ClampedLeftTurn, TEXT("applied")) == -360.0);

	// A path without a turn: its length and end cover the whole section, and its peak is the fastest frame.
	const TSharedPtr<FJsonObject> PlainPath = ParseJson(Subsystem->GenerateTrajectory(PathSection, nullptr, TEXT("{\"TurnAngleAtStart\": 0}")));
	TestTrue(TEXT("The path length runs to the end of the section"), FMath::IsNearlyEqual(GetJsonNumber(PlainPath, TEXT("path_length")), 400.0, 0.05)
		&& FMath::IsNearlyEqual(GetJsonNumber(PlainPath, TEXT("net_distance")), 400.0, 0.05));
	TestTrue(TEXT("The travel time is the section duration"), FMath::IsNearlyEqual(GetJsonNumber(PlainPath, TEXT("travel_seconds")), 4.0, 0.001)
		&& FMath::IsNearlyEqual(GetJsonNumber(PlainPath, TEXT("duration_seconds")), 4.0, 0.001)
		&& FMath::IsNearlyEqual(GetJsonNumber(PlainPath, TEXT("average_speed")), 100.0, 0.05));
	TestTrue(TEXT("The peak speed is the speed of the fastest frame"), FMath::IsNearlyEqual(GetJsonNumber(PlainPath, TEXT("peak_speed")), 100.0, 0.2)
		&& GetJsonString(PlainPath, TEXT("peak_speed_is")) == TEXT("per_frame"));
	TestEqual(TEXT("A straight walk gets no quality warning"), GetNumJsonEntries(PlainPath, TEXT("path_warnings")), 0);
	TestEqual(TEXT("Property JSON without a clamped number lists none"), GetNumJsonEntries(PlainPath, TEXT("clamped")), 0);

	// A value that needs another Mode names the Mode to send, and is taken when the call sends it.
	AddExpectedMessagePlain(TEXT("Duration needs Mode to be Duration or DistanceAndDuration, and Mode is Distance once the values of this call are applied. Send \"Mode\": \"Duration\" in the same call"),
		ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A duration without its Mode is refused"), Subsystem->SetTrajectoryGeneratorProperties(PathSection, TEXT("{\"Duration\": 4}")).IsEmpty());
	TestFalse(TEXT("The same duration with the Mode the refusal named is taken"),
		Subsystem->SetTrajectoryGeneratorProperties(PathSection, TEXT("{\"Duration\": 4, \"Mode\": \"Duration\"}")).IsEmpty());

	// One lap of the default circle turns the facing by a full turn while the character walks, which is warned about with its radius.
	const TSharedPtr<FJsonObject> CirclePath = ParseJson(Subsystem->GenerateTrajectory(PathSection, UAnimGenOfflineCircularTrajectoryGenerator::StaticClass(), FString()));
	const TSharedPtr<FJsonObject> CurveWarning = FindJsonEntry(CirclePath, TEXT("path_warnings"), TEXT("code"), TEXT("AnimGenOffline.PathCurveQuality"));
	TestTrue(TEXT("A lap of a tight circle gets a curve quality warning with its radius"), CurveWarning.IsValid()
		&& FMath::IsNearlyEqual(GetJsonNumber(CurveWarning, TEXT("radius")), 200.0, 10.0) && FMath::Abs(GetJsonNumber(CurveWarning, TEXT("degrees"))) > 300.0);
	TestTrue(TEXT("GetCharacterPath gives the same quality warnings"),
		GetWarningCodes(ParseJson(Subsystem->GetCharacterPath(PathSection)), TEXT("path_warnings")) == GetWarningCodes(CirclePath, TEXT("path_warnings")));

	// Half a turn on the spot stays below the warning, a full turn does not.
	const TSharedPtr<FJsonObject> HalfTurn = ParseJson(Subsystem->GenerateTrajectory(PathSection, UAnimGenOfflineTurnTrajectoryGenerator::StaticClass(),
		TEXT("{\"TurnAngle\": 180, \"Mode\": \"Duration\", \"Duration\": 3}")));
	TestTrue(TEXT("Half a turn on the spot gets no quality warning"), HalfTurn.IsValid() && GetNumJsonEntries(HalfTurn, TEXT("path_warnings")) == 0);
	const TSharedPtr<FJsonObject> WholeTurn = ParseJson(Subsystem->GenerateTrajectory(PathSection, nullptr, TEXT("{\"TurnAngle\": 360}")));
	TestTrue(TEXT("A full turn in place gets the turn quality warning"),
		FindJsonEntry(WholeTurn, TEXT("path_warnings"), TEXT("code"), TEXT("AnimGenOffline.PathTurnOnSpotQuality")).IsValid());

	// A new character follows the tangent of its spline, turned against it. A straight path of a model that faces Y still faces along its travel.
	UAnimGenOfflineGeneratorSection* FacingSection = Subsystem->AddCharacter(LevelSequence, nullptr, UAnimGenOfflineScriptingTestGenerator::StaticClass(),
		EAnimGenOfflineCharacterFeature::Enabled, EAnimGenOfflineCharacterFeature::Enabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr);
	UAnimGenOfflineScriptingTestGenerator* FacingGenerator = FacingSection ? Cast<UAnimGenOfflineScriptingTestGenerator>(FacingSection->GetPoseGenerator()) : nullptr;
	if (!TestNotNull(TEXT("A character that faces Y is added"), FacingGenerator) || !FacingGenerator)
	{
		return false;
	}
	FacingGenerator->TestFacingAxis = FVector::YAxisVector;
	const TSharedPtr<FJsonObject> FacingPath = ParseJson(Subsystem->GenerateTrajectory(FacingSection, UAnimGenOfflineStraightTrajectoryGenerator::StaticClass(),
		TEXT("{\"Mode\": \"Duration\", \"Duration\": 4, \"SpeedProfile\": {\"Speed\": 100}}")));
	const TSharedRef<FJsonObject> FacingStart = GetJsonObject(FacingPath, TEXT("start"));
	const FVector FacingTravel = GetJsonVector(GetJsonObject(FacingPath, TEXT("end")), TEXT("location")) - GetJsonVector(FacingStart, TEXT("location"));
	const double TravelYaw = FMath::RadiansToDegrees(FMath::Atan2(FacingTravel.Y, FacingTravel.X));
	TestTrue(TEXT("The straight path travels and faces along the facing axis of the model"), FacingTravel.Size2D() > 300.0
		&& FMath::Abs(FMath::FindDeltaAngleDegrees(TravelYaw, GetJsonNumber(FacingStart, TEXT("facing_yaw")))) < 1.0
		&& FMath::Abs(FMath::FindDeltaAngleDegrees(TravelYaw, 90.0)) < 1.0);
	TestFalse(TEXT("A path that faces along its travel gets no facing warning"),
		FindJsonEntry(FacingPath, TEXT("path_warnings"), TEXT("code"), TEXT("AnimGenOffline.PathFacingOffTravel")).IsValid());

	// A strafe faces away from its travel, which the path warns about with the angle.
	const TSharedPtr<FJsonObject> StrafePath = ParseJson(Subsystem->SetCharacterPath(FacingSection, {FVector(0.0, 0.0, 0.0), FVector(400.0, 0.0, 0.0)},
		100.0f, true, -90.0f));
	const TSharedPtr<FJsonObject> StrafeWarning = FindJsonEntry(StrafePath, TEXT("path_warnings"), TEXT("code"), TEXT("AnimGenOffline.PathFacingOffTravel"));
	TestTrue(TEXT("A strafe gets the facing warning with the angle between facing and travel"), StrafeWarning.IsValid()
		&& FMath::IsNearlyEqual(FMath::Abs(GetJsonNumber(StrafeWarning, TEXT("degrees"))), 90.0, 2.0) && !GetJsonBool(StrafeWarning, TEXT("blocks_generation"), true));

	// A facing offset of minus 90 turns the character to the left of its travel, so it moves to its right, which the warning spells out.
	TestTrue(TEXT("The strafe warning names the side the character moves to"), GetJsonString(StrafeWarning, TEXT("travel_direction")) == TEXT("right")
		&& GetJsonNumber(StrafeWarning, TEXT("degrees")) < 0.0 && GetJsonString(StrafeWarning, TEXT("message")).Contains(TEXT("to the left of the direction it travels")));
	const TSharedPtr<FJsonObject> BackwardPath = ParseJson(Subsystem->SetCharacterPath(FacingSection, {FVector(0.0, 0.0, 0.0), FVector(400.0, 0.0, 0.0)},
		100.0f, true, 180.0f));
	TestEqual(TEXT("A path that faces against its travel warns about a backward walk"), GetJsonString(FindJsonEntry(BackwardPath, TEXT("path_warnings"), TEXT("code"),
		TEXT("AnimGenOffline.PathFacingOffTravel")), TEXT("travel_direction")), FString(TEXT("backward")));
	return true;
}

// 1. Create a character with the regression generator.
// 2. Add a section after it with AddSection. Expect the requested range on the same track, binding and row, with a new generator of the same class.
// 3. Expect overlapping and empty ranges to be refused, a section right after the last with a given class to be added, and one undo to remove it.
// 4. Give the new section a path of its own, then open its end and expect continuation and ranges behind its start refused. Restore its range. The fixture closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingAddSectionTest, "Animation.AnimGenOffline.Core.Scripting.AddSection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingAddSectionTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem || !GEditor)
	{
		return false;
	}
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	UMovieScene* MovieScene = State->Sequence.IsValid() ? State->Sequence->GetMovieScene() : nullptr;
	UAnimGenOfflineGeneratorTrack* Track = Section ? Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>() : nullptr;
	if (!TestNotNull(TEXT("The section exists"), Section) || !Section || !TestNotNull(TEXT("The movie scene exists"), MovieScene) || !MovieScene
		|| !TestNotNull(TEXT("The section lies on a generator track"), Track) || !Track || !Section->GetPoseGenerator())
	{
		return false;
	}
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	int32 StartFrame = 0;
	int32 EndFrame = 0;
	FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(MovieScene, *Section, StartFrame, EndFrame);
	const int32 NumSectionsBefore = Track->GetAllSections().Num();

	UAnimGenOfflineGeneratorSection* Second = Subsystem->AddSection(Section, EndFrame, EndFrame + 60);
	if (!TestNotNull(TEXT("AddSection returns the new section"), Second) || !Second)
	{
		return false;
	}
	int32 SecondStart = 0;
	int32 SecondEnd = 0;
	FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(MovieScene, *Second, SecondStart, SecondEnd);
	TestTrue(TEXT("The new section lies on the track of the character with the range asked for"), Second->GetTypedOuter<UAnimGenOfflineGeneratorTrack>() == Track
		&& Track->GetAllSections().Num() == NumSectionsBefore + 1 && SecondStart == EndFrame && SecondEnd == EndFrame + 60
		&& Second->GetBindingGuid() == Section->GetBindingGuid() && Second->GetRowIndex() == Section->GetRowIndex());
	TestTrue(TEXT("Without a class the new section takes the class of the given section"), Second->GetPoseGenerator()
		&& Second->GetPoseGenerator()->GetClass() == Section->GetPoseGenerator()->GetClass() && Second->GetPoseGenerator() != Section->GetPoseGenerator());
	TestTrue(TEXT("The new section is listed with the sections of the sequence"),
		Subsystem->GetGeneratedAnimationSections(State->Sequence->GetLevelSequence()).Contains(Second));

	AddExpectedMessagePlain(FString::Printf(TEXT("overlaps Generated Animation sections of this character: %d to %d"), EndFrame, EndFrame + 60),
		ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("A range that overlaps a section of the character is refused"), Subsystem->AddSection(Section, EndFrame + 30, EndFrame + 90));
	AddExpectedMessagePlain(TEXT("EndFrame must lie after StartFrame"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("A range without a frame is refused"), Subsystem->AddSection(Section, EndFrame + 200, EndFrame + 200));
	TestEqual(TEXT("Refused calls add no section"), Track->GetAllSections().Num(), NumSectionsBefore + 1);

	// A section that starts where the one before ends is fine, and a class can be given.
	UAnimGenOfflineGeneratorSection* Third = Subsystem->AddSection(Second, EndFrame + 60, EndFrame + 90, UAnimGenOfflineRegressionGenerator::StaticClass());
	TestTrue(TEXT("A section right after the last one is added with the class asked for"), Third && Third->GetPoseGenerator()
		&& Third->GetPoseGenerator()->GetClass() == UAnimGenOfflineRegressionGenerator::StaticClass() && Track->GetAllSections().Num() == NumSectionsBefore + 2);
	TestTrue(TEXT("One undo removes the added section"), GEditor->UndoTransaction() && Track->GetAllSections().Num() == NumSectionsBefore + 1
		&& Track->GetAllSections().Contains(Second));

	// The new section takes a path of its own.
	const TSharedPtr<FJsonObject> SecondPath = ParseJson(Subsystem->SetCharacterPath(Second, {FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0)}, 0.0f));
	TestTrue(TEXT("The new section gets a path of its own"), SecondPath.IsValid() && FMath::IsNearlyEqual(GetJsonNumber(SecondPath, TEXT("path_length")), 100.0, 0.5));

	// A section without an end is refused as the given section, and named as an overlap for a range behind its start.
	const FFrameNumber SecondStartTick = Second->GetInclusiveStartFrame();
	Second->SetRange(TRange<FFrameNumber>(TRangeBound<FFrameNumber>::Inclusive(SecondStartTick), TRangeBound<FFrameNumber>::Open()));
	AddExpectedMessagePlain(TEXT("AddSection: the section has no closed range"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("A section without an end cannot be continued"), Subsystem->AddSection(Second, EndFrame + 300, EndFrame + 330));
	AddExpectedMessagePlain(TEXT("overlaps Generated Animation sections of this character: an open range"), ELogVerbosity::Error,
		EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("A range behind the start of a section without an end overlaps it"), Subsystem->AddSection(Section, EndFrame + 300, EndFrame + 330));
	Second->SetRange(TRange<FFrameNumber>(SecondStartTick, SecondStartTick + MovieScene->GetTickResolution().AsFrameNumber(2.0)));
	return true;
}

// 1. Create a character with the scripting test generator, expect GetPathErrors to refuse without an animation, and give the character a path of 30 cm in one second.
// 2. Generate with the test worker and expect the report to carry the facts of the generator.
// 3. Expect GetPathErrors to match the position and facing errors worked out from the generated root and the path per frame, and a window to read its six frames.
// 4. Expect reversed and outside windows to be refused, and a character the generator moves to have no path errors. The fixture closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingPathErrorsTest, "Animation.AnimGenOffline.Core.Scripting.PathErrors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingPathErrorsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
	{
		return false;
	}
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	if (!TestNotNull(TEXT("The section exists"), Section) || !Section)
	{
		return false;
	}
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("GetPathErrors: the section has no generated animation"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A section without an animation has no path errors"), Subsystem->GetPathErrors(Section).IsEmpty());
	TestFalse(TEXT("The character gets a path of 30 cm in one second"),
		Subsystem->SetCharacterPath(Section, {FVector(0.0, 0.0, 0.0), FVector(30.0, 0.0, 0.0)}, 30.0f, true, 0.0f, 0.0f).IsEmpty());

	State->Generate(true);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
			if (!Subsystem || !Section)
			{
				AddError(TEXT("The scripting subsystem or the test section went away while the test ran."));
				return true;
			}
			if (FPlatformTime::Seconds() - State->PhaseStartTimeSeconds > 90.0)
			{
				AddError(TEXT("The generation of the path errors test timed out."));
				Subsystem->CancelGeneration(nullptr);
				return true;
			}
			const TSharedPtr<FJsonObject> SectionReport = State->FindFinishedSectionReport();
			if (!SectionReport.IsValid())
			{
				return false;
			}
			if (GetJsonString(SectionReport, TEXT("status")) != TEXT("generated"))
			{
				AddError(FString::Printf(TEXT("The animation of the path errors test was not generated: %s"), *GetJsonString(SectionReport, TEXT("error"))));
				return true;
			}
			TestEqual(TEXT("The report carries the facts the generator reports about itself"),
				GetJsonString(GetJsonObject(SectionReport, TEXT("generator_facts")), TEXT("test_fact")), FString(TEXT("from_editor")));

			// The same numbers worked out from the two reads a script would otherwise combine: the generated root and the path per frame.
			const TSharedPtr<FJsonObject> Bones = ParseJson(Subsystem->GetGeneratedBoneTransforms(Section, {}, {}, true));
			const TSharedPtr<FJsonObject> Path = ParseJson(Subsystem->GetCharacterPath(Section, 1));
			TMap<int32, TSharedRef<FJsonObject>> PathByFrame;
			const int32 NumPathSamples = FMath::Max(GetNumJsonEntries(Path, TEXT("samples")), 0);
			PathByFrame.Reserve(NumPathSamples);
			for (int32 SampleIndex = 0; SampleIndex < NumPathSamples; ++SampleIndex)
			{
				const TSharedRef<FJsonObject> Sample = GetJsonArrayObject(Path, TEXT("samples"), SampleIndex);
				PathByFrame.Add(FMath::RoundToInt32(GetJsonNumber(Sample, TEXT("frame"))), Sample);
			}
			const int32 NumBoneFrames = FMath::Max(GetNumJsonEntries(Bones, TEXT("frames")), 0);
			double ExpectedMaxPosition = -1.0;
			double ExpectedSumPosition = 0.0;
			double ExpectedMaxFacing = -1.0;
			int32 ExpectedMaxPositionFrame = 0;
			TArray<int32> ComparedFrames;
			ComparedFrames.Reserve(NumBoneFrames);
			for (int32 FrameIndex = 0; FrameIndex < NumBoneFrames; ++FrameIndex)
			{
				const TSharedRef<FJsonObject> BoneFrame = GetJsonArrayObject(Bones, TEXT("frames"), FrameIndex);
				const int32 Frame = FMath::RoundToInt32(GetJsonNumber(BoneFrame, TEXT("frame")));
				const TSharedRef<FJsonObject>* PathSample = PathByFrame.Find(Frame);
				if (!PathSample)
				{
					continue;
				}
				const FVector RootLocation = GetJsonVector(GetJsonObject(BoneFrame, TEXT("root")), TEXT("location"));
				const double PositionError = FVector::Dist2D(RootLocation, GetJsonVector(*PathSample, TEXT("location")));
				const double FacingError = FMath::Abs(FMath::FindDeltaAngleDegrees(GetJsonNumber(*PathSample, TEXT("facing_yaw")), GetJsonNumber(BoneFrame, TEXT("facing_yaw"))));
				ExpectedSumPosition += PositionError;
				if (PositionError > ExpectedMaxPosition)
				{
					ExpectedMaxPosition = PositionError;
					ExpectedMaxPositionFrame = Frame;
				}
				ExpectedMaxFacing = FMath::Max(ExpectedMaxFacing, FacingError);
				ComparedFrames.Add(Frame);
			}
			const int32 NumCompared = ComparedFrames.Num();
			const TSharedPtr<FJsonObject> Errors = ParseJson(Subsystem->GetPathErrors(Section));
			if (!TestTrue(TEXT("Frames of the animation and of the path are compared"), NumCompared > 10 && Errors.IsValid()))
			{
				return true;
			}
			TestEqual(TEXT("Every generated frame inside the section is compared"), static_cast<int32>(GetJsonNumber(Errors, TEXT("num_frames"))), NumCompared);
			TestTrue(TEXT("The largest position error is the distance of root and path at its frame"),
				FMath::IsNearlyEqual(GetJsonNumber(Errors, TEXT("max_position_error")), ExpectedMaxPosition, 0.01)
				&& static_cast<int32>(GetJsonNumber(Errors, TEXT("max_position_error_frame"))) == ExpectedMaxPositionFrame);
			TestTrue(TEXT("The mean position error is the mean over the frames"),
				FMath::IsNearlyEqual(GetJsonNumber(Errors, TEXT("mean_position_error")), ExpectedSumPosition / NumCompared, 0.01));
			TestTrue(TEXT("The largest facing error is the largest yaw difference"), FMath::IsNearlyEqual(GetJsonNumber(Errors, TEXT("max_facing_error")), ExpectedMaxFacing, 0.01));
			TestTrue(TEXT("Without frames every frame is read and the result says so"), GetJsonBool(Errors, TEXT("is_all_frames"))
				&& Errors->HasTypedField<EJson::Null>(TEXT("window_start_frame")) && !GetJsonBool(Errors, TEXT("needs_regenerate"), true));

			// A window reads the frames inside it, both ends included.
			const int32 WindowStart = ComparedFrames[2];
			const int32 WindowEnd = ComparedFrames[7];
			const TSharedPtr<FJsonObject> Window = ParseJson(Subsystem->GetPathErrors(Section, WindowStart, WindowEnd));
			TestTrue(TEXT("A window reads the six frames inside it"), static_cast<int32>(GetJsonNumber(Window, TEXT("num_frames"))) == 6
				&& !GetJsonBool(Window, TEXT("is_all_frames"), true) && static_cast<int32>(GetJsonNumber(Window, TEXT("first_frame"))) == WindowStart
				&& static_cast<int32>(GetJsonNumber(Window, TEXT("last_frame"))) == WindowEnd);
			AddExpectedMessagePlain(TEXT("GetPathErrors: the window"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
			TestTrue(TEXT("A window that ends before it starts is refused"), Subsystem->GetPathErrors(Section, WindowEnd, WindowStart).IsEmpty());
			TestTrue(TEXT("A window outside the animation is refused"), Subsystem->GetPathErrors(Section, WindowEnd + 5000, WindowEnd + 5010).IsEmpty());

			// Without a Sequencer path there is nothing to compare with.
			Subsystem->SetMovementSource(Section, EAnimGenOfflineMovementSource::GeneratedAnimation);
			AddExpectedMessagePlain(TEXT("GetPathErrors: the character follows no Sequencer path"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			TestTrue(TEXT("A character the generator moves has no path errors"), Subsystem->GetPathErrors(Section).IsEmpty());
			return true;
		}));
	return true;
}

// 1. Create a character with the scripting test generator and stop all workers.
// 2. Run worker control requests. Expect a skip when the worker may not start, then success, then a failure with its message, and no request left running.
// 3. Run a slow request past its wait. Expect it to keep running and a second request to be refused.
// 4. Generate, and expect the generation to wait in the queue while the request runs and then to generate. The fixture shuts the worker down, closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingWorkerControlRequestTest, "Animation.AnimGenOffline.Core.Scripting.WorkerControlRequest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingWorkerControlRequestTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
	{
		return false;
	}
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	FAnimGenOfflineWorkerPool* Pool = FAnimGenOfflineModule::GetWorkerPool();
	if (!TestNotNull(TEXT("The worker pool exists"), Pool) || !Pool)
	{
		return false;
	}
	UClass* GeneratorClass = UAnimGenOfflineScriptingTestGenerator::StaticClass();
	FAnimGenOfflineInferenceInput Input;
	Input.NumFramesToGenerate = 1;
	Input.ModelFrameRate = 30;
	Input.MovementSource = EAnimGenOfflineMovementSource::GeneratedAnimation;
	Input.StringParams.Add(TEXT("request_kind"), TEXT("load_model"));

	// The workers are stopped first, so the call that may not start a worker finds none.
	Subsystem->ShutdownWorkers();
	FAnimGenOfflineWorkerControlResult Result;
	FString Error;
	TestTrue(TEXT("A worker that does not run is skipped when it may not be started"),
		Subsystem->RunWorkerControlRequest(GeneratorClass, Input, 30.0, false, Result, Error) && !Result.bSent && !Result.bFinished);
	TestTrue(TEXT("A request the worker finishes reports success"), Subsystem->RunWorkerControlRequest(GeneratorClass, Input, 30.0, true, Result, Error)
		&& Result.bSent && Result.bFinished && Result.bSucceeded && Result.ResultCode == 0);
	Input.StringParams.Add(TEXT("test_mode"), TEXT("error"));
	TestTrue(TEXT("A request the worker fails reports its message"), Subsystem->RunWorkerControlRequest(GeneratorClass, Input, 30.0, true, Result, Error)
		&& Result.bFinished && !Result.bSucceeded && Result.ErrorMessage.Contains(TEXT("Deterministic test worker error")));
	TestFalse(TEXT("A finished request holds back nothing"), Pool->IsAnyWorkerRunningControlRequest());

	// A request that outlasts its wait goes on and holds back the next generation until it ends.
	Input.StringParams.Add(TEXT("test_mode"), TEXT("slow"));
	TestTrue(TEXT("A request that outlasts its wait is left running"), Subsystem->RunWorkerControlRequest(GeneratorClass, Input, 0.1, true, Result, Error)
		&& Result.bSent && !Result.bFinished && Pool->IsAnyWorkerRunningControlRequest());
	TestFalse(TEXT("A second request is refused while the first one runs"), Subsystem->RunWorkerControlRequest(GeneratorClass, Input, 0.1, true, Result, Error));
	TestTrue(TEXT("The refusal says the worker still runs a request"), Error.Contains(TEXT("still runs an earlier request")));

	State->Generate(true);
	const TSharedRef<bool> bSawHeldBack = MakeShared<bool>(false);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, bSawHeldBack]()
		{
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			FAnimGenOfflineWorkerPool* Pool = FAnimGenOfflineModule::GetWorkerPool();
			UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
			if (!Subsystem || !Pool || !Section)
			{
				AddError(TEXT("The scripting subsystem, the pool or the test section went away while the test ran."));
				return true;
			}
			if (FPlatformTime::Seconds() - State->PhaseStartTimeSeconds > 90.0)
			{
				AddError(TEXT("The generation behind the control request timed out."));
				Subsystem->CancelGeneration(nullptr);
				return true;
			}
			if (Pool->IsAnyWorkerRunningControlRequest())
			{
				*bSawHeldBack |= GetJsonString(ParseJson(Subsystem->GetGenerationStatus(Section)), TEXT("state")) == TEXT("queued");
				return false;
			}
			const TSharedPtr<FJsonObject> SectionReport = State->FindFinishedSectionReport();
			if (!SectionReport.IsValid())
			{
				return false;
			}
			TestTrue(TEXT("The generation waited in the queue while the control request ran"), *bSawHeldBack);
			TestEqual(TEXT("The generation runs once the control request ended"), GetJsonString(SectionReport, TEXT("status")), FString(TEXT("generated")));
			return true;
		}));
	return true;
}

// 1. Create a character with the scripting test generator. Expect DescribeSection to name the class twice, and the sequence status to count one idle section without animation.
// 2. Generate the turning motion. Expect the report to name the character, binding and track, and reads that end on end_frame_exclusive to stop at the last frame.
// 3. Expect pose differences to give root velocity, edge and stride speeds over their windows that match hand worked values, and an exported range to give the same loop seam.
// 4. Add two characters and a later section, and expect the section order, the filter by binding and the sequence status per section.
// 5. Read at 50 display frames per second and restore the rate. The fixture removes the export, closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingReadbackConventionsTest, "Animation.AnimGenOffline.Core.Scripting.ReadbackConventions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingReadbackConventionsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
	if (!TestNotNull(TEXT("The scripting subsystem exists"), Subsystem) || !Subsystem)
	{
		return false;
	}
	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineScriptingTestGenerator* TurningGenerator = Cast<UAnimGenOfflineScriptingTestGenerator>(State->GetGenerator());
	ULevelSequence* LevelSequence = State->Sequence.IsValid() ? State->Sequence->GetLevelSequence() : nullptr;
	UAnimGenOfflineGeneratorSection* FirstSection = State->Section.Get();
	if (!TestNotNull(TEXT("The section has the scripting test generator"), TurningGenerator) || !TurningGenerator
		|| !TestNotNull(TEXT("The sequence exists"), LevelSequence) || !LevelSequence || !FirstSection)
	{
		return false;
	}
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);

	// The generator class is named as class and as class_path.
	const TSharedRef<FJsonObject> DescribedGenerator = GetJsonObject(ParseJson(Subsystem->DescribeSection(FirstSection)), TEXT("pose_generator"));
	TestTrue(TEXT("DescribeSection names the generator class as class and as class_path"),
		!GetJsonString(DescribedGenerator, TEXT("class")).IsEmpty()
		&& GetJsonString(DescribedGenerator, TEXT("class_path")) == GetJsonString(DescribedGenerator, TEXT("class")));

	// Nothing is generated yet, so the sequence status counts one idle section that needs a generation.
	const TSharedPtr<FJsonObject> IdleStatus = ParseJson(Subsystem->GetSequenceGenerationStatus(LevelSequence));
	TestTrue(TEXT("The sequence status counts the section that has no animation yet"), GetJsonString(IdleStatus, TEXT("state")) == TEXT("idle")
		&& GetJsonNumber(IdleStatus, TEXT("num_sections")) == 1.0 && GetJsonNumber(IdleStatus, TEXT("num_with_animation")) == 0.0
		&& !GetJsonBool(IdleStatus, TEXT("all_up_to_date"), true));
	AddExpectedMessagePlain(TEXT("GetSequenceGenerationStatus: Sequence is None"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A null sequence has no status"), Subsystem->GetSequenceGenerationStatus(nullptr).IsEmpty());

	TurningGenerator->bTestTurningMotion = true;
	State->Generate(false);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
			ULevelSequence* LevelSequence = State->Sequence.IsValid() ? State->Sequence->GetLevelSequence() : nullptr;
			const UMovieScene* MovieScene = State->Sequence.IsValid() ? State->Sequence->GetMovieScene() : nullptr;
			if (!Subsystem || !Section || !LevelSequence || !MovieScene)
			{
				AddError(TEXT("The scripting subsystem or the test section went away while the test ran."));
				return true;
			}
			if (FPlatformTime::Seconds() - State->PhaseStartTimeSeconds > 90.0)
			{
				AddError(TEXT("The generation of the readback conventions test timed out."));
				Subsystem->CancelGeneration(nullptr);
				return true;
			}
			const TSharedPtr<FJsonObject> SectionReport = State->FindFinishedSectionReport();
			if (!SectionReport.IsValid())
			{
				return false;
			}
			if (GetJsonString(SectionReport, TEXT("status")) != TEXT("generated"))
			{
				AddError(FString::Printf(TEXT("The turning animation was not generated: %s"), *GetJsonString(SectionReport, TEXT("error"))));
				return true;
			}
			const UMovieSceneTrack* SectionTrack = Section->GetTypedOuter<UMovieSceneTrack>();
			const FString CharacterName = MovieScene->GetObjectDisplayName(Section->GetBindingGuid()).ToString();
			TestTrue(TEXT("The report entry names the character, the binding and the track of the section"), SectionTrack
				&& GetJsonString(SectionReport, TEXT("character")) == CharacterName && !CharacterName.IsEmpty()
				&& GetJsonString(SectionReport, TEXT("binding_guid")) == Section->GetBindingGuid().ToString(EGuidFormats::DigitsWithHyphens)
				&& GetJsonString(SectionReport, TEXT("track")) == SectionTrack->GetName());

			// Frame N of the turning motion has its root N + 1 cm along a heading of 3 N degrees, drifted 2 N cm along world Y.
			const auto GetExpectedRoot = [](int32 FrameIndex)
				{
					const double Frame = static_cast<double>(FrameIndex);
					const double Yaw = FMath::DegreesToRadians(3.0 * Frame);
					return FVector((Frame + 1.0) * FMath::Cos(Yaw), (Frame + 1.0) * FMath::Sin(Yaw) + 2.0 * Frame, 0.0);
				};
			const int32 NumFrames = FGenerationState::NumGeneratedFrames;
			const TSharedPtr<FJsonObject> Whole = ParseJson(Subsystem->GetGeneratedMotionSummary(Section));
			const int32 StartFrame = static_cast<int32>(GetJsonNumber(Whole, TEXT("start_frame")));
			const int32 EndFrameExclusive = static_cast<int32>(GetJsonNumber(Whole, TEXT("end_frame_exclusive")));
			TestEqual(TEXT("The animation ends one display frame after its last frame"), EndFrameExclusive, StartFrame + NumFrames);

			// The end_frame_exclusive of the animation reads up to the last frame, one frame further is outside and says why.
			const TSharedPtr<FJsonObject> Tail = ParseJson(Subsystem->GetGeneratedMotionSummary(Section, StartFrame + 10, EndFrameExclusive));
			TestTrue(TEXT("A window that ends on end_frame_exclusive reads up to the last frame"),
				GetJsonNumber(Tail, TEXT("num_frames")) == static_cast<double>(NumFrames - 10)
				&& GetJsonNumber(Tail, TEXT("last_frame")) == static_cast<double>(EndFrameExclusive - 1)
				&& GetJsonBool(Tail, TEXT("end_frame_was_exclusive")) && GetJsonNumber(Tail, TEXT("requested_end_frame")) == static_cast<double>(EndFrameExclusive));
			const TSharedPtr<FJsonObject> Inclusive = ParseJson(Subsystem->GetGeneratedMotionSummary(Section, StartFrame + 10, EndFrameExclusive - 1));
			TestTrue(TEXT("The last frame as the end reads the same frames"), GetJsonNumber(Inclusive, TEXT("num_frames")) == static_cast<double>(NumFrames - 10)
				&& !GetJsonBool(Inclusive, TEXT("end_frame_was_exclusive"), true)
				&& FMath::IsNearlyEqual(GetJsonNumber(Inclusive, TEXT("travel_distance")), GetJsonNumber(Tail, TEXT("travel_distance")), 0.001));
			AddExpectedMessagePlain(TEXT("lies outside the generated animation"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			TestTrue(TEXT("A window past end_frame_exclusive reads nothing"),
				Subsystem->GetGeneratedMotionSummary(Section, StartFrame + 10, EndFrameExclusive + 1).IsEmpty());
			const TSharedPtr<FJsonObject> LastBones = ParseJson(Subsystem->GetGeneratedBoneTransforms(Section, {EndFrameExclusive}, {}, true));
			TestEqual(TEXT("A bone read at end_frame_exclusive reads the last frame"),
				GetJsonNumber(GetJsonArrayObject(LastBones, TEXT("frames"), 0), TEXT("frame")), static_cast<double>(EndFrameExclusive - 1));

			// With a 0.1 s window the earlier frame of a pose difference measures the root velocity over the 0.1 s after it, the later one before it.
			constexpr float ShortWindowSeconds = 0.1f;
			constexpr int32 NumWindowFrames = 3;
			constexpr double FrameRate = 30.0;
			const FVector ExpectedVelocityA = (GetExpectedRoot(5 + NumWindowFrames) - GetExpectedRoot(5)) * (FrameRate / NumWindowFrames);
			const FVector ExpectedVelocityB = (GetExpectedRoot(15) - GetExpectedRoot(15 - NumWindowFrames)) * (FrameRate / NumWindowFrames);
			const FVector LocalVelocityA = FRotator(0.0, 15.0, 0.0).UnrotateVector(ExpectedVelocityA);
			const FVector LocalVelocityB = FRotator(0.0, 45.0, 0.0).UnrotateVector(ExpectedVelocityB);
			const double ExpectedVelocityDifference = FVector2D(LocalVelocityB.X - LocalVelocityA.X, LocalVelocityB.Y - LocalVelocityA.Y).Size();
			const TSharedPtr<FJsonObject> Seam = ParseJson(Subsystem->GetGeneratedPoseDifference(Section, StartFrame + 5, StartFrame + 15, {}, ShortWindowSeconds));
			const TSharedRef<FJsonObject> SeamVelocityA = GetJsonObject(Seam, TEXT("root_velocity_a"));
			const TSharedRef<FJsonObject> SeamVelocityB = GetJsonObject(Seam, TEXT("root_velocity_b"));
			TestTrue(TEXT("The velocity leaving the earlier frame is the travel of the next 0.1 s"),
				FMath::IsNearlyEqual(GetJsonNumber(Seam, TEXT("speed_a")), ExpectedVelocityA.Size2D(), 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(SeamVelocityA, TEXT("forward")), LocalVelocityA.X, 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(SeamVelocityA, TEXT("right")), LocalVelocityA.Y, 0.01));
			TestTrue(TEXT("The velocity arriving at the later frame is the travel of the 0.1 s before it"),
				FMath::IsNearlyEqual(GetJsonNumber(Seam, TEXT("speed_b")), ExpectedVelocityB.Size2D(), 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(SeamVelocityB, TEXT("forward")), LocalVelocityB.X, 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(SeamVelocityB, TEXT("right")), LocalVelocityB.Y, 0.01));
			TestTrue(TEXT("The seam differences compare the two velocities"),
				FMath::IsNearlyEqual(GetJsonNumber(Seam, TEXT("speed_difference")), ExpectedVelocityB.Size2D() - ExpectedVelocityA.Size2D(), 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(Seam, TEXT("velocity_difference")), ExpectedVelocityDifference, 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(Seam, TEXT("velocity_window_seconds")), NumWindowFrames / FrameRate, 0.0001)
				&& GetJsonNumber(Seam, TEXT("velocity_window_frames")) == static_cast<double>(NumWindowFrames)
				&& FMath::IsNearlyEqual(GetJsonNumber(Seam, TEXT("requested_velocity_window_seconds")), static_cast<double>(ShortWindowSeconds), 0.0001));
			const TSharedPtr<FJsonObject> Swapped = ParseJson(Subsystem->GetGeneratedPoseDifference(Section, StartFrame + 15, StartFrame + 5, {}, ShortWindowSeconds));
			TestTrue(TEXT("Swapping the frames keeps which frame is measured leaving and which arriving"),
				FMath::IsNearlyEqual(GetJsonNumber(Swapped, TEXT("speed_a")), ExpectedVelocityB.Size2D(), 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(Swapped, TEXT("speed_b")), ExpectedVelocityA.Size2D(), 0.01));
			const TSharedPtr<FJsonObject> LoopEnds = ParseJson(Subsystem->GetGeneratedPoseDifference(Section, StartFrame, EndFrameExclusive, {}));
			TestTrue(TEXT("A pose difference up to end_frame_exclusive compares the last frame"),
				GetJsonNumber(LoopEnds, TEXT("frame_b")) == static_cast<double>(EndFrameExclusive - 1) && GetJsonBool(LoopEnds, TEXT("frame_b_was_exclusive_end")));

			// Without a window the speeds are measured over one stride of 1 s, but at most over half of the 30 frames between the ends.
			TestTrue(TEXT("The default window keeps to half the span and is reported as not requested"),
				FMath::IsNearlyEqual(GetJsonNumber(LoopEnds, TEXT("velocity_window_seconds")), 0.5, 0.0001)
				&& GetJsonNumber(LoopEnds, TEXT("velocity_window_frames")) == 15.0 && LoopEnds.IsValid()
				&& LoopEnds->HasTypedField<EJson::Null>(TEXT("requested_velocity_window_seconds")));
			const TSharedPtr<FJsonObject> DefaultSeam = ParseJson(Subsystem->GetGeneratedPoseDifference(Section, StartFrame + 5, StartFrame + 15, {}));
			const FVector DefaultVelocityA = (GetExpectedRoot(10) - GetExpectedRoot(5)) * (FrameRate / 5.0);
			const FVector DefaultVelocityB = (GetExpectedRoot(15) - GetExpectedRoot(10)) * (FrameRate / 5.0);
			TestTrue(TEXT("The default windows of two frames 10 apart meet in the middle without overlap"),
				GetJsonNumber(DefaultSeam, TEXT("velocity_window_frames")) == 5.0
				&& FMath::IsNearlyEqual(GetJsonNumber(DefaultSeam, TEXT("speed_a")), DefaultVelocityA.Size2D(), 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(DefaultSeam, TEXT("speed_b")), DefaultVelocityB.Size2D(), 0.01));

			// The edge speeds take the world pelvis over the 3 frames of 0.1 s on the same sides, while the stride window is longer.
			const FString PelvisBoneName = GetJsonString(Seam, TEXT("pelvis_bone"));
			const TSharedPtr<FJsonObject> PelvisFrames = ParseJson(Subsystem->GetGeneratedBoneTransforms(Section,
				{StartFrame + 5, StartFrame + 5 + NumWindowFrames, StartFrame + 15 - NumWindowFrames, StartFrame + 15}, {FName(*PelvisBoneName)}, true));
			TArray<FVector> PelvisLocations;
			PelvisLocations.SetNumZeroed(4);
			for (int32 SampleIndex = 0; SampleIndex < PelvisLocations.Num() && !PelvisBoneName.IsEmpty(); ++SampleIndex)
			{
				const TSharedRef<FJsonObject> PelvisBones = GetJsonObject(GetJsonArrayObject(PelvisFrames, TEXT("frames"), SampleIndex), TEXT("bones"));
				PelvisLocations[SampleIndex] = GetJsonVector(GetJsonObject(PelvisBones, *PelvisBoneName), TEXT("location"));
			}
			const double ExpectedEdgeSpeedA = FVector::Dist2D(PelvisLocations[0], PelvisLocations[1]) * (FrameRate / NumWindowFrames);
			const double ExpectedEdgeSpeedB = FVector::Dist2D(PelvisLocations[2], PelvisLocations[3]) * (FrameRate / NumWindowFrames);
			TestTrue(TEXT("The edge speeds read the world pelvis over 0.1 s leaving the earlier and arriving at the later frame"), !PelvisBoneName.IsEmpty()
				&& ExpectedEdgeSpeedA > 1.0 && GetJsonString(DefaultSeam, TEXT("edge_speed_bone")) == PelvisBoneName
				&& GetJsonNumber(DefaultSeam, TEXT("edge_window_frames")) == static_cast<double>(NumWindowFrames)
				&& FMath::IsNearlyEqual(GetJsonNumber(DefaultSeam, TEXT("edge_window_seconds")), NumWindowFrames / FrameRate, 0.0001)
				&& FMath::IsNearlyEqual(GetJsonNumber(DefaultSeam, TEXT("edge_speed_a")), ExpectedEdgeSpeedA, 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(DefaultSeam, TEXT("edge_speed_b")), ExpectedEdgeSpeedB, 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(DefaultSeam, TEXT("edge_speed_difference")), ExpectedEdgeSpeedB - ExpectedEdgeSpeedA, 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(DefaultSeam, TEXT("edge_speed_difference_percent")),
					100.0 * FMath::Abs(ExpectedEdgeSpeedB - ExpectedEdgeSpeedA) / FMath::Max(ExpectedEdgeSpeedA, ExpectedEdgeSpeedB), 0.01));
			TestTrue(TEXT("The stride speeds are also given under their stride names"),
				GetJsonNumber(DefaultSeam, TEXT("stride_speed_a")) == GetJsonNumber(DefaultSeam, TEXT("speed_a"))
				&& GetJsonNumber(DefaultSeam, TEXT("stride_speed_b")) == GetJsonNumber(DefaultSeam, TEXT("speed_b"))
				&& GetJsonNumber(DefaultSeam, TEXT("stride_speed_difference")) == GetJsonNumber(DefaultSeam, TEXT("speed_difference"))
				&& GetJsonNumber(DefaultSeam, TEXT("stride_speed_difference_percent")) == GetJsonNumber(DefaultSeam, TEXT("speed_difference_percent")));
			TestTrue(TEXT("Swapping the frames swaps the edge speeds with the sides they are measured on"),
				FMath::IsNearlyEqual(GetJsonNumber(Swapped, TEXT("edge_speed_a")), ExpectedEdgeSpeedB, 0.01)
				&& FMath::IsNearlyEqual(GetJsonNumber(Swapped, TEXT("edge_speed_b")), ExpectedEdgeSpeedA, 0.01));
			const TSharedPtr<FJsonObject> NearSeam = ParseJson(Subsystem->GetGeneratedPoseDifference(Section, StartFrame + 5, StartFrame + 7, {}));
			TestEqual(TEXT("The edge window keeps to half the frames between the two ends"), GetJsonNumber(NearSeam, TEXT("edge_window_frames")), 1.0);
			const TSharedPtr<FJsonObject> LongWindow = ParseJson(Subsystem->GetGeneratedPoseDifference(Section, StartFrame, EndFrameExclusive, {}, 100.0f));
			TestTrue(TEXT("A window longer than the animation is shortened to its frames"),
				GetJsonNumber(LongWindow, TEXT("velocity_window_frames")) == 30.0 && GetJsonNumber(LongWindow, TEXT("requested_velocity_window_seconds")) == 100.0);
			AddExpectedMessagePlain(TEXT("VelocityWindowSeconds is"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
			TestTrue(TEXT("A negative window is refused"), Subsystem->GetGeneratedPoseDifference(Section, StartFrame, StartFrame + 10, {}, -1.0f).IsEmpty());

			// An export of the same range holds its frames as keys, so its seam has the same speeds and turned bone.
			// Compression can run on the exported sequence before its import data is post loaded, which the engine logs as a warning.
			AddExpectedMessagePlain(TEXT("EnsureDependenciesAreLoaded: [ConditionalPostLoad Dependency]"), ELogVerbosity::Warning,
				EAutomationExpectedMessageFlags::Contains, -1);
			const TSharedPtr<FJsonObject> RangeJson = ParseJson(Subsystem->ExportAnimationRange(Section, StartFrame + 5, StartFrame + 15,
				State->ExportFolder / TEXT("Seam")));
			UAnimSequence* Exported = FindExportedSequence(RangeJson);
			State->ExportedSequences.Add(Exported);
			if (TestNotNull(TEXT("The range is exported"), Exported) && Exported)
			{
				const TSharedPtr<FJsonObject> AssetSeam = ParseJson(Subsystem->GetAnimationLoopSeam(Exported, ShortWindowSeconds));
				TestTrue(TEXT("The asset seam reads the keys of the range"), GetJsonNumber(AssetSeam, TEXT("num_keys")) == 11.0
					&& FMath::IsNearlyEqual(GetJsonNumber(AssetSeam, TEXT("root_travel")), FVector::Dist2D(GetExpectedRoot(5), GetExpectedRoot(15)), 0.01));
				TestTrue(TEXT("The asset seam speeds leave the first key and arrive at the last"),
					FMath::IsNearlyEqual(GetJsonNumber(AssetSeam, TEXT("speed_start")), ExpectedVelocityA.Size2D(), 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(AssetSeam, TEXT("speed_end")), ExpectedVelocityB.Size2D(), 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(AssetSeam, TEXT("velocity_difference")), ExpectedVelocityDifference, 0.05));
				TestTrue(TEXT("The bone that turns 2 degrees per frame differs by 20 degrees between the ends"),
					FMath::IsNearlyEqual(GetJsonNumber(AssetSeam, TEXT("max_rotation_difference")), 20.0, 0.01)
					&& GetJsonString(AssetSeam, TEXT("max_rotation_bone")) == UAnimGenOfflineScriptingTestEditor::GetTurningBoneName().ToString()
					&& FMath::IsNearlyEqual(GetJsonNumber(AssetSeam, TEXT("pelvis_height_difference")), 5.0, 0.01));

				// The default window of 1 s keeps to half of the 10 key steps of the asset, so the start and the end measure their own halves.
				const TSharedPtr<FJsonObject> DefaultAssetSeam = ParseJson(Subsystem->GetAnimationLoopSeam(Exported));
				TestTrue(TEXT("The asset seam with the default window measures each half of the keys"),
					GetJsonNumber(DefaultAssetSeam, TEXT("velocity_window_frames")) == 5.0
					&& FMath::IsNearlyEqual(GetJsonNumber(DefaultAssetSeam, TEXT("speed_start")), DefaultVelocityA.Size2D(), 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(DefaultAssetSeam, TEXT("speed_end")), DefaultVelocityB.Size2D(), 0.01));
				TestTrue(TEXT("The asset edge speeds are those of the section range it was exported from"),
					GetJsonNumber(DefaultAssetSeam, TEXT("edge_window_frames")) == static_cast<double>(NumWindowFrames)
					&& GetJsonString(DefaultAssetSeam, TEXT("edge_speed_bone")) == PelvisBoneName
					&& FMath::IsNearlyEqual(GetJsonNumber(DefaultAssetSeam, TEXT("edge_speed_start")), ExpectedEdgeSpeedA, 0.05)
					&& FMath::IsNearlyEqual(GetJsonNumber(DefaultAssetSeam, TEXT("edge_speed_end")), ExpectedEdgeSpeedB, 0.05)
					&& GetJsonNumber(DefaultAssetSeam, TEXT("stride_speed_start")) == GetJsonNumber(DefaultAssetSeam, TEXT("speed_start"))
					&& GetJsonNumber(DefaultAssetSeam, TEXT("stride_speed_end")) == GetJsonNumber(DefaultAssetSeam, TEXT("speed_end")));
				TestTrue(TEXT("A negative asset seam window is refused"), Subsystem->GetAnimationLoopSeam(Exported, -0.5f).IsEmpty());
			}
			AddExpectedMessagePlain(TEXT("GetAnimationLoopSeam: AnimSequence is None"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			TestTrue(TEXT("A null asset has no seam"), Subsystem->GetAnimationLoopSeam(nullptr).IsEmpty());

			// A second and a third character come after the first, and a later section on the first track right after that one.
			UAnimGenOfflineGeneratorSection* SecondCharacter = Subsystem->AddCharacter(LevelSequence, nullptr, UAnimGenOfflineScriptingTestGenerator::StaticClass(),
				EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Enabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr);
			UAnimGenOfflineGeneratorSection* ThirdCharacter = Subsystem->AddCharacter(LevelSequence, nullptr, UAnimGenOfflineScriptingTestGenerator::StaticClass(),
				EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Enabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr);
			const int32 SectionEndFrame = static_cast<int32>(GetJsonNumber(ParseJson(Subsystem->DescribeSection(Section)), TEXT("end_frame")));
			UAnimGenOfflineGeneratorSection* LaterSection = Subsystem->AddSection(Section, SectionEndFrame + 10, SectionEndFrame + 40);
			if (!TestNotNull(TEXT("A second character is added"), SecondCharacter) || !SecondCharacter
				|| !TestNotNull(TEXT("A third character is added"), ThirdCharacter) || !ThirdCharacter
				|| !TestNotNull(TEXT("A later section is added to the first track"), LaterSection) || !LaterSection)
			{
				return true;
			}
			const TArray<UAnimGenOfflineGeneratorSection*> Ordered = Subsystem->GetGeneratedAnimationSections(LevelSequence);
			TestTrue(TEXT("The sections come in the order their tracks were added, those of one track by start"), Ordered.Num() == 4
				&& Ordered[0] == Section && Ordered[1] == LaterSection && Ordered[2] == SecondCharacter && Ordered[3] == ThirdCharacter);
			const FString SecondName = MovieScene->GetObjectDisplayName(SecondCharacter->GetBindingGuid()).ToString();
			const TArray<UAnimGenOfflineGeneratorSection*> ByGuid = Subsystem->GetGeneratedAnimationSections(LevelSequence,
				SecondCharacter->GetBindingGuid().ToString(EGuidFormats::DigitsWithHyphens));
			TestTrue(TEXT("A binding guid keeps only the sections of that character"), ByGuid.Num() == 1 && ByGuid[0] == SecondCharacter);
			const TArray<UAnimGenOfflineGeneratorSection*> FirstByGuid = Subsystem->GetGeneratedAnimationSections(LevelSequence,
				Section->GetBindingGuid().ToString(EGuidFormats::DigitsWithHyphens));
			TestTrue(TEXT("Every section of the character is kept, in order"), FirstByGuid.Num() == 2 && FirstByGuid[0] == Section && FirstByGuid[1] == LaterSection);
			AddExpectedMessagePlain(TEXT("Character names no character of"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			TestTrue(TEXT("A name no binding has keeps nothing"), Subsystem->GetGeneratedAnimationSections(LevelSequence, TEXT("No such character")).IsEmpty());

			// The sequence status lists every section in that order and tells the generated one from the new ones.
			const TSharedPtr<FJsonObject> SequenceStatus = ParseJson(Subsystem->GetSequenceGenerationStatus(LevelSequence));
			const TSharedRef<FJsonObject> FirstStatus = GetJsonArrayObject(SequenceStatus, TEXT("sections"), 0);
			const TSharedRef<FJsonObject> SecondStatus = GetJsonArrayObject(SequenceStatus, TEXT("sections"), 2);
			TestTrue(TEXT("The sequence status counts the sections and the one that is up to date"), GetJsonNumber(SequenceStatus, TEXT("num_sections")) == 4.0
				&& GetJsonNumber(SequenceStatus, TEXT("num_up_to_date")) == 1.0 && GetJsonNumber(SequenceStatus, TEXT("num_with_animation")) == 1.0
				&& !GetJsonBool(SequenceStatus, TEXT("all_up_to_date"), true) && GetJsonString(SequenceStatus, TEXT("state")) == TEXT("idle"));
			TestTrue(TEXT("Each section of the status names its character and state"), GetJsonString(FirstStatus, TEXT("section")) == Section->GetPathName()
				&& GetJsonBool(FirstStatus, TEXT("is_up_to_date")) && GetJsonString(GetJsonObject(FirstStatus, TEXT("last_result")), TEXT("status")) == TEXT("generated")
				&& GetJsonString(SecondStatus, TEXT("character")) == SecondName && GetJsonBool(SecondStatus, TEXT("needs_regenerate"))
				&& !GetJsonBool(SecondStatus, TEXT("has_animation"), true));

			// At 50 display frames per second the 31 frames of 30 per second end between two display frames. The display frame inside
			// the time of the last generated frame, where end_frame_exclusive lies, still reads up to that frame.
			UMovieScene* EditableMovieScene = State->Sequence.IsValid() ? State->Sequence->GetMovieScene() : nullptr;
			if (!EditableMovieScene)
			{
				AddError(TEXT("The movie scene of the test sequence went away."));
				return true;
			}
			const FFrameRate PreviousDisplayRate = EditableMovieScene->GetDisplayRate();
			EditableMovieScene->SetDisplayRate(FFrameRate(50, 1));
			const TSharedPtr<FJsonObject> FastWhole = ParseJson(Subsystem->GetGeneratedMotionSummary(Section));
			const double FastStartFrame = GetJsonNumber(FastWhole, TEXT("start_frame"));
			const double FastLastFrame = GetJsonNumber(FastWhole, TEXT("last_frame"));
			const int32 FastEndFrame = FMath::FloorToInt32(GetJsonNumber(FastWhole, TEXT("end_frame_exclusive")));
			if (TestTrue(TEXT("The animation ends between two display frames at 50 per second"), FMath::IsNearlyEqual(FastStartFrame, FMath::RoundToDouble(FastStartFrame))
				&& static_cast<double>(FastEndFrame) > FastLastFrame + 0.1))
			{
				const TSharedPtr<FJsonObject> FastTail = ParseJson(Subsystem->GetGeneratedMotionSummary(Section, static_cast<int32>(FastStartFrame), FastEndFrame));
				TestTrue(TEXT("The display frame after the last generated frame reads up to it"),
					GetJsonNumber(FastTail, TEXT("num_frames")) == static_cast<double>(NumFrames) && GetJsonBool(FastTail, TEXT("end_frame_was_exclusive")));
			}
			EditableMovieScene->SetDisplayRate(PreviousDisplayRate);
			return true;
		}));
	return true;
}

// 1. Create a character with the scripting test generator set to a straight run with the feet carried along, and generate it.
// 2. Expect one non blocking glide warning in the report and the motion summary, with the speed, the foot speed ratios and no steps, and no warning for half a second of the run.
// 3. Plant the feet in turn and generate again.
// 4. Expect no motion warning and at least four counted steps. The fixture closes the sequence and clears the undo history.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineScriptingMotionWarningsTest, "Animation.AnimGenOffline.Core.Scripting.MotionWarnings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineScriptingMotionWarningsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::Scripting;

	const TSharedRef<FGenerationState> State = MakeShared<FGenerationState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	UAnimGenOfflineScriptingTestGenerator* RunGenerator = Cast<UAnimGenOfflineScriptingTestGenerator>(State->GetGenerator());
	if (!TestNotNull(TEXT("The section has the scripting test generator"), RunGenerator) || !RunGenerator)
	{
		return false;
	}
	RunGenerator->bTestStraightRunMotion = true;
	State->Generate(false);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineScriptingSubsystem* Subsystem = FindScriptingSubsystem();
			UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
			UAnimGenOfflineScriptingTestGenerator* Generator = Cast<UAnimGenOfflineScriptingTestGenerator>(State->GetGenerator());
			if (!Subsystem || !Section || !Generator)
			{
				AddError(TEXT("The scripting subsystem or the test section went away while the test ran."));
				return true;
			}
			if (FPlatformTime::Seconds() - State->PhaseStartTimeSeconds > 90.0)
			{
				AddError(FString::Printf(TEXT("Phase %d of the motion warnings test timed out."), State->Phase));
				Subsystem->CancelGeneration(nullptr);
				return true;
			}
			const TSharedPtr<FJsonObject> SectionReport = State->FindFinishedSectionReport();
			if (!SectionReport.IsValid())
			{
				return false;
			}
			if (GetJsonString(SectionReport, TEXT("status")) != TEXT("generated"))
			{
				AddError(FString::Printf(TEXT("The run was not generated: %s"), *GetJsonString(SectionReport, TEXT("error"))));
				return true;
			}
			const TSharedRef<FJsonObject> ReportSummary = GetJsonObject(SectionReport, TEXT("motion_summary"));
			const int32 NumWarnings = GetNumJsonEntries(SectionReport, TEXT("motion_warnings"));
			const TSharedPtr<FJsonObject> Summary = ParseJson(Subsystem->GetGeneratedMotionSummary(Section));
			if (State->Phase == 0)
			{
				// 31 frames of 5 cm at 30 frames per second run at 150 cm/s for one second, with the feet carried along the whole way.
				const TSharedPtr<FJsonObject> Glide = FindJsonEntry(SectionReport, TEXT("motion_warnings"), TEXT("code"), TEXT("AnimGenOffline.PossibleGlide"));
				TestEqual(TEXT("The report has one motion warning"), NumWarnings, 1);
				TestTrue(TEXT("The glide warning covers the run with its speed, the foot speed ratios and no steps"), Glide.IsValid()
					&& !GetJsonBool(Glide, TEXT("blocks_generation"), true) && GetJsonNumber(Glide, TEXT("seconds")) >= 1.0
					&& FMath::IsNearlyEqual(GetJsonNumber(Glide, TEXT("average_speed")), 150.0, 1.0)
					&& FMath::IsNearlyEqual(GetJsonNumber(Glide, TEXT("left_foot_speed_ratio")), 1.0, 0.01)
					&& FMath::IsNearlyEqual(GetJsonNumber(Glide, TEXT("right_foot_speed_ratio")), 1.0, 0.01)
					&& GetJsonNumber(Glide, TEXT("step_count")) == 0.0
					&& GetJsonNumber(Glide, TEXT("start_frame")) == GetJsonNumber(Summary, TEXT("start_frame"))
					&& GetJsonNumber(Glide, TEXT("end_frame")) == GetJsonNumber(Summary, TEXT("last_frame")));
				TestTrue(TEXT("The summary in the report and the summary call carry the same warning and no steps"),
					GetNumJsonEntries(ReportSummary, TEXT("motion_warnings")) == 1 && GetNumJsonEntries(Summary, TEXT("motion_warnings")) == 1
					&& GetJsonNumber(Summary, TEXT("step_count")) == 0.0);
				TestTrue(TEXT("The summary names the foot bones it read"), GetNumJsonEntries(Summary, TEXT("foot_bones")) == 2);
				const int32 StartFrame = static_cast<int32>(GetJsonNumber(Summary, TEXT("start_frame")));
				const TSharedPtr<FJsonObject> ShortWindow = ParseJson(Subsystem->GetGeneratedMotionSummary(Section, StartFrame, StartFrame + 15));
				TestTrue(TEXT("Half a second of the same glide is too short for a warning"), ShortWindow.IsValid()
					&& GetNumJsonEntries(ShortWindow, TEXT("motion_warnings")) == 0);

				Generator->bTestSteppingFeet = true;
				State->Phase = 1;
				State->Generate(true);
				return false;
			}

			// The same run with feet that plant in turn steps about every fifth of a second and never glides.
			TestEqual(TEXT("A run with planted feet has no motion warning in the report"), NumWarnings, 0);
			TestEqual(TEXT("A run with planted feet has no motion warning in the summary"), GetNumJsonEntries(Summary, TEXT("motion_warnings")), 0);
			TestTrue(TEXT("The steps of both feet are counted"), GetJsonNumber(Summary, TEXT("step_count")) >= 4.0
				&& GetJsonNumber(ReportSummary, TEXT("step_count")) == GetJsonNumber(Summary, TEXT("step_count")));
			return true;
		}));
	return true;
}

#endif
