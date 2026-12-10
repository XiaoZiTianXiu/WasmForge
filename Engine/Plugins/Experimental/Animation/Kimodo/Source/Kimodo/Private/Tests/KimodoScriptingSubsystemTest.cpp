// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KimodoScriptingSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineGenerationJobData.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "AnimGenOfflineScriptingSubsystem.h"
#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Channels/MovieSceneChannelData.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "ISequencer.h"
#include "KimodoPoseGenerator.h"
#include "KimodoPoseGeneratorEditor.h"
#include "KimodoSettings.h"
#include "LevelSequence.h"
#include "Math/Range.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FrameNumber.h"
#include "Misc/FileHelper.h"
#include "Misc/FrameRate.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "Scripting/AnimGenOfflineScriptingUtils.h"
#include "Scripting/KimodoModelStatus.h"
#include "Scripting/KimodoScriptingTestSeams.h"
#include "Templates/Function.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace UE::Kimodo::Tests::Scripting
{
	// One segment of the anim description as GetAnimDescription reports it. EndFrame is the first frame after the segment.
	struct FSegment
	{
		FString Text;
		int32 StartFrame = INDEX_NONE;
		int32 EndFrame = INDEX_NONE;
	};

	// The Kimodo scripting subsystem of the editor, or null when the editor has none.
	UKimodoScriptingSubsystem* FindKimodoScripting()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UKimodoScriptingSubsystem>() : nullptr;
	}

	UAnimGenOfflineScriptingSubsystem* FindAnimGenOfflineScripting()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UAnimGenOfflineScriptingSubsystem>() : nullptr;
	}

	// Closes a test sequence and drops the undo steps of the test, so a later undo check cannot pass on a step left behind.
	void CloseTestSequence(UE::AnimGenOffline::Tests::FAnimGenOfflineTestLevelSequence& Sequence)
	{
		Sequence.Close();
		if (GEditor)
		{
			GEditor->ResetTransaction(FText::FromString(TEXT("Kimodo scripting test teardown")));
		}
	}

	TSharedPtr<FJsonObject> ParseJson(const FString& Text)
	{
		FString Error;
		return UE::AnimGenOffline::Scripting::ParseJsonObject(Text, Error);
	}

	FString GetString(const TSharedPtr<FJsonObject>& Object, const TCHAR* FieldName)
	{
		FString Value;
		if (Object.IsValid())
		{
			Object->TryGetStringField(FieldName, Value);
		}
		return Value;
	}

	// The object held by a field, or null when the field is missing or holds something else, such as JSON null.
	TSharedPtr<FJsonObject> GetObject(const TSharedPtr<FJsonObject>& Object, const TCHAR* FieldName)
	{
		const TSharedPtr<FJsonObject>* Value = nullptr;
		if (!Object.IsValid() || !Object->TryGetObjectField(FieldName, Value) || !Value)
		{
			return nullptr;
		}
		return *Value;
	}

	int32 GetArrayNum(const TSharedPtr<FJsonObject>& Object, const TCHAR* FieldName)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Object.IsValid() || !Object->TryGetArrayField(FieldName, Values) || !Values)
		{
			return INDEX_NONE;
		}
		return Values->Num();
	}

	void ReadSegments(const TSharedPtr<FJsonObject>& Description, TArray<FSegment>& OutSegments)
	{
		OutSegments.Reset();
		const TArray<TSharedPtr<FJsonValue>>* SegmentValues = nullptr;
		if (!Description.IsValid() || !Description->TryGetArrayField(TEXT("segments"), SegmentValues) || !SegmentValues)
		{
			return;
		}
		OutSegments.Reserve(SegmentValues->Num());
		for (const TSharedPtr<FJsonValue>& SegmentValue : *SegmentValues)
		{
			const TSharedPtr<FJsonObject>* SegmentObject = nullptr;
			if (!SegmentValue.IsValid() || !SegmentValue->TryGetObject(SegmentObject) || !SegmentObject || !SegmentObject->IsValid())
			{
				continue;
			}
			FSegment& Segment = OutSegments.AddDefaulted_GetRef();
			(*SegmentObject)->TryGetStringField(TEXT("text"), Segment.Text);
			(*SegmentObject)->TryGetNumberField(TEXT("start_frame"), Segment.StartFrame);
			(*SegmentObject)->TryGetNumberField(TEXT("end_frame"), Segment.EndFrame);
		}
	}

	// Whether the warnings of a GetAnimDescription result hold the given code.
	bool HasWarningCode(const TSharedPtr<FJsonObject>& Description, const TCHAR* Code)
	{
		const TArray<TSharedPtr<FJsonValue>>* WarningValues = nullptr;
		if (!Description.IsValid() || !Description->TryGetArrayField(TEXT("warnings"), WarningValues) || !WarningValues)
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& WarningValue : *WarningValues)
		{
			const TSharedPtr<FJsonObject>* WarningObject = nullptr;
			FString WarningCode;
			if (WarningValue.IsValid() && WarningValue->TryGetObject(WarningObject) && WarningObject && WarningObject->IsValid()
				&& (*WarningObject)->TryGetStringField(TEXT("code"), WarningCode) && WarningCode == Code)
			{
				return true;
			}
		}
		return false;
	}

	// The entry of an array of JSON objects whose field KeyName holds KeyValue, or null when there is none.
	TSharedPtr<FJsonObject> FindEntry(const TSharedPtr<FJsonObject>& Object, const TCHAR* ArrayName, const TCHAR* KeyName, const FString& KeyValue)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Object.IsValid() || !Object->TryGetArrayField(ArrayName, Values) || !Values)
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

	// Whether a bool field of an object is true. A missing field or a null object reads as bDefault.
	bool GetBool(const TSharedPtr<FJsonObject>& Object, const TCHAR* FieldName, bool bDefault)
	{
		bool bValue = bDefault;
		return Object.IsValid() && Object->TryGetBoolField(FieldName, bValue) ? bValue : bDefault;
	}

	// The number a field of an object holds, or minus one when the field is missing.
	double GetNumber(const TSharedPtr<FJsonObject>& Object, const TCHAR* FieldName)
	{
		double Value = -1.0;
		if (Object.IsValid())
		{
			Object->TryGetNumberField(FieldName, Value);
		}
		return Value;
	}

	// A running Kimodo worker that reports the given model state and detail flags.
	FAnimGenOfflineWorkerStatus MakeRunningWorkerStatus(EAnimGenOfflineWorkerModelState ModelState, int32 DetailFlags)
	{
		FAnimGenOfflineWorkerStatus WorkerStatus;
		WorkerStatus.GeneratorClass = UKimodoPoseGenerator::StaticClass();
		WorkerStatus.GeneratorDisplayName = TEXT("Kimodo");
		WorkerStatus.Status = TEXT("idle");
		WorkerStatus.bIsRunning = true;
		WorkerStatus.ModelState = ModelState;
		WorkerStatus.ModelDetailFlags = DetailFlags;
		return WorkerStatus;
	}

	// What a test hands to the Kimodo tools in place of the editor: settings and a config file of its own, a Kimodo worker
	// that only exists as a status, and a shutdown that is counted. Nothing of the editor session is touched.
	struct FToolsFixture
	{
		explicit FToolsFixture(const TCHAR* ConfigName)
			: Settings(NewObject<UKimodoSettings>(GetTransientPackage()))
			, ConfigFilename(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / ConfigName))
		{
			// A new settings object starts as a copy of the user settings. The token must not travel into a file a test writes.
			if (UKimodoSettings* TestSettings = Settings.Get())
			{
				TestSettings->HuggingFaceToken.Reset();
				TestSettings->ModelPlacement = EKimodoModelPlacement::Gpu;
				TestSettings->TextEncoderPlacement = EKimodoTextEncoderPlacement::Cpu;
				TestSettings->TextEncoderPrecision = EKimodoTextEncoderPrecision::Nf4;
				TestSettings->bUnloadModelWhenIdle = true;
				TestSettings->IdleUnloadMinutes = 15;
			}
			IFileManager::Get().Delete(*ConfigFilename);
			StartWorker(false);

			Overrides.Settings = Settings.Get();
			Overrides.SettingsConfigFilename = ConfigFilename;
			Overrides.ShutdownWorkers = [this]()
				{
					++NumShutdowns;
					if (OnShutdown)
					{
						OnShutdown();
					}
					Worker.bIsExiting = bWorkerExitsSlowly && Worker.bIsRunning;
					Worker.bIsRunning = Worker.bIsExiting;
					Worker.bIsGenerating = false;
				};
			Overrides.GatherWorkerStatuses = [this](TArray<FAnimGenOfflineWorkerStatus>& OutStatuses)
				{
					if (IsGenerating)
					{
						Worker.bIsGenerating = IsGenerating();
					}
					OutStatuses.Add(Worker);
				};

			// A request that generates nothing is recorded and answered here. A model load that succeeds leaves a loaded model.
			Overrides.RunWorkerControlRequest = [this](const FAnimGenOfflineInferenceInput& Input, double TimeoutSeconds, bool bLaunchWorker,
				FAnimGenOfflineWorkerControlResult& OutResult, FString& OutError)
				{
					++NumControlRequests;
					LastControlRequestKind = Input.StringParams.FindRef(TEXT("request_kind"));
					LastControlDevice = Input.StringParams.FindRef(TEXT("kimodo_device"));
					LastControlIdleSeconds = Input.FloatParams.FindRef(TEXT("idle_unload_seconds"));
					LastControlTimeoutSeconds = TimeoutSeconds;
					bLastControlLaunchesWorker = bLaunchWorker;
					OutResult = FAnimGenOfflineWorkerControlResult();
					OutResult.bSent = bLaunchWorker || Worker.bIsRunning;
					OutResult.bFinished = OutResult.bSent && bControlRequestFinishes;
					OutResult.bSucceeded = OutResult.bFinished && ControlRequestError.IsEmpty();
					OutResult.ResultCode = OutResult.bSucceeded ? 0 : -1;
					OutResult.ErrorMessage = ControlRequestError;
					if (OutResult.bSucceeded && LastControlRequestKind == TEXT("load_model"))
					{
						Worker = MakeRunningWorkerStatus(EAnimGenOfflineWorkerModelState::Loaded, 19);
					}
					return true;
				};
		}

		~FToolsFixture()
		{
			if (GConfig)
			{
				GConfig->UnloadFile(ConfigFilename);
			}
			IFileManager::Get().Delete(*ConfigFilename);
		}

		FToolsFixture(const FToolsFixture&) = delete;
		FToolsFixture& operator=(const FToolsFixture&) = delete;

		// Puts a running worker with a loaded model in place, and says whether a generation is queued or running.
		void StartWorker(bool bIsGenerating)
		{
			Worker = MakeRunningWorkerStatus(EAnimGenOfflineWorkerModelState::Loaded, 19);
			Worker.bIsGenerating = bIsGenerating;
			NumShutdowns = 0;
		}

		// The text of the config file the tools saved the settings to, or an empty text when nothing was saved.
		FString ReadConfigFile() const
		{
			FString Text;
			FFileHelper::LoadFileToString(Text, *ConfigFilename);
			return Text;
		}

		TStrongObjectPtr<UKimodoSettings> Settings;
		FString ConfigFilename;
		FAnimGenOfflineWorkerStatus Worker;
		UE::Kimodo::Scripting::FTestOverrides Overrides;

		// Runs when the tools ask for the shutdown, before the worker status changes.
		TFunction<void()> OnShutdown;

		// When set, decides whether a generation is queued or running in place of the flag of the worker status.
		TFunction<bool()> IsGenerating;

		int32 NumShutdowns = 0;
		bool bWorkerExitsSlowly = false;

		// What the last request that generates nothing carried, how many there were, and how the next one ends.
		int32 NumControlRequests = 0;
		FString LastControlRequestKind;
		FString LastControlDevice;
		float LastControlIdleSeconds = -1.0f;
		double LastControlTimeoutSeconds = -1.0;
		bool bLastControlLaunchesWorker = false;
		bool bControlRequestFinishes = true;
		FString ControlRequestError;
	};

	// Whether one of the effects of a settings result contains the text.
	bool HasEffect(const TSharedPtr<FJsonObject>& Result, const TCHAR* Text)
	{
		const TArray<TSharedPtr<FJsonValue>>* Effects = nullptr;
		if (!Result.IsValid() || !Result->TryGetArrayField(TEXT("effects"), Effects) || !Effects)
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Effect : *Effects)
		{
			if (Effect.IsValid() && Effect->AsString().Contains(Text))
			{
				return true;
			}
		}
		return false;
	}

	// The warning of a section that has the given code and names the given channel, or null.
	const FAnimGenOfflineGenerationWarning* FindWarning(const UAnimGenOfflineGeneratorSection& Section, const TCHAR* Code, FName ChannelName)
	{
		const FName CodeName(Code);
		for (const FAnimGenOfflineGenerationWarning& Warning : Section.GetGenerationWarnings())
		{
			if (Warning.Code == CodeName && Warning.ChannelName == ChannelName)
			{
				return &Warning;
			}
		}
		return nullptr;
	}

	// Replaces the keys of a target channel by the given number of keys, one tick apart from FirstTick.
	void SetNumTargetKeys(FMovieSceneAudioTriggerChannel* Channel, int32 NumKeys, FFrameNumber FirstTick)
	{
		if (!Channel)
		{
			return;
		}
		Channel->Reset();
		TMovieSceneChannelData<bool> ChannelData = Channel->GetData();
		for (int32 KeyIndex = 0; KeyIndex < NumKeys; ++KeyIndex)
		{
			ChannelData.AddKey(FirstTick + KeyIndex, true);
		}
	}
}

