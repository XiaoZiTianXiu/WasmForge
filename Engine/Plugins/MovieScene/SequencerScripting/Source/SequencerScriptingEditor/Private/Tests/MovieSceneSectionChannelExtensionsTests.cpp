// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneSectionExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "IAssetTools.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameRate.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneScriptingChannel.h"
#include "MovieSceneSection.h"
#include "Sections/MovieSceneBoolSection.h"
#include "Sections/MovieSceneDoubleSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Sections/MovieSceneIntegerSection.h"
#include "Sections/MovieSceneObjectPropertySection.h"
#include "Sections/MovieSceneParticleSection.h"
#include "Sections/MovieSceneStringSection.h"
#include "SequencerScriptingChannelTestUtilities.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Templates/SharedPointer.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "Tracks/MovieSceneDoubleTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Tracks/MovieSceneIntegerTrack.h"
#include "Tracks/MovieSceneObjectPropertyTrack.h"
#include "Tracks/MovieSceneParticleTrack.h"
#include "Tracks/MovieSceneStringTrack.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::SequencerScripting::Tests
{
	// UMovieSceneIntegerSection only exposes a const channel, so tests edit it through the section's channel proxy.
	inline FMovieSceneIntegerChannel* MutableIntegerChannel(UMovieSceneIntegerSection* Section)
	{
		return Section->GetChannelProxy().GetChannel<FMovieSceneIntegerChannel>(0);
	}

	inline TArray<TSharedPtr<FJsonValue>> ParseKeys(const FString& Json)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Values);
		return Values;
	}
}

