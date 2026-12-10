// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineAnimDescription.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrackEditor.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "AnimGenOfflineVersion.h"
#include "Channels/MovieSceneChannelData.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneStringChannel.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Math/Range.h"
#include "Misc/AutomationTest.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameRate.h"
#include "MovieScene.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Tests/AnimGenOfflineAnimDescriptionTestFixtures.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::AnimGenOffline::Tests::AnimDescription
{
	// The tick resolution of the test movie scenes. One model frame at 30 frames per second is 800 ticks.
	const FFrameRate TestTickResolution(24000, 1);

	// A transient movie scene with one Generated Animation section in it.
	struct FSectionFixture
	{
		FSectionFixture()
			: MovieScene(NewObject<UMovieScene>())
		{
			UMovieScene* NewMovieScene = MovieScene.Get();
			if (NewMovieScene == nullptr)
			{
				return;
			}
			NewMovieScene->SetTickResolutionDirectly(TestTickResolution);
			NewMovieScene->SetDisplayRate(FFrameRate(24, 1));
			Section.Reset(NewObject<UAnimGenOfflineGeneratorSection>(NewMovieScene));
		}

		TStrongObjectPtr<UMovieScene> MovieScene;
		TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section;
	};

	// Replaces the keys and the default of a string channel. Ticks and Texts are parallel.
	void SetKeys(FMovieSceneStringChannel& Channel, const TArray<int32>& Ticks, const TArray<FString>& Texts)
	{
		Channel.Reset();
		TMovieSceneChannelData<FString> ChannelData = Channel.GetData();
		for (int32 KeyIndex = 0; KeyIndex < Ticks.Num() && KeyIndex < Texts.Num(); ++KeyIndex)
		{
			ChannelData.AddKey(FFrameNumber(Ticks[KeyIndex]), Texts[KeyIndex]);
		}
	}

	// Puts stale content into the two output arrays, so a test sees that a call cleared them.
	void SeedOutputs(TArray<FString>& OutDescriptions, TArray<int32>& OutNumFrames)
	{
		OutDescriptions.Reset();
		OutNumFrames.Reset();
		OutDescriptions.Add(TEXT("Stale description"));
		OutNumFrames.Add(7);
	}

	int32 SumFrames(const TArray<int32>& NumFrames)
	{
		int32 Sum = 0;
		for (const int32 SegmentNumFrames : NumFrames)
		{
			Sum += SegmentNumFrames;
		}
		return Sum;
	}

	// One case of the pure segment builder: the keys, the section start, the frame count and the segments it must give.
	struct FSegmentCase
	{
		const TCHAR* Name = TEXT("");
		TArray<int32> KeyTicks;
		TArray<FString> KeyTexts;
		int32 SectionStartTick = 0;
		int32 NumFrames = 0;
		TArray<FString> ExpectedDescriptions;
		TArray<int32> ExpectedNumFrames;
	};

	// Whether the string channels of the section proxy are exactly the expected ones, in the order they were registered.
	bool HasStringChannels(UAnimGenOfflineGeneratorSection& Section, TConstArrayView<const FMovieSceneStringChannel*> ExpectedChannels)
	{
		Section.InvalidateChannelProxy();
		const TArrayView<FMovieSceneStringChannel*> StringChannels = Section.GetChannelProxy().GetChannels<FMovieSceneStringChannel>();
		if (StringChannels.Num() != ExpectedChannels.Num())
		{
			return false;
		}
		for (int32 ChannelIndex = 0; ChannelIndex < StringChannels.Num(); ++ChannelIndex)
		{
			if (StringChannels[ChannelIndex] != ExpectedChannels[ChannelIndex])
			{
				return false;
			}
		}
		return true;
	}
}