// 1. Setup: check that ListPoseGeneratorClasses names the Kimodo agent skill and guide, reports description and key support and the Neutral Locomotion default, then open a test sequence at 30 fps and add a Kimodo character through AddCharacter with a five second section.
// 2. Verify GetAnimDescription of the new section: supported with keys, default source and text, the AnimDescriptionOverride property, the keys channel, one 150 frame segment and no keys, and that DescribeSection lists the channel and the support.
// 3. SetAnimDescription and verify the text is stored on the generator and in its property as the single segment.
// 4. SetAnimDescriptionKeys at frames 90 and 0 and verify the text is cleared, two segments split at frame 90, and GatherInputs sends both descriptions as 90 and 60 model frames.
// 5. Key 15 and 25 second sections in several layouts, including later sections at 24 and 60 display fps, and verify segments over ten seconds split into equal automatic parts with no Kimodo.AnimationTooLong warning, and that the parts report auto_split with a null source_key_index.
// 6. Verify a text over keys reports keys_ignored and AnimGenOffline.AnimDescriptionKeysIgnored, and that empty keys and an empty text return to the default source.
// 7. Verify eight variations over 40 seconds raise Kimodo.VariationsReduced, 200 seconds and 4097 model frames raise Kimodo.SectionTooLong, and exactly 4096 model frames do not.
// 8. Verify a stored target pose raises Kimodo.TargetsWithoutPostProcessing only while post processing is off, then clear the target pose data.
// 9. Cleanup: close the sequence and reset the transaction buffer on scope exit.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoScriptingAnimDescriptionTest, "Animation.AnimGenOffline.Kimodo.Scripting.AnimDescription",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoScriptingAnimDescriptionTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::Kimodo::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* AnimGenOffline = FindAnimGenOfflineScripting();
	if (!TestNotNull(TEXT("The AnimGenOffline scripting subsystem exists"), AnimGenOffline) || !AnimGenOffline)
	{
		return false;
	}

	// The generic class list names the agent skill and the guide this plugin registered, and what the generator does with a description.
	const TSharedPtr<FJsonObject> ClassEntry = FindEntry(ParseJson(AnimGenOffline->ListPoseGeneratorClasses()), TEXT("pose_generator_classes"),
		TEXT("class_path"), UKimodoPoseGenerator::StaticClass()->GetPathName());
	TestEqual(TEXT("ListPoseGeneratorClasses names the Kimodo agent skill"), GetString(ClassEntry, TEXT("agent_skill")),
		FString(TEXT("/Kimodo/Python/kimodo_toolset/skills/kimodo_PY.KimodoSkill")));
	TestEqual(TEXT("ListPoseGeneratorClasses names the Kimodo guide"), GetString(ClassEntry, TEXT("agent_guide")),
		FString(TEXT("Experimental/Animation/Kimodo/Content/Python/kimodo_toolset/KimodoPythonGuide.md")));
	TestTrue(TEXT("ListPoseGeneratorClasses reports that Kimodo takes an anim description and can key it"),
		GetBool(ClassEntry, TEXT("supports_anim_description"), false) && GetBool(ClassEntry, TEXT("supports_anim_description_keys"), false));
	TestEqual(TEXT("ListPoseGeneratorClasses reports the default anim description"), GetString(ClassEntry, TEXT("default_anim_description")),
		FString(TEXT("Neutral Locomotion")));

	FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_KimodoScriptingAnimDescription"));
	if (!TestTrue(TEXT("The test level sequence is open in Sequencer"), Sequence.IsOpen()))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		UE::Kimodo::Tests::Scripting::CloseTestSequence(Sequence);
	};
	UMovieScene* MovieScene = Sequence.GetMovieScene();
	if (!TestNotNull(TEXT("The sequence has a movie scene"), MovieScene) || !MovieScene)
	{
		return false;
	}
	MovieScene->SetDisplayRate(FFrameRate(30, 1));
	UAnimGenOfflineGeneratorSection* Section = AnimGenOffline->AddCharacter(
		Sequence.GetLevelSequence(), nullptr, UKimodoPoseGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Disabled,
		EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr);
	UKimodoPoseGenerator* Generator = Section ? Cast<UKimodoPoseGenerator>(Section->GetPoseGenerator()) : nullptr;
	if (!TestNotNull(TEXT("AddCharacter returns a section"), Section) || !Section
		|| !TestNotNull(TEXT("The section has a Kimodo pose generator"), Generator) || !Generator)
	{
		return false;
	}

	// Five seconds from frame 0, which is 150 frames at the display rate and at the model rate.
	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), TickResolution.AsFrameNumber(5.0)));

	TArray<FSegment> Segments;
	TSharedPtr<FJsonObject> Description = ParseJson(AnimGenOffline->GetAnimDescription(Section));
	if (!TestTrue(TEXT("GetAnimDescription returns a JSON object"), Description.IsValid()))
	{
		return false;
	}
	ReadSegments(Description, Segments);
	const FString KeysChannelName = UKimodoPoseGenerator::GetAnimDescriptionChannelName().ToString();
	TestTrue(TEXT("Kimodo takes an anim description and can key it"),
		GetBool(Description, TEXT("supported"), false) && GetBool(Description, TEXT("supports_keys"), false));
	TestEqual(TEXT("A new section uses the default description"), GetString(Description, TEXT("source")), FString(TEXT("default")));
	TestEqual(TEXT("The default description is Neutral Locomotion"), GetString(Description, TEXT("default_text")), FString(TEXT("Neutral Locomotion")));
	TestEqual(TEXT("The text is stored in the Anim Description Override property"), GetString(Description, TEXT("text_property")),
		FString(TEXT("AnimDescriptionOverride")));
	TestEqual(TEXT("The keys are on the Anim Description channel"), GetString(Description, TEXT("keys_channel")), KeysChannelName);
	TestTrue(TEXT("The default description is one segment over the whole section"), Segments.Num() == 1 && Segments[0].StartFrame == 0
		&& Segments[0].EndFrame == 150 && Segments[0].Text == TEXT("Neutral Locomotion"));
	TestEqual(TEXT("A new section has no description keys"), GetArrayNum(Description, TEXT("keys")), 0);

	const TSharedPtr<FJsonObject> SectionDescription = ParseJson(AnimGenOffline->DescribeSection(Section));
	TestTrue(TEXT("DescribeSection lists the keys channel the section registers for the generator"),
		FindEntry(SectionDescription, TEXT("channels"), TEXT("name"), KeysChannelName).IsValid());
	TestTrue(TEXT("DescribeSection reports the anim description as supported"),
		GetBool(GetObject(SectionDescription, TEXT("pose_generator")), TEXT("supports_anim_description"), false));

	// One text for the whole section is the value of the property the details panel shows.
	Description = ParseJson(AnimGenOffline->SetAnimDescription(Section, TEXT("A person walks forward.")));
	ReadSegments(Description, Segments);
	TestEqual(TEXT("SetAnimDescription reports the text as the source"), GetString(Description, TEXT("source")), FString(TEXT("text")));
	TestEqual(TEXT("SetAnimDescription stores the text on the generator"), Generator->GetAnimDescription(), FString(TEXT("A person walks forward.")));
	TestEqual(TEXT("The text is the value of the generator property"),
		GetString(GetObject(ParseJson(AnimGenOffline->GetPoseGeneratorProperties(Section)), TEXT("properties")), TEXT("AnimDescriptionOverride")),
		FString(TEXT("A person walks forward.")));
	TestTrue(TEXT("The text is the single segment"), Segments.Num() == 1 && Segments[0].Text == TEXT("A person walks forward.")
		&& Segments[0].StartFrame == 0 && Segments[0].EndFrame == 150);

	// Keys given out of order. They clear the text and split the section at frame 90.
	Description = ParseJson(AnimGenOffline->SetAnimDescriptionKeys(Section, {90, 0}, {TEXT("A person jumps."), TEXT("A zombie walks forward.")}));
	ReadSegments(Description, Segments);
	TestEqual(TEXT("SetAnimDescriptionKeys reports the keys as the source"), GetString(Description, TEXT("source")), FString(TEXT("keys")));
	TestTrue(TEXT("SetAnimDescriptionKeys clears the text that would hide the keys"), Generator->GetAnimDescription().IsEmpty());
	TestEqual(TEXT("Both keys are stored"), GetArrayNum(Description, TEXT("keys")), 2);
	if (TestEqual(TEXT("Two keys give two segments"), Segments.Num(), 2))
	{
		TestTrue(TEXT("The first segment runs up to the second key"), Segments[0].Text == TEXT("A zombie walks forward.")
			&& Segments[0].StartFrame == 0 && Segments[0].EndFrame == 90);
		TestTrue(TEXT("The second segment runs to the section end"), Segments[1].Text == TEXT("A person jumps.")
			&& Segments[1].StartFrame == 90 && Segments[1].EndFrame == 150);
	}

	// The keyed switch reaches the inputs of a generation as two segments of 90 and 60 model frames.
	Generator->SetMovementSource(EAnimGenOfflineMovementSource::GeneratedAnimation);
	const TStrongObjectPtr<UKimodoPoseGeneratorEditor> EditorStorage(UKimodoPoseGeneratorEditor::MakeInstance(GetTransientPackage()));
	UKimodoPoseGeneratorEditor* Editor = EditorStorage.Get();
	const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
	if (!TestNotNull(TEXT("A Kimodo generator editor can be created"), Editor) || !Editor
		|| !TestTrue(TEXT("The test sequence has a Sequencer"), Sequencer.IsValid()) || !Sequencer.IsValid())
	{
		return false;
	}
	Editor->SetPoseGenerator(Generator);
	Editor->Init();
	const USkeletalMesh* GenerationMesh = Editor->GetGenerationSkeletalMesh();
	if (!TestNotNull(TEXT("The Kimodo generation mesh is available"), GenerationMesh) || !GenerationMesh)
	{
		return false;
	}
	FAnimGenOfflineInferenceInput Input;
	if (TestTrue(TEXT("The section gathers its generation inputs"),
		Editor->GatherInputs(*Section, GenerationMesh->GetRefSkeleton(), *Sequencer, Input, false)))
	{
		TestTrue(TEXT("The keyed descriptions reach the generation inputs"),
			Input.StringArrayParams.FindRef(TEXT("segment_descriptions")) == TArray<FString>{TEXT("A zombie walks forward."), TEXT("A person jumps.")});
		TestTrue(TEXT("The segment lengths reach the generation inputs"),
			Input.IntArrayParams.FindRef(TEXT("segment_num_frames")) == TArray<int32>{90, 60});
	}

	// The length warning counts the frames of each keyed segment, not of the whole section. 25 seconds are 750 model frames.
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), TickResolution.AsFrameNumber(25.0)));
	Description = ParseJson(AnimGenOffline->SetAnimDescriptionKeys(Section, {0, 300, 600},
		{TEXT("A person walks."), TEXT("A person runs."), TEXT("A person jumps.")}));
	TestFalse(TEXT("Segments of at most ten seconds are not too long"), HasWarningCode(Description, TEXT("Kimodo.AnimationTooLong")));
	Description = ParseJson(AnimGenOffline->SetAnimDescriptionKeys(Section, {0, 450}, {TEXT("A person walks."), TEXT("A person runs.")}));
	TestFalse(TEXT("A segment longer than ten seconds is split instead of announced"), HasWarningCode(Description, TEXT("Kimodo.AnimationTooLong")));
	TestFalse(TEXT("Keys the generator uses are not reported as ignored"), GetBool(Description, TEXT("keys_ignored"), true));

	// The same text keyed every ten seconds: each key starts its own segment, so no segment is longer than ten seconds.
	const auto GatherSegmentInputs = [Editor, Section, GenerationMesh, &Sequencer](TArray<FString>& OutTexts, TArray<int32>& OutNumFrames)
		{
			FAnimGenOfflineInferenceInput SegmentInput;
			const bool bGathered = Editor->GatherInputs(*Section, GenerationMesh->GetRefSkeleton(), *Sequencer, SegmentInput, false);
			OutTexts = SegmentInput.StringArrayParams.FindRef(TEXT("segment_descriptions"));
			OutNumFrames = SegmentInput.IntArrayParams.FindRef(TEXT("segment_num_frames"));
			return bGathered;
		};
	const FString WalkText(TEXT("A person walks forward."));
	TArray<FString> InputTexts;
	TArray<int32> InputNumFrames;
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), TickResolution.AsFrameNumber(15.0)));
	Description = ParseJson(AnimGenOffline->SetAnimDescriptionKeys(Section, {0, 300}, {WalkText, WalkText}));
	ReadSegments(Description, Segments);
	TestTrue(TEXT("Keys at 0 and 10 seconds with the same text give two segments"), Segments.Num() == 2 && Segments[0].EndFrame == 300
		&& Segments[1].StartFrame == 300 && Segments[1].Text == WalkText);
	TestFalse(TEXT("The setter result of a 15 second walk keyed every ten seconds has no length warning"), HasWarningCode(Description, TEXT("Kimodo.AnimationTooLong")));
	TestFalse(TEXT("The status of a 15 second walk keyed every ten seconds has no length warning"),
		HasWarningCode(ParseJson(AnimGenOffline->GetGenerationStatus(Section)), TEXT("Kimodo.AnimationTooLong")));
	TestTrue(TEXT("The worker gets the repeated text unchanged as segments of 300 and 150 model frames"), GatherSegmentInputs(InputTexts, InputNumFrames)
		&& InputTexts == TArray<FString>{WalkText, WalkText} && InputNumFrames == TArray<int32>{300, 150});

	// One key at 10 seconds alone extends back to the section start, and its 15 seconds split in two automatic parts of 7.5 seconds.
	Description = ParseJson(AnimGenOffline->SetAnimDescriptionKeys(Section, {300}, {WalkText}));
	TestTrue(TEXT("A single key at 10 seconds gives two automatic parts of 225 model frames"), GatherSegmentInputs(InputTexts, InputNumFrames)
		&& InputNumFrames == TArray<int32>{225, 225});
	TestFalse(TEXT("A single key at 10 seconds raises no length warning"), HasWarningCode(Description, TEXT("Kimodo.AnimationTooLong")));

	// One text over 15 seconds splits the same way, and the scripts see the parts as automatic with no source key.
	Description = ParseJson(AnimGenOffline->SetAnimDescription(Section, WalkText));
	TestTrue(TEXT("One text over 15 seconds gives two automatic parts of 225 model frames"), GatherSegmentInputs(InputTexts, InputNumFrames)
		&& InputTexts == TArray<FString>{WalkText, WalkText} && InputNumFrames == TArray<int32>{225, 225});
	TestFalse(TEXT("One text over 15 seconds raises no length warning"), HasWarningCode(Description, TEXT("Kimodo.AnimationTooLong")));
	const TArray<TSharedPtr<FJsonValue>>* SplitSegmentValues = nullptr;
	const TSharedPtr<FJsonObject>* FirstPart = nullptr;
	TestTrue(TEXT("The scripts report the parts as an automatic split of one text"), Description.IsValid()
		&& Description->TryGetArrayField(TEXT("segments"), SplitSegmentValues) && SplitSegmentValues && SplitSegmentValues->Num() == 2
		&& (*SplitSegmentValues)[0].IsValid() && (*SplitSegmentValues)[0]->TryGetObject(FirstPart) && FirstPart && FirstPart->IsValid()
		&& (*FirstPart)->GetBoolField(TEXT("auto_split")) && (*FirstPart)->HasTypedField<EJson::Null>(TEXT("source_key_index")));
	AnimGenOffline->SetAnimDescription(Section, FString());

	// Keys at 0 and 12 seconds over 25 seconds: each of their segments splits in halves of 6 and 6.5 seconds.
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), TickResolution.AsFrameNumber(25.0)));
	Description = ParseJson(AnimGenOffline->SetAnimDescriptionKeys(Section, {0, 360}, {WalkText, TEXT("A person runs forward.")}));
	TestTrue(TEXT("Keys at 0 and 12 seconds over 25 seconds give parts of 180, 180, 195 and 195 model frames"), GatherSegmentInputs(InputTexts, InputNumFrames)
		&& InputNumFrames == TArray<int32>{180, 180, 195, 195});

	// Keys at 0, 10 and 20 seconds over 25 seconds give three segments and no warning.
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), TickResolution.AsFrameNumber(25.0)));
	Description = ParseJson(AnimGenOffline->SetAnimDescriptionKeys(Section, {0, 300, 600}, {WalkText, WalkText, WalkText}));
	TestFalse(TEXT("A 25 second walk keyed every ten seconds has no length warning"), HasWarningCode(Description, TEXT("Kimodo.AnimationTooLong")));
	TestTrue(TEXT("A 25 second walk keyed every ten seconds gives segments of 300, 300 and 150 model frames"), GatherSegmentInputs(InputTexts, InputNumFrames)
		&& InputTexts.Num() == 3 && InputNumFrames == TArray<int32>{300, 300, 150});

	// A key on the first frame of a section that starts later, at 24 and at 60 display frames per second, lands on model frame 0,
	// and a key exactly ten seconds later gives a segment of exactly 300 model frames.
	for (const int32 DisplayRate : {24, 60})
	{
		MovieScene->SetDisplayRate(FFrameRate(DisplayRate, 1));
		const FFrameNumber LateStartTick = TickResolution.AsFrameNumber(2.5);
		Section->SetRange(TRange<FFrameNumber>(LateStartTick, LateStartTick + TickResolution.AsFrameNumber(15.0)));
		const int32 FirstDisplayFrame = FMath::RoundToInt32(2.5 * DisplayRate);
		Description = ParseJson(AnimGenOffline->SetAnimDescriptionKeys(Section, {FirstDisplayFrame, FirstDisplayFrame + 10 * DisplayRate}, {WalkText, WalkText}));
		TestTrue(*FString::Printf(TEXT("At %d frames per second a later section keyed every ten seconds gives 300 and 150 model frames"), DisplayRate),
			GatherSegmentInputs(InputTexts, InputNumFrames) && InputNumFrames == TArray<int32>{300, 150});
		TestFalse(*FString::Printf(TEXT("At %d frames per second the later section has no length warning"), DisplayRate),
			HasWarningCode(Description, TEXT("Kimodo.AnimationTooLong")));
	}
	MovieScene->SetDisplayRate(FFrameRate(30, 1));
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), TickResolution.AsFrameNumber(25.0)));
	Description = ParseJson(AnimGenOffline->SetAnimDescriptionKeys(Section, {0, 450}, {TEXT("A person walks."), TEXT("A person runs.")}));
	TestTrue(TEXT("A first segment of 15 seconds splits in two automatic parts before the 10 second one"), GatherSegmentInputs(InputTexts, InputNumFrames)
		&& InputNumFrames == TArray<int32>{225, 225, 300});

	// A text hides the keys. The result says so and carries the notice of the generic functions.
	Description = ParseJson(AnimGenOffline->SetAnimDescription(Section, TEXT("A person walks forward.")));
	TestTrue(TEXT("Keys under a text are reported as ignored"), GetBool(Description, TEXT("keys_ignored"), false));
	TestTrue(TEXT("Ignored keys raise the notice of the generic functions"),
		HasWarningCode(Description, TEXT("AnimGenOffline.AnimDescriptionKeysIgnored")));
	TestFalse(TEXT("One text over 25 seconds is split in parts that are not too long"), HasWarningCode(Description, TEXT("Kimodo.AnimationTooLong")));

	// Empty arrays remove every key and an empty text clears the text, which leaves the default.
	Description = ParseJson(AnimGenOffline->SetAnimDescriptionKeys(Section, {}, {}));
	TestEqual(TEXT("Empty arrays remove all keys"), GetArrayNum(Description, TEXT("keys")), 0);
	Description = ParseJson(AnimGenOffline->SetAnimDescription(Section, FString()));
	TestEqual(TEXT("Without text and keys the default applies again"), GetString(Description, TEXT("source")), FString(TEXT("default")));

	// The warnings of the generator reach the result with their codes: more variations than fit and a section above the frame budget.
	Generator->SetNumVariations(8);
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), TickResolution.AsFrameNumber(40.0)));
	Description = ParseJson(AnimGenOffline->GetAnimDescription(Section));
	TestTrue(TEXT("Variations that exceed the frame budget are announced"), HasWarningCode(Description, TEXT("Kimodo.VariationsReduced")));
	TestFalse(TEXT("A section inside the frame budget is not too long"), HasWarningCode(Description, TEXT("Kimodo.SectionTooLong")));
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), TickResolution.AsFrameNumber(200.0)));
	Description = ParseJson(AnimGenOffline->GetAnimDescription(Section));
	TestTrue(TEXT("A section above the frame budget is announced"), HasWarningCode(Description, TEXT("Kimodo.SectionTooLong")));

	// A section of exactly the frame budget still generates, one model frame more does not.
	const FFrameRate ModelFrameRate = Generator->GetModelFrameRate();
	const FFrameNumber BudgetEndTick = FFrameRate::TransformTime(FFrameTime(FFrameNumber(4096)), ModelFrameRate, TickResolution).RoundToFrame();
	const FFrameNumber OverBudgetEndTick = FFrameRate::TransformTime(FFrameTime(FFrameNumber(4097)), ModelFrameRate, TickResolution).RoundToFrame();
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), BudgetEndTick));
	Description = ParseJson(AnimGenOffline->GetAnimDescription(Section));
	TestEqual(TEXT("The section holds the whole frame budget"), GetNumber(Description, TEXT("num_model_frames")), 4096.0);
	TestFalse(TEXT("A section of 4096 frames is not too long"), HasWarningCode(Description, TEXT("Kimodo.SectionTooLong")));
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), OverBudgetEndTick));
	Description = ParseJson(AnimGenOffline->GetAnimDescription(Section));
	TestTrue(TEXT("A section of 4097 frames is too long"), HasWarningCode(Description, TEXT("Kimodo.SectionTooLong")));

	// Post processing is what pins target poses, so stored target poses without it are announced.
	Generator->SetNumVariations(1);
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), TickResolution.AsFrameNumber(5.0)));
	FAnimGenOfflineTargetPoseData TargetPoseData;
	TargetPoseData.PoseKeyframes.AddDefaulted();
	Section->SetTargetPoseData(MoveTemp(TargetPoseData));
	Generator->SetQualityMode(EAnimGenOfflineQualityMode::Override);
	Generator->SetPostProcessing(false);
	Description = ParseJson(AnimGenOffline->GetAnimDescription(Section));
	TestTrue(TEXT("Target poses without post processing are announced"), HasWarningCode(Description, TEXT("Kimodo.TargetsWithoutPostProcessing")));
	Generator->SetPostProcessing(true);
	Description = ParseJson(AnimGenOffline->GetAnimDescription(Section));
	TestFalse(TEXT("Target poses with post processing are not announced"), HasWarningCode(Description, TEXT("Kimodo.TargetsWithoutPostProcessing")));
	Section->ClearTargetPoseData();
	return true;
}

