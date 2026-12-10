// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneSectionExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Curves/RealCurve.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreMisc.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameRate.h"
#include "MovieScene.h"
#include "MovieSceneScriptingChannel.h"
#include "MovieSceneSection.h"
#include "ScopedTransaction.h"
#include "Sections/MovieSceneActorReferenceSection.h"
#include "Sections/MovieSceneBoolSection.h"
#include "Sections/MovieSceneByteSection.h"
#include "Sections/MovieSceneDoubleSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Sections/MovieSceneIntegerSection.h"
#include "Sections/MovieSceneObjectPropertySection.h"
#include "Sections/MovieSceneStringSection.h"
#include "SequencerScriptingChannelTestUtilities.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"
#include "Tracks/MovieSceneActorReferenceTrack.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "Tracks/MovieSceneByteTrack.h"
#include "Tracks/MovieSceneDoubleTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Tracks/MovieSceneIntegerTrack.h"
#include "Tracks/MovieSceneObjectPropertyTrack.h"
#include "Tracks/MovieSceneStringTrack.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace UE::SequencerScripting::Tests
{
	template<typename TSection>
	TArray<int32> KeyTicksOf(UMovieSceneSection* Section)
	{
		TArray<int32> Ticks;
		for (const FFrameNumber& Time : CastChecked<TSection>(Section)->GetChannel().GetData().GetTimes())
		{
			Ticks.Add(Time.Value);
		}
		return Ticks;
	}

	inline FString ValueToText(const FMovieSceneFloatValue& Value) { return FString::SanitizeFloat(Value.Value); }
	inline FString ValueToText(const FMovieSceneDoubleValue& Value) { return FString::SanitizeFloat(Value.Value); }
	inline FString ValueToText(bool Value) { return Value ? TEXT("true") : TEXT("false"); }
	inline FString ValueToText(int32 Value) { return FString::FromInt(Value); }
	inline FString ValueToText(const FString& Value) { return Value; }

	template<typename TSection>
	FString FirstValueOf(UMovieSceneSection* Section)
	{
		const auto Values = CastChecked<TSection>(Section)->GetChannel().GetData().GetValues();
		return Values.IsEmpty() ? FString() : ValueToText(Values[0]);
	}

	struct FShowCurveChannels
	{
		UMovieSceneFloatSection* FloatSection = nullptr;
		UMovieSceneDoubleSection* DoubleSection = nullptr;
		UMovieSceneScriptingChannel* FloatChannel = nullptr;
		UMovieSceneScriptingChannel* DoubleChannel = nullptr;
	};

	/** Adds a float and a double section to the movie scene and resolves their scripting channels, failing the running test on the first missing one */
	static bool MakeShowCurveChannels(FAutomationTestBase& InTest, UMovieScene* const InMovieScene, FShowCurveChannels& OutChannels)
	{
		OutChannels.FloatSection = AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(InMovieScene);
		if (!InTest.TestNotNull(TEXT("Float section"), OutChannels.FloatSection))
		{
			return false;
		}
		OutChannels.DoubleSection = AddChannelSection<UMovieSceneDoubleSection, UMovieSceneDoubleTrack>(InMovieScene);
		if (!InTest.TestNotNull(TEXT("Double section"), OutChannels.DoubleSection))
		{
			return false;
		}
		OutChannels.FloatChannel = UMovieSceneSectionExtensions::GetChannel(OutChannels.FloatSection, OnlyChannelName(OutChannels.FloatSection));
		if (!InTest.TestNotNull(TEXT("Float scripting channel"), OutChannels.FloatChannel))
		{
			return false;
		}
		OutChannels.DoubleChannel = UMovieSceneSectionExtensions::GetChannel(OutChannels.DoubleSection, OnlyChannelName(OutChannels.DoubleSection));
		return InTest.TestNotNull(TEXT("Double scripting channel"), OutChannels.DoubleChannel);
	}

	struct FLegacyChannelCase
	{
		const TCHAR* Name;
		TFunction<UMovieSceneSection*(UMovieScene*)> MakeSection;
		TFunction<TArray<int32>(UMovieSceneSection*)> KeyTicks;
		TFunction<FString(UMovieSceneSection*)> ReadFirstValue;
		FString FirstValue;
		FString SecondValue;
	};

	TArray<FLegacyChannelCase> MakeLegacyChannelCases()
	{
		return {
			{ TEXT("float"), [](UMovieScene* MovieScene) -> UMovieSceneSection* { return AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(MovieScene); },
				&KeyTicksOf<UMovieSceneFloatSection>, &FirstValueOf<UMovieSceneFloatSection>, TEXT("1.5"), TEXT("2.5") },
			{ TEXT("double"), [](UMovieScene* MovieScene) -> UMovieSceneSection* { return AddChannelSection<UMovieSceneDoubleSection, UMovieSceneDoubleTrack>(MovieScene); },
				&KeyTicksOf<UMovieSceneDoubleSection>, &FirstValueOf<UMovieSceneDoubleSection>, TEXT("1.5"), TEXT("2.5") },
			{ TEXT("bool"), [](UMovieScene* MovieScene) -> UMovieSceneSection* { return AddChannelSection<UMovieSceneBoolSection, UMovieSceneBoolTrack>(MovieScene); },
				&KeyTicksOf<UMovieSceneBoolSection>, &FirstValueOf<UMovieSceneBoolSection>, TEXT("true"), TEXT("false") },
			{ TEXT("integer"), [](UMovieScene* MovieScene) -> UMovieSceneSection* { return AddChannelSection<UMovieSceneIntegerSection, UMovieSceneIntegerTrack>(MovieScene); },
				&KeyTicksOf<UMovieSceneIntegerSection>, &FirstValueOf<UMovieSceneIntegerSection>, TEXT("3"), TEXT("4") },
			{ TEXT("string"), [](UMovieScene* MovieScene) -> UMovieSceneSection* { return AddChannelSection<UMovieSceneStringSection, UMovieSceneStringTrack>(MovieScene); },
				&KeyTicksOf<UMovieSceneStringSection>, &FirstValueOf<UMovieSceneStringSection>, TEXT("First"), TEXT("Second") },
		};
	}
}