// 1. Run the pure segment builder over keys that split, repeat a text, snap together, are empty or lie outside a trimmed section, and expect the descriptions and frame counts of each case.
// 2. Split long segments into the fewest near equal parts, expect the parts to name their source segment and key, and expect a channel default to give no segment.
// 3. Resolve a keyed generator on a trimmed section at a fractional display rate and expect the key segments, the borders the section editor draws and the automatic split borders.
// 4. Expect a text to win over keys, the default without text or keys, no source for zero frames or an open range, and one frame for a range shorter than a frame.
// 5. Expect a text only generator to resolve on its own frame grid, and a generator without a description and a section outside a movie scene to have no source. The fixtures release the transient objects.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAnimDescriptionSegmentsTest, "Animation.AnimGenOffline.Core.AnimDescription.Segments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAnimDescriptionSegmentsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests::AnimDescription;

	const FFrameRate ModelFrameRate(30, 1);
	const FSegmentCase Cases[] = {
		{TEXT("SplitTenSeconds"), {0, 240000}, {TEXT("Walk"), TEXT("Run")}, 0, 600, {TEXT("Walk"), TEXT("Run")}, {300, 300}},
		{TEXT("LongFirstPart"), {0, 240800}, {TEXT("Walk"), TEXT("Run")}, 0, 600, {TEXT("Walk"), TEXT("Run")}, {301, 299}},
		{TEXT("LongLastPart"), {0, 239200}, {TEXT("Walk"), TEXT("Run")}, 0, 600, {TEXT("Walk"), TEXT("Run")}, {299, 301}},
		{TEXT("BothPartsLong"), {0, 240800}, {TEXT("Walk"), TEXT("Run")}, 0, 602, {TEXT("Walk"), TEXT("Run")}, {301, 301}},
		{TEXT("RepeatedTextKeepsItsSegments"), {0, 240000}, {TEXT("Walk"), TEXT("Walk")}, 0, 600, {TEXT("Walk"), TEXT("Walk")}, {300, 300}},
		{TEXT("RepeatedTextEveryTenSeconds"), {0, 240000, 480000}, {TEXT("Walk"), TEXT("Walk"), TEXT("Walk")}, 0, 900,
			{TEXT("Walk"), TEXT("Walk"), TEXT("Walk")}, {300, 300, 300}},
		{TEXT("EmptyKeys"), {0, 240000}, {TEXT("Walk"), TEXT("")}, 0, 600, {TEXT("Walk")}, {600}},
		{TEXT("SnappedKeyTakesThePreviousText"), {0, 240000, 240001}, {TEXT("Walk"), TEXT("Run"), TEXT("Walk")}, 0, 600, {TEXT("Walk"), TEXT("Walk")}, {300, 300}},
		{TEXT("SnappedKeysKeepTheLatest"), {0, 240000, 240001}, {TEXT("Walk"), TEXT("Run"), TEXT("Jump")}, 0, 600, {TEXT("Walk"), TEXT("Jump")}, {300, 300}},
		{TEXT("Trimmed"), {0, 240000}, {TEXT("Walk"), TEXT("Run")}, 120000, 450, {TEXT("Walk"), TEXT("Run")}, {150, 300}},
		{TEXT("TrimmedBoundaries"), {0, 12000, 20000, 36000, 48000}, {TEXT("Walk"), TEXT("Run"), TEXT(""), TEXT("Jump"), TEXT("Outside")},
			24000, 30, {TEXT("Run"), TEXT("Jump")}, {15, 15}},
		{TEXT("SinglePriorKey"), {0}, {TEXT("BeforeTrim")}, 24000, 30, {TEXT("BeforeTrim")}, {30}},
		{TEXT("FirstKeyAfterTheStart"), {8000}, {TEXT("Walk")}, 0, 30, {TEXT("Walk")}, {30}},
		{TEXT("OnlyEmptyKeys"), {0, 8000}, {TEXT(""), TEXT("")}, 0, 30, {}, {}},
		{TEXT("NoKeys"), {}, {}, 0, 30, {}, {}},
		{TEXT("ZeroFrames"), {0}, {TEXT("Walk")}, 0, 0, {}, {}}};

	FMovieSceneStringChannel Channel;
	TArray<FString> Descriptions;
	TArray<int32> SegmentNumFrames;
	for (const FSegmentCase& Case : Cases)
	{
		SetKeys(Channel, Case.KeyTicks, Case.KeyTexts);
		SeedOutputs(Descriptions, SegmentNumFrames);
		UE::AnimGenOffline::BuildAnimDescriptionSegments(Channel, TestTickResolution, FFrameNumber(Case.SectionStartTick), ModelFrameRate,
			Case.NumFrames, Descriptions, SegmentNumFrames);
		TestTrue(FString::Printf(TEXT("%s gives the expected descriptions"), Case.Name), Descriptions == Case.ExpectedDescriptions);
		TestTrue(FString::Printf(TEXT("%s gives the expected frame counts"), Case.Name), SegmentNumFrames == Case.ExpectedNumFrames);
		if (!SegmentNumFrames.IsEmpty())
		{
			TestEqual(FString::Printf(TEXT("%s covers every frame of the section"), Case.Name), SumFrames(SegmentNumFrames), Case.NumFrames);
		}
	}

	// Long segments split into the fewest parts that fit, which differ by at most one frame, keep their text and name their source.
	{
		TArray<FString> SplitDescriptions = {TEXT("Walk"), TEXT("Run"), TEXT("Jump")};
		TArray<int32> SplitNumFrames = {360, 390, 300};
		TArray<FAnimGenOfflineAnimDescriptionSegmentSource> SplitSources;
		UE::AnimGenOffline::SplitLongAnimDescriptionSegments(300, SplitDescriptions, SplitNumFrames, {2, 5, 7}, SplitSources);
		TestTrue(TEXT("Segments of 12 and 13 seconds split in halves and one of 10 seconds stays whole"),
			SplitNumFrames == TArray<int32>{180, 180, 195, 195, 300}
			&& SplitDescriptions == TArray<FString>{TEXT("Walk"), TEXT("Walk"), TEXT("Run"), TEXT("Run"), TEXT("Jump")});
		TestTrue(TEXT("Each part names its source segment and key and whether it was split"), SplitSources.Num() == 5
			&& SplitSources[1].bAutoSplit && SplitSources[1].SourceSegmentIndex == 0 && SplitSources[1].SourceKeyIndex == 2
			&& SplitSources[3].bAutoSplit && SplitSources[3].SourceSegmentIndex == 1 && SplitSources[3].SourceKeyIndex == 5
			&& !SplitSources[4].bAutoSplit && SplitSources[4].SourceSegmentIndex == 2 && SplitSources[4].SourceKeyIndex == 7);

		TArray<FString> OddDescriptions = {TEXT("Walk")};
		TArray<int32> OddNumFrames = {601};
		UE::AnimGenOffline::SplitLongAnimDescriptionSegments(300, OddDescriptions, OddNumFrames, {}, SplitSources);
		TestTrue(TEXT("601 frames give three parts that differ by at most one frame, without a source key"),
			OddNumFrames == TArray<int32>{201, 200, 200} && SplitSources.Num() == 3 && SplitSources[0].SourceKeyIndex == INDEX_NONE);

		TArray<FString> UnlimitedDescriptions = {TEXT("Walk")};
		TArray<int32> UnlimitedNumFrames = {900};
		UE::AnimGenOffline::SplitLongAnimDescriptionSegments(0, UnlimitedDescriptions, UnlimitedNumFrames, {}, SplitSources);
		TestTrue(TEXT("Without a limit nothing is split"), UnlimitedNumFrames == TArray<int32>{900} && SplitSources.Num() == 1 && !SplitSources[0].bAutoSplit);
	}

	// A channel default is no key, so the builder gives no segment for it.
	Channel.Reset();
	Channel.SetDefault(TEXT("Channel default"));
	SeedOutputs(Descriptions, SegmentNumFrames);
	UE::AnimGenOffline::BuildAnimDescriptionSegments(Channel, TestTickResolution, FFrameNumber(0), ModelFrameRate, 30, Descriptions, SegmentNumFrames);
	TestTrue(TEXT("A channel default gives no segment"), Descriptions.IsEmpty() && SegmentNumFrames.IsEmpty());

	const FSectionFixture Fixture;
	UMovieScene* MovieScene = Fixture.MovieScene.Get();
	UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
	if (!TestNotNull(TEXT("The test movie scene exists"), MovieScene) || MovieScene == nullptr
		|| !TestNotNull(TEXT("The test section exists"), Section) || Section == nullptr)
	{
		return false;
	}
	UAnimGenOfflineKeyedDescriptionTestGenerator* KeyedGenerator = NewObject<UAnimGenOfflineKeyedDescriptionTestGenerator>(Section);
	if (!TestNotNull(TEXT("The keyed generator exists"), KeyedGenerator) || KeyedGenerator == nullptr)
	{
		return false;
	}
	FMovieSceneStringChannel* Keys = KeyedGenerator->GetAnimDescriptionKeys();
	if (!TestNotNull(TEXT("The keyed generator has a keys channel"), Keys) || Keys == nullptr)
	{
		return false;
	}
	Section->SetPoseGenerator(KeyedGenerator, false);

	// A fractional display rate must not change the model frames. The section is trimmed to its second second.
	MovieScene->SetDisplayRate(FFrameRate(24000, 1001));
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(24000), FFrameNumber(48000)));
	SetKeys(*Keys, {0, 12000, 20000, 36000, 48000}, {TEXT("Walk"), TEXT("Run"), TEXT(""), TEXT("Jump"), TEXT("Outside")});
	SeedOutputs(Descriptions, SegmentNumFrames);
	EAnimGenOfflineAnimDescriptionSource Source = KeyedGenerator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentNumFrames);
	TestTrue(TEXT("Keys with text are the source"), Source == EAnimGenOfflineAnimDescriptionSource::Keys);
	TestTrue(TEXT("The prior key survives the trim and the empty key"), Descriptions == TArray<FString>{TEXT("Run"), TEXT("Jump")});
	TestTrue(TEXT("The key at the exclusive end starts no segment"), SegmentNumFrames == TArray<int32>{15, 15});

	// The section editor draws a border where the second segment starts, 15 model frames after the section start, and follows key edits.
	{
		using FSegmentBorder = UE::AnimGenOffline::FAnimGenOfflineGeneratorSectionEditor::FSegmentBorder;
		const UE::AnimGenOffline::FAnimGenOfflineGeneratorSectionEditor SectionEditor(*Section);
		TConstArrayView<FSegmentBorder> Borders = SectionEditor.GetSegmentBorders();
		TestTrue(TEXT("The section editor puts one key border where the second segment starts"),
			Borders.Num() == 1 && Borders[0].Tick == FFrameNumber(36000) && !Borders[0].bAutoSplit);
		SetKeys(*Keys, {24000, 32000, 40000}, {TEXT("Walk"), TEXT("Walk"), TEXT("Walk")});
		Borders = SectionEditor.GetSegmentBorders();
		TestTrue(TEXT("Keys of one repeated text give a border at each of their later keys"), Borders.Num() == 2
			&& Borders[0].Tick == FFrameNumber(32000) && Borders[1].Tick == FFrameNumber(40000));
		SetKeys(*Keys, {24000}, {TEXT("Walk")});
		TestTrue(TEXT("A single segment has no border"), SectionEditor.GetSegmentBorders().IsEmpty());

		// With a limit of 10 model frames the 30 frames of the section split in three parts with automatic borders.
		KeyedGenerator->TestMaxSegmentFrames = 10;
		Borders = SectionEditor.GetSegmentBorders();
		TestTrue(TEXT("A segment longer than the limit gets automatic borders"), Borders.Num() == 2 && Borders[0].bAutoSplit && Borders[1].bAutoSplit
			&& Borders[0].Tick == FFrameNumber(32000) && Borders[1].Tick == FFrameNumber(40000));
		TArray<FAnimGenOfflineAnimDescriptionSegmentSource> Sources;
		KeyedGenerator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentNumFrames, &Sources);
		TestTrue(TEXT("The generator splits a long segment for every consumer and names the parts"), SegmentNumFrames == TArray<int32>{10, 10, 10}
			&& Sources.Num() == 3 && Sources[2].bAutoSplit && Sources[2].SourceKeyIndex == 0);
		KeyedGenerator->TestMaxSegmentFrames = 0;
		SetKeys(*Keys, {0, 12000, 20000, 36000, 48000}, {TEXT("Walk"), TEXT("Run"), TEXT(""), TEXT("Jump"), TEXT("Outside")});
	}

	SetKeys(*Keys, {0}, {TEXT("BeforeTrim")});
	Source = KeyedGenerator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentNumFrames);
	TestTrue(TEXT("A single key before the trimmed start is the source"), Source == EAnimGenOfflineAnimDescriptionSource::Keys
		&& Descriptions == TArray<FString>{TEXT("BeforeTrim")} && SegmentNumFrames == TArray<int32>{30});

	TestTrue(TEXT("The text is set"), KeyedGenerator->SetAnimDescription(TEXT("Override")));
	Source = KeyedGenerator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentNumFrames);
	TestTrue(TEXT("A text wins over the keys"), Source == EAnimGenOfflineAnimDescriptionSource::Text
		&& Descriptions == TArray<FString>{TEXT("Override")} && SegmentNumFrames == TArray<int32>{30});
	TestEqual(TEXT("The text is the description of a generator that sends one"), KeyedGenerator->GetAnimDescriptionOrDefault(), FString(TEXT("Override")));

	TestTrue(TEXT("The text is cleared"), KeyedGenerator->SetAnimDescription(FString()));
	Keys->Reset();
	Source = KeyedGenerator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentNumFrames);
	TestTrue(TEXT("Without text and keys the default is the source"), Source == EAnimGenOfflineAnimDescriptionSource::Default
		&& Descriptions == TArray<FString>{TEXT("Test Default")} && SegmentNumFrames == TArray<int32>{30});
	TestEqual(TEXT("The default stands in for an empty text"), KeyedGenerator->GetAnimDescriptionOrDefault(), FString(TEXT("Test Default")));

	Keys->SetDefault(TEXT("Channel default"));
	Source = KeyedGenerator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentNumFrames);
	TestTrue(TEXT("The default of the keys channel is ignored"), Source == EAnimGenOfflineAnimDescriptionSource::Default
		&& Descriptions == TArray<FString>{TEXT("Test Default")});
	Keys->ClearDefault();

	SetKeys(*Keys, {24000, 36000}, {TEXT(""), TEXT("")});
	Source = KeyedGenerator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentNumFrames);
	TestTrue(TEXT("Keys without text leave the default as the source"), Source == EAnimGenOfflineAnimDescriptionSource::Default
		&& Descriptions == TArray<FString>{TEXT("Test Default")} && SegmentNumFrames == TArray<int32>{30});
	Keys->Reset();

	// A section without frames gives nothing and clears what the arrays held, with and without a text.
	Section->SetRange(TRange<FFrameNumber>::Inclusive(FFrameNumber(0), FFrameNumber(0)));
	for (const bool bHasText : {false, true})
	{
		KeyedGenerator->SetAnimDescription(bHasText ? TEXT("Walk") : TEXT(""));
		SeedOutputs(Descriptions, SegmentNumFrames);
		Source = KeyedGenerator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentNumFrames);
		TestTrue(TEXT("Zero frames have no source"), Source == EAnimGenOfflineAnimDescriptionSource::None);
		TestTrue(TEXT("Zero frames clear both arrays"), Descriptions.IsEmpty() && SegmentNumFrames.IsEmpty());
	}

	// A range shorter than one model frame rounds up to one frame.
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(1)));
	for (const bool bHasText : {false, true})
	{
		KeyedGenerator->SetAnimDescription(bHasText ? TEXT("Walk") : TEXT(""));
		Source = KeyedGenerator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentNumFrames);
		TestTrue(TEXT("A sub frame range has the text or the default as its source"), Source == (bHasText
			? EAnimGenOfflineAnimDescriptionSource::Text : EAnimGenOfflineAnimDescriptionSource::Default));
		TestTrue(TEXT("A sub frame range keeps one description"), Descriptions == TArray<FString>{bHasText ? TEXT("Walk") : TEXT("Test Default")});
		TestTrue(TEXT("A sub frame range rounds up to one model frame"), SegmentNumFrames == TArray<int32>{1});
	}
	KeyedGenerator->SetAnimDescription(TEXT("Walk"));

	// An open range has no frames to split.
	Section->SetRange(TRange<FFrameNumber>::All());
	SeedOutputs(Descriptions, SegmentNumFrames);
	Source = KeyedGenerator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentNumFrames);
	TestTrue(TEXT("An open range has no source and clears both arrays"), Source == EAnimGenOfflineAnimDescriptionSource::None
		&& Descriptions.IsEmpty() && SegmentNumFrames.IsEmpty());
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(24000)));

	// A generator that only takes a text resolves on its own frame grid and never from keys.
	UAnimGenOfflineTextDescriptionTestGenerator* TextGenerator = NewObject<UAnimGenOfflineTextDescriptionTestGenerator>(Section);
	if (!TestNotNull(TEXT("The text generator exists"), TextGenerator) || TextGenerator == nullptr)
	{
		return false;
	}
	Source = TextGenerator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentNumFrames);
	TestTrue(TEXT("A generator without keys falls back to its default over its own frames"), Source == EAnimGenOfflineAnimDescriptionSource::Default
		&& Descriptions == TArray<FString>{TEXT("Test Default")} && SegmentNumFrames == TArray<int32>{60});
	TextGenerator->TestDescription = TEXT("Stand");
	Source = TextGenerator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentNumFrames);
	TestTrue(TEXT("A generator without keys sends its text"), Source == EAnimGenOfflineAnimDescriptionSource::Text
		&& Descriptions == TArray<FString>{TEXT("Stand")} && SegmentNumFrames == TArray<int32>{60});

	// A generator without a description has no source at all.
	UAnimGenOfflinePlainTestGenerator* PlainGenerator = NewObject<UAnimGenOfflinePlainTestGenerator>(Section);
	if (!TestNotNull(TEXT("The plain generator exists"), PlainGenerator) || PlainGenerator == nullptr)
	{
		return false;
	}
	SeedOutputs(Descriptions, SegmentNumFrames);
	Source = PlainGenerator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentNumFrames);
	TestTrue(TEXT("No description support has no source and clears both arrays"), Source == EAnimGenOfflineAnimDescriptionSource::None
		&& Descriptions.IsEmpty() && SegmentNumFrames.IsEmpty());

	// A section outside a movie scene has no tick resolution to count frames with.
	const TStrongObjectPtr<UAnimGenOfflineGeneratorSection> LooseSection(NewObject<UAnimGenOfflineGeneratorSection>(GetTransientPackage()));
	UAnimGenOfflineGeneratorSection* LooseSectionPtr = LooseSection.Get();
	if (!TestNotNull(TEXT("The section without a movie scene exists"), LooseSectionPtr) || LooseSectionPtr == nullptr)
	{
		return false;
	}
	LooseSectionPtr->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(24000)));
	SeedOutputs(Descriptions, SegmentNumFrames);
	Source = KeyedGenerator->GetAnimDescriptionSegments(*LooseSectionPtr, Descriptions, SegmentNumFrames);
	TestTrue(TEXT("A section without a movie scene has no source"), Source == EAnimGenOfflineAnimDescriptionSource::None
		&& Descriptions.IsEmpty() && SegmentNumFrames.IsEmpty());
	return true;
}