BEGIN_DEFINE_SPEC(FMovieSceneSectionChannelExtensionsSpec, "AI.Sequencer.MovieSceneSectionChannelExtensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
END_DEFINE_SPEC(FMovieSceneSectionChannelExtensionsSpec)

void FMovieSceneSectionChannelExtensionsSpec::Define()
{
	using namespace UE::SequencerScripting::Tests;

	BeforeEach([this]()
	{
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		MovieScene->SetDisplayRate(FFrameRate(24, 1));
		MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
		MovieScene->SetPlaybackRange(FFrameNumber(0), 24000);
	});

	AfterEach([this]()
	{
		Sequence.Reset();
	});

	It("snapshots keys with display frame, subframe, value, index and interpolation", [this]()
	{
		UMovieSceneFloatSection* Section = AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("Section"), Section))
		{
			return;
		}
		FMovieSceneFloatValue Constant(2.f);
		Constant.InterpMode = RCIM_Constant;
		FMovieSceneFloatValue Linear(3.f);
		Linear.InterpMode = RCIM_Linear;
		Section->GetChannel().GetData().AddKey(FFrameNumber(2000), Constant);
		Section->GetChannel().GetData().AddKey(FFrameNumber(5500), Linear);
		const FName ChannelName = OnlyChannelName(Section);

		const TArray<FString> Errors = CaptureScriptErrors([this, Section, ChannelName]()
		{
			const TArray<TSharedPtr<FJsonValue>> Keys = ParseKeys(UMovieSceneSectionExtensions::GetChannelKeys(Section, ChannelName));
			if (!TestEqual(TEXT("Key count"), Keys.Num(), 2))
			{
				return;
			}
			const TSharedPtr<FJsonObject> First = Keys[0]->AsObject();
			const TSharedPtr<FJsonObject> Second = Keys[1]->AsObject();
			TestEqual(TEXT("First index"), static_cast<int32>(First->GetNumberField(TEXT("index"))), 0);
			TestEqual(TEXT("First frame"), static_cast<int32>(First->GetNumberField(TEXT("frame"))), 2);
			TestEqual(TEXT("First value"), First->GetNumberField(TEXT("value")), 2.0);
			TestEqual(TEXT("First interpolation"), First->GetStringField(TEXT("interpolation")), FString(TEXT("constant")));
			TestEqual(TEXT("Second index"), static_cast<int32>(Second->GetNumberField(TEXT("index"))), 1);
			TestEqual(TEXT("Second frame"), static_cast<int32>(Second->GetNumberField(TEXT("frame"))), 5);
			TestEqual(TEXT("Second subframe"), Second->GetNumberField(TEXT("subframe")), 0.5, 0.01);
			TestEqual(TEXT("Second interpolation"), Second->GetStringField(TEXT("interpolation")), FString(TEXT("linear")));
		});
		TestEqual(TEXT("Snapshot raises nothing"), Errors.Num(), 0);
	});

	It("snapshots requested key indices and reports missing ones as null", [this]()
	{
		UMovieSceneIntegerSection* Section = AddChannelSection<UMovieSceneIntegerSection, UMovieSceneIntegerTrack>(Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("Section"), Section))
		{
			return;
		}
		FMovieSceneIntegerChannel* Channel = MutableIntegerChannel(Section);
		if (!TestNotNull(TEXT("Integer channel"), Channel))
		{
			return;
		}
		Channel->GetData().AddKey(FFrameNumber(1000), 7);
		Channel->GetData().AddKey(FFrameNumber(3000), 9);
		const FName ChannelName = OnlyChannelName(Section);
		const TArray<TSharedPtr<FJsonValue>> Keys = ParseKeys(UMovieSceneSectionExtensions::GetChannelKeysByIndex(Section, ChannelName, { 1, 4 }));
		if (!TestEqual(TEXT("Entry per requested index"), Keys.Num(), 2))
		{
			return;
		}
		const TSharedPtr<FJsonObject> Present = Keys[0]->AsObject();
		const TSharedPtr<FJsonObject> Missing = Keys[1]->AsObject();
		TestEqual(TEXT("Present index"), static_cast<int32>(Present->GetNumberField(TEXT("index"))), 1);
		TestEqual(TEXT("Present frame"), static_cast<int32>(Present->GetNumberField(TEXT("frame"))), 3);
		TestEqual(TEXT("Present value"), static_cast<int32>(Present->GetNumberField(TEXT("value"))), 9);
		TestEqual(TEXT("Missing index"), static_cast<int32>(Missing->GetNumberField(TEXT("index"))), 4);
		TestTrue(TEXT("Missing frame is null"), Missing->HasTypedField<EJson::Null>(TEXT("frame")));
		TestTrue(TEXT("Missing value is null"), Missing->HasTypedField<EJson::Null>(TEXT("value")));
	});

	It("redacts the path of an object-path key whose asset the editor hides", [this]()
	{
		FChannelAssetFixture Asset;
		if (!TestNotNull(TEXT("Fixture section"), Asset.Section.Get()))
		{
			return;
		}
		UMovieSceneObjectPropertySection* PathSection = AddChannelSection<UMovieSceneObjectPropertySection, UMovieSceneObjectPropertyTrack>(Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("PathSection"), PathSection))
		{
			return;
		}
		UMovieSceneScriptingChannel* PathChannel = UMovieSceneSectionExtensions::GetChannel(PathSection, OnlyChannelName(PathSection));
		if (!TestNotNull(TEXT("Path channel"), PathChannel))
		{
			return;
		}
		// The key references the fixture's sequence, which lives in the folder that is hidden later.
		if (!TestNotNull(TEXT("Key added"), CallReflected(PathChannel, TEXT("AddKey"), { { "InTime", FrameText(2) } }, TMap<FName, UObject*>{ { FName("NewValue"), static_cast<UObject*>(Asset.Sequence.Get()) } })))
		{
			return;
		}
		const FName ChannelName = OnlyChannelName(PathSection);
		const TArray<TSharedPtr<FJsonValue>> Visible = ParseKeys(UMovieSceneSectionExtensions::GetChannelKeys(PathSection, ChannelName));
		if (!TestEqual(TEXT("One visible key"), Visible.Num(), 1))
		{
			return;
		}
		TestEqual(TEXT("A visible asset reports its path"), Visible[0]->AsObject()->GetStringField(TEXT("value")), Asset.Sequence->GetPathName());

		Asset.AssetTools.GetFolderPermissionList()->AddDenyListItem(Asset.Owner, Asset.FolderPath);
		const TArray<TSharedPtr<FJsonValue>> Hidden = ParseKeys(UMovieSceneSectionExtensions::GetChannelKeys(PathSection, ChannelName));
		if (TestEqual(TEXT("One hidden-asset key"), Hidden.Num(), 1))
		{
			TestEqual(TEXT("A hidden asset's path is redacted"), Hidden[0]->AsObject()->GetStringField(TEXT("value")), FString(TEXT("<inaccessible asset>")));
			TestEqual(TEXT("The key time is still reported"), static_cast<int32>(Hidden[0]->AsObject()->GetNumberField(TEXT("frame"))), 2);
		}
	});

	It("raises for an unknown channel name and a null section", [this]()
	{
		UMovieSceneBoolSection* Section = AddChannelSection<UMovieSceneBoolSection, UMovieSceneBoolTrack>(Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("Section"), Section))
		{
			return;
		}
		FString Keys = TEXT("unset");
		const TArray<FString> Errors = CaptureScriptErrors([this, Section, &Keys]()
		{
			Keys = UMovieSceneSectionExtensions::GetChannelKeys(Section, TEXT("NoSuchChannel"));
			TestTrue(TEXT("Null section has no names"), UMovieSceneSectionExtensions::GetChannelNames(nullptr).IsEmpty());
		});
		TestTrue(TEXT("No snapshot for an unknown channel"), Keys.IsEmpty());
		TestEqual(TEXT("Two errors"), Errors.Num(), 2);
		TestTrue(TEXT("Unknown channel diagnostic"), HasError(Errors, TEXT("The named channel is not present in its section")));
		TestTrue(TEXT("Null section diagnostic"), HasError(Errors, TEXT("A live section is required")));
	});

	It("removes the first key within a display frame including its subframes", [this]()
	{
		UMovieSceneIntegerSection* Section = AddChannelSection<UMovieSceneIntegerSection, UMovieSceneIntegerTrack>(Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("Section"), Section))
		{
			return;
		}
		FMovieSceneIntegerChannel* Channel = MutableIntegerChannel(Section);
		if (!TestNotNull(TEXT("Integer channel"), Channel))
		{
			return;
		}
		Channel->GetData().AddKey(FFrameNumber(2500), 1);
		Channel->GetData().AddKey(FFrameNumber(6000), 2);
		const FName ChannelName = OnlyChannelName(Section);
		bool bRemoved = false;
		const TArray<FString> Errors = CaptureScriptErrors([Section, ChannelName, &bRemoved]()
		{
			bRemoved = UMovieSceneSectionExtensions::RemoveChannelKeyAtFrame(Section, ChannelName, 2);
		});
		TestTrue(TEXT("Subframe key removed"), bRemoved);
		TestEqual(TEXT("No error"), Errors.Num(), 0);
		TestEqual(TEXT("One key left"), Section->GetChannel().GetNumKeys(), 1);
		TestEqual(TEXT("Other key retained"), Section->GetChannel().GetData().GetTimes()[0].Value, 6000);
	});

	It("samples float, double, bool, integer and particle channels", [this]()
	{
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		UMovieSceneFloatSection* FloatSection = AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(MovieScene);
		if (!TestNotNull(TEXT("FloatSection"), FloatSection))
		{
			return;
		}
		FMovieSceneFloatValue FloatStart(0.f);
		FloatStart.InterpMode = RCIM_Linear;
		FMovieSceneFloatValue FloatEnd(4.f);
		FloatEnd.InterpMode = RCIM_Linear;
		FloatSection->GetChannel().GetData().AddKey(FFrameNumber(0), FloatStart);
		FloatSection->GetChannel().GetData().AddKey(FFrameNumber(4000), FloatEnd);

		UMovieSceneDoubleSection* DoubleSection = AddChannelSection<UMovieSceneDoubleSection, UMovieSceneDoubleTrack>(MovieScene);
		if (!TestNotNull(TEXT("DoubleSection"), DoubleSection))
		{
			return;
		}
		const double Precise = 10000000000.5;
		FMovieSceneDoubleValue DoubleValue(Precise);
		DoubleValue.InterpMode = RCIM_Constant;
		DoubleSection->GetChannel().GetData().AddKey(FFrameNumber(0), DoubleValue);

		UMovieSceneBoolSection* BoolSection = AddChannelSection<UMovieSceneBoolSection, UMovieSceneBoolTrack>(MovieScene);
		if (!TestNotNull(TEXT("BoolSection"), BoolSection))
		{
			return;
		}
		BoolSection->GetChannel().GetData().AddKey(FFrameNumber(0), true);

		UMovieSceneIntegerSection* IntegerSection = AddChannelSection<UMovieSceneIntegerSection, UMovieSceneIntegerTrack>(MovieScene);
		if (!TestNotNull(TEXT("IntegerSection"), IntegerSection))
		{
			return;
		}
		FMovieSceneIntegerChannel* IntegerChannel = MutableIntegerChannel(IntegerSection);
		if (!TestNotNull(TEXT("Integer channel"), IntegerChannel))
		{
			return;
		}
		IntegerChannel->GetData().AddKey(FFrameNumber(0), 7);

		UMovieSceneParticleSection* ParticleSection = AddChannelSection<UMovieSceneParticleSection, UMovieSceneParticleTrack>(MovieScene);
		if (!TestNotNull(TEXT("ParticleSection"), ParticleSection))
		{
			return;
		}
		FMovieSceneParticleChannel* ParticleChannel = ParticleSection->GetChannelProxy().GetChannel<FMovieSceneParticleChannel>(0);
		if (!TestNotNull(TEXT("Particle channel"), ParticleChannel))
		{
			return;
		}
		ParticleChannel->GetData().AddKey(FFrameNumber(1000), static_cast<uint8>(EParticleKey::Deactivate));
		ParticleChannel->GetData().AddKey(FFrameNumber(3000), static_cast<uint8>(EParticleKey::Trigger));

		const TArray<FString> Errors = CaptureScriptErrors([this, FloatSection, DoubleSection, BoolSection, IntegerSection, ParticleSection, Precise]()
		{
			const TArray<double> FloatValues = UMovieSceneSectionExtensions::EvaluateChannelKeys(FloatSection, OnlyChannelName(FloatSection), 0, 4);
			if (TestEqual(TEXT("Float sample count"), FloatValues.Num(), 4))
			{
				TestEqual(TEXT("Float first"), FloatValues[0], 0.0, 0.01);
				TestEqual(TEXT("Float last"), FloatValues[3], 3.0, 0.01);
			}
			const TArray<double> DoubleValues = UMovieSceneSectionExtensions::EvaluateChannelKeys(DoubleSection, OnlyChannelName(DoubleSection), 0, 3);
			if (TestEqual(TEXT("Double sample count"), DoubleValues.Num(), 3))
			{
				TestEqual(TEXT("Double keeps precision beyond float"), DoubleValues[0], Precise);
			}
			const TArray<double> BoolValues = UMovieSceneSectionExtensions::EvaluateChannelKeys(BoolSection, OnlyChannelName(BoolSection), 0, 2);
			if (TestEqual(TEXT("Bool sample count"), BoolValues.Num(), 2))
			{
				TestEqual(TEXT("Bool true is one"), BoolValues[0], 1.0);
			}
			const TArray<double> IntegerValues = UMovieSceneSectionExtensions::EvaluateChannelKeys(IntegerSection, OnlyChannelName(IntegerSection), 0, 2);
			if (TestEqual(TEXT("Integer sample count"), IntegerValues.Num(), 2))
			{
				TestEqual(TEXT("Integer value"), IntegerValues[1], 7.0);
			}
			const TArray<double> ParticleValues = UMovieSceneSectionExtensions::EvaluateChannelKeys(ParticleSection, OnlyChannelName(ParticleSection), 0, 5);
			if (TestEqual(TEXT("Particle sample count"), ParticleValues.Num(), 5))
			{
				TestEqual(TEXT("Particle at the first key"), ParticleValues[1], static_cast<double>(EParticleKey::Deactivate));
				TestEqual(TEXT("Particle between keys holds the first key"), ParticleValues[2], static_cast<double>(EParticleKey::Deactivate));
				TestEqual(TEXT("Particle at the second key"), ParticleValues[3], static_cast<double>(EParticleKey::Trigger));
				TestEqual(TEXT("Particle after the last key holds it"), ParticleValues[4], static_cast<double>(EParticleKey::Trigger));
			}
		});
		TestEqual(TEXT("Sampling raises nothing"), Errors.Num(), 0);
	});

	It("rejects inverted, oversized and non-numeric sampling requests", [this]()
	{
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		UMovieSceneFloatSection* FloatSection = AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(MovieScene);
		if (!TestNotNull(TEXT("FloatSection"), FloatSection))
		{
			return;
		}
		UMovieSceneStringSection* StringSection = AddChannelSection<UMovieSceneStringSection, UMovieSceneStringTrack>(MovieScene);
		if (!TestNotNull(TEXT("StringSection"), StringSection))
		{
			return;
		}
		const FName FloatChannel = OnlyChannelName(FloatSection);
		const int32 MaxSamples = UMovieSceneSectionExtensions::MaxEvaluatedChannelSamples;

		TArray<double> AtLimit;
		TArray<double> OverLimit;
		TArray<double> Inverted;
		TArray<double> NonNumeric;
		const TArray<FString> Errors = CaptureScriptErrors([FloatSection, StringSection, FloatChannel, MaxSamples, &AtLimit, &OverLimit, &Inverted, &NonNumeric]()
		{
			AtLimit = UMovieSceneSectionExtensions::EvaluateChannelKeys(FloatSection, FloatChannel, 0, MaxSamples);
			OverLimit = UMovieSceneSectionExtensions::EvaluateChannelKeys(FloatSection, FloatChannel, 0, MaxSamples + 1);
			Inverted = UMovieSceneSectionExtensions::EvaluateChannelKeys(FloatSection, FloatChannel, 5, 4);
			NonNumeric = UMovieSceneSectionExtensions::EvaluateChannelKeys(StringSection, OnlyChannelName(StringSection), 0, 2);
		});
		TestEqual(TEXT("A range at the limit is sampled"), AtLimit.Num(), MaxSamples);
		TestTrue(TEXT("A range over the limit returns nothing"), OverLimit.IsEmpty());
		TestTrue(TEXT("An inverted range returns nothing"), Inverted.IsEmpty());
		TestTrue(TEXT("A string channel returns nothing"), NonNumeric.IsEmpty());
		TestEqual(TEXT("Three errors"), Errors.Num(), 3);
		TestTrue(TEXT("Limit diagnostic"), HasError(Errors, TEXT("exceeds the maximum")));
		TestTrue(TEXT("Order diagnostic"), HasError(Errors, TEXT("The end frame must not precede the start frame")));
		TestTrue(TEXT("Type diagnostic"), HasError(Errors, TEXT("This channel does not support numeric sampling")));
	});

	It("rejects a sampling range whose frames overflow the tick resolution", [this]()
	{
		UMovieSceneFloatSection* Section = AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("Section"), Section))
		{
			return;
		}
		const FName ChannelName = OnlyChannelName(Section);
		TArray<double> Values = { 1.0 };
		const TArray<FString> Errors = CaptureScriptErrors([Section, ChannelName, &Values]()
		{
			// The range is far below the sample cap, but its frames cannot be expressed in ticks.
			Values = UMovieSceneSectionExtensions::EvaluateChannelKeys(Section, ChannelName, 2000000000, 2000000010);
		});
		TestTrue(TEXT("An overflowing range returns nothing"), Values.IsEmpty());
		TestTrue(TEXT("Overflow diagnostic"), IsSingleError(Errors, TEXT("The frame range is too large for the sequence tick resolution")));
	});

	It("rejects a typed key whose display frame overflows the tick resolution", [this]()
	{
		UMovieSceneBoolSection* Section = AddChannelSection<UMovieSceneBoolSection, UMovieSceneBoolTrack>(Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("Section"), Section))
		{
			return;
		}
		const FName ChannelName = OnlyChannelName(Section);
		const TArray<FString> Errors = CaptureScriptErrors([Section, ChannelName]()
		{
			UMovieSceneSectionExtensions::AddBoolKey(Section, ChannelName, 3000000, true);
		});
		TestTrue(TEXT("Overflow diagnostic"), IsSingleError(Errors, TEXT("The frame range is too large for the sequence tick resolution")));
		TestEqual(TEXT("No key added"), Section->GetChannel().GetNumKeys(), 0);
	});

	It("adds typed bool, integer and string keys at display frames", [this]()
	{
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		UMovieSceneBoolSection* BoolSection = AddChannelSection<UMovieSceneBoolSection, UMovieSceneBoolTrack>(MovieScene);
		if (!TestNotNull(TEXT("BoolSection"), BoolSection))
		{
			return;
		}
		UMovieSceneIntegerSection* IntegerSection = AddChannelSection<UMovieSceneIntegerSection, UMovieSceneIntegerTrack>(MovieScene);
		if (!TestNotNull(TEXT("IntegerSection"), IntegerSection))
		{
			return;
		}
		UMovieSceneStringSection* StringSection = AddChannelSection<UMovieSceneStringSection, UMovieSceneStringTrack>(MovieScene);
		if (!TestNotNull(TEXT("StringSection"), StringSection))
		{
			return;
		}
		const TArray<FString> Errors = CaptureScriptErrors([BoolSection, IntegerSection, StringSection]()
		{
			UMovieSceneSectionExtensions::AddBoolKey(BoolSection, OnlyChannelName(BoolSection), 3, true);
			UMovieSceneSectionExtensions::AddIntegerKey(IntegerSection, OnlyChannelName(IntegerSection), 4, 42);
			UMovieSceneSectionExtensions::AddStringKey(StringSection, OnlyChannelName(StringSection), 5, TEXT("Hello"));
		});
		TestEqual(TEXT("Adding raises nothing"), Errors.Num(), 0);
		if (TestEqual(TEXT("Bool key"), BoolSection->GetChannel().GetNumKeys(), 1))
		{
			TestEqual(TEXT("Bool key tick"), BoolSection->GetChannel().GetData().GetTimes()[0].Value, 3000);
			TestTrue(TEXT("Bool key value"), BoolSection->GetChannel().GetData().GetValues()[0]);
		}
		if (TestEqual(TEXT("Integer key"), IntegerSection->GetChannel().GetNumKeys(), 1))
		{
			TestEqual(TEXT("Integer key tick"), IntegerSection->GetChannel().GetData().GetTimes()[0].Value, 4000);
			TestEqual(TEXT("Integer key value"), IntegerSection->GetChannel().GetData().GetValues()[0], 42);
		}
		if (TestEqual(TEXT("String key"), StringSection->GetChannel().GetNumKeys(), 1))
		{
			TestEqual(TEXT("String key tick"), StringSection->GetChannel().GetData().GetTimes()[0].Value, 5000);
			TestEqual(TEXT("String key value"), StringSection->GetChannel().GetData().GetValues()[0], FString(TEXT("Hello")));
		}
	});

	It("rejects typed keys for a null section, an unknown channel and then a locked section", [this]()
	{
		UMovieSceneBoolSection* Section = AddChannelSection<UMovieSceneBoolSection, UMovieSceneBoolTrack>(Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("Section"), Section))
		{
			return;
		}
		const FName ChannelName = OnlyChannelName(Section);
		// An editable section reaches the channel lookup, so an unknown name is reported as such.
		const TArray<FString> LookupErrors = CaptureScriptErrors([Section, ChannelName]()
		{
			UMovieSceneSectionExtensions::AddBoolKey(nullptr, ChannelName, 1, true);
			UMovieSceneSectionExtensions::AddBoolKey(Section, TEXT("NoSuchChannel"), 1, true);
		});
		TestEqual(TEXT("One error per rejected call"), LookupErrors.Num(), 2);
		TestTrue(TEXT("Null diagnostic"), HasError(LookupErrors, TEXT("A live section is required to add a key")));
		TestTrue(TEXT("Unknown channel diagnostic"), HasError(LookupErrors, TEXT("The named typed channel is not present in its section")));
		TestEqual(TEXT("No key added by the lookup failures"), Section->GetChannel().GetNumKeys(), 0);

		Section->SetIsLocked(true);
		const TArray<FString> LockedErrors = CaptureScriptErrors([Section, ChannelName]()
		{
			UMovieSceneSectionExtensions::AddBoolKey(Section, ChannelName, 1, true);
		});
		TestTrue(TEXT("Locked diagnostic"), IsSingleError(LockedErrors, TEXT("The owning section is locked and read-only")));
		TestEqual(TEXT("No key added to the locked section"), Section->GetChannel().GetNumKeys(), 0);
	});

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("denies channel discovery, snapshots and writes on hidden assets") : TEXT("denies channel writes on read-only assets"), [this, bHidden]()
		{
			FChannelAssetFixture Asset;
			if (!TestNotNull(TEXT("Fixture section"), Asset.Section.Get()))
			{
				return;
			}
			const FName ChannelName = OnlyChannelName(Asset.Section.Get());
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? Asset.AssetTools.GetFolderPermissionList()
				: Asset.AssetTools.GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Asset.Owner, Asset.FolderPath);
			const TArray<FString> Errors = CaptureScriptErrors([this, &Asset, ChannelName, bHidden]()
			{
				if (bHidden)
				{
					TestTrue(TEXT("Hidden names are empty"), UMovieSceneSectionExtensions::GetChannelNames(Asset.Section.Get()).IsEmpty());
					UMovieSceneSectionExtensions::GetChannelKeys(Asset.Section.Get(), ChannelName);
					UMovieSceneSectionExtensions::GetChannelKeysByIndex(Asset.Section.Get(), ChannelName, { 0 });
					UMovieSceneSectionExtensions::EvaluateChannelKeys(Asset.Section.Get(), ChannelName, 0, 2);
				}
				UMovieSceneSectionExtensions::RemoveChannelKeyAtFrame(Asset.Section.Get(), ChannelName, 2);
				UMovieSceneSectionExtensions::AddBoolKey(Asset.Section.Get(), ChannelName, 5, false);
			});
			TestEqual(TEXT("Permission errors"), Errors.Num(), bHidden ? 6 : 2);
			TestTrue(TEXT("Permission diagnostic"), AllErrorsContain(Errors, bHidden
				? TEXT("The owning asset is not visible in this editor")
				: TEXT("The owning asset is read-only in this editor")));
			TestEqual(TEXT("Keys unchanged"), Asset.Section->GetChannel().GetNumKeys(), 1);
			TestFalse(TEXT("Package stays clean"), Asset.Sequence->GetOutermost()->IsDirty());
		});
	}
}

#endif