// 1. Setup: put an FToolsFixture in place through FScopedTestOverrides, with its own settings object without a token, a config file under Saved/Automation and a worker that only exists as a status.
// 2. Verify GetSettings returns the settings group keyed by property name without the token, the configured devices and the info group, reports hugging_face_token_set, describes ModelPlacement with its display name and enum values, and describes the token as a secret.
// 3. Put a marker token in memory and verify GetSettings and GetModelStatus never contain it, it reads as set, token values are refused flat, grouped and in another case without changing it, and an empty token reads as not set.
// 4. Send invalid JSON, an empty object, an unknown name, a wrong type, an unknown enum name, a value next to the settings object and a 300 character name, and verify each raises its expected script error, with the long name cut to 120 characters.
// 5. Verify the refused calls changed no setting, asked for no shutdown and saved no config file.
// 6. Send a value equal to the current one and verify it is reported unchanged with one effect, stops and cancels nothing, carries the settings and saves nothing.
// 7. Cleanup: the scoped overrides end and the fixture unloads and deletes its config file.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoScriptingSettingsTest, "Animation.AnimGenOffline.Kimodo.Scripting.Settings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoScriptingSettingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Tests::Scripting;

	UKimodoScriptingSubsystem* Kimodo = FindKimodoScripting();
	FToolsFixture Fixture(TEXT("KimodoScriptingSettingsTest.ini"));
	UKimodoSettings* KimodoSettings = Fixture.Settings.Get();
	if (!TestNotNull(TEXT("The Kimodo scripting subsystem exists"), Kimodo) || !Kimodo
		|| !TestNotNull(TEXT("The test settings exist"), KimodoSettings) || !KimodoSettings)
	{
		return false;
	}
	const UE::Kimodo::Scripting::FScopedTestOverrides ScopedOverrides(Fixture.Overrides);

	const FString SettingsText = Kimodo->GetSettings();
	const TSharedPtr<FJsonObject> Settings = ParseJson(SettingsText);
	const TSharedPtr<FJsonObject> Values = GetObject(Settings, TEXT("settings"));
	const TSharedPtr<FJsonObject> Configured = GetObject(Settings, TEXT("configured"));
	const TSharedPtr<FJsonObject> Info = GetObject(Settings, TEXT("info"));
	if (!TestTrue(TEXT("GetSettings returns its groups"), Settings.IsValid() && Values.IsValid() && Configured.IsValid() && Info.IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("The settings are keyed by property name"), Values->HasField(TEXT("ModelPlacement")) && Values->HasField(TEXT("TextEncoderPlacement"))
		&& Values->HasField(TEXT("TextEncoderPrecision")) && Values->HasField(TEXT("bUnloadModelWhenIdle")) && Values->HasField(TEXT("IdleUnloadMinutes")));
	TestFalse(TEXT("The token is no setting value"), Values->HasField(TEXT("HuggingFaceToken")));
	TestTrue(TEXT("The token state is reported"), Settings->HasField(TEXT("hugging_face_token_set")));
	TestTrue(TEXT("The configured devices are named"), Configured->HasField(TEXT("model_device")) && Configured->HasField(TEXT("text_encoder_device"))
		&& Configured->HasField(TEXT("text_encoder_precision")) && Configured->HasField(TEXT("idle_unload_seconds")));
	const TSharedPtr<FJsonObject> PlacementInfo = GetObject(Info, TEXT("ModelPlacement"));
	if (TestTrue(TEXT("Each setting is described"), PlacementInfo.IsValid()))
	{
		TestEqual(TEXT("The description has the UI display name"), GetString(PlacementInfo, TEXT("display_name")), FString(TEXT("Kimodo Model Placement")));
		TestTrue(TEXT("The description lists the enum values"), GetArrayNum(PlacementInfo, TEXT("enum_values")) >= 2);
	}
	const TSharedPtr<FJsonObject> TokenInfo = GetObject(Info, TEXT("HuggingFaceToken"));
	TestTrue(TEXT("The token is described as a secret"), TokenInfo.IsValid() && TokenInfo->HasField(TEXT("is_secret")) && TokenInfo->GetBoolField(TEXT("is_secret"))
		&& TokenInfo->HasField(TEXT("display_name")));

	// A marker token on the test settings. It only lives in memory, nothing below saves while it is set.
	const FString MarkerToken(TEXT("hf_KimodoScriptingTestMarker"));
	KimodoSettings->HuggingFaceToken = MarkerToken;
	const FString SettingsWithToken = Kimodo->GetSettings();
	const TSharedPtr<FJsonObject> ParsedWithToken = ParseJson(SettingsWithToken);
	TestFalse(TEXT("GetSettings never contains the token"), SettingsWithToken.Contains(MarkerToken));
	TestTrue(TEXT("A stored token is reported as set"), ParsedWithToken.IsValid() && ParsedWithToken->GetBoolField(TEXT("hugging_face_token_set")));
	TestFalse(TEXT("GetModelStatus never contains the token"), Kimodo->GetModelStatus().Contains(MarkerToken));

	// Refused input raises a script error, which logs its message and an empty script call stack outside a script.
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("HuggingFaceToken cannot be set by script"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
	TestTrue(TEXT("A token value is refused"), Kimodo->SetSettings(TEXT("{\"HuggingFaceToken\": \"hf_AnotherTestMarker\"}")).IsEmpty());
	TestTrue(TEXT("A token value is refused in the grouped shape and in another case"),
		Kimodo->SetSettings(TEXT("{\"settings\": {\"huggingfacetoken\": \"hf_AnotherTestMarker\", \"IdleUnloadMinutes\": 3}}")).IsEmpty());
	TestTrue(TEXT("A refused token leaves the stored token alone"), KimodoSettings->HuggingFaceToken.Equals(MarkerToken, ESearchCase::CaseSensitive));
	KimodoSettings->HuggingFaceToken.Reset();
	const TSharedPtr<FJsonObject> ParsedWithoutToken = ParseJson(Kimodo->GetSettings());
	TestTrue(TEXT("An empty token is reported as not set"), ParsedWithoutToken.IsValid() && !ParsedWithoutToken->GetBoolField(TEXT("hugging_face_token_set")));

	AddExpectedMessagePlain(TEXT("SetSettings: SettingsJson is invalid"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Text that is no JSON object is refused"), Kimodo->SetSettings(TEXT("not json")).IsEmpty());
	AddExpectedMessagePlain(TEXT("SetSettings: SettingsJson names no setting"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("An empty object is refused"), Kimodo->SetSettings(TEXT("{}")).IsEmpty());
	AddExpectedMessagePlain(TEXT("there is no Kimodo setting named NoSuchKimodoSetting. Valid names: ModelPlacement"), ELogVerbosity::Error,
		EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("An unknown setting is refused"), Kimodo->SetSettings(TEXT("{\"NoSuchKimodoSetting\": 1}")).IsEmpty());
	AddExpectedMessagePlain(TEXT("bUnloadModelWhenIdle expects true or false"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A value of the wrong type is refused"), Kimodo->SetSettings(TEXT("{\"bUnloadModelWhenIdle\": \"yes\"}")).IsEmpty());
	AddExpectedMessagePlain(TEXT("ModelPlacement expects one of the EKimodoModelPlacement values"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("An unknown enum name is refused"), Kimodo->SetSettings(TEXT("{\"ModelPlacement\": \"Tpu\"}")).IsEmpty());

	// A value next to the settings object would be dropped without a word, so the call is refused as a whole.
	AddExpectedMessagePlain(TEXT("ModelPlacement stands next to the settings object and would be ignored"), ELogVerbosity::Error,
		EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A value next to the settings object is refused"),
		Kimodo->SetSettings(TEXT("{\"settings\": {\"IdleUnloadMinutes\": 5}, \"ModelPlacement\": \"Cpu\"}")).IsEmpty());

	// An unknown name comes back cut to 120 characters, however long it was.
	const FString LongName = FString::ChrN(300, TEXT('N'));
	AddExpectedMessagePlain(*FString::Printf(TEXT("there is no Kimodo setting named %s. Valid names"), *FString::ChrN(120, TEXT('N'))), ELogVerbosity::Error,
		EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("An over long unknown name is refused"), Kimodo->SetSettings(FString::Printf(TEXT("{\"%s\": 1}"), *LongName)).IsEmpty());

	TestEqual(TEXT("Refused calls change no setting"), Kimodo->GetSettings(), SettingsText);
	TestEqual(TEXT("Refused calls stop no worker"), Fixture.NumShutdowns, 0);
	TestFalse(TEXT("Refused calls save nothing"), IFileManager::Get().FileExists(*Fixture.ConfigFilename));

	// A value equal to the current one is accepted, reported as unchanged and neither saved nor a reason to stop the worker.
	const TSharedPtr<FJsonObject> Unchanged = ParseJson(Kimodo->SetSettings(TEXT("{\"bUnloadModelWhenIdle\": true}")));
	if (TestTrue(TEXT("SetSettings returns a JSON object"), Unchanged.IsValid()))
	{
		TestEqual(TEXT("An equal value changes nothing"), GetArrayNum(Unchanged, TEXT("changed")), 0);
		TestEqual(TEXT("The call says what it caused"), GetArrayNum(Unchanged, TEXT("effects")), 1);
		TestFalse(TEXT("An equal value does not stop the worker"), Unchanged->GetBoolField(TEXT("worker_shut_down")));
		TestEqual(TEXT("An equal value stops no worker"), GetArrayNum(Unchanged, TEXT("workers_stopped")), 0);
		TestTrue(TEXT("An equal value cancels no generation"), Unchanged->HasTypedField<EJson::Boolean>(TEXT("generation_canceled"))
			&& !Unchanged->GetBoolField(TEXT("generation_canceled")));
		TestTrue(TEXT("The result carries the settings"), Unchanged->HasField(TEXT("settings")));
	}
	TestEqual(TEXT("An equal value asks for no shutdown"), Fixture.NumShutdowns, 0);
	TestFalse(TEXT("An equal value saves nothing"), IFileManager::Get().FileExists(*Fixture.ConfigFilename));
	return true;
}

// 1. Setup: put an FToolsFixture in place and record the placement and idle values of the user settings.
// 2. Change ModelPlacement to Cpu with a loaded model and a queued generation and verify the result names the change, the shutdown, the stopped worker and the cancel, the setting changed, one shutdown was asked for, and the config file holds the value and no token.
// 3. Set IdleUnloadMinutes to 0 and verify it is clamped to 1, stops no worker and is saved.
// 4. Send a model placement with a text encoder placement that fails its edit condition and verify the call is refused, asks for no shutdown, leaves the worker running and generating, leaves both settings alone and writes no config file.
// 5. Send two placements that only fit together and verify both change with one shutdown and no cancel.
// 6. With a worker that exits slowly, change TextEncoderPrecision and verify the worker is reported shut down and pending.
// 7. Verify the user settings are untouched.
// 8. Cleanup: the scoped overrides end and the fixture unloads and deletes its config file.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoScriptingSettingsChangeTest, "Animation.AnimGenOffline.Kimodo.Scripting.SettingsChange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoScriptingSettingsChangeTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Tests::Scripting;

	UKimodoScriptingSubsystem* Kimodo = FindKimodoScripting();
	FToolsFixture Fixture(TEXT("KimodoScriptingSettingsChangeTest.ini"));
	UKimodoSettings* KimodoSettings = Fixture.Settings.Get();
	const UKimodoSettings* UserSettings = GetDefault<UKimodoSettings>();
	if (!TestNotNull(TEXT("The Kimodo scripting subsystem exists"), Kimodo) || !Kimodo
		|| !TestNotNull(TEXT("The test settings exist"), KimodoSettings) || !KimodoSettings
		|| !TestNotNull(TEXT("The user settings exist"), UserSettings) || !UserSettings)
	{
		return false;
	}
	const EKimodoModelPlacement UserModelPlacement = UserSettings->ModelPlacement;
	const EKimodoTextEncoderPlacement UserEncoderPlacement = UserSettings->TextEncoderPlacement;
	const int32 UserIdleUnloadMinutes = UserSettings->IdleUnloadMinutes;
	const UE::Kimodo::Scripting::FScopedTestOverrides ScopedOverrides(Fixture.Overrides);

	// A placement change with a loaded model and a generation in the queue.
	Fixture.StartWorker(true);
	TSharedPtr<FJsonObject> Changed = ParseJson(Kimodo->SetSettings(TEXT("{\"ModelPlacement\": \"Cpu\"}")));
	if (TestTrue(TEXT("A placement change returns a JSON object"), Changed.IsValid()))
	{
		TestEqual(TEXT("The changed setting is named"), GetArrayNum(Changed, TEXT("changed")), 1);
		TestEqual(TEXT("The result carries the new value"), GetString(GetObject(Changed, TEXT("settings")), TEXT("ModelPlacement")), FString(TEXT("Cpu")));
		TestTrue(TEXT("The worker is reported as shut down"), Changed->GetBoolField(TEXT("worker_shut_down")) && Changed->GetBoolField(TEXT("worker_was_running")));
		TestEqual(TEXT("The stopped worker is named"), GetArrayNum(Changed, TEXT("workers_stopped")), 1);
		TestTrue(TEXT("The canceled generation is reported"), Changed->GetBoolField(TEXT("generation_canceled")));
		TestFalse(TEXT("A worker that ended is not pending"), Changed->GetBoolField(TEXT("worker_exit_pending")));
		TestTrue(TEXT("The effects name the save, the shutdown, the cancel and the sections"), GetArrayNum(Changed, TEXT("effects")) >= 4);
	}
	TestTrue(TEXT("The setting changed"), KimodoSettings->ModelPlacement == EKimodoModelPlacement::Cpu);
	TestEqual(TEXT("A placement change asks for the shutdown once"), Fixture.NumShutdowns, 1);
	TestTrue(TEXT("The change is saved to the config file of the test"), Fixture.ReadConfigFile().Contains(TEXT("ModelPlacement=Cpu")));
	TestFalse(TEXT("The config file of the test holds no token value"), Fixture.ReadConfigFile().Contains(TEXT("hf_")));

	// The idle settings do not need another model. A number below the minimum is clamped.
	Fixture.StartWorker(false);
	Changed = ParseJson(Kimodo->SetSettings(TEXT("{\"IdleUnloadMinutes\": 0}")));
	if (TestTrue(TEXT("An idle change returns a JSON object"), Changed.IsValid()))
	{
		TestEqual(TEXT("Zero minutes are clamped to one"), GetNumber(GetObject(Changed, TEXT("settings")), TEXT("IdleUnloadMinutes")), 1.0);
		TestFalse(TEXT("An idle change stops no worker"), Changed->GetBoolField(TEXT("worker_shut_down")));
		TestEqual(TEXT("An idle change names no stopped worker"), GetArrayNum(Changed, TEXT("workers_stopped")), 0);
	}
	TestEqual(TEXT("An idle change asks for no shutdown"), Fixture.NumShutdowns, 0);
	TestTrue(TEXT("The idle change is saved"), Fixture.ReadConfigFile().Contains(TEXT("IdleUnloadMinutes=1")));

	// A call that is refused part way. The model placement alone would be applied first and stop the worker, and the text
	// encoder placement then fails its edit condition. The whole call must leave the worker, the settings and the file alone.
	KimodoSettings->ModelPlacement = EKimodoModelPlacement::Gpu;
	KimodoSettings->TextEncoderPlacement = EKimodoTextEncoderPlacement::Cpu;
	Fixture.StartWorker(true);
	IFileManager::Get().Delete(*Fixture.ConfigFilename);
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("TextEncoderPlacement cannot be changed because its edit condition"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A call whose second value fails its edit condition is refused"),
		Kimodo->SetSettings(TEXT("{\"ModelPlacement\": \"Cpu\", \"TextEncoderPlacement\": \"Gpu\"}")).IsEmpty());
	TestEqual(TEXT("The refused call asks for no shutdown"), Fixture.NumShutdowns, 0);
	TestTrue(TEXT("The refused call leaves the worker running and generating"), Fixture.Worker.bIsRunning && Fixture.Worker.bIsGenerating);
	TestTrue(TEXT("The refused call leaves both settings alone"), KimodoSettings->ModelPlacement == EKimodoModelPlacement::Gpu
		&& KimodoSettings->TextEncoderPlacement == EKimodoTextEncoderPlacement::Cpu);
	TestFalse(TEXT("The refused call does not touch the config file"), IFileManager::Get().FileExists(*Fixture.ConfigFilename));

	// Two values that only fit together pass in one call, whatever their order.
	KimodoSettings->ModelPlacement = EKimodoModelPlacement::Cpu;
	Fixture.StartWorker(false);
	Changed = ParseJson(Kimodo->SetSettings(TEXT("{\"TextEncoderPlacement\": \"SystemRam\", \"ModelPlacement\": \"Gpu\"}")));
	if (TestTrue(TEXT("Two values that fit together return a JSON object"), Changed.IsValid()))
	{
		TestEqual(TEXT("Both settings are named as changed"), GetArrayNum(Changed, TEXT("changed")), 2);
		TestFalse(TEXT("Nothing was generating, so nothing was canceled"), Changed->GetBoolField(TEXT("generation_canceled")));
	}
	TestEqual(TEXT("Two placement values ask for the shutdown once"), Fixture.NumShutdowns, 1);
	TestTrue(TEXT("Both settings changed"), KimodoSettings->ModelPlacement == EKimodoModelPlacement::Gpu
		&& KimodoSettings->TextEncoderPlacement == EKimodoTextEncoderPlacement::SystemRam);

	// A worker whose process has not ended yet is reported as pending, not as running.
	Fixture.StartWorker(false);
	Fixture.bWorkerExitsSlowly = true;
	Changed = ParseJson(Kimodo->SetSettings(TEXT("{\"TextEncoderPrecision\": \"Full\"}")));
	TestTrue(TEXT("A worker that is still exiting is reported as pending"), Changed.IsValid() && Changed->GetBoolField(TEXT("worker_exit_pending"))
		&& Changed->GetBoolField(TEXT("worker_shut_down")));

	// Nothing above reached the settings of the user.
	TestTrue(TEXT("The user settings are untouched"), UserSettings->ModelPlacement == UserModelPlacement
		&& UserSettings->TextEncoderPlacement == UserEncoderPlacement && UserSettings->IdleUnloadMinutes == UserIdleUnloadMinutes);
	return true;
}

// 1. Setup: create a settings object of the test's own with Gpu, SystemRam and Nf4, with no worker and no overrides.
// 2. Verify MakeModelStatusJson for a stopped worker (not loaded, null configuration and memory), a worker that never reports, one without a model, and one that is loading with 8 GB of GPU memory in use (loading, not loaded).
// 3. Verify all five detail flags decode to cuda, system_ram, nf4 and parked, match the settings and leave last_request null.
// 4. Verify the last request bits for an encode on the GPU and for prompts served from the encoding cache, and that the bit values match the worker script.
// 5. Verify a CPU and full precision fallback and a model without a text encoder each differ from the settings in three values, and that unreadable facts read as unknown and differ in four.
// 6. Verify an exiting worker is pending, not running, and holds no model.
// 7. Cleanup: the settings object is released by TStrongObjectPtr.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoScriptingModelStateDecodeTest, "Animation.AnimGenOffline.Kimodo.Scripting.ModelStateDecode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoScriptingModelStateDecodeTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Scripting;
	using namespace UE::Kimodo::Tests::Scripting;

	// A settings object of its own, so the user settings are neither read nor changed.
	const TStrongObjectPtr<UKimodoSettings> SettingsStorage(NewObject<UKimodoSettings>(GetTransientPackage()));
	UKimodoSettings* Settings = SettingsStorage.Get();
	if (!TestNotNull(TEXT("A settings object can be created"), Settings) || !Settings)
	{
		return false;
	}
	Settings->ModelPlacement = EKimodoModelPlacement::Gpu;
	Settings->TextEncoderPlacement = EKimodoTextEncoderPlacement::SystemRam;
	Settings->TextEncoderPrecision = EKimodoTextEncoderPrecision::Nf4;

	// A worker that is not running holds no model, also when its last report said loaded.
	FAnimGenOfflineWorkerStatus StoppedWorker = MakeRunningWorkerStatus(EAnimGenOfflineWorkerModelState::Loaded, 31);
	StoppedWorker.bIsRunning = false;
	TSharedPtr<FJsonObject> Status = MakeModelStatusJson(StoppedWorker, *Settings);
	TestEqual(TEXT("A stopped worker has no model"), GetString(Status, TEXT("model_state")), FString(TEXT("not_loaded")));
	TestTrue(TEXT("A stopped worker reports the model as not loaded"), Status->HasTypedField<EJson::Boolean>(TEXT("model_loaded")) && !Status->GetBoolField(TEXT("model_loaded")));
	TestTrue(TEXT("A stopped worker has no loaded configuration"), Status->HasTypedField<EJson::Null>(TEXT("loaded")));
	TestTrue(TEXT("A stopped worker has no GPU memory figure"), Status->HasTypedField<EJson::Null>(TEXT("vram_bytes")));

	Status = MakeModelStatusJson(MakeRunningWorkerStatus(EAnimGenOfflineWorkerModelState::NotReported, 0), *Settings);
	TestEqual(TEXT("A worker that never reports is named so"), GetString(Status, TEXT("model_state")), FString(TEXT("not_reported")));
	TestTrue(TEXT("A worker that never reports gives no loaded answer"), Status->HasTypedField<EJson::Null>(TEXT("model_loaded")));

	Status = MakeModelStatusJson(MakeRunningWorkerStatus(EAnimGenOfflineWorkerModelState::NotLoaded, 0), *Settings);
	TestEqual(TEXT("A running worker without a model reports not loaded"), GetString(Status, TEXT("model_state")), FString(TEXT("not_loaded")));

	// GPU memory in use must not turn loading or not loaded into loaded.
	FAnimGenOfflineWorkerStatus LoadingWorker = MakeRunningWorkerStatus(EAnimGenOfflineWorkerModelState::Loading, 0);
	LoadingWorker.VideoMemoryBytes = 8ull * 1024 * 1024 * 1024;
	Status = MakeModelStatusJson(LoadingWorker, *Settings);
	TestEqual(TEXT("A loading worker reports loading"), GetString(Status, TEXT("model_state")), FString(TEXT("loading")));
	TestTrue(TEXT("Loading is not loaded whatever the GPU memory says"), Status->HasTypedField<EJson::Boolean>(TEXT("model_loaded")) && !Status->GetBoolField(TEXT("model_loaded")));

	// Loaded with every flag: model on the GPU, a 4 bit text encoder that encodes on the GPU and rests in system memory.
	const int32 AllFlags = static_cast<int32>(EKimodoModelDetailFlags::ModelOnGpu | EKimodoModelDetailFlags::TextEncoderLoaded
		| EKimodoModelDetailFlags::TextEncoderOnGpu | EKimodoModelDetailFlags::TextEncoderParked | EKimodoModelDetailFlags::TextEncoderNf4);
	TestEqual(TEXT("The flag bits match the worker script"), AllFlags, 31);
	Status = MakeModelStatusJson(MakeRunningWorkerStatus(EAnimGenOfflineWorkerModelState::Loaded, AllFlags), *Settings);
	TSharedPtr<FJsonObject> Loaded = GetObject(Status, TEXT("loaded"));
	TestTrue(TEXT("Loaded without any GPU memory figure is still loaded"), Status->GetBoolField(TEXT("model_loaded")) && GetString(Status, TEXT("model_state")) == TEXT("loaded"));
	if (TestTrue(TEXT("A loaded model has a loaded configuration"), Loaded.IsValid()))
	{
		TestTrue(TEXT("The flags decode to the devices and precision"), GetString(Loaded, TEXT("model_device")) == TEXT("cuda")
			&& GetString(Loaded, TEXT("text_encoder_device")) == TEXT("cuda") && GetString(Loaded, TEXT("text_encoder_storage")) == TEXT("system_ram")
			&& GetString(Loaded, TEXT("text_encoder_precision")) == TEXT("nf4") && Loaded->GetBoolField(TEXT("text_encoder_parked")));
	}
	TestTrue(TEXT("A load that follows the settings matches them"), Status->GetBoolField(TEXT("settings_match")) && GetArrayNum(Status, TEXT("differences")) == 0);
	TestTrue(TEXT("Without a request record the last request is null"), Status->HasTypedField<EJson::Null>(TEXT("last_request")));

	// The record of the last request: the text encoder ran on the GPU, or every prompt came from the encoding cache.
	const int32 RanOnGpuFlags = AllFlags | static_cast<int32>(EKimodoModelDetailFlags::LastRequestEncodedPrompts
		| EKimodoModelDetailFlags::LastRequestRanTextEncoder | EKimodoModelDetailFlags::LastRequestTextEncoderOnGpu);
	TestEqual(TEXT("The request bits match the worker script"), RanOnGpuFlags, 31 + 32 + 64 + 128);
	Status = MakeModelStatusJson(MakeRunningWorkerStatus(EAnimGenOfflineWorkerModelState::Loaded, RanOnGpuFlags), *Settings);
	TSharedPtr<FJsonObject> LastRequest = GetObject(Status, TEXT("last_request"));
	if (TestTrue(TEXT("A recorded request is reported"), LastRequest.IsValid()))
	{
		TestTrue(TEXT("The text encoder ran on the GPU"), LastRequest->GetBoolField(TEXT("text_encoder_ran"))
			&& GetString(LastRequest, TEXT("text_encoder_ran_on")) == TEXT("cuda") && !LastRequest->GetBoolField(TEXT("prompts_from_encoding_cache")));
	}
	TestTrue(TEXT("The request bits do not change the loaded configuration"), Status->GetBoolField(TEXT("settings_match")));
	const int32 FromCacheFlags = AllFlags | static_cast<int32>(EKimodoModelDetailFlags::LastRequestEncodedPrompts | EKimodoModelDetailFlags::LastRequestUsedEncodingCache);
	TestEqual(TEXT("The cache bit matches the worker script"), FromCacheFlags, 31 + 32 + 256);
	Status = MakeModelStatusJson(MakeRunningWorkerStatus(EAnimGenOfflineWorkerModelState::Loaded, FromCacheFlags), *Settings);
	LastRequest = GetObject(Status, TEXT("last_request"));
	if (TestTrue(TEXT("A request served from the cache is reported"), LastRequest.IsValid()))
	{
		TestTrue(TEXT("The text encoder did not run"), LastRequest->HasTypedField<EJson::Boolean>(TEXT("text_encoder_ran")) && !LastRequest->GetBoolField(TEXT("text_encoder_ran"))
			&& LastRequest->HasTypedField<EJson::Null>(TEXT("text_encoder_ran_on")) && LastRequest->GetBoolField(TEXT("prompts_from_encoding_cache")));
	}

	// The fallbacks of the worker: the model on the CPU and a full precision text encoder, against the same settings.
	Status = MakeModelStatusJson(MakeRunningWorkerStatus(EAnimGenOfflineWorkerModelState::Loaded, static_cast<int32>(EKimodoModelDetailFlags::TextEncoderLoaded)), *Settings);
	Loaded = GetObject(Status, TEXT("loaded"));
	if (TestTrue(TEXT("A fallback load has a loaded configuration"), Loaded.IsValid()))
	{
		TestTrue(TEXT("The fallback shows as the real devices and precision"), GetString(Loaded, TEXT("model_device")) == TEXT("cpu")
			&& GetString(Loaded, TEXT("text_encoder_device")) == TEXT("cpu") && GetString(Loaded, TEXT("text_encoder_precision")) == TEXT("full"));
	}
	TestTrue(TEXT("A fallback differs from the settings in device, encoder device and precision"),
		!Status->GetBoolField(TEXT("settings_match")) && GetArrayNum(Status, TEXT("differences")) == 3);

	// A loaded model without a text encoder cannot match settings that need one.
	Status = MakeModelStatusJson(MakeRunningWorkerStatus(EAnimGenOfflineWorkerModelState::Loaded, static_cast<int32>(EKimodoModelDetailFlags::ModelOnGpu)), *Settings);
	TestTrue(TEXT("A model without a text encoder does not match the settings"),
		!Status->GetBoolField(TEXT("settings_match")) && GetArrayNum(Status, TEXT("differences")) == 3);

	// What the worker could not read off the loaded objects is reported as unknown, never as the configured value.
	const int32 UnknownFlags = static_cast<int32>(EKimodoModelDetailFlags::TextEncoderLoaded | EKimodoModelDetailFlags::TextEncoderPlacementUnknown
		| EKimodoModelDetailFlags::TextEncoderPrecisionUnknown | EKimodoModelDetailFlags::ModelDeviceUnknown | EKimodoModelDetailFlags::LastRequestEncodedPrompts
		| EKimodoModelDetailFlags::LastRequestRanTextEncoder | EKimodoModelDetailFlags::LastRequestDeviceUnknown);
	TestEqual(TEXT("The unknown bits match the worker script"), UnknownFlags, 2 + 512 + 1024 + 4096 + 32 + 64 + 2048);
	Status = MakeModelStatusJson(MakeRunningWorkerStatus(EAnimGenOfflineWorkerModelState::Loaded, UnknownFlags), *Settings);
	Loaded = GetObject(Status, TEXT("loaded"));
	if (TestTrue(TEXT("A model with unknown facts has a loaded configuration"), Loaded.IsValid()))
	{
		TestTrue(TEXT("Unread devices and precision are unknown"), GetString(Loaded, TEXT("model_device")) == TEXT("unknown")
			&& GetString(Loaded, TEXT("text_encoder_device")) == TEXT("unknown") && GetString(Loaded, TEXT("text_encoder_storage")) == TEXT("unknown")
			&& GetString(Loaded, TEXT("text_encoder_precision")) == TEXT("unknown") && Loaded->HasTypedField<EJson::Null>(TEXT("text_encoder_parked")));
	}
	TestEqual(TEXT("An unread encode device is unknown"), GetString(GetObject(Status, TEXT("last_request")), TEXT("text_encoder_ran_on")), FString(TEXT("unknown")));
	TestTrue(TEXT("Unknown facts never count as a match"), !Status->GetBoolField(TEXT("settings_match")) && GetArrayNum(Status, TEXT("differences")) == 4);

	// A worker that was shut down and whose process has not ended yet is no running worker and holds no model.
	FAnimGenOfflineWorkerStatus ExitingWorker = MakeRunningWorkerStatus(EAnimGenOfflineWorkerModelState::Loaded, AllFlags);
	ExitingWorker.bIsExiting = true;
	Status = MakeModelStatusJson(ExitingWorker, *Settings);
	TestTrue(TEXT("An exiting worker is pending, not running"), !Status->GetBoolField(TEXT("worker_running")) && Status->GetBoolField(TEXT("worker_exit_pending")));
	TestTrue(TEXT("An exiting worker holds no model"), GetString(Status, TEXT("model_state")) == TEXT("not_loaded")
		&& Status->HasTypedField<EJson::Null>(TEXT("loaded")));
	return true;
}

// 1. Setup: put an FToolsFixture in place with a running worker that has a loaded model and a generation.
// 2. Verify GetModelStatus has the worker, model and configuration fields, reports the worker running, loaded and generating, and asks for no shutdown.
// 3. Verify UnloadModel reports no running or pending worker, not_loaded, the stopped worker and the canceled generation, and asks for the shutdown once.
// 4. Unload again with no worker and verify nothing is reported stopped or canceled.
// 5. With a worker that exits slowly, unload and verify it reads as pending, not running, holds no model and gives a still exiting reason.
// 6. Cleanup: the scoped overrides end and the fixture deletes its config file.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoScriptingModelStatusTest, "Animation.AnimGenOffline.Kimodo.Scripting.ModelStatus",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoScriptingModelStatusTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Tests::Scripting;

	UKimodoScriptingSubsystem* Kimodo = FindKimodoScripting();
	FToolsFixture Fixture(TEXT("KimodoScriptingModelStatusTest.ini"));
	if (!TestNotNull(TEXT("The Kimodo scripting subsystem exists"), Kimodo) || !Kimodo)
	{
		return false;
	}
	const UE::Kimodo::Scripting::FScopedTestOverrides ScopedOverrides(Fixture.Overrides);

	Fixture.StartWorker(true);
	const TSharedPtr<FJsonObject> Status = ParseJson(Kimodo->GetModelStatus());
	if (!TestTrue(TEXT("GetModelStatus returns a JSON object"), Status.IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("The status has the worker and model fields"), Status->HasField(TEXT("worker_running")) && Status->HasField(TEXT("worker_exit_pending"))
		&& Status->HasField(TEXT("worker_status")) && Status->HasField(TEXT("model_loaded")) && Status->HasField(TEXT("model_state"))
		&& Status->HasField(TEXT("model_detail_flags")) && Status->HasField(TEXT("loaded")) && Status->HasField(TEXT("is_generating"))
		&& Status->HasField(TEXT("vram_bytes")));
	TestTrue(TEXT("The status has the configuration fields"), GetObject(Status, TEXT("configured")).IsValid() && Status->HasField(TEXT("unload_when_idle"))
		&& Status->HasField(TEXT("idle_unload_minutes")) && Status->HasField(TEXT("text_encoder_cache_bytes"))
		&& GetObject(Status, TEXT("text_encoder_cache")).IsValid() && Status->HasField(TEXT("last_request")));
	TestTrue(TEXT("The worker of the test is reported as running with a loaded model"), Status->GetBoolField(TEXT("worker_running"))
		&& GetString(Status, TEXT("model_state")) == TEXT("loaded") && Status->GetBoolField(TEXT("is_generating")));
	TestEqual(TEXT("Reading the status asks for no shutdown"), Fixture.NumShutdowns, 0);

	const TSharedPtr<FJsonObject> Unloaded = ParseJson(Kimodo->UnloadModel());
	if (TestTrue(TEXT("UnloadModel returns a JSON object"), Unloaded.IsValid()))
	{
		TestFalse(TEXT("No worker runs after the unload"), Unloaded->GetBoolField(TEXT("worker_running")));
		TestFalse(TEXT("A worker that ended is not pending"), Unloaded->GetBoolField(TEXT("worker_exit_pending")));
		TestEqual(TEXT("No model is loaded after the unload"), GetString(Unloaded, TEXT("model_state")), FString(TEXT("not_loaded")));
		TestTrue(TEXT("The model is reported as not loaded"), Unloaded->HasTypedField<EJson::Boolean>(TEXT("model_loaded")) && !Unloaded->GetBoolField(TEXT("model_loaded")));
		TestTrue(TEXT("The unload says what it stopped and canceled"), Unloaded->GetBoolField(TEXT("worker_was_running"))
			&& GetArrayNum(Unloaded, TEXT("workers_stopped")) == 1 && Unloaded->GetBoolField(TEXT("generation_canceled")));
	}
	TestEqual(TEXT("The unload asks for the shutdown once"), Fixture.NumShutdowns, 1);

	// Nothing ran and nothing generated: the unload still asks for the shutdown, and reports that it canceled nothing.
	const TSharedPtr<FJsonObject> UnloadedAgain = ParseJson(Kimodo->UnloadModel());
	TestTrue(TEXT("An unload without a worker stops and cancels nothing"), UnloadedAgain.IsValid() && !UnloadedAgain->GetBoolField(TEXT("worker_was_running"))
		&& GetArrayNum(UnloadedAgain, TEXT("workers_stopped")) == 0 && !UnloadedAgain->GetBoolField(TEXT("generation_canceled")));

	// A worker whose process is still exiting holds no model for the editor and takes no work.
	Fixture.StartWorker(false);
	Fixture.bWorkerExitsSlowly = true;
	const TSharedPtr<FJsonObject> Exiting = ParseJson(Kimodo->UnloadModel());
	if (TestTrue(TEXT("UnloadModel of a slow worker returns a JSON object"), Exiting.IsValid()))
	{
		TestTrue(TEXT("A worker that is still exiting is pending, not running"), !Exiting->GetBoolField(TEXT("worker_running"))
			&& Exiting->GetBoolField(TEXT("worker_exit_pending")));
		TestEqual(TEXT("A worker that is still exiting holds no model"), GetString(Exiting, TEXT("model_state")), FString(TEXT("not_loaded")));
		TestTrue(TEXT("The reason says that the worker is exiting"), GetString(Exiting, TEXT("model_state_reason")).Contains(TEXT("still exiting")));
	}
	return true;
}

// 1. Setup: put an FToolsFixture in place and point the text encoder cache at an empty Saved/Automation/KimodoScriptingClearCacheTest folder.
// 2. Clear a missing cache with a generating worker and verify nothing is freed, stopped or canceled and no shutdown is asked for.
// 3. Write a 100 byte weights file and a 10 byte encodings file, then clear with a worker that exits slowly and verify the expected refusal and that both files remain.
// 4. On Windows, add a junction to a sibling folder and verify the clear is refused before any shutdown with every file kept, then remove the junction, verify its target remains and delete the target folder. When the junction cannot be created the step is skipped with a note.
// 5. Verify GetModelStatus measures both files, then clear with a generating worker and verify 110 bytes freed and reported per kind, an empty cache, the folder path, the stopped worker and the cancel, one shutdown asked for while the files still existed, and the folder gone.
// 6. Cleanup: restore the real cache directory, which is asserted, delete the temporary folder on scope exit and let the fixture delete its config file.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoScriptingClearCacheTest, "Animation.AnimGenOffline.Kimodo.Scripting.ClearTextEncoderCache",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoScriptingClearCacheTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Tests::Scripting;

	UKimodoScriptingSubsystem* Kimodo = FindKimodoScripting();
	FToolsFixture Fixture(TEXT("KimodoScriptingClearCacheTest.ini"));
	if (!TestNotNull(TEXT("The Kimodo scripting subsystem exists"), Kimodo) || !Kimodo)
	{
		return false;
	}

	IFileManager& FileManager = IFileManager::Get();
	const FString CacheDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("KimodoScriptingClearCacheTest"));
	const FString WeightsFile = CacheDirectory / TEXT("0123456789abcdef") / TEXT("weights.bin");
	const FString EncodingsFile = CacheDirectory / TEXT("kimodo_encodings_test.pt");
	const FString RealCacheDirectory = UKimodoSettings::GetTextEncoderCacheDir();
	FileManager.DeleteDirectory(*CacheDirectory, false, true);
	UKimodoSettings::SetTextEncoderCacheDirOverrideForTests(CacheDirectory);
	ON_SCOPE_EXIT
	{
		UKimodoSettings::SetTextEncoderCacheDirOverrideForTests(FString());
		IFileManager::Get().DeleteDirectory(*CacheDirectory, false, true);
	};
	if (!TestEqual(TEXT("The cache points at the temporary directory"), UKimodoSettings::GetTextEncoderCacheDir(), CacheDirectory))
	{
		return false;
	}
	const UE::Kimodo::Scripting::FScopedTestOverrides ScopedOverrides(Fixture.Overrides);

	// A cache that does not exist: nothing is stopped, nothing is canceled, nothing is freed.
	Fixture.StartWorker(true);
	const TSharedPtr<FJsonObject> Empty = ParseJson(Kimodo->ClearTextEncoderCache());
	if (TestTrue(TEXT("Clearing a missing cache returns a JSON object"), Empty.IsValid()))
	{
		TestEqual(TEXT("A missing cache frees nothing"), GetNumber(Empty, TEXT("freed_bytes")), 0.0);
		TestTrue(TEXT("A missing cache stops and cancels nothing"), GetArrayNum(Empty, TEXT("workers_stopped")) == 0 && !Empty->GetBoolField(TEXT("generation_canceled"))
			&& Empty->GetBoolField(TEXT("worker_running")));
	}
	TestEqual(TEXT("A missing cache asks for no shutdown"), Fixture.NumShutdowns, 0);

	const FString WeightsText = FString::ChrN(100, TEXT('w'));
	const FString EncodingsText = FString::ChrN(10, TEXT('e'));
	if (!TestTrue(TEXT("The weights file is written"), FFileHelper::SaveStringToFile(WeightsText, *WeightsFile, FFileHelper::EEncodingOptions::ForceAnsi))
		|| !TestTrue(TEXT("The encodings file is written"), FFileHelper::SaveStringToFile(EncodingsText, *EncodingsFile, FFileHelper::EEncodingOptions::ForceAnsi)))
	{
		return false;
	}

	// A worker that is still exiting may hold cached files, so nothing is deleted and the call says so.
	Fixture.StartWorker(false);
	Fixture.bWorkerExitsSlowly = true;
	Fixture.Overrides.WorkerExitWaitSeconds = 0.3;
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("its process has not ended"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A clear is refused while the worker is still exiting"), Kimodo->ClearTextEncoderCache().IsEmpty());
	TestTrue(TEXT("The refused clear deleted nothing"), FileManager.FileExists(*WeightsFile) && FileManager.FileExists(*EncodingsFile));
	Fixture.bWorkerExitsSlowly = false;

#if PLATFORM_WINDOWS
	// A junction inside the cache folder would lead the delete out of it, so the clear is refused before anything stops.
	FString LinkTargetDirectory = CacheDirectory + TEXT("LinkTarget");
	FString LinkDirectory = CacheDirectory / TEXT("linked");
	const FString LinkTargetFile = LinkTargetDirectory / TEXT("kept.bin");
	FFileHelper::SaveStringToFile(EncodingsText, *LinkTargetFile, FFileHelper::EEncodingOptions::ForceAnsi);
	FPaths::MakePlatformFilename(LinkTargetDirectory);
	FPaths::MakePlatformFilename(LinkDirectory);
	int32 MakeLinkReturnCode = INDEX_NONE;
	FPlatformProcess::ExecProcess(TEXT("cmd.exe"), *FString::Printf(TEXT("/c mklink /J \"%s\" \"%s\""), *LinkDirectory, *LinkTargetDirectory),
		&MakeLinkReturnCode, nullptr, nullptr);
	if (FileManager.IsSymlink(*LinkDirectory))
	{
		Fixture.StartWorker(true);
		AddExpectedMessagePlain(TEXT("holds a link or junction"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		TestTrue(TEXT("A clear is refused while the folder holds a junction"), Kimodo->ClearTextEncoderCache().IsEmpty());
		TestEqual(TEXT("The refused clear asks for no shutdown"), Fixture.NumShutdowns, 0);
		TestTrue(TEXT("The refused clear keeps the cache and what the junction points at"), FileManager.FileExists(*WeightsFile)
			&& FileManager.FileExists(*EncodingsFile) && FileManager.FileExists(*LinkTargetFile));

		// Removing the junction itself leaves what it points at alone.
		FileManager.DeleteDirectory(*LinkDirectory, false, false);
		TestTrue(TEXT("The junction is gone and its target is still there"), !FileManager.DirectoryExists(*LinkDirectory) && FileManager.FileExists(*LinkTargetFile));
	}
	else
	{
		AddInfo(FString::Printf(TEXT("The junction could not be created (mklink returned %d), so its refusal was not tested."), MakeLinkReturnCode));
	}
	FileManager.DeleteDirectory(*LinkTargetDirectory, false, true);
#endif

	// A full cache with a loaded model and a generation in the queue.
	Fixture.StartWorker(true);
	bool bFilesExistedAtShutdown = false;
	Fixture.OnShutdown = [&bFilesExistedAtShutdown, &FileManager, &WeightsFile, &EncodingsFile]()
		{
			bFilesExistedAtShutdown = FileManager.FileExists(*WeightsFile) && FileManager.FileExists(*EncodingsFile);
		};
	const TSharedPtr<FJsonObject> Status = ParseJson(Kimodo->GetModelStatus());
	const TSharedPtr<FJsonObject> Cache = GetObject(Status, TEXT("text_encoder_cache"));
	if (TestTrue(TEXT("The status describes the cache"), Cache.IsValid()))
	{
		TestEqual(TEXT("The encoder weights are measured"), GetNumber(Cache, TEXT("encoder_weights_bytes")), 100.0);
		TestEqual(TEXT("One set of encoder weights is counted"), GetNumber(Cache, TEXT("num_encoder_weight_sets")), 1.0);
		TestEqual(TEXT("The prompt encodings are measured"), GetNumber(Cache, TEXT("prompt_encodings_bytes")), 10.0);
		TestEqual(TEXT("One prompt encoding file is counted"), GetNumber(Cache, TEXT("num_prompt_encoding_files")), 1.0);
		TestEqual(TEXT("The total is the sum of both"), GetNumber(Status, TEXT("text_encoder_cache_bytes")), 110.0);
	}

	const TSharedPtr<FJsonObject> Cleared = ParseJson(Kimodo->ClearTextEncoderCache());
	if (TestTrue(TEXT("ClearTextEncoderCache returns a JSON object"), Cleared.IsValid()))
	{
		TestEqual(TEXT("The freed bytes are what the folder held"), GetNumber(Cleared, TEXT("freed_bytes")), 110.0);
		TestEqual(TEXT("The deleted weights are reported"), GetNumber(GetObject(Cleared, TEXT("deleted")), TEXT("encoder_weights_bytes")), 100.0);
		TestEqual(TEXT("The deleted prompt encodings are reported"), GetNumber(GetObject(Cleared, TEXT("deleted")), TEXT("prompt_encodings_bytes")), 10.0);
		TestEqual(TEXT("The cache is empty afterwards"), GetNumber(Cleared, TEXT("text_encoder_cache_bytes")), 0.0);
		TestEqual(TEXT("The result names the folder"), GetString(Cleared, TEXT("cache_directory")), CacheDirectory);
		TestFalse(TEXT("No worker runs after the clear"), Cleared->GetBoolField(TEXT("worker_running")));
		TestTrue(TEXT("The clear says what it stopped and canceled"), GetArrayNum(Cleared, TEXT("workers_stopped")) == 1
			&& Cleared->GetBoolField(TEXT("worker_was_running")) && Cleared->GetBoolField(TEXT("generation_canceled")));
	}
	TestEqual(TEXT("The clear asks for the shutdown once"), Fixture.NumShutdowns, 1);
	TestTrue(TEXT("The shutdown comes before anything is deleted"), bFilesExistedAtShutdown);
	TestFalse(TEXT("The folder is gone"), FileManager.DirectoryExists(*CacheDirectory));

	UKimodoSettings::SetTextEncoderCacheDirOverrideForTests(FString());
	TestEqual(TEXT("The real cache directory is back in place"), UKimodoSettings::GetTextEncoderCacheDir(), RealCacheDirectory);
	return true;
}

// 1. Setup: open a test sequence with three Kimodo characters, put an FToolsFixture in place whose queue state comes from the real queue and whose shutdown cancels the three sections, and point the cache at a Saved/Automation folder.
// 2. Queue three forced generations, which start no worker before the next tick, then clear the cache by script and verify the cancel is reported, the queue is empty, one shutdown was asked for and the folder is gone.
// 3. Queue again, change ModelPlacement by script and verify the same, then change it back with an empty queue and verify no cancel is reported.
// 4. Queue again and send property changed events as the settings panel does: IdleUnloadMinutes asks for no shutdown and keeps the queue, ModelPlacement asks for one and empties it, nothing is saved, and an event on a copy of the settings asks for no shutdown.
// 5. Write a cache file, queue again, run the clear of the Kimodo menu and verify one shutdown, an empty queue and a deleted folder.
// 6. Cleanup: end the overrides, restore the cache directory and delete its folder, then a latent command waits for the four async results, verifies each reports three canceled sections, and closes the sequence with a transaction buffer reset.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoScriptingQueuedGenerationsTest, "Animation.AnimGenOffline.Kimodo.Scripting.QueuedGenerations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoScriptingQueuedGenerationsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::Kimodo::Tests::Scripting;

	UKimodoScriptingSubsystem* Kimodo = FindKimodoScripting();
	UAnimGenOfflineScriptingSubsystem* AnimGenOffline = FindAnimGenOfflineScripting();
	const TSharedRef<FToolsFixture> Fixture = MakeShared<FToolsFixture>(TEXT("KimodoScriptingQueuedGenerationsTest.ini"));
	if (!TestNotNull(TEXT("The Kimodo scripting subsystem exists"), Kimodo) || !Kimodo
		|| !TestNotNull(TEXT("The AnimGenOffline scripting subsystem exists"), AnimGenOffline) || !AnimGenOffline)
	{
		return false;
	}

	const TSharedRef<FAnimGenOfflineTestLevelSequence> Sequence = MakeShared<FAnimGenOfflineTestLevelSequence>(TEXT("LS_KimodoScriptingQueuedGenerations"));
	if (!TestTrue(TEXT("The test level sequence is open in Sequencer"), Sequence->IsOpen()))
	{
		return false;
	}
	constexpr int32 NumSections = 3;
	TArray<UAnimGenOfflineGeneratorSection*> Sections;
	Sections.Reserve(NumSections);
	for (int32 SectionIndex = 0; SectionIndex < NumSections; ++SectionIndex)
	{
		UAnimGenOfflineGeneratorSection* Section = AnimGenOffline->AddCharacter(
			Sequence->GetLevelSequence(), nullptr, UKimodoPoseGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Disabled,
			EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr);
		if (!TestNotNull(TEXT("AddCharacter returns a section with the Kimodo generator"), Section) || !Section)
		{
			UE::Kimodo::Tests::Scripting::CloseTestSequence(*Sequence);
			return false;
		}
		Sections.Add(Section);
	}

	// The queue is the real one. The shutdown of the test cancels the sections of the test and nothing else of the session.
	const auto IsQueueBusy = [AnimGenOffline]()
		{
			const TSharedPtr<FJsonObject> QueueStatus = ParseJson(AnimGenOffline->GetGenerationStatus(nullptr));
			return GetBool(QueueStatus, TEXT("is_busy"), false);
		};
	Fixture->IsGenerating = IsQueueBusy;
	Fixture->OnShutdown = [AnimGenOffline, Sections]()
		{
			for (UAnimGenOfflineGeneratorSection* Section : Sections)
			{
				AnimGenOffline->CancelGeneration(Section);
			}
		};
	Fixture->Worker.bIsRunning = false;

	IFileManager& FileManager = IFileManager::Get();
	const FString CacheDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("KimodoScriptingQueuedGenerationsTest"));
	FileManager.DeleteDirectory(*CacheDirectory, false, true);
	UKimodoSettings::SetTextEncoderCacheDirOverrideForTests(CacheDirectory);
	TArray<TStrongObjectPtr<UAsyncFunctionResultString>> Results;
	{
		const UE::Kimodo::Scripting::FScopedTestOverrides ScopedOverrides(Fixture->Overrides);
		ON_SCOPE_EXIT
		{
			UKimodoSettings::SetTextEncoderCacheDirOverrideForTests(FString());
			IFileManager::Get().DeleteDirectory(*CacheDirectory, false, true);
		};

		// Three queued sections, then the cache clear. Nothing starts before the next tick, so no worker is launched here.
		FFileHelper::SaveStringToFile(FString::ChrN(10, TEXT('e')), *(CacheDirectory / TEXT("kimodo_encodings_test.pt")), FFileHelper::EEncodingOptions::ForceAnsi);
		Results.Emplace(AnimGenOffline->GenerateAnimationsAsync(Sections, true, 5.0f));
		TestTrue(TEXT("Three forced generations are queued"), IsQueueBusy());
		const TSharedPtr<FJsonObject> Cleared = ParseJson(Kimodo->ClearTextEncoderCache());
		TestTrue(TEXT("The cache clear reports the canceled generations"), Cleared.IsValid() && Cleared->GetBoolField(TEXT("generation_canceled")));
		TestFalse(TEXT("The cache clear leaves nothing in the queue"), IsQueueBusy());
		TestEqual(TEXT("The cache clear asks for the shutdown once"), Fixture->NumShutdowns, 1);
		TestFalse(TEXT("The cache folder is gone"), FileManager.DirectoryExists(*CacheDirectory));

		// The same queue, then a placement change.
		Fixture->NumShutdowns = 0;
		Results.Emplace(AnimGenOffline->GenerateAnimationsAsync(Sections, true, 5.0f));
		TestTrue(TEXT("Three forced generations are queued again"), IsQueueBusy());
		const TSharedPtr<FJsonObject> Changed = ParseJson(Kimodo->SetSettings(TEXT("{\"ModelPlacement\": \"Cpu\"}")));
		TestTrue(TEXT("The placement change reports the canceled generations"), Changed.IsValid() && Changed->GetBoolField(TEXT("generation_canceled")));
		TestFalse(TEXT("The placement change leaves nothing in the queue"), IsQueueBusy());
		TestEqual(TEXT("The placement change asks for the shutdown once"), Fixture->NumShutdowns, 1);

		// Without anything queued the same change reports no cancel.
		const TSharedPtr<FJsonObject> ChangedBack = ParseJson(Kimodo->SetSettings(TEXT("{\"ModelPlacement\": \"Gpu\"}")));
		TestTrue(TEXT("A placement change without a queue cancels nothing"), ChangedBack.IsValid() && !ChangedBack->GetBoolField(TEXT("generation_canceled")));

		// The settings panel sets the value and then sends a property changed event to the settings object. With the same
		// queue that must cancel the queue through the same shutdown, once.
		UKimodoSettings* PanelSettings = Fixture->Settings.Get();
		FProperty* PlacementProperty = FindFProperty<FProperty>(UKimodoSettings::StaticClass(), GET_MEMBER_NAME_CHECKED(UKimodoSettings, ModelPlacement));
		FProperty* IdleProperty = FindFProperty<FProperty>(UKimodoSettings::StaticClass(), GET_MEMBER_NAME_CHECKED(UKimodoSettings, IdleUnloadMinutes));
		if (TestNotNull(TEXT("The test settings exist"), PanelSettings) && PanelSettings
			&& TestNotNull(TEXT("The settings have a model placement property"), PlacementProperty) && PlacementProperty
			&& TestNotNull(TEXT("The settings have an idle unload property"), IdleProperty) && IdleProperty)
		{
			// The event is sent through the base class, as the details panel sends it.
			UObject* PanelObject = PanelSettings;
			Fixture->NumShutdowns = 0;
			Results.Emplace(AnimGenOffline->GenerateAnimationsAsync(Sections, true, 5.0f));
			TestTrue(TEXT("Three forced generations are queued for the settings panel"), IsQueueBusy());

			// A setting that needs no other model stops nothing, so the queue stays.
			PanelSettings->IdleUnloadMinutes = 30;
			FPropertyChangedEvent IdleChangedEvent(IdleProperty, EPropertyChangeType::ValueSet);
			PanelObject->PostEditChangeProperty(IdleChangedEvent);
			TestEqual(TEXT("An idle change in the settings panel asks for no shutdown"), Fixture->NumShutdowns, 0);
			TestTrue(TEXT("An idle change in the settings panel leaves the queue alone"), IsQueueBusy());

			PanelSettings->ModelPlacement = EKimodoModelPlacement::Cpu;
			FPropertyChangedEvent PlacementChangedEvent(PlacementProperty, EPropertyChangeType::ValueSet);
			PanelObject->PostEditChangeProperty(PlacementChangedEvent);
			TestEqual(TEXT("A placement change in the settings panel asks for the shutdown once"), Fixture->NumShutdowns, 1);
			TestFalse(TEXT("A placement change in the settings panel leaves nothing in the queue"), IsQueueBusy());
			TestFalse(TEXT("The settings panel of a test saves nothing"), IFileManager::Get().FileExists(*Fixture->ConfigFilename)
				&& Fixture->ReadConfigFile().Contains(TEXT("IdleUnloadMinutes=30")));

			// A copy a change is tried on is no settings object of the editor, so its events stop nothing.
			const TStrongObjectPtr<UKimodoSettings> CopiedSettings(NewObject<UKimodoSettings>(GetTransientPackage()));
			if (UKimodoSettings* Copy = CopiedSettings.Get())
			{
				Fixture->NumShutdowns = 0;
				UObject* CopyObject = Copy;
				Copy->ModelPlacement = EKimodoModelPlacement::Gpu;
				FPropertyChangedEvent CopyChangedEvent(PlacementProperty, EPropertyChangeType::ValueSet);
				CopyObject->PostEditChangeProperty(CopyChangedEvent);
				TestEqual(TEXT("A placement change on a copy asks for no shutdown"), Fixture->NumShutdowns, 0);
			}
		}

		// The cache entry of the Kimodo menu runs this function. With the same queue it must cancel the queue too.
		Fixture->NumShutdowns = 0;
		FFileHelper::SaveStringToFile(FString::ChrN(10, TEXT('e')), *(CacheDirectory / TEXT("kimodo_encodings_test.pt")), FFileHelper::EEncodingOptions::ForceAnsi);
		Results.Emplace(AnimGenOffline->GenerateAnimationsAsync(Sections, true, 5.0f));
		TestTrue(TEXT("Three forced generations are queued for the menu entry"), IsQueueBusy());
		UKimodoSettings::ClearTextEncoderCache();
		TestEqual(TEXT("The menu entry asks for the shutdown once"), Fixture->NumShutdowns, 1);
		TestFalse(TEXT("The menu entry leaves nothing in the queue"), IsQueueBusy());
		TestFalse(TEXT("The menu entry deletes the cache folder"), FileManager.DirectoryExists(*CacheDirectory));
	}

	// The calls end as canceled on a later tick. The sequence stays open until they did.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Sequence, Results, Fixture]()
		{
			for (const TStrongObjectPtr<UAsyncFunctionResultString>& Result : Results)
			{
				const UAsyncFunctionResultString* ResultObject = Result.Get();
				if (ResultObject && !ResultObject->bIsComplete)
				{
					return false;
				}
			}
			for (const TStrongObjectPtr<UAsyncFunctionResultString>& Result : Results)
			{
				const UAsyncFunctionResultString* ResultObject = Result.Get();
				const TSharedPtr<FJsonObject> Report = ResultObject ? ParseJson(ResultObject->Value) : nullptr;
				TestEqual(TEXT("Every queued section ended as canceled"), GetNumber(Report, TEXT("num_canceled")), 3.0);
			}
			UE::Kimodo::Tests::Scripting::CloseTestSequence(*Sequence);
			return true;
		}));
	return true;
}

