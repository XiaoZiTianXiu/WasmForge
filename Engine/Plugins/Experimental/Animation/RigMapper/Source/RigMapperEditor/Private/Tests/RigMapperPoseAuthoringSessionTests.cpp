// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperAuthoringSetupResolver.h"
#include "CrossRig/RigMapperPoseAuthoringSessionIO.h"
#include "CrossRig/RigMapperPoseAuthoringTypes.h"
#include "CrossRig/RigMapperPoseAuthoringViewModel.h"
#include "CrossRig/SRigMapperPosePairsPanel.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformFile.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Templates/Function.h"

#include <limits>

namespace UE::RigMapper::PoseAuthoringSessionTests::Private
{
	FRigMapperPoseAuthoringSession MakeSession()
	{
		FRigMapperPoseAuthoringSession Session;
		Session.GroupId = FGuid(1, 2, 3, 4);
		Session.Label = TEXT("Face session");
		Session.DefinitionPath = TEXT("/Game/RigMapper/TestDefinition.TestDefinition");
		Session.Rule = ERigMapperAuthoringRule::CombinedExpression;
		Session.Source.Settings.Mesh = FSoftObjectPath(TEXT("/Game/Test/Source.Source"));
		Session.Source.Settings.ControlRig = FSoftObjectPath(TEXT("/Game/Test/Rig.Rig_C"));
		Session.Source.Settings.PostProcessAnimBlueprint = FSoftObjectPath(TEXT("/Game/Test/Post.Post_C"));
		Session.Source.Settings.Animation = FSoftObjectPath(TEXT("/Game/Test/Animation.Animation"));
		Session.Source.Settings.Provider = ERigMapperAuthoringProvider::AnimationFrame;
		Session.Source.Settings.TimeSeconds = 1.25;
		Session.Source.Settings.bFrozenFrame = true;
		FRigMapperAuthoringChannel Channel;
		Channel.Name = TEXT("Jaw");
		Channel.Origin = TEXT("Imported curve");
		Channel.Value = 0.0;
		Channel.NeutralValue = -0.125;
		Channel.MixerWeight = 0.75;
		Channel.SliderMin = -1.0;
		Channel.SliderMax = 2.0;
		Channel.bIncluded = true;
		Channel.bEditable = false;
		Session.Source.Channels.Add(Channel);
		Channel.Name = TEXT("jaw");
		Channel.Value = 0.5;
		Session.Source.Channels.Add(Channel);
		Session.Source.Neutral.Values.Emplace(TEXT("Jaw"), 0.0);
		Session.Source.Neutral.Values.Emplace(TEXT("jaw"), 0.125);
		Session.Source.Neutral.Provider = ERigMapperPoseCaptureProvider::AnimFrame;
		Session.Source.Neutral.CapturedAtUtc = FDateTime(638700000000000123LL);
		Session.Target = Session.Source;
		Session.Target.Settings.Provider = ERigMapperAuthoringProvider::ControlCurves;
		Session.Target.Neutral.Provider = ERigMapperPoseCaptureProvider::ControlRigControls;
		FRigMapperPosePair Pair;
		Pair.Label = TEXT("Jaw pose");
		Pair.Source = Session.Source.Neutral;
		Pair.TargetReference = Session.Target.Neutral;
		Pair.CapturedAtUtc = FDateTime(638700000000000456LL);
		Session.Examples.Add(Pair);
		FRigMapperAuthoringChannel ExcludedChannel;
		ExcludedChannel.Name = TEXT("Excluded");
		ExcludedChannel.Value = 0.625;
		ExcludedChannel.bIncluded = false;
		Session.Source.Channels.Add(ExcludedChannel);
		Session.Target.Channels.Add(ExcludedChannel);
		FRigMapperAuthoringExampleReplay Replay;
		Replay.Label = Pair.Label;
		Replay.SourceSettings = Session.Source.Settings;
		Replay.TargetSettings = Session.Target.Settings;
		Replay.SourceSettings.TimeSeconds = 2.5;
		Replay.SourceSettings.bFrozenFrame = false;
		Replay.TargetSettings.TimeSeconds = 3.75;
		Replay.SourcePose = Pair.Source;
		Replay.TargetPose = Pair.TargetReference;
		Replay.SourcePose.Values.Emplace(ExcludedChannel.Name, ExcludedChannel.Value);
		Replay.TargetPose.Values.Emplace(ExcludedChannel.Name, 0.0);
		Session.ExampleReplays.Add(Replay);
		return Session;
	}