BEGIN_DEFINE_SPEC(FMovieSceneLegacyChannelsSpec, "AI.Sequencer.MovieSceneLegacyChannels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<ULevelSequence> OtherSequence;
END_DEFINE_SPEC(FMovieSceneLegacyChannelsSpec)

void FMovieSceneLegacyChannelsSpec::Define()
{
	using namespace UE::SequencerScripting::Tests;

	BeforeEach([this]()
	{
		for (TStrongObjectPtr<ULevelSequence>* Target : { &Sequence, &OtherSequence })
		{
			Target->Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
			(*Target)->Initialize();
			(*Target)->GetMovieScene()->SetDisplayRate(FFrameRate(24, 1));
			(*Target)->GetMovieScene()->SetTickResolutionDirectly(FFrameRate(24000, 1));
		}
	});

	AfterEach([this]()
	{
		OtherSequence.Reset();
		Sequence.Reset();
	});

	for (const FLegacyChannelCase& Case : MakeLegacyChannelCases())
	{
		for (bool bLockSection : { true, false })
		{
			It(FString::Printf(TEXT("rejects %s channel and key edits on %s"), Case.Name, bLockSection ? TEXT("locked sections") : TEXT("read-only scenes")),
				[this, Case, bLockSection]()
			{
				UMovieSceneSection* Section = Case.MakeSection(Sequence->GetMovieScene());
				if (!TestNotNull(TEXT("Section"), Section))
				{
					return;
				}
				UMovieSceneScriptingChannel* Channel = UMovieSceneSectionExtensions::GetChannel(Section, OnlyChannelName(Section));
				if (!TestNotNull(TEXT("Scripting channel"), Channel))
				{
					return;
				}
				UObject* Key = CallReflected(Channel, TEXT("AddKey"), { { "InTime", FrameText(1) }, { "NewValue", Case.FirstValue } });
				if (!TestNotNull(TEXT("Key added while editable"), Key))
				{
					return;
				}
				const TArray<int32> OriginalTicks = Case.KeyTicks(Section);
				TestEqual(TEXT("One key"), OriginalTicks.Num(), 1);

				if (bLockSection)
				{
					Section->SetIsLocked(true);
				}
				else
				{
					Sequence->GetMovieScene()->SetReadOnly(true);
				}
				UObject* RejectedKey = Key;
				const TArray<FString> Errors = CaptureScriptErrors([&Case, Channel, Key, &RejectedKey]()
				{
					RejectedKey = CallReflected(Channel, TEXT("AddKey"), { { "InTime", FrameText(2) }, { "NewValue", Case.SecondValue } });
					CallReflected(Key, TEXT("SetTime"), { { "NewFrameNumber", FrameText(5) } });
					CallReflected(Key, TEXT("SetValue"), { { "InNewValue", Case.SecondValue } });
					CallReflected(Channel, TEXT("RemoveKey"), {}, { { "Key", Key } });
				});
				TestNull(TEXT("No key returned"), RejectedKey);
				TestEqual(TEXT("One error per edit"), Errors.Num(), 4);
				TestTrue(TEXT("Access diagnostic"), AllErrorsContain(Errors, bLockSection
					? TEXT("The owning section is locked and read-only")
					: TEXT("The owning movie scene is read-only")));
				TestEqual(TEXT("Keys unchanged"), Case.KeyTicks(Section), OriginalTicks);
			});
		}
	}

	for (const FLegacyChannelCase& Case : MakeLegacyChannelCases())
	{
		It(FString::Printf(TEXT("adds, retimes, revalues and removes %s keys with the stored result"), Case.Name), [this, Case]()
		{
			UMovieSceneSection* Section = Case.MakeSection(Sequence->GetMovieScene());
			if (!TestNotNull(TEXT("Section"), Section))
			{
				return;
			}
			UMovieSceneScriptingChannel* Channel = UMovieSceneSectionExtensions::GetChannel(Section, OnlyChannelName(Section));
			if (!TestNotNull(TEXT("Scripting channel"), Channel))
			{
				return;
			}
			const TArray<FString> Errors = CaptureScriptErrors([Channel, &Case, Section, this]()
			{
				UObject* Key = CallReflected(Channel, TEXT("AddKey"), { { "InTime", FrameText(3) }, { "NewValue", Case.FirstValue } });
				if (!TestNotNull(TEXT("Key added"), Key))
				{
					return;
				}
				TestEqual(TEXT("Added key tick"), Case.KeyTicks(Section), TArray<int32>({ 3000 }));
				TestEqual(TEXT("Added key value"), Case.ReadFirstValue(Section), Case.FirstValue);
				CallReflected(Key, TEXT("SetTime"), { { "NewFrameNumber", FrameText(6) } });
				TestEqual(TEXT("Retimed key tick"), Case.KeyTicks(Section), TArray<int32>({ 6000 }));
				TestEqual(TEXT("Retimed key keeps its value"), Case.ReadFirstValue(Section), Case.FirstValue);
				CallReflected(Key, TEXT("SetValue"), { { "InNewValue", Case.SecondValue } });
				TestEqual(TEXT("Revalued key value"), Case.ReadFirstValue(Section), Case.SecondValue);
				TestEqual(TEXT("Revalued key keeps its tick"), Case.KeyTicks(Section), TArray<int32>({ 6000 }));
				CallReflected(Channel, TEXT("RemoveKey"), {}, { { "Key", Key } });
				TestTrue(TEXT("Key removed"), Case.KeyTicks(Section).IsEmpty());
			});
			TestEqual(TEXT("Editing raises nothing"), Errors.Num(), 0);
		});
	}

	It("rejects a key from another channel or one already removed, and ignores a null key", [this]()
	{
		UMovieSceneFloatSection* SectionA = AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("SectionA"), SectionA))
		{
			return;
		}
		UMovieSceneFloatSection* SectionB = AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("SectionB"), SectionB))
		{
			return;
		}
		UMovieSceneScriptingChannel* ChannelA = UMovieSceneSectionExtensions::GetChannel(SectionA, OnlyChannelName(SectionA));
		UMovieSceneScriptingChannel* ChannelB = UMovieSceneSectionExtensions::GetChannel(SectionB, OnlyChannelName(SectionB));
		if (!TestNotNull(TEXT("Channel A"), ChannelA) || !TestNotNull(TEXT("Channel B"), ChannelB))
		{
			return;
		}
		UObject* KeyA = CallReflected(ChannelA, TEXT("AddKey"), { { "InTime", FrameText(1) }, { "NewValue", TEXT("1") } });
		UObject* KeyB = CallReflected(ChannelB, TEXT("AddKey"), { { "InTime", FrameText(1) }, { "NewValue", TEXT("2") } });
		if (!TestNotNull(TEXT("Key A"), KeyA) || !TestNotNull(TEXT("Key B"), KeyB))
		{
			return;
		}

		const TArray<FString> ForeignErrors = CaptureScriptErrors([ChannelA, KeyB]()
		{
			CallReflected(ChannelA, TEXT("RemoveKey"), {}, { { "Key", KeyB } });
		});
		TestTrue(TEXT("Foreign key diagnostic"), IsSingleError(ForeignErrors, TEXT("The key does not belong to this channel")));
		TestEqual(TEXT("Channel A keeps its key"), KeyTicksOf<UMovieSceneFloatSection>(SectionA).Num(), 1);
		TestEqual(TEXT("Channel B keeps its key"), KeyTicksOf<UMovieSceneFloatSection>(SectionB).Num(), 1);

		const TArray<FString> Errors = CaptureScriptErrors([ChannelA, KeyA]()
		{
			CallReflected(ChannelA, TEXT("RemoveKey"), {}, { { "Key", nullptr } });
			CallReflected(ChannelA, TEXT("RemoveKey"), {}, { { "Key", KeyA } });
		});
		TestEqual(TEXT("Null and first removal raise nothing"), Errors.Num(), 0);
		TestTrue(TEXT("Own key removed"), KeyTicksOf<UMovieSceneFloatSection>(SectionA).IsEmpty());

		const TArray<FString> RepeatedErrors = CaptureScriptErrors([ChannelA, KeyA]()
		{
			CallReflected(ChannelA, TEXT("RemoveKey"), {}, { { "Key", KeyA } });
		});
		TestTrue(TEXT("Repeated removal diagnostic"), IsSingleError(RepeatedErrors, TEXT("The key is no longer present in this channel")));
		TestTrue(TEXT("Channel A stays empty"), KeyTicksOf<UMovieSceneFloatSection>(SectionA).IsEmpty());
		TestEqual(TEXT("Channel B unaffected"), KeyTicksOf<UMovieSceneFloatSection>(SectionB).Num(), 1);
	});

	It("rejects edits once the section no longer belongs to the channel's sequence", [this]()
	{
		UMovieSceneFloatSection* Section = AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("Section"), Section))
		{
			return;
		}
		UMovieSceneScriptingChannel* Channel = UMovieSceneSectionExtensions::GetChannel(Section, OnlyChannelName(Section));
		if (!TestNotNull(TEXT("Scripting channel"), Channel))
		{
			return;
		}
		Section->Rename(nullptr, OtherSequence->GetMovieScene(), REN_DontCreateRedirectors | REN_NonTransactional);
		UObject* Key = Channel;
		const TArray<FString> Errors = CaptureScriptErrors([Channel, &Key]()
		{
			Key = CallReflected(Channel, TEXT("AddKey"), { { "InTime", FrameText(1) }, { "NewValue", TEXT("1") } });
		});
		TestNull(TEXT("No key returned"), Key);
		TestTrue(TEXT("Ownership diagnostic"), IsSingleError(Errors, TEXT("The channel section does not belong to its owning sequence")));
		TestTrue(TEXT("No key added"), KeyTicksOf<UMovieSceneFloatSection>(Section).IsEmpty());
	});

	for (bool bLockSection : { true, false })
	{
		It(bLockSection ? TEXT("rejects the integer interpolation flag on locked sections") : TEXT("rejects the integer interpolation flag on read-only scenes"), [this, bLockSection]()
		{
			UMovieSceneIntegerSection* Section = AddChannelSection<UMovieSceneIntegerSection, UMovieSceneIntegerTrack>(Sequence->GetMovieScene());
			if (!TestNotNull(TEXT("Section"), Section))
			{
				return;
			}
			UMovieSceneScriptingChannel* Channel = UMovieSceneSectionExtensions::GetChannel(Section, OnlyChannelName(Section));
			if (!TestNotNull(TEXT("Scripting channel"), Channel))
			{
				return;
			}
			if (bLockSection)
			{
				Section->SetIsLocked(true);
			}
			else
			{
				Sequence->GetMovieScene()->SetReadOnly(true);
			}
			const TArray<FString> Errors = CaptureScriptErrors([Channel]()
			{
				CallReflected(Channel, TEXT("SetInterpolateLinearKeys"), { { "bInInterpolateLinearKeys", TEXT("true") } });
			});
			TestTrue(TEXT("Access diagnostic"), IsSingleError(Errors, bLockSection
				? TEXT("The owning section is locked and read-only")
				: TEXT("The owning movie scene is read-only")));
			TestFalse(TEXT("Flag unchanged"), Section->GetChannel().bInterpolateLinearKeys);
		});
	}

	It("denies the integer interpolation flag on hidden assets", [this]()
	{
		FChannelAssetFixture Asset;
		if (!TestNotNull(TEXT("Fixture section"), Asset.Section.Get()))
		{
			return;
		}
		UMovieSceneIntegerSection* Section = AddChannelSection<UMovieSceneIntegerSection, UMovieSceneIntegerTrack>(Asset.Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("Section"), Section))
		{
			return;
		}
		UMovieSceneScriptingChannel* Channel = UMovieSceneSectionExtensions::GetChannel(Section, OnlyChannelName(Section));
		if (!TestNotNull(TEXT("Scripting channel"), Channel))
		{
			return;
		}
		Asset.AssetTools.GetFolderPermissionList()->AddDenyListItem(Asset.Owner, Asset.FolderPath);
		const TArray<FString> Errors = CaptureScriptErrors([Channel]()
		{
			CallReflected(Channel, TEXT("SetInterpolateLinearKeys"), { { "bInInterpolateLinearKeys", TEXT("true") } });
			CallReflected(Channel, TEXT("GetInterpolateLinearKeys"), {});
		});
		TestEqual(TEXT("One error per access"), Errors.Num(), 2);
		TestTrue(TEXT("Hidden diagnostic"), AllErrorsContain(Errors, TEXT("The owning asset is not visible in this editor")));
		TestFalse(TEXT("Flag unchanged"), Section->GetChannel().bInterpolateLinearKeys);
	});

	for (bool bLockSection : { true, false })
	{
		It(bLockSection ? TEXT("rejects object-path and actor-reference default edits on locked sections") : TEXT("rejects object-path and actor-reference default edits on read-only scenes"), [this, bLockSection]()
		{
			UMovieSceneObjectPropertySection* PathSection = AddChannelSection<UMovieSceneObjectPropertySection, UMovieSceneObjectPropertyTrack>(Sequence->GetMovieScene());
			if (!TestNotNull(TEXT("PathSection"), PathSection))
			{
				return;
			}
			UMovieSceneActorReferenceSection* ActorSection = AddChannelSection<UMovieSceneActorReferenceSection, UMovieSceneActorReferenceTrack>(Sequence->GetMovieScene());
			if (!TestNotNull(TEXT("ActorSection"), ActorSection))
			{
				return;
			}
			UMovieSceneScriptingChannel* PathChannel = UMovieSceneSectionExtensions::GetChannel(PathSection, OnlyChannelName(PathSection));
			UMovieSceneScriptingChannel* ActorChannel = UMovieSceneSectionExtensions::GetChannel(ActorSection, OnlyChannelName(ActorSection));
			if (!TestNotNull(TEXT("Path channel"), PathChannel) || !TestNotNull(TEXT("Actor channel"), ActorChannel))
			{
				return;
			}
			// An authored default gives the edits below something to clear.
			CallReflected(PathChannel, TEXT("SetDefault"), {}, TMap<FName, UObject*>{ { FName("InDefaultValue"), static_cast<UObject*>(Sequence.Get()) } });
			if (!TestTrue(TEXT("Default authored while editable"), CallReflectedBool(PathChannel, TEXT("HasDefault"), {})))
			{
				return;
			}
			if (bLockSection)
			{
				PathSection->SetIsLocked(true);
				ActorSection->SetIsLocked(true);
			}
			else
			{
				Sequence->GetMovieScene()->SetReadOnly(true);
			}
			const TArray<FString> Errors = CaptureScriptErrors([PathChannel, ActorChannel]()
			{
				CallReflected(PathChannel, TEXT("SetDefault"), {}, { { "InDefaultValue", nullptr } });
				CallReflected(PathChannel, TEXT("RemoveDefault"), {});
				CallReflected(ActorChannel, TEXT("RemoveDefault"), {});
			});
			TestEqual(TEXT("One error per edit"), Errors.Num(), 3);
			TestTrue(TEXT("Access diagnostic"), AllErrorsContain(Errors, bLockSection
				? TEXT("The owning section is locked and read-only")
				: TEXT("The owning movie scene is read-only")));
			TestTrue(TEXT("The authored default is untouched"), CallReflectedBool(PathChannel, TEXT("HasDefault"), {}));
		});
	}

	It("denies channel reads of defaults and key counts on hidden assets", [this]()
	{
		FChannelAssetFixture Asset;
		if (!TestNotNull(TEXT("Fixture section"), Asset.Section.Get()))
		{
			return;
		}
		UMovieSceneObjectPropertySection* PathSection = AddChannelSection<UMovieSceneObjectPropertySection, UMovieSceneObjectPropertyTrack>(Asset.Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("PathSection"), PathSection))
		{
			return;
		}
		UMovieSceneActorReferenceSection* ActorSection = AddChannelSection<UMovieSceneActorReferenceSection, UMovieSceneActorReferenceTrack>(Asset.Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("ActorSection"), ActorSection))
		{
			return;
		}
		UMovieSceneScriptingChannel* PathChannel = UMovieSceneSectionExtensions::GetChannel(PathSection, OnlyChannelName(PathSection));
		UMovieSceneScriptingChannel* ActorChannel = UMovieSceneSectionExtensions::GetChannel(ActorSection, OnlyChannelName(ActorSection));
		UMovieSceneScriptingChannel* BoolChannel = UMovieSceneSectionExtensions::GetChannel(Asset.Section.Get(), OnlyChannelName(Asset.Section.Get()));
		if (!TestNotNull(TEXT("Path channel"), PathChannel) || !TestNotNull(TEXT("Actor channel"), ActorChannel) || !TestNotNull(TEXT("Bool channel"), BoolChannel))
		{
			return;
		}
		Asset.AssetTools.GetFolderPermissionList()->AddDenyListItem(Asset.Owner, Asset.FolderPath);
		bool bPathHasDefault = true;
		const TArray<FString> Errors = CaptureScriptErrors([PathChannel, ActorChannel, BoolChannel, &bPathHasDefault]()
		{
			CallReflected(PathChannel, TEXT("GetDefault"), {});
			bPathHasDefault = CallReflectedBool(PathChannel, TEXT("HasDefault"), {});
			CallReflected(ActorChannel, TEXT("GetDefault"), {});
			CallReflectedBool(ActorChannel, TEXT("HasDefault"), {});
			CallReflected(BoolChannel, TEXT("GetNumKeys"), {});
		});
		TestEqual(TEXT("One error per read"), Errors.Num(), 5);
		TestTrue(TEXT("Hidden diagnostic"), AllErrorsContain(Errors, TEXT("The owning asset is not visible in this editor")));
		TestFalse(TEXT("Hidden default is reported as absent"), bPathHasDefault);
		TestEqual(TEXT("The hidden channel keeps its key"), Asset.Section->GetChannel().GetNumKeys(), 1);
	});

	It("records the integer interpolation flag in the caller's transaction", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		UMovieSceneIntegerSection* Section = AddChannelSection<UMovieSceneIntegerSection, UMovieSceneIntegerTrack>(Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("Section"), Section))
		{
			return;
		}
		UMovieSceneScriptingChannel* Channel = UMovieSceneSectionExtensions::GetChannel(Section, OnlyChannelName(Section));
		if (!TestNotNull(TEXT("Scripting channel"), Channel))
		{
			return;
		}
		// Keeps the original undo buffer referenced while the guard swaps it out.
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		TestFalse(TEXT("Flag starts off"), Section->GetChannel().bInterpolateLinearKeys);
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneLegacyChannelsTests", "SetInterpolateLinearKeys", "Set interpolation flag"));
			CallReflected(Channel, TEXT("SetInterpolateLinearKeys"), { { "bInInterpolateLinearKeys", TEXT("true") } });
		}
		TestTrue(TEXT("Flag applied"), Section->GetChannel().bInterpolateLinearKeys);
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestFalse(TEXT("Flag restored"), Section->GetChannel().bInterpolateLinearKeys);
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		TestTrue(TEXT("Flag reapplied"), Section->GetChannel().bInterpolateLinearKeys);
	});

	for (bool bLockSection : { true, false })
	{
		It(bLockSection ? TEXT("refuses to set a byte default by name on a locked section") : TEXT("sets a byte default by name on a writable section"), [this, bLockSection]()
		{
			UMovieSceneByteTrack* ByteTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneByteTrack>();
			if (!TestNotNull(TEXT("ByteTrack"), ByteTrack))
			{
				return;
			}
			ByteTrack->SetEnum(StaticEnum<EMovieSceneBlendType>());
			UMovieSceneByteSection* Section = Cast<UMovieSceneByteSection>(ByteTrack->CreateNewSection());
			if (!TestNotNull(TEXT("Section"), Section))
			{
				return;
			}
			ByteTrack->AddSection(*Section);
			UMovieSceneScriptingChannel* Channel = UMovieSceneSectionExtensions::GetChannel(Section, OnlyChannelName(Section));
			if (!TestNotNull(TEXT("Scripting channel"), Channel))
			{
				return;
			}
			if (bLockSection)
			{
				Section->SetIsLocked(true);
			}
			bool bSet = !bLockSection;
			const TArray<FString> Errors = CaptureScriptErrors([Channel, &bSet]()
			{
				bSet = CallReflectedBool(Channel, TEXT("SetDefaultByName"), { { "EnumValueName", TEXT("Additive") } });
			});
			if (bLockSection)
			{
				TestFalse(TEXT("Locked section reports failure"), bSet);
				TestTrue(TEXT("Locked diagnostic"), IsSingleError(Errors, TEXT("The owning section is locked and read-only")));
				TestFalse(TEXT("No default written"), CallReflectedBool(Channel, TEXT("HasDefault"), {}));
			}
			else
			{
				TestTrue(TEXT("Writable section reports success"), bSet);
				TestEqual(TEXT("No error"), Errors.Num(), 0);
				TestTrue(TEXT("Default written"), CallReflectedBool(Channel, TEXT("HasDefault"), {}));
				TestEqual(TEXT("Default is the named entry"), static_cast<int32>(Section->ByteCurve.GetDefault().Get(0)), static_cast<int32>(EMovieSceneBlendType::Additive));
			}
		});
	}

	It("records extrapolation changes in the caller's transaction", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		UMovieSceneFloatSection* Section = AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(Sequence->GetMovieScene());
		if (!TestNotNull(TEXT("Section"), Section))
		{
			return;
		}
		UMovieSceneScriptingChannel* Channel = UMovieSceneSectionExtensions::GetChannel(Section, OnlyChannelName(Section));
		if (!TestNotNull(TEXT("Scripting channel"), Channel))
		{
			return;
		}
		Section->GetChannel().PreInfinityExtrap = RCCE_Constant;
		Section->GetChannel().PostInfinityExtrap = RCCE_Constant;
		// Keeps the original undo buffer referenced while the guard swaps it out.
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneLegacyChannelsTests", "SetExtrapolation", "Set extrapolation"));
			CallReflected(Channel, TEXT("SetPreInfinityExtrapolation"), { { "InExtrapolation", TEXT("RCCE_Cycle") } });
			CallReflected(Channel, TEXT("SetPostInfinityExtrapolation"), { { "InExtrapolation", TEXT("RCCE_Oscillate") } });
		}
		TestEqual(TEXT("Pre-infinity applied"), static_cast<ERichCurveExtrapolation>(Section->GetChannel().PreInfinityExtrap), RCCE_Cycle);
		TestEqual(TEXT("Post-infinity applied"), static_cast<ERichCurveExtrapolation>(Section->GetChannel().PostInfinityExtrap), RCCE_Oscillate);
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestEqual(TEXT("Pre-infinity restored"), static_cast<ERichCurveExtrapolation>(Section->GetChannel().PreInfinityExtrap), RCCE_Constant);
		TestEqual(TEXT("Post-infinity restored"), static_cast<ERichCurveExtrapolation>(Section->GetChannel().PostInfinityExtrap), RCCE_Constant);
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		TestEqual(TEXT("Pre-infinity reapplied"), static_cast<ERichCurveExtrapolation>(Section->GetChannel().PreInfinityExtrap), RCCE_Cycle);
	});

	It("records show curve changes in the caller's transaction and refuses them on a locked section", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}

		FShowCurveChannels Channels;
		if (!MakeShowCurveChannels(*this, Sequence->GetMovieScene(), Channels))
		{
			return;
		}

		TestFalse(TEXT("Float curve starts hidden"), CallReflectedBool(Channels.FloatChannel, TEXT("GetShowCurve"), {}));
		TestFalse(TEXT("Double curve starts hidden"), CallReflectedBool(Channels.DoubleChannel, TEXT("GetShowCurve"), {}));

		// Keeps the original undo buffer referenced while the guard swaps it out
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		{
			const FScopedTransaction Transaction(NSLOCTEXT("MovieSceneLegacyChannelsTests", "SetShowCurve", "Set show curve"));
			CallReflected(Channels.FloatChannel, TEXT("SetShowCurve"), { { "bInShowCurve", TEXT("true") } });
			CallReflected(Channels.DoubleChannel, TEXT("SetShowCurve"), { { "bInShowCurve", TEXT("true") } });
		}

		const FMovieSceneFloatChannel& RawFloatChannel = Channels.FloatSection->GetChannel();
		const FMovieSceneDoubleChannel& RawDoubleChannel = Channels.DoubleSection->GetChannel();
		const auto TestCurvesShown = [this, &RawFloatChannel, &RawDoubleChannel](const TCHAR* What, const bool bExpected)
		{
			TestTrue(FString::Printf(TEXT("Float curve %s"), What), RawFloatChannel.GetShowCurve() == bExpected);
			TestTrue(FString::Printf(TEXT("Double curve %s"), What), RawDoubleChannel.GetShowCurve() == bExpected);
		};
		TestCurvesShown(TEXT("shown"), true);
		TestTrue(TEXT("Float getter reads the flag"), CallReflectedBool(Channels.FloatChannel, TEXT("GetShowCurve"), {}));
		TestTrue(TEXT("Double getter reads the flag"), CallReflectedBool(Channels.DoubleChannel, TEXT("GetShowCurve"), {}));
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestCurvesShown(TEXT("restored"), false);
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		TestCurvesShown(TEXT("reapplied"), true);

		Channels.FloatSection->SetIsLocked(true);
		Channels.DoubleSection->SetIsLocked(true);
		const TArray<FString> Errors = CaptureScriptErrors([&Channels]()
		{
			CallReflected(Channels.FloatChannel, TEXT("SetShowCurve"), { { "bInShowCurve", TEXT("false") } });
			CallReflected(Channels.DoubleChannel, TEXT("SetShowCurve"), { { "bInShowCurve", TEXT("false") } });
		});
		TestEqual(TEXT("One error per edit"), Errors.Num(), 2);
		TestTrue(TEXT("Locked diagnostic"), AllErrorsContain(Errors, TEXT("The owning section is locked and read-only")));
		TestCurvesShown(TEXT("keeps its flag while locked"), true);
	});

	It("rejects show curve edits on read-only scenes", [this]()
	{
		UMovieScene* const MovieScene = Sequence->GetMovieScene();
		FShowCurveChannels Channels;
		if (!MakeShowCurveChannels(*this, MovieScene, Channels))
		{
			return;
		}
		MovieScene->SetReadOnly(true);
		const TArray<FString> Errors = CaptureScriptErrors([&Channels]()
		{
			CallReflected(Channels.FloatChannel, TEXT("SetShowCurve"), { { "bInShowCurve", TEXT("true") } });
			CallReflected(Channels.DoubleChannel, TEXT("SetShowCurve"), { { "bInShowCurve", TEXT("true") } });
		});
		TestEqual(TEXT("One error per edit"), Errors.Num(), 2);
		TestTrue(TEXT("Read-only diagnostic"), AllErrorsContain(Errors, TEXT("The owning movie scene is read-only")));
		TestFalse(TEXT("Float curve stays hidden"), Channels.FloatSection->GetChannel().GetShowCurve());
		TestFalse(TEXT("Double curve stays hidden"), Channels.DoubleSection->GetChannel().GetShowCurve());
	});

	It("denies show curve reads and edits on hidden assets", [this]()
	{
		FChannelAssetFixture Asset;
		if (!TestNotNull(TEXT("Fixture section"), Asset.Section.Get()))
		{
			return;
		}
		FShowCurveChannels Channels;
		if (!MakeShowCurveChannels(*this, Asset.Sequence->GetMovieScene(), Channels))
		{
			return;
		}
		Asset.AssetTools.GetFolderPermissionList()->AddDenyListItem(Asset.Owner, Asset.FolderPath);
		const TArray<FString> Errors = CaptureScriptErrors([&Channels]()
		{
			CallReflected(Channels.FloatChannel, TEXT("SetShowCurve"), { { "bInShowCurve", TEXT("true") } });
			CallReflected(Channels.FloatChannel, TEXT("GetShowCurve"), {});
			CallReflected(Channels.DoubleChannel, TEXT("SetShowCurve"), { { "bInShowCurve", TEXT("true") } });
			CallReflected(Channels.DoubleChannel, TEXT("GetShowCurve"), {});
		});
		TestEqual(TEXT("One error per access"), Errors.Num(), 4);
		TestTrue(TEXT("Hidden diagnostic"), AllErrorsContain(Errors, TEXT("The owning asset is not visible in this editor")));
		TestFalse(TEXT("Float curve stays hidden"), Channels.FloatSection->GetChannel().GetShowCurve());
		TestFalse(TEXT("Double curve stays hidden"), Channels.DoubleSection->GetChannel().GetShowCurve());
	});
}

#endif