// 1. Setup: create a Kimodo generator editor in the transient package.
// 2. Map the status codes 0 to 14 of kimodo_generate.py and the unpublished code 99 to stages and verify each expected stage name.
// 3. Verify the access check and the request preparation codes have a status text.
// 4. Cleanup: the editor is released by TStrongObjectPtr.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoScriptingGenerationStageTest, "Animation.AnimGenOffline.Kimodo.Scripting.GenerationStage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoScriptingGenerationStageTest::RunTest(const FString& Parameters)
{
	const TStrongObjectPtr<UKimodoPoseGeneratorEditor> EditorStorage(UKimodoPoseGeneratorEditor::MakeInstance(GetTransientPackage()));
	const UKimodoPoseGeneratorEditor* Editor = EditorStorage.Get();
	if (!TestNotNull(TEXT("A Kimodo generator editor can be created"), Editor) || !Editor)
	{
		return false;
	}

	// The codes are the KIMODO_STATUS values of kimodo_generate.py. 99 is a code the worker does not publish.
	struct FExpectedStage
	{
		int32 StatusCode;
		const TCHAR* Stage;
	};
	const FExpectedStage ExpectedStages[] = {
		{0, TEXT("generating")}, {1, TEXT("loading_model")}, {2, TEXT("downloading")}, {3, TEXT("downloading")}, {4, TEXT("loading_model")},
		{5, TEXT("loading_model")}, {6, TEXT("loading_model")}, {7, TEXT("loading_model")}, {8, TEXT("loading_model")}, {9, TEXT("loading_model")},
		{10, TEXT("loading_model")}, {11, TEXT("loading_model")}, {12, TEXT("encoding_text")}, {13, TEXT("preparing")}, {14, TEXT("preparing")}, {99, TEXT("preparing")}};
	for (const FExpectedStage& Expected : ExpectedStages)
	{
		TestEqual(*FString::Printf(TEXT("Status code %d maps to its stage"), Expected.StatusCode),
			FString(UE::AnimGenOffline::LexToString(Editor->GetGenerationStage(Expected.StatusCode))), FString(Expected.Stage));
	}
	TestFalse(TEXT("The access check has a status text"), Editor->GetStatusText(13).IsEmpty());
	TestFalse(TEXT("The request preparation has a status text"), Editor->GetStatusText(14).IsEmpty());
	return true;
}

