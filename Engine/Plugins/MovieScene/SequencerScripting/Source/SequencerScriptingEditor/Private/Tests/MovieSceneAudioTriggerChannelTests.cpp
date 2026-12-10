// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAudioTriggerChannelTests.h"

#include "Channels/MovieSceneChannelProxy.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneAudioTriggerChannelTests)

EMovieSceneChannelProxyType UMovieSceneAudioTriggerTestSection::CacheChannelProxy()
{
	FMovieSceneChannelProxyData Channels;
#if WITH_EDITOR
	Channels.Add(Trigger, FMovieSceneChannelMetaData(TEXT("Trigger"), FText::FromString(TEXT("Trigger"))), TMovieSceneExternalValue<bool>());
#else
	Channels.Add(Trigger);
#endif
	ChannelProxy = MakeShared<FMovieSceneChannelProxy>(MoveTemp(Channels));
	return EMovieSceneChannelProxyType::Static;
}

#if WITH_DEV_AUTOMATION_TESTS

#include "ExtensionLibraries/MovieSceneSectionExtensions.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/FrameRate.h"
#include "MovieScene.h"
#include "MovieSceneScriptingChannel.h"
#include "MovieSceneTimeUnit.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace MovieSceneAudioTriggerChannelTests
{
	// The wrapper classes aren't exported, so calls go through reflection, the same way Python reaches them.
	UObject* CallAddKey(UMovieSceneScriptingChannel* Channel, FFrameNumber Tick)
	{
		UFunction* AddKey = Channel->FindFunction(TEXT("AddKey"));
		if (!AddKey)
		{
			return nullptr;
		}
		FStructOnScope Params(AddKey);
		*CastFieldChecked<FStructProperty>(AddKey->FindPropertyByName(TEXT("InTime")))->ContainerPtrToValuePtr<FFrameNumber>(Params.GetStructMemory()) = Tick;
		FEnumProperty* TimeUnit = CastFieldChecked<FEnumProperty>(AddKey->FindPropertyByName(TEXT("TimeUnit")));
		TimeUnit->GetUnderlyingProperty()->SetIntPropertyValue(TimeUnit->ContainerPtrToValuePtr<void>(Params.GetStructMemory()), static_cast<int64>(EMovieSceneTimeUnit::TickResolution));
		Channel->ProcessEvent(AddKey, Params.GetStructMemory());
		return CastFieldChecked<FObjectProperty>(AddKey->GetReturnProperty())->GetObjectPropertyValue_InContainer(Params.GetStructMemory());
	}

	TArray<int32> KeyTicks(UMovieSceneScriptingChannel* Channel)
	{
		TArray<int32> Ticks;
		for (UMovieSceneScriptingKey* Key : Channel->GetKeys())
		{
			Ticks.Add(Key->GetTime(EMovieSceneTimeUnit::TickResolution).GetFrame().Value);
		}
		Ticks.Sort();
		return Ticks;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAudioTriggerChannelTest,
	"Audio.Sequencer.AudioTriggerChannel.Keys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneAudioTriggerChannelTest::RunTest(const FString& Parameters)
{
	using namespace MovieSceneAudioTriggerChannelTests;

	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	Sequence->Initialize();
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	TStrongObjectPtr<UMovieSceneAudioTriggerTestSection> Section(NewObject<UMovieSceneAudioTriggerTestSection>(MovieScene, NAME_None, RF_Transactional));

	// Keys on whole display frames, so frame-based removal finds them.
	const FFrameNumber TicksPerFrame = FFrameRate::TransformTime(FFrameTime(1), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
	Section->Trigger.GetData().AddKey(TicksPerFrame * 5, true);

	const TArray<UMovieSceneScriptingChannel*> Channels = UMovieSceneSectionExtensions::GetAllChannels(Section.Get());
	if (!TestEqual(TEXT("The trigger channel is listed"), Channels.Num(), 1))
	{
		return false;
	}
	UMovieSceneScriptingChannel* Channel = Channels[0];
	TestEqual(TEXT("Wrapper class"), Channel->GetClass()->GetName(), FString(TEXT("MovieSceneScriptingAudioTriggerChannel")));
	TestEqual(TEXT("Channel name"), Channel->ChannelName, FName(TEXT("Trigger")));
	TestEqual(TEXT("Lists the existing key"), KeyTicks(Channel), TArray<int32>{ (TicksPerFrame * 5).Value });

	TestEqual(TEXT("Found by type"), UMovieSceneSectionExtensions::GetChannelsByType(Section.Get(), Channel->GetClass()).Num(), 1);

	TestNotNull(TEXT("AddKey returns the new key"), CallAddKey(Channel, TicksPerFrame * 10));
	TestEqual(TEXT("Both keys listed"), KeyTicks(Channel), TArray<int32>{ (TicksPerFrame * 5).Value, (TicksPerFrame * 10).Value });
	TestEqual(TEXT("Added to the section's channel"), Section->Trigger.GetNumKeys(), 2);

	TestNotNull(TEXT("AddKey at an existing time returns the key"), CallAddKey(Channel, TicksPerFrame * 10));
	TestEqual(TEXT("Adding at an existing time replaces the key"), Section->Trigger.GetNumKeys(), 2);

	TestTrue(TEXT("Removes the key at frame 5"), UMovieSceneSectionExtensions::RemoveChannelKeyAtFrame(Section.Get(), TEXT("Trigger"), 5));
	TestEqual(TEXT("Only the frame 10 key remains"), KeyTicks(Channel), TArray<int32>{ (TicksPerFrame * 10).Value });

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