	FString JsonString(const TSharedRef<FJsonObject>& Object)
	{
		FString Json;
		FJsonSerializer::Serialize(Object, TJsonWriterFactory<>::Create(&Json));
		return Json;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperPoseSessionRoundTripTest,
	"RigMapper.CrossRig.PoseAuthoring.Session.RoundTrip", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPoseSessionRoundTripTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::PoseAuthoringSessionTests::Private;
	const FRigMapperPoseAuthoringSession Original = MakeSession();
	FString Json;
	FString Error;
	if (!TestTrue(TEXT("Serialize"), FRigMapperPoseAuthoringSessionIO::Serialize(Original, Json, Error)))
	{
		AddError(Error);
		return false;
	}
	FRigMapperPoseAuthoringSession Restored;
	if (!TestTrue(TEXT("Deserialize"), FRigMapperPoseAuthoringSessionIO::Deserialize(Json, Restored, Error)))
	{
		AddError(Error);
		return false;
	}
	TestFalse(TEXT("Mapped preview is not persisted"), Json.Contains(TEXT("TargetMapped")));
	TestEqual(TEXT("Group identity"), Restored.GroupId, Original.GroupId);
	TestEqual(TEXT("Definition path"), Restored.DefinitionPath, Original.DefinitionPath);
	if (!TestEqual(TEXT("Channel count including excluded"), Restored.Source.Channels.Num(), 3))
	{
		return false;
	}
	if (!TestEqual(TEXT("Example count"), Restored.Examples.Num(), 1))
	{
		return false;
	}
	TestTrue(TEXT("First spelling"), Restored.Source.Channels[0].Name.Equals(TEXT("Jaw"), ESearchCase::CaseSensitive));
	TestTrue(TEXT("Second spelling"), Restored.Source.Channels[1].Name.Equals(TEXT("jaw"), ESearchCase::CaseSensitive));
	TestEqual(TEXT("Channel neutral"), Restored.Source.Channels[0].NeutralValue, -0.125);
	TestEqual(TEXT("Mixer weight"), Restored.Source.Channels[0].MixerWeight, 0.75);
	TestTrue(TEXT("Included"), Restored.Source.Channels[0].bIncluded);
	TestFalse(TEXT("Editable"), Restored.Source.Channels[0].bEditable);
	TestTrue(TEXT("Frozen time"), Restored.Source.Settings.bFrozenFrame);
	TestEqual(TEXT("Time"), Restored.Source.Settings.TimeSeconds, 1.25);
	const FRigMapperPoseSnapshot& Snapshot = Restored.Examples[0].Source;
	if (TestNotNull(TEXT("Explicit zero remains present"), Snapshot.FindValue(TEXT("Jaw"))))
	{
		TestEqual(TEXT("Explicit zero value"), Snapshot.FindValue(TEXT("Jaw"))->Value, 0.0);
	}
	TestNull(TEXT("Unmeasured value remains missing"), Snapshot.FindValue(TEXT("Missing")));
	TestEqual(TEXT("Snapshot ticks retain sub-millisecond precision"), Snapshot.CapturedAtUtc, Original.Source.Neutral.CapturedAtUtc);
	TestEqual(TEXT("Example timestamp"), Restored.Examples[0].CapturedAtUtc, Original.Examples[0].CapturedAtUtc);
	if (!TestEqual(TEXT("Replay count"), Restored.ExampleReplays.Num(), 1))
	{
		return false;
	}
	const FRigMapperAuthoringExampleReplay& Replay = Restored.ExampleReplays[0];
	const FRigMapperAuthoringExampleReplay& OriginalReplay = Original.ExampleReplays[0];
	TestTrue(TEXT("Exact replay label"), Replay.Label.Equals(OriginalReplay.Label, ESearchCase::CaseSensitive));
	TestEqual(TEXT("Replay source time differs from session"), Replay.SourceSettings.TimeSeconds, 2.5);
	TestEqual(TEXT("Replay target time differs from session"), Replay.TargetSettings.TimeSeconds, 3.75);
	TestFalse(TEXT("Replay source frozen state"), Replay.SourceSettings.bFrozenFrame);
	TestTrue(TEXT("Replay target frozen state"), Replay.TargetSettings.bFrozenFrame);
	TestEqual(TEXT("Replay animation asset"), Replay.SourceSettings.Animation, OriginalReplay.SourceSettings.Animation);
	TestEqual(TEXT("Replay source provider"), Replay.SourceSettings.Provider, OriginalReplay.SourceSettings.Provider);
	TestEqual(TEXT("Replay target provider"), Replay.TargetSettings.Provider, OriginalReplay.TargetSettings.Provider);
	TestEqual(TEXT("Replay source capture time"), Replay.SourcePose.CapturedAtUtc, OriginalReplay.SourcePose.CapturedAtUtc);
	TestEqual(TEXT("Replay target capture time"), Replay.TargetPose.CapturedAtUtc, OriginalReplay.TargetPose.CapturedAtUtc);
	TestFalse(TEXT("Replay does not change channel inclusion"), Restored.Source.Channels[2].bIncluded);
	TestNull(TEXT("Excluded source is not fitting evidence"), Restored.Examples[0].Source.FindValue(TEXT("Excluded")));
	TestNull(TEXT("Excluded target is not fitting evidence"), Restored.Examples[0].TargetReference.FindValue(TEXT("Excluded")));
	if (TestNotNull(TEXT("Full replay contains excluded source channel"), Replay.SourcePose.FindValue(TEXT("Excluded"))))
	{
		TestEqual(TEXT("Excluded source value preserved"), Replay.SourcePose.FindValue(TEXT("Excluded"))->Value, 0.625);
	}
	if (TestNotNull(TEXT("Full replay contains explicit excluded target zero"), Replay.TargetPose.FindValue(TEXT("Excluded"))))
	{
		TestEqual(TEXT("Excluded target zero preserved"), Replay.TargetPose.FindValue(TEXT("Excluded"))->Value, 0.0);
	}
	TestNull(TEXT("Unmeasured replay value remains missing"), Replay.SourcePose.FindValue(TEXT("Missing")));
	FString Reserialized;
	TestTrue(TEXT("Reserialize"), FRigMapperPoseAuthoringSessionIO::Serialize(Restored, Reserialized, Error));
	TestEqual(TEXT("Stable complete round trip"), Reserialized, Json);
	FRigMapperPoseAuthoringSession PartialReplay = Original;
	PartialReplay.ExampleReplays[0].SourcePose.Values.Reset();
	FString PartialJson;
	TestTrue(TEXT("Backend preserves incomplete replay without guessing"),
		FRigMapperPoseAuthoringSessionIO::Serialize(PartialReplay, PartialJson, Error));
	TestTrue(TEXT("Backend loads incomplete replay"),
		FRigMapperPoseAuthoringSessionIO::Deserialize(PartialJson, PartialReplay, Error));
	TestTrue(TEXT("Missing physical values are not populated from fitting evidence"), PartialReplay.ExampleReplays[0].SourcePose.IsEmpty());
	TSharedPtr<FJsonObject> LegacyObject;
	if (!TestTrue(TEXT("Parse legacy fixture"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), LegacyObject)))
	{
		return false;
	}
	LegacyObject->RemoveField(TEXT("ExampleReplays"));
	TestTrue(TEXT("Missing replay collection remains compatible"),
		FRigMapperPoseAuthoringSessionIO::Deserialize(JsonString(LegacyObject.ToSharedRef()), Restored, Error));
	TestEqual(TEXT("Missing replay collection clears prior replay state"), Restored.ExampleReplays.Num(), 0);
	TestEqual(TEXT("Legacy fitting evidence preserved"), Restored.Examples.Num(), 1);
	TestEqual(TEXT("Current sessions report the current schema"), Restored.LoadedSchemaVersion,
		FRigMapperPoseAuthoringSession::SchemaVersion);
	LegacyObject->SetNumberField(TEXT("SchemaVersion"), 1);
	TestTrue(TEXT("Schema-1 sessions still load"),
		FRigMapperPoseAuthoringSessionIO::Deserialize(JsonString(LegacyObject.ToSharedRef()), Restored, Error));
	TestEqual(TEXT("Schema-1 sessions are flagged for post-process migration"), Restored.LoadedSchemaVersion, 1);
	const TFunction<int32(const FRigMapperPoseAuthoringSession&)> WrittenVersion =
		[this, &Error](const FRigMapperPoseAuthoringSession& InSession)
	{
		FString Written;
		TSharedPtr<FJsonObject> WrittenObject;
		if (!TestTrue(TEXT("Session reserializes"), FRigMapperPoseAuthoringSessionIO::Serialize(InSession, Written, Error))
			|| !TestTrue(TEXT("Reserialized session parses"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Written), WrittenObject)))
		{
			return -1;
		}
		return static_cast<int32>(WrittenObject->GetNumberField(TEXT("SchemaVersion")));
	};
	// Relabeling unmigrated data as current would make its empty post-process fields mean "none" forever.
	TestEqual(TEXT("An unmigrated schema-1 session is saved as schema 1"), WrittenVersion(Restored), 1);
	TestTrue(TEXT("Migration reports a schema-1 session"), UE::RigMapper::PoseAuthoring::MigrateSessionToCurrentSchema(Restored).bWasOlder);
	TestEqual(TEXT("Migration marks the session current"), Restored.LoadedSchemaVersion, FRigMapperPoseAuthoringSession::SchemaVersion);
	TestEqual(TEXT("Explicit post-process values are untouched by migration"),
		Restored.Source.Settings.PostProcessAnimBlueprint.ToString(), Original.Source.Settings.PostProcessAnimBlueprint.ToString());
	TestEqual(TEXT("A migrated session is saved as the current schema"), WrittenVersion(Restored), FRigMapperPoseAuthoringSession::SchemaVersion);
	TestFalse(TEXT("A current session needs no migration"), UE::RigMapper::PoseAuthoring::MigrateSessionToCurrentSchema(Restored).bWasOlder);
	FRigMapperPoseAuthoringSession Empty;
	TestTrue(TEXT("Default empty session serializes"), FRigMapperPoseAuthoringSessionIO::Serialize(Empty, Json, Error));
	TestTrue(TEXT("Default empty session deserializes"), FRigMapperPoseAuthoringSessionIO::Deserialize(Json, Restored, Error));
	TestTrue(TEXT("Empty capture remains empty"), Restored.Source.Neutral.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperPoseSessionRejectJsonTest,
	"RigMapper.CrossRig.PoseAuthoring.Session.RejectInvalidJson", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPoseSessionRejectJsonTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::PoseAuthoringSessionTests::Private;
	FRigMapperPoseAuthoringSession Sentinel = MakeSession();
	FString Baseline;
	FString Error;
	if (!TestTrue(TEXT("Serialize baseline"), FRigMapperPoseAuthoringSessionIO::Serialize(Sentinel, Baseline, Error)))
	{
		return false;
	}
	const TFunction<void(const FString&, const TCHAR*)> Reject =
		[this, &Sentinel, &Baseline, &Error](const FString& Json, const TCHAR* Description)
	{
		TestFalse(Description, FRigMapperPoseAuthoringSessionIO::Deserialize(Json, Sentinel, Error));
		TestFalse(TEXT("Failure has diagnostic"), Error.IsEmpty());
		FString After;
		TestTrue(TEXT("Sentinel remains valid"), FRigMapperPoseAuthoringSessionIO::Serialize(Sentinel, After, Error));
		TestEqual(TEXT("Failed read does not mutate output"), After, Baseline);
	};
	const TFunction<FString(TFunctionRef<void(const TSharedRef<FJsonObject>&)>)> Mutate =
		[&Baseline](TFunctionRef<void(const TSharedRef<FJsonObject>&)> Mutation)
	{
		TSharedPtr<FJsonObject> Object;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Baseline), Object);
		Mutation(Object.ToSharedRef());
		return JsonString(Object.ToSharedRef());
	};
	Reject(Baseline.Left(Baseline.Len() / 2), TEXT("Truncated JSON"));
	Reject(TEXT("[]"), TEXT("Wrong root type"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->SetNumberField(TEXT("SchemaVersion"), FRigMapperPoseAuthoringSession::SchemaVersion + 1);
	}), TEXT("Future schema"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->SetNumberField(TEXT("SchemaVersion"), 0);
	}), TEXT("Unknown old schema"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->SetStringField(TEXT("Rule"), TEXT("Unknown"));
	}), TEXT("Unknown rule"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->GetObjectField(TEXT("Source"))->GetObjectField(TEXT("Settings"))->SetStringField(TEXT("Provider"), TEXT("Unknown"));
	}), TEXT("Unknown authoring provider"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->GetObjectField(TEXT("Source"))->GetObjectField(TEXT("Neutral"))->SetStringField(TEXT("Provider"), TEXT("Unknown"));
	}), TEXT("Unknown capture provider"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->GetObjectField(TEXT("Source"))->GetObjectField(TEXT("Settings"))->SetNumberField(TEXT("TimeSeconds"), -1.0);
	}), TEXT("Negative time"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->GetObjectField(TEXT("Source"))->GetArrayField(TEXT("Channels"))[0]->AsObject()->RemoveField(TEXT("Value"));
	}), TEXT("Missing channel value is not zero"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->GetObjectField(TEXT("Source"))->GetArrayField(TEXT("Channels"))[0]->AsObject()->SetStringField(TEXT("Value"), TEXT("NaN"));
	}), TEXT("String number rejected"));
	const FString Overflow = Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->GetObjectField(TEXT("Source"))->GetArrayField(TEXT("Channels"))[0]->AsObject()
			->SetStringField(TEXT("Value"), TEXT("OVERFLOW_NUMBER"));
	});
	Reject(Overflow.Replace(TEXT("\"OVERFLOW_NUMBER\""), TEXT("1e999")), TEXT("Overflowing number rejected"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->GetObjectField(TEXT("Source"))->GetArrayField(TEXT("Channels"))[0]->AsObject()->SetNumberField(TEXT("SliderMin"), 3.0);
	}), TEXT("Reversed range"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->GetObjectField(TEXT("Source"))->GetArrayField(TEXT("Channels"))[1]->AsObject()->SetStringField(TEXT("Name"), TEXT("Jaw"));
	}), TEXT("Exact duplicate channel"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->GetObjectField(TEXT("Source"))->GetObjectField(TEXT("Neutral"))->GetArrayField(TEXT("Values"))[0]->AsObject()
			->RemoveField(TEXT("Value"));
	}), TEXT("Missing snapshot value is not zero"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->GetObjectField(TEXT("Source"))->GetObjectField(TEXT("Neutral"))->GetArrayField(TEXT("Values"))[1]->AsObject()
			->SetStringField(TEXT("Name"), TEXT("Jaw"));
	}), TEXT("Exact duplicate snapshot name"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		TArray<TSharedPtr<FJsonValue>> Examples = Root->GetArrayField(TEXT("Examples"));
		const TSharedPtr<FJsonValue> Duplicate = Examples[0];
		Examples.Add(Duplicate);
		Root->SetArrayField(TEXT("Examples"), Examples);
	}), TEXT("Duplicate example label"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->GetObjectField(TEXT("Source"))->GetObjectField(TEXT("Neutral"))->SetStringField(TEXT("CapturedAtUtc"), TEXT("9999999999999999999"));
	}), TEXT("Invalid timestamp"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->SetStringField(TEXT("ExampleReplays"), TEXT("Not an array"));
	}), TEXT("Replay collection must be an array"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->GetArrayField(TEXT("ExampleReplays"))[0]->AsObject()->SetStringField(TEXT("Label"), TEXT("Unknown pose"));
	}), TEXT("Orphan replay label"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->GetArrayField(TEXT("ExampleReplays"))[0]->AsObject()->SetStringField(TEXT("Label"), TEXT("jaw pose"));
	}), TEXT("Replay label match is case sensitive"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		TArray<TSharedPtr<FJsonValue>> Replays = Root->GetArrayField(TEXT("ExampleReplays"));
		const TSharedPtr<FJsonValue> Duplicate = Replays[0];
		Replays.Add(Duplicate);
		Root->SetArrayField(TEXT("ExampleReplays"), Replays);
	}), TEXT("Duplicate replay label"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->GetArrayField(TEXT("ExampleReplays"))[0]->AsObject()->GetObjectField(TEXT("SourceSettings"))
			->SetNumberField(TEXT("TimeSeconds"), -1.0);
	}), TEXT("Negative replay time"));
	Reject(Mutate([](const TSharedRef<FJsonObject>& Root)
	{
		Root->GetArrayField(TEXT("ExampleReplays"))[0]->AsObject()->GetObjectField(TEXT("TargetPose"))
			->GetArrayField(TEXT("Values"))[0]->AsObject()->RemoveField(TEXT("Value"));
	}), TEXT("Missing replay numeric value is not zero"));
	Reject(FString::ChrN(40, TEXT('[')) + FString::ChrN(40, TEXT(']')), TEXT("Excessive nesting"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperPoseSessionRejectStateTest,
	"RigMapper.CrossRig.PoseAuthoring.Session.RejectInvalidState", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPoseSessionRejectStateTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::PoseAuthoringSessionTests::Private;
	FString Json = TEXT("Unchanged output");
	FString Error;
	FRigMapperPoseAuthoringSession Session = MakeSession();
	Session.Source.Channels[0].Value = std::numeric_limits<double>::quiet_NaN();
	TestFalse(TEXT("NaN rejected"), FRigMapperPoseAuthoringSessionIO::Serialize(Session, Json, Error));
	Session.Source.Channels[0].Value = std::numeric_limits<double>::infinity();
	TestFalse(TEXT("Infinity rejected"), FRigMapperPoseAuthoringSessionIO::Serialize(Session, Json, Error));
	Session = MakeSession();
	Session.Source.Channels[0].Name.Reset();
	TestFalse(TEXT("Empty name rejected"), FRigMapperPoseAuthoringSessionIO::Serialize(Session, Json, Error));
	Session = MakeSession();
	Session.Rule = static_cast<ERigMapperAuthoringRule>(255);
	TestFalse(TEXT("Unknown in-memory enum rejected"), FRigMapperPoseAuthoringSessionIO::Serialize(Session, Json, Error));
	Session = MakeSession();
	Session.ExampleReplays[0].Label = TEXT("Unknown pose");
	TestFalse(TEXT("Orphan in-memory replay rejected"), FRigMapperPoseAuthoringSessionIO::Serialize(Session, Json, Error));
	Session = MakeSession();
	const FRigMapperAuthoringExampleReplay Duplicate = Session.ExampleReplays[0];
	Session.ExampleReplays.Add(Duplicate);
	TestFalse(TEXT("Duplicate in-memory replay rejected"), FRigMapperPoseAuthoringSessionIO::Serialize(Session, Json, Error));
	TestEqual(TEXT("Failed serialization preserves output"), Json, FString(TEXT("Unchanged output")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperPoseSessionFileTest,
	"RigMapper.CrossRig.PoseAuthoring.Session.Files", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPoseSessionFileTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::PoseAuthoringSessionTests::Private;
	IFileManager& Files = IFileManager::Get();
	IPlatformFile& Platform = FPlatformFileManager::Get().GetPlatformFile();
	const FString Directory = FPaths::Combine(FPaths::ProjectIntermediateDir(), TEXT("RigMapperSessionTests"), FGuid::NewGuid().ToString());
	const FString Filename = FPaths::Combine(Directory, TEXT("Session.json"));
	if (!TestTrue(TEXT("Create isolated test directory"), Files.MakeDirectory(*Directory, true)))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		Platform.SetReadOnly(*Filename, false);
		Files.DeleteDirectory(*Directory, false, true);
	};
	FRigMapperPoseAuthoringSession Session = MakeSession();
	FString Error;
	if (!TestTrue(TEXT("Initial save"), FRigMapperPoseAuthoringSessionIO::Save(Filename, Session, Error)))
	{
		AddError(Error);
		return false;
	}
	Session.Label = TEXT("Replacement");
	TestTrue(TEXT("Replace existing file"), FRigMapperPoseAuthoringSessionIO::Save(Filename, Session, Error));
	FRigMapperPoseAuthoringSession Loaded;
	TestTrue(TEXT("Load saved file"), FRigMapperPoseAuthoringSessionIO::Load(Filename, Loaded, Error));
	TestEqual(TEXT("Replacement reached disk"), Loaded.Label, Session.Label);
	FString Before;
	TestTrue(TEXT("Read baseline bytes"), FFileHelper::LoadFileToString(Before, *Filename));
	TestTrue(TEXT("Make only test fixture read-only"), Platform.SetReadOnly(*Filename, true));
	Session.Label = TEXT("Must not replace");
	TestFalse(TEXT("Read-only save fails"), FRigMapperPoseAuthoringSessionIO::Save(Filename, Session, Error));
	FString After;
	TestTrue(TEXT("Read protected file"), FFileHelper::LoadFileToString(After, *Filename));
	TestEqual(TEXT("Failed save retains original content"), After, Before);
	TestTrue(TEXT("Read-only attribute not bypassed"), Files.IsReadOnly(*Filename));
	TestFalse(TEXT("Missing parent save fails"),
		FRigMapperPoseAuthoringSessionIO::Save(FPaths::Combine(Directory, TEXT("Missing/Session.json")), Session, Error));
	TestFalse(TEXT("Missing load fails"), FRigMapperPoseAuthoringSessionIO::Load(FPaths::Combine(Directory, TEXT("Missing.json")), Loaded, Error));
	TestEqual(TEXT("Failed load preserves output"), Loaded.Label, FString(TEXT("Replacement")));
	TArray<FString> TemporaryFiles;
	Files.FindFiles(TemporaryFiles, *FPaths::Combine(Directory, TEXT("*.tmp")), true, false);
	TestEqual(TEXT("No abandoned temporary files"), TemporaryFiles.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperPoseWizardWidgetTest,
	"RigMapper.CrossRig.PoseAuthoring.WizardConstruction", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPoseWizardWidgetTest::RunTest(const FString& Parameters)
{
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	URigMapperDefinitionEditorGraph* Graph = NewObject<URigMapperDefinitionEditorGraph>(Definition, NAME_None, RF_Transactional);
	Graph->Initialize(Definition);
	TSharedRef<FRigMapperPoseAuthoringViewModel> ViewModel = MakeShared<FRigMapperPoseAuthoringViewModel>(Graph);
	TSharedRef<SRigMapperPosePairsPanel> Widget = SNew(SRigMapperPosePairsPanel, ViewModel);
	Widget->SlatePrepass(1.0f);
	TestFalse(TEXT("Opening wizard does not choose rigs implicitly"), ViewModel->IsConfigured());
	TestFalse(TEXT("Opening wizard does not dirty session"), ViewModel->IsDirty());
	TestTrue(TEXT("Clean setup can close without a prompt"), Widget->ConfirmClose());
	TestTrue(TEXT("Wizard constructs visible controls"), Widget->GetDesiredSize().X > 0.0);
	ViewModel->Shutdown();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