// 1. Setup: find the AnimGenOffline scripting subsystem and the Kimodo generator default object.
// 2. Verify the property names NumVariations and RandomSeed, and that ListPoseGeneratorClasses names both with their defaults, a strengths summary, a recommended maximum of one prompt segment, and path following with strafing.
// 3. Open a test sequence, add a Kimodo character and verify DescribeSection names the variation count property with its default.
// 4. Change the variation count and the seed through SetPoseGeneratorProperties and verify the generator and DescribeSection report the new values while the class default stays.
// 5. Cleanup: close the sequence and reset the transaction buffer on scope exit.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoScriptingVariationCountTest, "Animation.AnimGenOffline.Kimodo.Scripting.VariationCount",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoScriptingVariationCountTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::Kimodo::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* AnimGenOffline = FindAnimGenOfflineScripting();
	const UKimodoPoseGenerator* DefaultGenerator = GetDefault<UKimodoPoseGenerator>();
	if (!TestNotNull(TEXT("The AnimGenOffline scripting subsystem exists"), AnimGenOffline) || !AnimGenOffline
		|| !TestNotNull(TEXT("The Kimodo generator has a default object"), DefaultGenerator) || !DefaultGenerator)
	{
		return false;
	}

	const FString PropertyName = UKimodoPoseGenerator::GetNumVariationsPropertyName().ToString();
	TestEqual(TEXT("The variation count property is NumVariations"), PropertyName, FString(TEXT("NumVariations")));
	const FString SeedPropertyName = UKimodoPoseGenerator::GetRandomSeedPropertyName().ToString();
	TestEqual(TEXT("The seed property is RandomSeed"), SeedPropertyName, FString(TEXT("RandomSeed")));
	const TSharedPtr<FJsonObject> KimodoClass = FindEntry(ParseJson(AnimGenOffline->ListPoseGeneratorClasses()), TEXT("pose_generator_classes"),
		TEXT("class_path"), UKimodoPoseGenerator::StaticClass()->GetPathName());
	if (TestTrue(TEXT("ListPoseGeneratorClasses lists the Kimodo generator"), KimodoClass.IsValid()))
	{
		TestEqual(TEXT("The class names its variation count property"), GetString(KimodoClass, TEXT("variation_count_property")), PropertyName);
		TestEqual(TEXT("The class reports the default variation count"), GetNumber(KimodoClass, TEXT("variation_count")),
			static_cast<double>(DefaultGenerator->GetNumVariations()));
		TestEqual(TEXT("The class names its seed property"), GetString(KimodoClass, TEXT("seed_property")), SeedPropertyName);
		TestEqual(TEXT("The class reports the default seed"), GetNumber(KimodoClass, TEXT("seed")), static_cast<double>(DefaultGenerator->GetRandomSeed()));

		// What helps an agent choose a generator: a summary, the longest stretch of one prompt and the kinds of path it follows.
		bool bFollowsPath = false;
		bool bCanStrafe = false;
		TestTrue(TEXT("The class summarizes its strengths"), GetString(KimodoClass, TEXT("strengths")).StartsWith(TEXT("Strong text to animation")));
		TestEqual(TEXT("The class recommends at most one prompt segment of 10 seconds"), GetNumber(KimodoClass, TEXT("recommended_max_duration_seconds")),
			static_cast<double>(UKimodoPoseGenerator::MaxPromptSegmentFrames) / DefaultGenerator->GetModelFrameRate().AsDecimal());
		TestTrue(TEXT("The class follows a path and can strafe"), KimodoClass.IsValid() && KimodoClass->TryGetBoolField(TEXT("follows_path"), bFollowsPath)
			&& KimodoClass->TryGetBoolField(TEXT("can_strafe"), bCanStrafe) && bFollowsPath && bCanStrafe);
	}

	FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_KimodoScriptingVariationCount"));
	if (!TestTrue(TEXT("The test level sequence is open in Sequencer"), Sequence.IsOpen()))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		UE::Kimodo::Tests::Scripting::CloseTestSequence(Sequence);
	};
	UAnimGenOfflineGeneratorSection* Section = AnimGenOffline->AddCharacter(
		Sequence.GetLevelSequence(), nullptr, UKimodoPoseGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Disabled,
		EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr);
	const UKimodoPoseGenerator* Generator = Section ? Cast<UKimodoPoseGenerator>(Section->GetPoseGenerator()) : nullptr;
	if (!TestNotNull(TEXT("AddCharacter returns a section"), Section) || !Section
		|| !TestNotNull(TEXT("The section has a Kimodo pose generator"), Generator) || !Generator)
	{
		return false;
	}

	TSharedPtr<FJsonObject> SectionGenerator = GetObject(ParseJson(AnimGenOffline->DescribeSection(Section)), TEXT("pose_generator"));
	TestEqual(TEXT("A new section names the variation count property"), GetString(SectionGenerator, TEXT("variation_count_property")), PropertyName);
	TestEqual(TEXT("A new section reports the default variation count"), GetNumber(SectionGenerator, TEXT("variation_count")),
		static_cast<double>(DefaultGenerator->GetNumVariations()));

	const int32 NumChangedVariations = DefaultGenerator->GetNumVariations() + 2;
	TestFalse(TEXT("SetPoseGeneratorProperties changes the variation count"),
		AnimGenOffline->SetPoseGeneratorProperties(Section, FString::Printf(TEXT("{\"%s\": %d}"), *PropertyName, NumChangedVariations)).IsEmpty());
	TestEqual(TEXT("The generator holds the changed variation count"), Generator->GetNumVariations(), NumChangedVariations);
	SectionGenerator = GetObject(ParseJson(AnimGenOffline->DescribeSection(Section)), TEXT("pose_generator"));
	TestEqual(TEXT("The section reports the changed variation count"), GetNumber(SectionGenerator, TEXT("variation_count")),
		static_cast<double>(NumChangedVariations));

	const int32 ChangedSeed = DefaultGenerator->GetRandomSeed() + 11;
	TestEqual(TEXT("The section names the seed property"), GetString(SectionGenerator, TEXT("seed_property")), SeedPropertyName);
	TestFalse(TEXT("SetPoseGeneratorProperties changes the seed through the named property"),
		AnimGenOffline->SetPoseGeneratorProperties(Section, FString::Printf(TEXT("{\"%s\": %d}"), *SeedPropertyName, ChangedSeed)).IsEmpty());
	TestEqual(TEXT("The section reports the changed seed"), GetNumber(GetObject(ParseJson(AnimGenOffline->DescribeSection(Section)), TEXT("pose_generator")),
		TEXT("seed")), static_cast<double>(ChangedSeed));
	TestEqual(TEXT("The default variation count is untouched"), GetNumber(FindEntry(ParseJson(AnimGenOffline->ListPoseGeneratorClasses()),
		TEXT("pose_generator_classes"), TEXT("class_path"), UKimodoPoseGenerator::StaticClass()->GetPathName()), TEXT("variation_count")),
		static_cast<double>(DefaultGenerator->GetNumVariations()));
	return true;
}

