// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneSectionExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Channels/MovieSceneChannelData.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneIntegerChannel.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "MovieSceneScriptingChannel.h"
#include "Sections/MovieSceneIntegerSection.h"
#include "Tracks/MovieSceneIntegerTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::SequencerScripting::Tests
{
	struct FLegacyChannelBoolParams
	{
		bool bValue = false;
	};

	struct FLegacyChannelKeyParams
	{
		UMovieSceneScriptingKey* Key = nullptr;
	};

	template<typename ParamsType>
	void CallLegacyChannelFunction(UObject* Object, const FName FunctionName, ParamsType& Params)
	{
		UFunction* Function = Object->FindFunction(FunctionName);
		check(Function);
		Object->ProcessEvent(Function, &Params);
	}
}

BEGIN_DEFINE_SPEC(FMovieSceneLegacyChannelValidationSpec, "SequencerScripting.MovieSceneLegacyChannelValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	UMovieSceneIntegerSection* Section = nullptr;
	UMovieSceneScriptingChannel* Channel = nullptr;
END_DEFINE_SPEC(FMovieSceneLegacyChannelValidationSpec)

void FMovieSceneLegacyChannelValidationSpec::Define()
{
	using namespace UE::SequencerScripting::Tests;

	BeforeEach([this]()
	{
		// FFrame::KismetExecutionMessage also logs the (empty) script call stack when called from native code.
		AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, -1);
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
		UMovieSceneIntegerTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneIntegerTrack>();
		Section = NewObject<UMovieSceneIntegerSection>(Track, NAME_None, RF_Transactional);
		Track->AddSection(*Section);
		const TArray<UMovieSceneScriptingChannel*> Channels = UMovieSceneSectionExtensions::GetAllChannels(Section);
		Channel = Channels.Num() == 1 ? Channels[0] : nullptr;
	});

	AfterEach([this]()
	{
		Channel = nullptr;
		Section = nullptr;
		Sequence.Reset();
	});

	It("reports an already removed key", [this]()
	{
		if (!TestNotNull(TEXT("Scripting channel"), Channel))
		{
			return;
		}

		FMovieSceneIntegerChannel* RawChannel = Section->GetChannelProxy().GetChannel<FMovieSceneIntegerChannel>(0);
		RawChannel->GetData().AddKey(FFrameNumber(100), 3);
		RawChannel->GetData().AddKey(FFrameNumber(200), 4);
		const TArray<UMovieSceneScriptingKey*> Keys = Channel->GetKeys();
		if (!TestEqual(TEXT("Two keys"), Keys.Num(), 2))
		{
			return;
		}

		FLegacyChannelKeyParams Params;
		Params.Key = Keys[0];
		CallLegacyChannelFunction(Channel, TEXT("RemoveKey"), Params);
		TestEqual(TEXT("One key left"), RawChannel->GetNumKeys(), 1);
		TestEqual(TEXT("The removed key's time is gone"), RawChannel->GetData().GetTimes()[0].Value, 200);

		AddExpectedErrorPlain(TEXT("The key is no longer present in this channel"), EAutomationExpectedErrorFlags::Contains, 1);
		CallLegacyChannelFunction(Channel, TEXT("RemoveKey"), Params);
		TestEqual(TEXT("Remaining key unaffected"), RawChannel->GetNumKeys(), 1);
		TestEqual(TEXT("Remaining key time"), RawChannel->GetData().GetTimes()[0].Value, 200);
		TestEqual(TEXT("Remaining key value"), RawChannel->GetData().GetValues()[0], 4);
	});

	It("ignores a null key", [this]()
	{
		if (!TestNotNull(TEXT("Scripting channel"), Channel))
		{
			return;
		}

		Section->GetChannelProxy().GetChannel<FMovieSceneIntegerChannel>(0)->GetData().AddKey(FFrameNumber(100), 3);

		FLegacyChannelKeyParams Params;
		CallLegacyChannelFunction(Channel, TEXT("RemoveKey"), Params);
		TestEqual(TEXT("Key retained"), Section->GetChannelProxy().GetChannel<FMovieSceneIntegerChannel>(0)->GetNumKeys(), 1);
	});

	It("reads and writes the integer interpolation flag", [this]()
	{
		if (!TestNotNull(TEXT("Scripting channel"), Channel))
		{
			return;
		}

		FLegacyChannelBoolParams Params;
		Params.bValue = true;
		CallLegacyChannelFunction(Channel, TEXT("SetInterpolateLinearKeys"), Params);

		FLegacyChannelBoolParams Result;
		CallLegacyChannelFunction(Channel, TEXT("GetInterpolateLinearKeys"), Result);
		TestTrue(TEXT("Flag set"), Result.bValue);
		TestTrue(TEXT("Flag stored on the channel"), Section->GetChannelProxy().GetChannel<FMovieSceneIntegerChannel>(0)->bInterpolateLinearKeys);

		Params.bValue = false;
		CallLegacyChannelFunction(Channel, TEXT("SetInterpolateLinearKeys"), Params);
		CallLegacyChannelFunction(Channel, TEXT("GetInterpolateLinearKeys"), Result);
		TestFalse(TEXT("Flag cleared"), Result.bValue);
	});

	It("reports a stale handle in the integer interpolation flag accessors", [this]()
	{
		if (!TestNotNull(TEXT("Scripting channel"), Channel))
		{
			return;
		}

		Section->InvalidateChannelProxy();

		AddExpectedErrorPlain(TEXT("Invalid ChannelHandle for MovieSceneScriptingChannel"), EAutomationExpectedErrorFlags::Contains, 2);
		FLegacyChannelBoolParams Params;
		Params.bValue = true;
		CallLegacyChannelFunction(Channel, TEXT("SetInterpolateLinearKeys"), Params);

		FLegacyChannelBoolParams Result;
		Result.bValue = true;
		CallLegacyChannelFunction(Channel, TEXT("GetInterpolateLinearKeys"), Result);
		TestFalse(TEXT("Default result"), Result.bValue);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