// 1. Expect the class default objects of the four fixture generators to report their description and keys support, their default description and the shared keys channel name.
// 2. Expect the text and keys accessors and the setter of keyed, text only and plain generators to read and write the right storage, and a plain generator to refuse a description.
// 3. Expect the section to register the keys channel first only for the keyed generator, with its name, display text and collapse flag, and no string channel for the others.
// 4. Expect the section title of the base generator editor to show the default, the note about keys, the text, or nothing for a plain generator.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAnimDescriptionCapabilitiesTest, "Animation.AnimGenOffline.Core.AnimDescription.Capabilities",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAnimDescriptionCapabilitiesTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests::AnimDescription;

	const UAnimGenOfflineKeyedDescriptionTestGenerator* DefaultKeyed = GetDefault<UAnimGenOfflineKeyedDescriptionTestGenerator>();
	const UAnimGenOfflineTextDescriptionTestGenerator* DefaultText = GetDefault<UAnimGenOfflineTextDescriptionTestGenerator>();
	const UAnimGenOfflinePlainTestGenerator* DefaultPlain = GetDefault<UAnimGenOfflinePlainTestGenerator>();
	const UAnimGenOfflineOwnDescriptionTestGenerator* DefaultOwn = GetDefault<UAnimGenOfflineOwnDescriptionTestGenerator>();
	if (!TestNotNull(TEXT("The keyed fixture has a default object"), DefaultKeyed) || DefaultKeyed == nullptr
		|| !TestNotNull(TEXT("The text fixture has a default object"), DefaultText) || DefaultText == nullptr
		|| !TestNotNull(TEXT("The plain fixture has a default object"), DefaultPlain) || DefaultPlain == nullptr
		|| !TestNotNull(TEXT("The own description fixture has a default object"), DefaultOwn) || DefaultOwn == nullptr)
	{
		return false;
	}
	TestTrue(TEXT("The keyed class takes a description with keys"), DefaultKeyed->GetSupportsAnimDescription() && DefaultKeyed->GetSupportsAnimDescriptionKeys());
	TestTrue(TEXT("The text class takes a description without keys"), DefaultText->GetSupportsAnimDescription() && !DefaultText->GetSupportsAnimDescriptionKeys());
	TestTrue(TEXT("The plain class takes no description"), !DefaultPlain->GetSupportsAnimDescription() && !DefaultPlain->GetSupportsAnimDescriptionKeys());
	TestTrue(TEXT("The own description class does not opt in"), !DefaultOwn->GetSupportsAnimDescription() && !DefaultOwn->GetSupportsAnimDescriptionKeys());
	TestEqual(TEXT("The keyed class has a default description"), FString(DefaultKeyed->GetDefaultAnimDescription()), FString(TEXT("Test Default")));
	TestEqual(TEXT("The text class has a default description"), FString(DefaultText->GetDefaultAnimDescription()), FString(TEXT("Test Default")));
	TestTrue(TEXT("The base default description is empty"), FString(DefaultPlain->GetDefaultAnimDescription()).IsEmpty());
	TestEqual(TEXT("The keys channel has its stable proxy name"), UAnimGenOfflinePoseGenerator::GetAnimDescriptionChannelName(), FName("AnimDescriptionChannel"));

	const FSectionFixture Fixture;
	UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
	if (!TestNotNull(TEXT("The test section exists"), Section) || Section == nullptr)
	{
		return false;
	}
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(24000)));
	UAnimGenOfflineKeyedDescriptionTestGenerator* KeyedGenerator = NewObject<UAnimGenOfflineKeyedDescriptionTestGenerator>(Section);
	UAnimGenOfflineTextDescriptionTestGenerator* TextGenerator = NewObject<UAnimGenOfflineTextDescriptionTestGenerator>(Section);
	UAnimGenOfflinePlainTestGenerator* PlainGenerator = NewObject<UAnimGenOfflinePlainTestGenerator>(Section);
	if (!TestNotNull(TEXT("The keyed generator exists"), KeyedGenerator) || KeyedGenerator == nullptr
		|| !TestNotNull(TEXT("The text generator exists"), TextGenerator) || TextGenerator == nullptr
		|| !TestNotNull(TEXT("The plain generator exists"), PlainGenerator) || PlainGenerator == nullptr)
	{
		return false;
	}

	// The accessors and what the helpers derive from them.
	FMovieSceneStringChannel* Keys = KeyedGenerator->GetAnimDescriptionKeys();
	if (!TestNotNull(TEXT("The keyed generator has a keys channel"), Keys) || Keys == nullptr)
	{
		return false;
	}
	TestTrue(TEXT("The keyed generator stores its text in the inherited property"), KeyedGenerator->GetAnimDescriptionText() == &KeyedGenerator->AnimDescriptionOverride);
	TestTrue(TEXT("The keyed generator takes a description with keys"), KeyedGenerator->GetSupportsAnimDescription() && KeyedGenerator->GetSupportsAnimDescriptionKeys());
	TestTrue(TEXT("The text generator stores its text in its own property"), TextGenerator->GetAnimDescriptionText() == &TextGenerator->TestDescription);
	TestNull(TEXT("The text generator has no keys channel"), TextGenerator->GetAnimDescriptionKeys());
	TestTrue(TEXT("The text generator takes a description without keys"), TextGenerator->GetSupportsAnimDescription() && !TextGenerator->GetSupportsAnimDescriptionKeys());
	TestNull(TEXT("The plain generator has no text storage"), PlainGenerator->GetAnimDescriptionText());
	TestNull(TEXT("The plain generator has no keys channel"), PlainGenerator->GetAnimDescriptionKeys());
	TestFalse(TEXT("Setting a description is refused without support"), PlainGenerator->SetAnimDescription(TEXT("Ignored")));
	TestTrue(TEXT("An unsupported description reads as empty"), PlainGenerator->GetAnimDescription().IsEmpty() && PlainGenerator->GetAnimDescriptionOrDefault().IsEmpty());
	TestTrue(TEXT("Setting a description writes the storage"), TextGenerator->SetAnimDescription(TEXT("Stand")));
	TestEqual(TEXT("The setter wrote the property of the generator"), TextGenerator->TestDescription, FString(TEXT("Stand")));
	TestEqual(TEXT("The getter reads the property of the generator"), TextGenerator->GetAnimDescription(), FString(TEXT("Stand")));
	TextGenerator->TestDescription.Reset();

	// The section registers the keys channel only for the keyed generator, before the channels the generator adds itself.
	Section->SetPoseGenerator(KeyedGenerator, false);
	Section->InvalidateChannelProxy();
	const TArrayView<FMovieSceneStringChannel*> KeyedStringChannels = Section->GetChannelProxy().GetChannels<FMovieSceneStringChannel>();
	const TArrayView<const FMovieSceneChannelMetaData> KeyedStringMetaData = Section->GetChannelProxy().GetMetaData<FMovieSceneStringChannel>();
	if (TestEqual(TEXT("The keyed section has the keys channel and the text channel of the generator"), KeyedStringChannels.Num(), 2)
		&& TestEqual(TEXT("Every string channel has meta data"), KeyedStringMetaData.Num(), 2))
	{
		TestTrue(TEXT("The keys channel is registered first and found by pointer"), KeyedStringChannels[0] == Keys);
		TestEqual(TEXT("The keys channel has the shared proxy name"), KeyedStringMetaData[0].Name, UAnimGenOfflinePoseGenerator::GetAnimDescriptionChannelName());
		TestEqual(TEXT("The keys channel has its display name"), KeyedStringMetaData[0].DisplayText.ToString(), FString(TEXT("Anim Description")));
		TestFalse(TEXT("The keys channel does not collapse to the track"), KeyedStringMetaData[0].bCanCollapseToTrack);
		TestEqual(TEXT("The text channel of the generator follows"), KeyedStringMetaData[1].Name, FName("TextChannel"));
	}
	Section->SetPoseGenerator(TextGenerator, false);
	TestTrue(TEXT("A generator without keys gets no string channel"), HasStringChannels(*Section, TConstArrayView<const FMovieSceneStringChannel*>()));
	Section->SetPoseGenerator(PlainGenerator, false);
	TestTrue(TEXT("A generator without a description gets no string channel"), HasStringChannels(*Section, TConstArrayView<const FMovieSceneStringChannel*>()));

	// The section title of the base generator editor: the text, a note about keys, the default, or nothing.
	const TStrongObjectPtr<UAnimGenOfflineRegressionEditor> Editor(NewObject<UAnimGenOfflineRegressionEditor>(GetTransientPackage()));
	UAnimGenOfflineRegressionEditor* EditorPtr = Editor.Get();
	if (!TestNotNull(TEXT("The generator editor exists"), EditorPtr) || EditorPtr == nullptr)
	{
		return false;
	}
	TestTrue(TEXT("An editor without a generator has no title text"), EditorPtr->GetGeneratorSectionDescription().IsEmpty());
	EditorPtr->SetPoseGenerator(KeyedGenerator);
	TestEqual(TEXT("Without text and keys the title shows the default"), EditorPtr->GetGeneratorSectionDescription().ToString(), FString(TEXT("Test Default")));
	SetKeys(*Keys, {0, 8000}, {TEXT(""), TEXT("")});
	TestEqual(TEXT("Keys without text still show the default"), EditorPtr->GetGeneratorSectionDescription().ToString(), FString(TEXT("Test Default")));
	SetKeys(*Keys, {0, 8000}, {TEXT(""), TEXT("Run")});
	TestEqual(TEXT("A key with text shows the note about keys"), EditorPtr->GetGeneratorSectionDescription().ToString(), FString(TEXT("(Keyframed Anim Description)")));
	KeyedGenerator->SetAnimDescription(TEXT("A person waves."));
	TestEqual(TEXT("The text wins in the title"), EditorPtr->GetGeneratorSectionDescription().ToString(), FString(TEXT("A person waves.")));
	EditorPtr->SetPoseGenerator(TextGenerator);
	TestEqual(TEXT("A generator without keys shows its default"), EditorPtr->GetGeneratorSectionDescription().ToString(), FString(TEXT("Test Default")));
	TextGenerator->TestDescription = TEXT("Stand");
	TestEqual(TEXT("A generator without keys shows its text"), EditorPtr->GetGeneratorSectionDescription().ToString(), FString(TEXT("Stand")));
	EditorPtr->SetPoseGenerator(PlainGenerator);
	TestTrue(TEXT("A generator without a description has no title text"), EditorPtr->GetGeneratorSectionDescription().IsEmpty());
	return true;
}