// 1. Setup: open a test sequence, add a Kimodo character, list the full body and five effector target channels with their codes, verify the limit of 20 keys and record the warnings without targets.
// 2. For each channel alone, verify 20 keys give no warning or icon, and 21 keys give one warning that does not block, names the count, the limit and the quality, and shows the icon on that row only.
// 3. Verify 20 keys in every channel give no warning.
// 4. On the full body channel, verify a key before the start or after the end frame does not count, a key on the end frame counts, and 22 keys inside with two outside report 22 keys, also as num_keys of GetGenerationStatus.
// 5. Verify two channels above the limit give two warnings, that GetGenerationStatus reports each with its code, channel and key count and DescribeSection lists the left hand one, and that the section can still generate.
// 6. Verify 30 target transform keys give no warning or icon.
// 7. Split a 20 second section with prompt keys at 0 and 10 seconds and verify 15 keys in each segment give no warning, while 21 keys in the second segment give one that names the segment and its time span.
// 8. Cleanup: remove the prompt keys, close the sequence and reset the transaction buffer on scope exit.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoScriptingTargetKeyWarningsTest, "Animation.AnimGenOffline.Kimodo.Scripting.TargetKeyWarnings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoScriptingTargetKeyWarningsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::Kimodo::Tests::Scripting;

	UAnimGenOfflineScriptingSubsystem* AnimGenOffline = FindAnimGenOfflineScripting();
	if (!TestNotNull(TEXT("The AnimGenOffline scripting subsystem exists"), AnimGenOffline) || !AnimGenOffline)
	{
		return false;
	}
	FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_KimodoScriptingTargetKeyWarnings"));
	if (!TestTrue(TEXT("The test level sequence is open in Sequencer"), Sequence.IsOpen()))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		UE::Kimodo::Tests::Scripting::CloseTestSequence(Sequence);
	};
	UAnimGenOfflineGeneratorSection* Section = AnimGenOffline->AddCharacter(
		Sequence.GetLevelSequence(), nullptr, UKimodoPoseGenerator::StaticClass(), EAnimGenOfflineCharacterFeature::Disabled,
		EAnimGenOfflineCharacterFeature::Disabled, EAnimGenOfflineCharacterFeature::Disabled, nullptr);
	UKimodoPoseGenerator* Generator = Section ? Cast<UKimodoPoseGenerator>(Section->GetPoseGenerator()) : nullptr;
	if (!TestNotNull(TEXT("AddCharacter returns a section"), Section) || !Section
		|| !TestNotNull(TEXT("The section has a Kimodo pose generator"), Generator) || !Generator)
	{
		return false;
	}

	// The channels the limit applies to, by the name their channel meta data has. The full body channel has its own code.
	struct FLimitedChannel
	{
		FMovieSceneAudioTriggerChannel* Channel;
		FName Name;
		const TCHAR* Code;
	};
	const TCHAR* EffectorCode = TEXT("Kimodo.TooManyEffectorTargets");
	const FLimitedChannel LimitedChannels[] = {
		{Generator->GetTargetPoseChannel(), FName("TargetPoseChannel"), TEXT("Kimodo.TooManyTargetPoses")},
		{Generator->GetEffectorTargetChannel(EAnimGenOfflineEffector::Hips), FName("HipsTargetChannel"), EffectorCode},
		{Generator->GetEffectorTargetChannel(EAnimGenOfflineEffector::LeftHand), FName("LeftHandTargetChannel"), EffectorCode},
		{Generator->GetEffectorTargetChannel(EAnimGenOfflineEffector::RightHand), FName("RightHandTargetChannel"), EffectorCode},
		{Generator->GetEffectorTargetChannel(EAnimGenOfflineEffector::LeftFoot), FName("LeftFootTargetChannel"), EffectorCode},
		{Generator->GetEffectorTargetChannel(EAnimGenOfflineEffector::RightFoot), FName("RightFootTargetChannel"), EffectorCode}};
	constexpr int32 Limit = UKimodoPoseGenerator::MaxTargetKeysPerChannel;
	TestEqual(TEXT("The limit is 20 keys in one channel"), Limit, 20);
	const UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
	const TRange<FFrameNumber> SectionRange = Section->GetRange();
	if (!TestNotNull(TEXT("The section is inside a movie scene"), MovieScene) || !MovieScene
		|| !TestTrue(TEXT("The section has a closed range"), SectionRange.HasLowerBound() && SectionRange.HasUpperBound()))
	{
		return false;
	}
	const FFrameNumber StartTick = SectionRange.GetLowerBoundValue();
	const FFrameNumber EndTick = SectionRange.GetUpperBoundValue();
	const FFrameNumber TicksPerModelFrame = FFrameRate::TransformTime(FFrameTime(FFrameNumber(1)), Generator->GetModelFrameRate(),
		MovieScene->GetTickResolution()).RoundToFrame();
	Section->UpdateGenerationWarnings();
	const int32 NumWarningsWithoutTargets = Section->GetGenerationWarnings().Num();

	for (const FLimitedChannel& LimitedChannel : LimitedChannels)
	{
		if (!TestNotNull(*FString::Printf(TEXT("%s exists"), *LimitedChannel.Name.ToString()), LimitedChannel.Channel) || !LimitedChannel.Channel)
		{
			continue;
		}
		SetNumTargetKeys(LimitedChannel.Channel, Limit, StartTick);
		Section->UpdateGenerationWarnings();
		TestEqual(*FString::Printf(TEXT("%s with 20 keys gives no warning"), *LimitedChannel.Name.ToString()),
			Section->GetGenerationWarnings().Num(), NumWarningsWithoutTargets);
		TestTrue(*FString::Printf(TEXT("%s with 20 keys shows no icon"), *LimitedChannel.Name.ToString()),
			Section->GetChannelWarningText(LimitedChannel.Name).IsEmpty());

		SetNumTargetKeys(LimitedChannel.Channel, Limit + 1, StartTick);
		Section->UpdateGenerationWarnings();
		const FAnimGenOfflineGenerationWarning* Warning = FindWarning(*Section, LimitedChannel.Code, LimitedChannel.Name);
		TestEqual(*FString::Printf(TEXT("%s with 21 keys gives one warning"), *LimitedChannel.Name.ToString()),
			Section->GetGenerationWarnings().Num(), NumWarningsWithoutTargets + 1);
		if (TestNotNull(*FString::Printf(TEXT("%s with 21 keys is named by a warning with its code"), *LimitedChannel.Name.ToString()), Warning) && Warning)
		{
			TestFalse(TEXT("The key limit never blocks a generation"), Warning->bBlocksGeneration);
			TestTrue(TEXT("The text names the count, the limit and the quality"), Warning->Message.ToString().Contains(TEXT("21 keys"))
				&& Warning->Message.ToString().Contains(TEXT("More than 20 keys")) && Warning->Message.ToString().Contains(TEXT("quality of the generated animation")));
		}
		TestFalse(*FString::Printf(TEXT("%s with 21 keys shows the icon on its row"), *LimitedChannel.Name.ToString()),
			Section->GetChannelWarningText(LimitedChannel.Name).IsEmpty());
		for (const FLimitedChannel& OtherChannel : LimitedChannels)
		{
			if (OtherChannel.Name != LimitedChannel.Name)
			{
				TestTrue(TEXT("No other channel row shows the icon"), Section->GetChannelWarningText(OtherChannel.Name).IsEmpty());
			}
		}
		SetNumTargetKeys(LimitedChannel.Channel, 0, StartTick);
	}

	// Channels are never summed: 20 keys in each of the six channels give no warning.
	for (const FLimitedChannel& LimitedChannel : LimitedChannels)
	{
		SetNumTargetKeys(LimitedChannel.Channel, Limit, StartTick);
	}
	Section->UpdateGenerationWarnings();
	TestEqual(TEXT("20 keys in every channel give no warning"), Section->GetGenerationWarnings().Num(), NumWarningsWithoutTargets);

	// Only the keys that reach the generator count, which are the keys that snap to a model frame of the section.
	// 20 keys in the section and one key before its start, or one key after its end frame, give no warning.
	FMovieSceneAudioTriggerChannel* RangeChannel = LimitedChannels[0].Channel;
	if (TestNotNull(TEXT("The full body target channel exists"), RangeChannel) && RangeChannel)
	{
		for (const FLimitedChannel& LimitedChannel : LimitedChannels)
		{
			SetNumTargetKeys(LimitedChannel.Channel, 0, StartTick);
		}
		SetNumTargetKeys(RangeChannel, Limit, StartTick);
		RangeChannel->GetData().AddKey(StartTick - TicksPerModelFrame, true);
		Section->UpdateGenerationWarnings();
		TestEqual(TEXT("The channel holds 21 keys"), RangeChannel->GetNumKeys(), Limit + 1);
		TestEqual(TEXT("20 keys in the section and one before its start give no warning"), Section->GetGenerationWarnings().Num(), NumWarningsWithoutTargets);
		TestTrue(TEXT("A key before the section shows no icon"), Section->GetChannelWarningText(LimitedChannels[0].Name).IsEmpty());

		SetNumTargetKeys(RangeChannel, Limit, StartTick);
		RangeChannel->GetData().AddKey(EndTick + TicksPerModelFrame + TicksPerModelFrame, true);
		Section->UpdateGenerationWarnings();
		TestEqual(TEXT("20 keys in the section and one after its end frame give no warning"), Section->GetGenerationWarnings().Num(), NumWarningsWithoutTargets);

		// A key on the end frame of the section snaps to the last model frame, so it is sent and counts.
		SetNumTargetKeys(RangeChannel, Limit, StartTick);
		RangeChannel->GetData().AddKey(EndTick, true);
		Section->UpdateGenerationWarnings();
		const FAnimGenOfflineGenerationWarning* EndFrameWarning = FindWarning(*Section, LimitedChannels[0].Code, LimitedChannels[0].Name);
		TestEqual(TEXT("20 keys in the section and one on its end frame give one warning"), Section->GetGenerationWarnings().Num(), NumWarningsWithoutTargets + 1);
		TestTrue(TEXT("The warning counts the 21 keys that are sent"), EndFrameWarning && EndFrameWarning->Message.ToString().Contains(TEXT("21 keys in this section")));

		// Keys outside the section never add to the count of the keys inside it.
		SetNumTargetKeys(RangeChannel, Limit + 2, StartTick);
		RangeChannel->GetData().AddKey(StartTick - TicksPerModelFrame, true);
		RangeChannel->GetData().AddKey(EndTick + TicksPerModelFrame + TicksPerModelFrame, true);
		Section->UpdateGenerationWarnings();
		const FAnimGenOfflineGenerationWarning* InsideWarning = FindWarning(*Section, LimitedChannels[0].Code, LimitedChannels[0].Name);
		TestTrue(TEXT("22 keys in the section and two outside are reported as 22 keys"), InsideWarning && InsideWarning->Message.ToString().Contains(TEXT("22 keys in this section")));
		TestEqual(TEXT("The channel holds 24 keys"), RangeChannel->GetNumKeys(), Limit + 4);
		const TSharedPtr<FJsonObject> InsideStatus = ParseJson(AnimGenOffline->GetGenerationStatus(Section));
		const TSharedPtr<FJsonObject> InsideJson = FindEntry(InsideStatus, TEXT("warnings"), TEXT("channel"), LimitedChannels[0].Name.ToString());
		TestTrue(TEXT("num_keys of the script warning counts the 22 keys in the section"), InsideJson.IsValid() && GetNumber(InsideJson, TEXT("num_keys")) == 22.0);
		SetNumTargetKeys(RangeChannel, 0, StartTick);
	}

	// Two channels above the limit give two warnings, each naming its own channel, also in the script results.
	SetNumTargetKeys(LimitedChannels[0].Channel, Limit + 1, StartTick);
	SetNumTargetKeys(LimitedChannels[2].Channel, Limit + 5, StartTick);
	Section->UpdateGenerationWarnings();
	TestEqual(TEXT("Two channels above the limit give two warnings"), Section->GetGenerationWarnings().Num(), NumWarningsWithoutTargets + 2);
	TestTrue(TEXT("Each of the two warnings names its channel"), FindWarning(*Section, LimitedChannels[0].Code, LimitedChannels[0].Name) != nullptr
		&& FindWarning(*Section, LimitedChannels[2].Code, LimitedChannels[2].Name) != nullptr);
	const TSharedPtr<FJsonObject> Status = ParseJson(AnimGenOffline->GetGenerationStatus(Section));
	const TSharedPtr<FJsonObject> PoseWarning = FindEntry(Status, TEXT("warnings"), TEXT("channel"), TEXT("TargetPoseChannel"));
	const TSharedPtr<FJsonObject> HandWarning = FindEntry(Status, TEXT("warnings"), TEXT("channel"), TEXT("LeftHandTargetChannel"));
	TestTrue(TEXT("GetGenerationStatus has the full body warning with code, channel and key count"), PoseWarning.IsValid()
		&& GetString(PoseWarning, TEXT("code")) == TEXT("Kimodo.TooManyTargetPoses") && GetNumber(PoseWarning, TEXT("num_keys")) == 21.0);
	TestTrue(TEXT("GetGenerationStatus has the left hand warning with code, channel and key count"), HandWarning.IsValid()
		&& GetString(HandWarning, TEXT("code")) == EffectorCode && GetNumber(HandWarning, TEXT("num_keys")) == 25.0
		&& !GetBool(HandWarning, TEXT("blocks_generation"), true));
	const TSharedPtr<FJsonObject> Description = ParseJson(AnimGenOffline->DescribeSection(Section));
	TestTrue(TEXT("DescribeSection has the warning too"),
		FindEntry(GetObject(Description, TEXT("generation")), TEXT("warnings"), TEXT("channel"), TEXT("LeftHandTargetChannel")).IsValid());
	TestTrue(TEXT("The section can still generate"), GetBool(Status, TEXT("can_generate"), false));

	// The target transform channel is never checked, however many keys it has.
	for (const FLimitedChannel& LimitedChannel : LimitedChannels)
	{
		SetNumTargetKeys(LimitedChannel.Channel, 0, StartTick);
	}
	SetNumTargetKeys(Generator->GetTargetTransformChannel(), Limit + 10, StartTick);
	Section->UpdateGenerationWarnings();
	TestEqual(TEXT("More than 20 target transform keys give no warning"), Section->GetGenerationWarnings().Num(), NumWarningsWithoutTargets);
	TestTrue(TEXT("The target transform row shows no icon"), Section->GetChannelWarningText(FName("TargetTransformChannel")).IsEmpty());
	SetNumTargetKeys(Generator->GetTargetTransformChannel(), 0, StartTick);

	// Kimodo generates each prompt segment on its own with the targets inside it, so the limit holds per segment.
	FMovieSceneAudioTriggerChannel* SegmentChannel = LimitedChannels[0].Channel;
	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	const int32 SectionStartFrame = FFrameRate::TransformTime(FFrameTime(StartTick), MovieScene->GetTickResolution(), DisplayRate).RoundToFrame().Value;
	const int32 TenSecondsInDisplayFrames = FMath::RoundToInt32(10.0 * DisplayRate.AsDecimal());
	Section->SetRange(TRange<FFrameNumber>(StartTick, StartTick + MovieScene->GetTickResolution().AsFrameNumber(20.0)));
	const TSharedPtr<FJsonObject> SegmentKeys = ParseJson(AnimGenOffline->SetAnimDescriptionKeys(Section,
		{SectionStartFrame, SectionStartFrame + TenSecondsInDisplayFrames}, {TEXT("A person walks forward."), TEXT("A person walks forward.")}));
	if (TestTrue(TEXT("Two prompt keys ten seconds apart split the section"), GetArrayNum(SegmentKeys, TEXT("segments")) == 2) && SegmentChannel)
	{
		const auto SetKeysOnModelFrames = [SegmentChannel, StartTick, TicksPerModelFrame](int32 NumKeys, int32 FirstModelFrame, int32 ModelFrameStep)
			{
				SegmentChannel->Reset();
				TMovieSceneChannelData<bool> ChannelData = SegmentChannel->GetData();
				for (int32 KeyIndex = 0; KeyIndex < NumKeys; ++KeyIndex)
				{
					ChannelData.AddKey(StartTick + TicksPerModelFrame * (FirstModelFrame + KeyIndex * ModelFrameStep), true);
				}
			};
		SetKeysOnModelFrames(30, 0, 20);
		Section->UpdateGenerationWarnings();
		TestEqual(TEXT("30 keys spread over two prompt segments, 15 in each, give no warning"), Section->GetGenerationWarnings().Num(), NumWarningsWithoutTargets);

		SetKeysOnModelFrames(21, 300, 14);
		Section->UpdateGenerationWarnings();
		const FAnimGenOfflineGenerationWarning* SegmentWarning = FindWarning(*Section, LimitedChannels[0].Code, LimitedChannels[0].Name);
		TestEqual(TEXT("21 keys inside one prompt segment give one warning"), Section->GetGenerationWarnings().Num(), NumWarningsWithoutTargets + 1);
		TestTrue(TEXT("The warning names the segment, its time span and its 21 keys"), SegmentWarning && SegmentWarning->NumChannelKeys == 21
			&& SegmentWarning->Message.ToString().Contains(TEXT("21 keys in prompt segment 2, 10.0 s to 20.0 s")));
		SetNumTargetKeys(SegmentChannel, 0, StartTick);
	}
	AnimGenOffline->SetAnimDescriptionKeys(Section, {}, {});
	return true;
}

