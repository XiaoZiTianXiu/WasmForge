// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sequencer/Scripting/MovieSceneScriptingConstraint.h"
#include "Sequencer/Scripting/MovieSceneScriptingSpace.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::ControlRigEditor::Tests
{
	/** Message CheckScriptingChannelAccess raises for a channel or key with no live owning sequence and section. */
	static const TCHAR* MissingOwnerError = TEXT("A live sequence and section are required for channel access");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSpaceChannelTest, "AI.ControlRigEditorSequencer.ScriptingChannels.SpaceChannel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSpaceChannelTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture sequence is open with a Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}

	UMovieSceneScriptingSpaceChannel* Channel = Cast<UMovieSceneScriptingSpaceChannel>(
		UControlRigSequencerEditorLibrary::GetSpaceChannel(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, true));
	if (!TestNotNull(TEXT("GetSpaceChannel creates a space channel"), Channel))
	{
		const TArray<UMovieSceneSection*> Sections = Fixture.Track->GetAllSections();
		AddInfo(FString::Printf(TEXT("Control '%s': fixture section is the first section %d, CanCreateSpaceChannel %d, HasSpaceChannel %d, in channel map %d"),
			*Fixture.ControlName.ToString(), Sections.Num() > 0 && Sections[0] == Fixture.Section, Fixture.Section->CanCreateSpaceChannel(Fixture.ControlName),
			Fixture.Section->HasSpaceChannel(Fixture.ControlName), Fixture.Section->ControlChannelMap.Contains(Fixture.ControlName)));
		return false;
	}

	FMovieSceneControlRigSpaceBaseKey WorldKey;
	WorldKey.SpaceType = EMovieSceneControlRigSpaceType::World;
	UMovieSceneScriptingSpaceChannelKey* Key = nullptr;
	TestEqual(TEXT("AddKey succeeds"), CaptureScriptErrors([Channel, &Key, &WorldKey]() { Key = Channel->AddKey(FFrameNumber(0), WorldKey); }).Num(), 0);
	if (!TestNotNull(TEXT("AddKey returns the key"), Key))
	{
		return false;
	}
	TestEqual(TEXT("Channel has one key"), Channel->GetKeys().Num(), 1);
	const UMovieSceneScriptingChannel* BaseChannel = Channel;
	TestEqual(TEXT("GetNumKeys through the base channel counts the key"), BaseChannel->GetNumKeys(), 1);
	TestTrue(TEXT("Key stores the world space"), Key->GetValue().SpaceType == EMovieSceneControlRigSpaceType::World);

	FMovieSceneControlRigSpaceBaseKey ParentKey;
	ParentKey.SpaceType = EMovieSceneControlRigSpaceType::Parent;
	TestEqual(TEXT("SetValue succeeds"), CaptureScriptErrors([Key, &ParentKey]() { Key->SetValue(ParentKey); }).Num(), 0);
	TestTrue(TEXT("SetValue changes the key"), Key->GetValue().SpaceType == EMovieSceneControlRigSpaceType::Parent);
	TestEqual(TEXT("SetTime succeeds"), CaptureScriptErrors([Key]() { Key->SetTime(FFrameNumber(5)); }).Num(), 0);
	TestEqual(TEXT("SetTime moves the key"), Key->GetTime().FrameNumber, FFrameNumber(5));

	// A new space channel defaults to the control's current parent when that differs from its first parent.
	TestEqual(TEXT("Clearing the initial default succeeds"), CaptureScriptErrors([Channel]() { Channel->RemoveDefault(); }).Num(), 0);
	TestFalse(TEXT("No default before SetDefault"), Channel->HasDefault());
	TestEqual(TEXT("SetDefault succeeds"), CaptureScriptErrors([Channel, &WorldKey]() { Channel->SetDefault(WorldKey); }).Num(), 0);
	TestTrue(TEXT("SetDefault sets a default"), Channel->HasDefault());
	TestTrue(TEXT("GetDefault returns the default"), Channel->GetDefault().SpaceType == EMovieSceneControlRigSpaceType::World);
	TestEqual(TEXT("RemoveDefault succeeds"), CaptureScriptErrors([Channel]() { Channel->RemoveDefault(); }).Num(), 0);
	TestFalse(TEXT("RemoveDefault clears the default"), Channel->HasDefault());

	UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
	MovieScene->SetReadOnly(true);
	TestTrue(TEXT("AddKey rejects a read-only movie scene"),
		IsSingleError(CaptureScriptErrors([Channel, &WorldKey]() { Channel->AddKey(FFrameNumber(10), WorldKey); }), TEXT("The owning movie scene is read-only")));
	TestTrue(TEXT("SetValue rejects a read-only movie scene"),
		IsSingleError(CaptureScriptErrors([Key, &WorldKey]() { Key->SetValue(WorldKey); }), TEXT("The owning movie scene is read-only")));
	TestTrue(TEXT("RemoveKey rejects a read-only movie scene"),
		IsSingleError(CaptureScriptErrors([Channel, Key]() { Channel->RemoveKey(Key); }), TEXT("The owning movie scene is read-only")));
	TestEqual(TEXT("GetKeys still reads a read-only movie scene"), CaptureScriptErrors([Channel]() { Channel->GetKeys(); }).Num(), 0);
	TestEqual(TEXT("Rejected writes leave one key"), Channel->GetKeys().Num(), 1);
	MovieScene->SetReadOnly(false);

	TestEqual(TEXT("RemoveKey succeeds"), CaptureScriptErrors([Channel, Key]() { Channel->RemoveKey(Key); }).Num(), 0);
	TestEqual(TEXT("RemoveKey removes the key"), Channel->GetKeys().Num(), 0);
	TestEqual(TEXT("GetNumKeys counts no keys after RemoveKey"), Channel->GetNumKeys(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSpaceChannelMissingOwnerTest, "AI.ControlRigEditorSequencer.ScriptingChannels.SpaceChannelMissingOwner",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSpaceChannelMissingOwnerTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	TStrongObjectPtr<UMovieSceneScriptingSpaceChannel> Channel(NewObject<UMovieSceneScriptingSpaceChannel>(GetTransientPackage()));
	TStrongObjectPtr<UMovieSceneScriptingSpaceChannelKey> Key(NewObject<UMovieSceneScriptingSpaceChannelKey>(GetTransientPackage()));
	const FMovieSceneControlRigSpaceBaseKey SpaceKey;

	TestTrue(TEXT("AddKey raises without an owner"), IsSingleError(CaptureScriptErrors([this, &Channel, &SpaceKey]() { TestNull(TEXT("AddKey returns null"), Channel->AddKey(FFrameNumber(0), SpaceKey)); }), MissingOwnerError));
	TestTrue(TEXT("RemoveKey raises without an owner"), IsSingleError(CaptureScriptErrors([&Channel, &Key]() { Channel->RemoveKey(Key.Get()); }), MissingOwnerError));
	TestTrue(TEXT("GetKeys raises without an owner"), IsSingleError(CaptureScriptErrors([&Channel]() { Channel->GetKeys(); }), MissingOwnerError));
	TestTrue(TEXT("GetKeysByIndex raises without an owner"), IsSingleError(CaptureScriptErrors([&Channel]() { Channel->GetKeysByIndex({ 0 }); }), MissingOwnerError));
	TestTrue(TEXT("GetNumKeys raises without an owner"), IsSingleError(CaptureScriptErrors([this, &Channel]() { TestEqual(TEXT("GetNumKeys returns 0"), Channel->GetNumKeys(), 0); }), MissingOwnerError));
	TestTrue(TEXT("EvaluateKeys raises without an owner"), IsSingleError(CaptureScriptErrors([&Channel]() { Channel->EvaluateKeys(FSequencerScriptingRange(), FFrameRate(30, 1)); }), MissingOwnerError));
	TestTrue(TEXT("SetDefault raises without an owner"), IsSingleError(CaptureScriptErrors([&Channel, &SpaceKey]() { Channel->SetDefault(SpaceKey); }), MissingOwnerError));
	TestTrue(TEXT("GetDefault raises without an owner"), IsSingleError(CaptureScriptErrors([&Channel]() { Channel->GetDefault(); }), MissingOwnerError));
	TestTrue(TEXT("RemoveDefault raises without an owner"), IsSingleError(CaptureScriptErrors([&Channel]() { Channel->RemoveDefault(); }), MissingOwnerError));
	TestTrue(TEXT("HasDefault raises without an owner"), IsSingleError(CaptureScriptErrors([this, &Channel]() { TestFalse(TEXT("HasDefault returns false"), Channel->HasDefault()); }), MissingOwnerError));
	TestTrue(TEXT("Transform raises without an owner"), IsSingleError(CaptureScriptErrors([&Channel]() { Channel->Transform(FFrameNumber(1), 1.0, FFrameNumber(0), FSequencerScriptingRange()); }), MissingOwnerError));
	TestTrue(TEXT("Key SetTime raises without an owner"), IsSingleError(CaptureScriptErrors([&Key]() { Key->SetTime(FFrameNumber(1)); }), MissingOwnerError));
	TestTrue(TEXT("Key SetValue raises without an owner"), IsSingleError(CaptureScriptErrors([&Key, &SpaceKey]() { Key->SetValue(SpaceKey); }), MissingOwnerError));
	TestEqual(TEXT("GetNumKeys on the abstract channel class's default object returns 0"), GetDefault<UMovieSceneScriptingChannel>()->GetNumKeys(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerConstraintChannelMissingOwnerTest, "AI.ControlRigEditorSequencer.ScriptingChannels.ConstraintChannelMissingOwner",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerConstraintChannelMissingOwnerTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	TStrongObjectPtr<UMovieSceneScriptingConstraintChannel> Channel(NewObject<UMovieSceneScriptingConstraintChannel>(GetTransientPackage()));
	TStrongObjectPtr<UMovieSceneScriptingConstraintChannelKey> Key(NewObject<UMovieSceneScriptingConstraintChannelKey>(GetTransientPackage()));

	TestTrue(TEXT("AddKey raises without an owner"), IsSingleError(CaptureScriptErrors([this, &Channel]() { TestNull(TEXT("AddKey returns null"), Channel->AddKey(FFrameNumber(0), true)); }), MissingOwnerError));
	TestTrue(TEXT("RemoveKey raises without an owner"), IsSingleError(CaptureScriptErrors([&Channel, &Key]() { Channel->RemoveKey(Key.Get()); }), MissingOwnerError));
	TestTrue(TEXT("GetKeys raises without an owner"), IsSingleError(CaptureScriptErrors([&Channel]() { Channel->GetKeys(); }), MissingOwnerError));
	TestTrue(TEXT("GetKeysByIndex raises without an owner"), IsSingleError(CaptureScriptErrors([&Channel]() { Channel->GetKeysByIndex({ 0 }); }), MissingOwnerError));
	TestTrue(TEXT("GetNumKeys raises without an owner"), IsSingleError(CaptureScriptErrors([this, &Channel]() { TestEqual(TEXT("GetNumKeys returns 0"), Channel->GetNumKeys(), 0); }), MissingOwnerError));
	TestTrue(TEXT("EvaluateKeys raises without an owner"), IsSingleError(CaptureScriptErrors([&Channel]() { Channel->EvaluateKeys(FSequencerScriptingRange(), FFrameRate(30, 1)); }), MissingOwnerError));
	TestTrue(TEXT("SetDefault raises without an owner"), IsSingleError(CaptureScriptErrors([&Channel]() { Channel->SetDefault(true); }), MissingOwnerError));
	TestTrue(TEXT("GetDefault raises without an owner"), IsSingleError(CaptureScriptErrors([this, &Channel]() { TestFalse(TEXT("GetDefault returns false"), Channel->GetDefault()); }), MissingOwnerError));
	TestTrue(TEXT("RemoveDefault raises without an owner"), IsSingleError(CaptureScriptErrors([&Channel]() { Channel->RemoveDefault(); }), MissingOwnerError));
	TestTrue(TEXT("HasDefault raises without an owner"), IsSingleError(CaptureScriptErrors([this, &Channel]() { TestFalse(TEXT("HasDefault returns false"), Channel->HasDefault()); }), MissingOwnerError));
	TestTrue(TEXT("Transform raises without an owner"), IsSingleError(CaptureScriptErrors([&Channel]() { Channel->Transform(FFrameNumber(1), 1.0, FFrameNumber(0), FSequencerScriptingRange()); }), MissingOwnerError));
	TestTrue(TEXT("GetConstraint raises without an owner"), IsSingleError(CaptureScriptErrors([this, &Channel]() { TestNull(TEXT("GetConstraint returns null"), Channel->GetConstraint()); }), MissingOwnerError));
	TestTrue(TEXT("Key SetTime raises without an owner"), IsSingleError(CaptureScriptErrors([&Key]() { Key->SetTime(FFrameNumber(1)); }), MissingOwnerError));
	TestTrue(TEXT("Key SetValue raises without an owner"), IsSingleError(CaptureScriptErrors([&Key]() { Key->SetValue(false); }), MissingOwnerError));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