// 1. Give a text only generator legacy keys on a section that starts at tick 1000.
// 2. Adopt the keys and expect the key at or before the section start to become the text, the keys removed, and a second call to find nothing.
// 3. Expect only later keys to give the first key, a channel default to give the text, a set text to stay and an empty key at the start to leave the text empty.
// 4. Expect a generator without a section to take the first key and a generator without a description to remove the keys without a text.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAnimDescriptionAdoptFromKeysTest, "Animation.AnimGenOffline.Core.AnimDescription.AdoptFromKeys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAnimDescriptionAdoptFromKeysTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests::AnimDescription;

	const FSectionFixture Fixture;
	UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
	if (!TestNotNull(TEXT("The test section exists"), Section) || Section == nullptr)
	{
		return false;
	}
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(1000), FFrameNumber(5000)));
	UAnimGenOfflineTextDescriptionTestGenerator* Generator = NewObject<UAnimGenOfflineTextDescriptionTestGenerator>(Section);
	if (!TestNotNull(TEXT("The text generator exists"), Generator) || Generator == nullptr)
	{
		return false;
	}
	Section->SetPoseGenerator(Generator, false);
	FMovieSceneStringChannel& LegacyKeys = Generator->LegacyKeys;

	SetKeys(LegacyKeys, {0, 3000}, {TEXT("Early"), TEXT("Late")});
	TestTrue(TEXT("Keys are reported"), Generator->AdoptAnimDescriptionFromKeys(LegacyKeys));
	TestEqual(TEXT("The key at or before the section start gives the text"), Generator->TestDescription, FString(TEXT("Early")));
	TestTrue(TEXT("The keys are gone"), LegacyKeys.GetNumKeys() == 0 && !LegacyKeys.GetDefault().IsSet());

	TestFalse(TEXT("A second call finds no keys"), Generator->AdoptAnimDescriptionFromKeys(LegacyKeys));
	TestEqual(TEXT("A second call keeps the text"), Generator->TestDescription, FString(TEXT("Early")));

	Generator->TestDescription.Reset();
	SetKeys(LegacyKeys, {3000, 4000}, {TEXT("Late"), TEXT("Later")});
	TestTrue(TEXT("Later keys are reported"), Generator->AdoptAnimDescriptionFromKeys(LegacyKeys));
	TestEqual(TEXT("Only later keys give the text of the first key"), Generator->TestDescription, FString(TEXT("Late")));
	TestTrue(TEXT("The later keys are gone"), LegacyKeys.GetNumKeys() == 0);

	Generator->TestDescription.Reset();
	LegacyKeys.Reset();
	LegacyKeys.SetDefault(TEXT("Channel default"));
	TestTrue(TEXT("A channel default counts as keys"), Generator->AdoptAnimDescriptionFromKeys(LegacyKeys));
	TestEqual(TEXT("A channel default without keys gives the text"), Generator->TestDescription, FString(TEXT("Channel default")));
	TestFalse(TEXT("The channel default is gone"), LegacyKeys.GetDefault().IsSet());

	Generator->TestDescription = TEXT("Kept");
	SetKeys(LegacyKeys, {0, 3000}, {TEXT("Early"), TEXT("Late")});
	TestTrue(TEXT("Keys next to a text are reported"), Generator->AdoptAnimDescriptionFromKeys(LegacyKeys));
	TestEqual(TEXT("A text that is set stays"), Generator->TestDescription, FString(TEXT("Kept")));
	TestTrue(TEXT("The keys next to a text are gone"), LegacyKeys.GetNumKeys() == 0);

	Generator->TestDescription.Reset();
	SetKeys(LegacyKeys, {0, 3000}, {TEXT(""), TEXT("Late")});
	TestTrue(TEXT("An empty key is reported"), Generator->AdoptAnimDescriptionFromKeys(LegacyKeys));
	TestTrue(TEXT("An empty key at the section start leaves the text empty"), Generator->TestDescription.IsEmpty());
	TestEqual(TEXT("An empty text falls back to the default"), Generator->GetAnimDescriptionOrDefault(), FString(TEXT("Test Default")));
	TestTrue(TEXT("The keys behind an empty key are gone"), LegacyKeys.GetNumKeys() == 0);

	// Without a section there is no start to sample at, so the first key applies.
	const TStrongObjectPtr<UAnimGenOfflineTextDescriptionTestGenerator> LooseGenerator(
		NewObject<UAnimGenOfflineTextDescriptionTestGenerator>(GetTransientPackage()));
	UAnimGenOfflineTextDescriptionTestGenerator* LooseGeneratorPtr = LooseGenerator.Get();
	if (!TestNotNull(TEXT("The generator without a section exists"), LooseGeneratorPtr) || LooseGeneratorPtr == nullptr)
	{
		return false;
	}
	SetKeys(LooseGeneratorPtr->LegacyKeys, {100, 200}, {TEXT("First"), TEXT("Second")});
	TestTrue(TEXT("Keys of a generator without a section are reported"), LooseGeneratorPtr->AdoptAnimDescriptionFromKeys(LooseGeneratorPtr->LegacyKeys));
	TestEqual(TEXT("Without a section the first key gives the text"), LooseGeneratorPtr->TestDescription, FString(TEXT("First")));
	TestTrue(TEXT("The keys of a generator without a section are gone"), LooseGeneratorPtr->LegacyKeys.GetNumKeys() == 0);

	// A generator without a description has nothing to adopt into. The keys still go.
	UAnimGenOfflinePlainTestGenerator* PlainGenerator = NewObject<UAnimGenOfflinePlainTestGenerator>(Section);
	if (!TestNotNull(TEXT("The plain generator exists"), PlainGenerator) || PlainGenerator == nullptr)
	{
		return false;
	}
	SetKeys(LegacyKeys, {0}, {TEXT("Early")});
	TestTrue(TEXT("Keys are reported without description support"), PlainGenerator->AdoptAnimDescriptionFromKeys(LegacyKeys));
	TestTrue(TEXT("The keys are gone without description support"), LegacyKeys.GetNumKeys() == 0);
	return true;
}