// 1. Setup: put an FToolsFixture in place whose control requests are recorded and answered by the test.
// 2. With no worker running, call LoadModel with a 120 second wait and verify the result is finished and loaded with the GetModelStatus fields, and that one load_model request went out that may start a worker, with the cuda device and a 900 second idle timeout.
// 3. Make the worker fail with marked up text and verify the expected script error quotes the reason without the markup.
// 4. Leave the request unfinished and verify the result says the load goes on and points to GetModelStatus.
// 5. Verify a load during a generation and a wait of zero seconds are refused without sending a request.
// 6. Cleanup: the scoped overrides end and the fixture deletes its config file.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoScriptingLoadModelTest, "Animation.AnimGenOffline.Kimodo.Scripting.LoadModel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoScriptingLoadModelTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Tests::Scripting;

	UKimodoScriptingSubsystem* Kimodo = FindKimodoScripting();
	FToolsFixture Fixture(TEXT("KimodoScriptingLoadModelTest.ini"));
	if (!TestNotNull(TEXT("The Kimodo scripting subsystem exists"), Kimodo) || !Kimodo || !TestNotNull(TEXT("The test settings exist"), Fixture.Settings.Get()))
	{
		return false;
	}
	const UE::Kimodo::Scripting::FScopedTestOverrides ScopedOverrides(Fixture.Overrides);

	// A worker that does not run: the load starts it and the status reports the model the worker then holds.
	Fixture.Worker.bIsRunning = false;
	Fixture.Worker.ModelState = EAnimGenOfflineWorkerModelState::NotLoaded;
	const TSharedPtr<FJsonObject> Loaded = ParseJson(Kimodo->LoadModel(120.0f));
	if (TestTrue(TEXT("LoadModel returns the model status"), Loaded.IsValid()))
	{
		TestTrue(TEXT("The load finished and the worker reports the model as loaded"), Loaded->GetBoolField(TEXT("load_finished"))
			&& GetString(Loaded, TEXT("model_state")) == TEXT("loaded") && !Loaded->GetBoolField(TEXT("worker_was_running")));
		TestTrue(TEXT("The status has the fields of GetModelStatus"), Loaded->HasField(TEXT("loaded")) && Loaded->HasField(TEXT("configured"))
			&& Loaded->HasField(TEXT("last_request")) && Loaded->HasField(TEXT("load_seconds")));
	}
	TestTrue(TEXT("One load request went out, which may start the worker and waits as asked"), Fixture.NumControlRequests == 1
		&& Fixture.LastControlRequestKind == TEXT("load_model") && Fixture.bLastControlLaunchesWorker && Fixture.LastControlTimeoutSeconds == 120.0);
	TestTrue(TEXT("The request carries the configured device and idle timeout"), Fixture.LastControlDevice == TEXT("cuda")
		&& Fixture.LastControlIdleSeconds == 900.0f);

	// A load the worker fails raises the reason of the worker without its markup.
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	Fixture.ControlRequestError = TEXT("**No Hugging Face token is configured.**");
	AddExpectedMessagePlain(TEXT("LoadModel: the Kimodo worker could not load the model: No Hugging Face token is configured."), ELogVerbosity::Error,
		EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A failed load raises"), Kimodo->LoadModel().IsEmpty());

	// A load that outlasts its wait goes on in the worker, and the result says so.
	Fixture.ControlRequestError.Reset();
	Fixture.bControlRequestFinishes = false;
	const TSharedPtr<FJsonObject> Pending = ParseJson(Kimodo->LoadModel(1.0f));
	TestTrue(TEXT("A load past its wait returns the status with a note"), Pending.IsValid() && !Pending->GetBoolField(TEXT("load_finished"))
		&& GetString(Pending, TEXT("load_note")).Contains(TEXT("GetModelStatus")));

	// A generation loads the model itself, and a wait outside its range is refused, both before anything is sent.
	Fixture.bControlRequestFinishes = true;
	Fixture.StartWorker(true);
	const int32 NumRequestsBefore = Fixture.NumControlRequests;
	AddExpectedMessagePlain(TEXT("LoadModel: a generation is queued or running"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A load during a generation is refused"), Kimodo->LoadModel().IsEmpty());
	AddExpectedMessagePlain(TEXT("TimeoutSeconds must be a number from 1 to 3600"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("A wait of zero seconds is refused"), Kimodo->LoadModel(0.0f).IsEmpty());
	TestEqual(TEXT("Refused loads send nothing"), Fixture.NumControlRequests, NumRequestsBefore);
	return true;
}

// 1. Setup: put an FToolsFixture in place with an idle running worker.
// 2. Turn the idle unload off with 30 minutes in one call and verify both changes, the effect naming the send, one apply_settings request with no idle timeout that starts no worker, and both values in the config file.
// 3. Verify minutes alone are refused while the unload is off, with a message that names the value to send.
// 4. Turn it on with 5 minutes and verify the 300 second timeout is sent.
// 5. Verify a generating worker and a missing worker get no request, with effects that say why.
// 6. Verify a send the worker refuses is reported with its reason while the change stays.
// 7. Verify 0 minutes are listed as clamped from 0 to 1.
// 8. Cleanup: the scoped overrides end and the fixture deletes its config file.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoScriptingIdleSettingsTest, "Animation.AnimGenOffline.Kimodo.Scripting.IdleSettings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoScriptingIdleSettingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Tests::Scripting;

	UKimodoScriptingSubsystem* Kimodo = FindKimodoScripting();
	FToolsFixture Fixture(TEXT("KimodoScriptingIdleSettingsTest.ini"));
	UKimodoSettings* KimodoSettings = Fixture.Settings.Get();
	if (!TestNotNull(TEXT("The Kimodo scripting subsystem exists"), Kimodo) || !Kimodo || !TestNotNull(TEXT("The test settings exist"), KimodoSettings) || !KimodoSettings)
	{
		return false;
	}
	const UE::Kimodo::Scripting::FScopedTestOverrides ScopedOverrides(Fixture.Overrides);
	Fixture.StartWorker(false);

	// Off with minutes in one call: the minutes are set while the unload is on, then the unload goes off. The idle worker gets it at once.
	TSharedPtr<FJsonObject> Changed = ParseJson(Kimodo->SetSettings(TEXT("{\"bUnloadModelWhenIdle\": false, \"IdleUnloadMinutes\": 30}")));
	if (TestTrue(TEXT("The unload off with its minutes returns the settings"), Changed.IsValid()))
	{
		TestEqual(TEXT("Both idle settings are named as changed"), GetArrayNum(Changed, TEXT("changed")), 2);
		TestTrue(TEXT("The idle settings were sent to the running worker"), Changed->GetBoolField(TEXT("idle_settings_sent_to_worker"))
			&& HasEffect(Changed, TEXT("were sent to the running Kimodo worker")));
	}
	TestTrue(TEXT("The unload is off and the minutes are kept"), !KimodoSettings->bUnloadModelWhenIdle && KimodoSettings->IdleUnloadMinutes == 30);
	TestTrue(TEXT("The worker got a settings request with no idle timeout, which it may not start for"), Fixture.NumControlRequests == 1
		&& Fixture.LastControlRequestKind == TEXT("apply_settings") && Fixture.LastControlIdleSeconds == 0.0f && !Fixture.bLastControlLaunchesWorker);
	TestTrue(TEXT("Both idle settings are saved"), Fixture.ReadConfigFile().Contains(TEXT("bUnloadModelWhenIdle=False"))
		&& Fixture.ReadConfigFile().Contains(TEXT("IdleUnloadMinutes=30")));

	// Minutes alone still need the unload on, and the refusal names the value to send.
	AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessagePlain(TEXT("Send \"bUnloadModelWhenIdle\": true in the same call"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("Minutes alone are refused while the unload is off"), Kimodo->SetSettings(TEXT("{\"IdleUnloadMinutes\": 10}")).IsEmpty());

	// On again with minutes in one call.
	Changed = ParseJson(Kimodo->SetSettings(TEXT("{\"bUnloadModelWhenIdle\": true, \"IdleUnloadMinutes\": 5}")));
	TestTrue(TEXT("The unload on with its minutes is sent with the new timeout"), Changed.IsValid() && Changed->GetBoolField(TEXT("idle_settings_sent_to_worker"))
		&& KimodoSettings->bUnloadModelWhenIdle && KimodoSettings->IdleUnloadMinutes == 5 && Fixture.LastControlIdleSeconds == 300.0f);

	// A worker that generates gets the timeout with its next request, so nothing is sent now.
	Fixture.StartWorker(true);
	const int32 NumRequestsBefore = Fixture.NumControlRequests;
	Changed = ParseJson(Kimodo->SetSettings(TEXT("{\"IdleUnloadMinutes\": 7}")));
	TestTrue(TEXT("During a generation the timeout waits for the next request"), Changed.IsValid() && !Changed->GetBoolField(TEXT("idle_settings_sent_to_worker"))
		&& HasEffect(Changed, TEXT("next generation request")) && Fixture.NumControlRequests == NumRequestsBefore);

	// Without a worker there is nothing to send to.
	Fixture.StartWorker(false);
	Fixture.Worker.bIsRunning = false;
	Changed = ParseJson(Kimodo->SetSettings(TEXT("{\"IdleUnloadMinutes\": 8}")));
	TestTrue(TEXT("Without a worker nothing is sent"), Changed.IsValid() && !Changed->GetBoolField(TEXT("idle_settings_sent_to_worker"))
		&& HasEffect(Changed, TEXT("No Kimodo worker runs")) && Fixture.NumControlRequests == NumRequestsBefore);

	// A send the worker fails is reported with its reason, and the change itself stays.
	Fixture.StartWorker(false);
	Fixture.ControlRequestError = TEXT("the test worker refused");
	Changed = ParseJson(Kimodo->SetSettings(TEXT("{\"IdleUnloadMinutes\": 9}")));
	TestTrue(TEXT("A failed send is reported with its reason"), Changed.IsValid() && !Changed->GetBoolField(TEXT("idle_settings_sent_to_worker"))
		&& HasEffect(Changed, TEXT("the test worker refused")) && KimodoSettings->IdleUnloadMinutes == 9);

	// A clamped number is listed with the asked and the applied value.
	Fixture.ControlRequestError.Reset();
	Changed = ParseJson(Kimodo->SetSettings(TEXT("{\"IdleUnloadMinutes\": 0}")));
	const TArray<TSharedPtr<FJsonValue>>* ClampedValues = nullptr;
	const TSharedPtr<FJsonObject>* ClampedEntry = nullptr;
	TestTrue(TEXT("The clamped minutes are listed"), Changed.IsValid() && Changed->TryGetArrayField(TEXT("clamped"), ClampedValues) && ClampedValues
		&& ClampedValues->Num() == 1 && (*ClampedValues)[0].IsValid() && (*ClampedValues)[0]->TryGetObject(ClampedEntry) && ClampedEntry && ClampedEntry->IsValid()
		&& GetString(*ClampedEntry, TEXT("property")) == TEXT("IdleUnloadMinutes") && GetNumber(*ClampedEntry, TEXT("requested")) == 0.0
		&& GetNumber(*ClampedEntry, TEXT("applied")) == 1.0);
	return true;
}

// 1. Setup: find the Kimodo scripting subsystem and create a Kimodo generator editor, with no overrides so the real worker state is read.
// 2. Call AddGenerationReportFacts and GetModelStatus.
// 3. Verify the facts come from the worker, hold the model state, loaded configuration, last request and settings match, and that the model state equals the one GetModelStatus reports.
// 4. Cleanup: the editor is released by TStrongObjectPtr. Nothing is changed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoScriptingGenerationFactsTest, "Animation.AnimGenOffline.Kimodo.Scripting.GenerationFacts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoScriptingGenerationFactsTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Tests::Scripting;

	UKimodoScriptingSubsystem* Kimodo = FindKimodoScripting();
	const TStrongObjectPtr<UKimodoPoseGeneratorEditor> Editor(UKimodoPoseGeneratorEditor::MakeInstance(GetTransientPackage()));
	if (!TestNotNull(TEXT("The Kimodo scripting subsystem exists"), Kimodo) || !Kimodo || !TestNotNull(TEXT("The Kimodo editor object exists"), Editor.Get()))
	{
		return false;
	}
	const TSharedRef<FJsonObject> Facts = MakeShared<FJsonObject>();
	const bool bHasFacts = Editor->AddGenerationReportFacts(*Facts);
	const TSharedPtr<FJsonObject> Status = ParseJson(Kimodo->GetModelStatus());
	TestTrue(TEXT("Kimodo reports facts from its worker"), bHasFacts && GetString(Facts, TEXT("source")) == TEXT("worker"));
	TestTrue(TEXT("The facts hold the model state, the loaded devices and the last request"), Facts->HasField(TEXT("model_state"))
		&& Facts->HasField(TEXT("loaded")) && Facts->HasField(TEXT("last_request")) && Facts->HasField(TEXT("settings_match")));
	TestEqual(TEXT("The model state is the one GetModelStatus reports"), GetString(Facts, TEXT("model_state")), GetString(Status, TEXT("model_state")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