// 1. Give a section a generator that keeps its own description property, channel and resolver under the names another plugin uses.
// 2. Expect no description or keys support, null shared accessors, an empty default, a refused shared setter and no source from the shared resolver.
// 3. Expect the section proxy to hold only the own channel of the generator with its own name, the own resolver to answer and the base editor title to stay empty.
// 4. Save the generator and load it into a new one, and expect the own text and keys to survive without errors and without description support.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAnimDescriptionOwnLayoutTest, "Animation.AnimGenOffline.Core.AnimDescription.OwnDescriptionLayout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAnimDescriptionOwnLayoutTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests::AnimDescription;

	const FSectionFixture Fixture;
	UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
	if (!TestNotNull(TEXT("The test section exists"), Section) || Section == nullptr)
	{
		return false;
	}
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(24000)));
	UAnimGenOfflineOwnDescriptionTestGenerator* Generator = NewObject<UAnimGenOfflineOwnDescriptionTestGenerator>(Section);
	if (!TestNotNull(TEXT("The own description generator exists"), Generator) || Generator == nullptr)
	{
		return false;
	}
	Section->SetPoseGenerator(Generator, false);

	TestFalse(TEXT("The generator reports no description support"), Generator->GetSupportsAnimDescription());
	TestFalse(TEXT("The generator reports no keys support"), Generator->GetSupportsAnimDescriptionKeys());
	TestNull(TEXT("The base text accessor returns null"), Generator->GetAnimDescriptionText());
	TestNull(TEXT("The base keys accessor returns null"), Generator->GetAnimDescriptionKeys());
	TestTrue(TEXT("The base default description is empty"), FString(Generator->GetDefaultAnimDescription()).IsEmpty());

	// The shared helpers neither read nor write the property of the generator.
	Generator->AnimDescriptionOverride = TEXT("Own text");
	TestFalse(TEXT("The shared setter is refused"), Generator->SetAnimDescription(TEXT("Shared text")));
	TestEqual(TEXT("The shared setter leaves the own property alone"), Generator->AnimDescriptionOverride, FString(TEXT("Own text")));
	TestTrue(TEXT("The shared getter reads nothing"), Generator->GetAnimDescription().IsEmpty() && Generator->GetAnimDescriptionOrDefault().IsEmpty());
	TArray<FString> Descriptions;
	TArray<int32> SegmentNumFrames;
	SeedOutputs(Descriptions, SegmentNumFrames);
	const EAnimGenOfflineAnimDescriptionSource Source = Generator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentNumFrames);
	TestTrue(TEXT("The shared resolver has no source"), Source == EAnimGenOfflineAnimDescriptionSource::None
		&& Descriptions.IsEmpty() && SegmentNumFrames.IsEmpty());

	// The section adds no channel of its own. The one string channel is the channel the generator registered itself.
	const FMovieSceneStringChannel* OwnChannel = &Generator->GetAnimDescriptionChannel();
	Section->InvalidateChannelProxy();
	const TArrayView<FMovieSceneStringChannel*> StringChannels = Section->GetChannelProxy().GetChannels<FMovieSceneStringChannel>();
	const TArrayView<const FMovieSceneChannelMetaData> StringMetaData = Section->GetChannelProxy().GetMetaData<FMovieSceneStringChannel>();
	if (!TestEqual(TEXT("The section proxy holds exactly one string channel"), StringChannels.Num(), 1)
		|| !TestEqual(TEXT("The string channel has meta data"), StringMetaData.Num(), 1))
	{
		return false;
	}
	FMovieSceneStringChannel* ProxyChannel = StringChannels[0];
	if (!TestNotNull(TEXT("The string channel of the proxy exists"), ProxyChannel) || ProxyChannel == nullptr)
	{
		return false;
	}
	TestTrue(TEXT("The string channel is the own channel of the generator"), ProxyChannel == OwnChannel);
	TestEqual(TEXT("The own channel keeps the proxy name it registered"), StringMetaData[0].Name, FName("AnimDescriptionChannel"));

	// The own resolver and the own channel accessor keep their signatures next to the base class.
	TArray<FString> OwnDescriptions;
	TArray<int32> OwnStartFrames;
	Generator->GetAnimationDescriptions(*Section, 30, OwnDescriptions, OwnStartFrames);
	TestTrue(TEXT("The own resolver still answers"), OwnDescriptions == TArray<FString>{TEXT("Own text")} && OwnStartFrames == TArray<int32>{0});

	// The title of the base generator editor stays empty, since the generator did not opt in.
	const TStrongObjectPtr<UAnimGenOfflineRegressionEditor> Editor(NewObject<UAnimGenOfflineRegressionEditor>(GetTransientPackage()));
	UAnimGenOfflineRegressionEditor* EditorPtr = Editor.Get();
	if (!TestNotNull(TEXT("The generator editor exists"), EditorPtr) || EditorPtr == nullptr)
	{
		return false;
	}
	EditorPtr->SetPoseGenerator(Generator);
	TestTrue(TEXT("The base title shows nothing for an own description"), EditorPtr->GetGeneratorSectionDescription().IsEmpty());

	// The own property and the own channel are saved and loaded under their own names.
	SetKeys(*ProxyChannel, {0, 8000}, {TEXT("Walk"), TEXT("Run")});
	const TStrongObjectPtr<UAnimGenOfflineOwnDescriptionTestGenerator> Restored(
		NewObject<UAnimGenOfflineOwnDescriptionTestGenerator>(GetTransientPackage()));
	UAnimGenOfflineOwnDescriptionTestGenerator* RestoredPtr = Restored.Get();
	if (!TestNotNull(TEXT("The generator to load into exists"), RestoredPtr) || RestoredPtr == nullptr)
	{
		return false;
	}
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes, true);
	FObjectAndNameAsStringProxyArchive Save(Writer, false);
	Save.ArNoDelta = true;
	Generator->Serialize(Save);
	FMemoryReader Reader(Bytes, true);
	FObjectAndNameAsStringProxyArchive Load(Reader, false);
	Load.SetCustomVersion(UE::AnimGenOffline::FAnimGenOfflineVersion::GUID, UE::AnimGenOffline::FAnimGenOfflineVersion::LatestVersion, FName("Dev-AnimGenOffline"));
	RestoredPtr->Serialize(Load);
	TestFalse(TEXT("The own values load without errors"), Load.IsError());
	TestEqual(TEXT("The own text survives the round trip"), RestoredPtr->AnimDescriptionOverride, FString(TEXT("Own text")));
	const TMovieSceneChannelData<const FString> RestoredData = RestoredPtr->GetAnimDescriptionChannel().GetData();
	const TArrayView<const FFrameNumber> RestoredTimes = RestoredData.GetTimes();
	const TArrayView<const FString> RestoredTexts = RestoredData.GetValues();
	if (TestEqual(TEXT("The own keys survive the round trip"), RestoredTimes.Num(), 2) && TestEqual(TEXT("The own key texts survive the round trip"), RestoredTexts.Num(), 2))
	{
		TestTrue(TEXT("The own key times are restored"), RestoredTimes[0] == FFrameNumber(0) && RestoredTimes[1] == FFrameNumber(8000));
		TestTrue(TEXT("The own key texts are restored"), RestoredTexts[0] == TEXT("Walk") && RestoredTexts[1] == TEXT("Run"));
	}
	TestFalse(TEXT("The loaded generator still reports no description support"), RestoredPtr->GetSupportsAnimDescription());
	return true;
}

#endif
