// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "EventHandlers/ISequenceDataEventHandler.h"
#include "EventHandlers/MovieSceneDataEventContainer.h"
#include "Math/Range.h"
#include "Misc/AutomationTest.h"
#include "Misc/FrameRate.h"
#include "Misc/Guid.h"
#include "MovieScene.h"
#include "MovieSceneMarkedFrame.h"
#include "MovieSceneTimeHelpers.h"
#include "Serialization/CustomVersion.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Tests/MovieSceneTestObjects.h"
#include "UObject/Package.h"
#include "UObject/UE5MainStreamObjectVersion.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneMarkedFrameRangeTest
	, "System.Engine.Sequencer.MarkedFrames.Range"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneMarkedFrameRangeTest::RunTest(const FString& InParameters)
{
	UMovieScene* const MovieScene = NewObject<UMovieScene>(GetTransientPackage());
	const int32 RangeIndex = MovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(10, 20));

	TestEqual(TEXT("Range contains its start")
		, MovieScene->FindMarkedFrameRangeContainingFrame(10), RangeIndex);
	TestEqual(TEXT("Range contains its final included frame")
		, MovieScene->FindMarkedFrameRangeContainingFrame(19), RangeIndex);
	TestEqual(TEXT("Range excludes its end")
		, MovieScene->FindMarkedFrameRangeContainingFrame(20), INDEX_NONE);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneMarkedFrameLookupTest
	, "System.Engine.Sequencer.MarkedFrames.Lookup"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneMarkedFrameLookupTest::RunTest(const FString& InParameters)
{
	UMovieScene* const RangeMovieScene = NewObject<UMovieScene>(GetTransientPackage());
	const int32 RangeIndex = RangeMovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(10, 20));

	TestEqual(TEXT("General lookup finds a range by its start frame")
		, RangeMovieScene->FindMarkedFrameByFrameNumber(10), RangeIndex);
	TestEqual(TEXT("Single-frame lookup does not return a range")
		, RangeMovieScene->FindSingleMarkedFrame(10), INDEX_NONE);

	UMovieScene* const SingleMovieScene = NewObject<UMovieScene>(GetTransientPackage());
	const int32 SingleIndex = SingleMovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(10));

	TestEqual(TEXT("General lookup finds a single-frame mark")
		, SingleMovieScene->FindMarkedFrameByFrameNumber(10), SingleIndex);
	TestEqual(TEXT("Single-frame lookup finds a single-frame mark")
		, SingleMovieScene->FindSingleMarkedFrame(10), SingleIndex);
	TestEqual(TEXT("Single-frame lookup misses a frame away from a single mark")
		, SingleMovieScene->FindSingleMarkedFrame(11), INDEX_NONE);

	UMovieScene* const MixedMovieScene = NewObject<UMovieScene>(GetTransientPackage());
	const int32 MixedSingleIndex = MixedMovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(10));
	MixedMovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(10, 20));

	TestEqual(TEXT("Single-frame lookup finds the single mark when a range shares its start frame")
		, MixedMovieScene->FindSingleMarkedFrame(10), MixedSingleIndex);

	UMovieScene* const FirstRangeMovieScene = NewObject<UMovieScene>(GetTransientPackage());
	const int32 LoneSingleIndex = FirstRangeMovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(5));
	const int32 EarlyRangeIndex = FirstRangeMovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(10, 20));
	const int32 LateRangeIndex = FirstRangeMovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(30, 40));

	FMovieSceneMarkedFrame FoundMarkedFrame;
	TestFalse(TEXT("First-range lookup misses when no given index is a range")
		, FirstRangeMovieScene->FindFirstMarkedFrameRange({ LoneSingleIndex }, FoundMarkedFrame));
	TestFalse(TEXT("First-range lookup misses on empty input")
		, FirstRangeMovieScene->FindFirstMarkedFrameRange({}, FoundMarkedFrame));

	TestTrue(TEXT("First-range lookup skips invalid indices and single marks")
		, FirstRangeMovieScene->FindFirstMarkedFrameRange({ 99, INDEX_NONE, LoneSingleIndex, EarlyRangeIndex }, FoundMarkedFrame));
	TestEqual(TEXT("First-range lookup returned the first range after the skips")
		, FoundMarkedFrame.GetStartFrame(), FFrameNumber(10));

	TestTrue(TEXT("First-range lookup follows the input order, not the array order")
		, FirstRangeMovieScene->FindFirstMarkedFrameRange({ LateRangeIndex, EarlyRangeIndex }, FoundMarkedFrame));
	TestEqual(TEXT("First-range lookup returned the range listed first")
		, FoundMarkedFrame.GetStartFrame(), FFrameNumber(30));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneMarkedFrameSortTest
	, "System.Engine.Sequencer.MarkedFrames.Sort"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneMarkedFrameSortTest::RunTest(const FString& InParameters)
{
	UMovieScene* const RemapMovieScene = NewObject<UMovieScene>(GetTransientPackage());

	RemapMovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(10));
	RemapMovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(20));
	RemapMovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(30));

	TArray<int32> MarkedFrameIndices { 0, 2, INDEX_NONE };

	RemapMovieScene->SetMarkedFrame(0, 40, 40);
	RemapMovieScene->SortMarkedFramesAndRemapIndices(MarkedFrameIndices);

	TestEqual(TEXT("Moved mark index is remapped"), MarkedFrameIndices[0], 2);
	TestEqual(TEXT("Unchanged mark index is remapped"), MarkedFrameIndices[1], 1);
	TestEqual(TEXT("Invalid mark index remains invalid"), MarkedFrameIndices[2], INDEX_NONE);

	UMovieScene* const StableMovieScene = NewObject<UMovieScene>(GetTransientPackage());

	FMovieSceneMarkedFrame FirstMark(10);
	FirstMark.Label = TEXT("Same");

	FMovieSceneMarkedFrame SecondMark(10);
	SecondMark.Label = TEXT("Same");
	SecondMark.bIsDeterminismFence = true;

	FMovieSceneMarkedFrame ThirdMark(10);
	ThirdMark.Label = TEXT("Same");
	ThirdMark.bIsDeterminismFence = true;
	ThirdMark.bIsInclusiveTime = true;

	StableMovieScene->AddMarkedFrame(FirstMark);
	StableMovieScene->AddMarkedFrame(SecondMark);
	StableMovieScene->AddMarkedFrame(ThirdMark);

	StableMovieScene->DeleteMarkedFrame(2);
	StableMovieScene->DeleteMarkedFrame(0);

	const TArray<FMovieSceneMarkedFrame>& StableMarkedFrames = StableMovieScene->GetMarkedFrames();
	TestEqual(TEXT("One equivalent mark remains"), StableMarkedFrames.Num(), 1);
	if (StableMarkedFrames.Num() == 1)
	{
		const FMovieSceneMarkedFrame& RemainingMark = StableMarkedFrames[0];
		TestTrue(TEXT("Stable sorting preserves the expected equivalent mark"), RemainingMark.bIsDeterminismFence);
		TestFalse(TEXT("Stable sorting preserves equivalent-mark order"), RemainingMark.bIsInclusiveTime);
	}

	UMovieScene* const TiebreakMovieScene = NewObject<UMovieScene>(GetTransientPackage());
	TiebreakMovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(10, 40));
	TiebreakMovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(10, 20));
	TiebreakMovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(5));

	const TArray<FMovieSceneMarkedFrame>& TiebreakMarkedFrames = TiebreakMovieScene->GetMarkedFrames();
	TestEqual(TEXT("All tiebreak marks are present"), TiebreakMarkedFrames.Num(), 3);
	if (TiebreakMarkedFrames.Num() == 3)
	{
		TestEqual(TEXT("Marks sort by start frame first"), TiebreakMarkedFrames[0].GetStartFrame(), FFrameNumber(5));
		TestEqual(TEXT("Equal starts sort by end frame"), TiebreakMarkedFrames[1].GetEndFrame(), FFrameNumber(20));
		TestEqual(TEXT("Equal starts keep the later end last")
			, TiebreakMarkedFrames[2].GetEndFrame(), FFrameNumber(40));
	}
	TestTrue(TEXT("The sort checker accepts the tiebroken order"), TiebreakMovieScene->AreMarkedFramesSorted());

	TiebreakMovieScene->SetMarkedFrame(1, FFrameNumber(10), FFrameNumber(90));
	TestFalse(TEXT("The sort checker rejects an equal-start end-frame inversion")
		, TiebreakMovieScene->AreMarkedFramesSorted());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneMarkedFrameContainmentTest
	, "System.Engine.Sequencer.MarkedFrames.Containment"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneMarkedFrameContainmentTest::RunTest(const FString& InParameters)
{
	const FMovieSceneMarkedFrame RangeMark(10, 20);

	TestTrue(TEXT("Range contains its start"), RangeMark.ContainsFrame(10));
	TestTrue(TEXT("Range contains its final included frame"), RangeMark.ContainsFrame(19));
	TestFalse(TEXT("Range excludes its end by default"), RangeMark.ContainsFrame(20));
	TestTrue(TEXT("Range includes its end when asked"), RangeMark.ContainsFrame(20, /*bInInclusiveEnd=*/true));
	TestFalse(TEXT("Range excludes frames before its start"), RangeMark.ContainsFrame(9));

	const FMovieSceneMarkedFrame SingleMark(10);
	TestFalse(TEXT("A single-frame mark contains no frames"), SingleMark.ContainsFrame(10));

	TestTrue(TEXT("Range overlaps a range crossing it"), RangeMark.OverlapsRange(TRange<FFrameNumber>(15, 25)));
	TestFalse(TEXT("Range does not overlap a range starting at its exclusive end")
		, RangeMark.OverlapsRange(TRange<FFrameNumber>(20, 30)));
	TestTrue(TEXT("Single-frame mark overlaps a range containing its frame")
		, SingleMark.OverlapsRange(TRange<FFrameNumber>(5, 15)));
	TestFalse(TEXT("Single-frame mark does not overlap a range ending exclusively at its frame")
		, SingleMark.OverlapsRange(TRange<FFrameNumber>(0, 10)));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneMarkedFrameRepairTest
	, "System.Engine.Sequencer.MarkedFrames.Repair"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneMarkedFrameRepairTest::RunTest(const FString& InParameters)
{
	// Hostile bounds only arrive via serialization of hand-edited or externally generated assets, so
	// corrupt the private Range through the property system the way a serializer would
	const FStructProperty* const RangeProperty = CastFieldChecked<FStructProperty>(
		FMovieSceneMarkedFrame::StaticStruct()->FindPropertyByName(TEXT("Range")));

	FMovieSceneMarkedFrame OpenUpperMark(10, 20);
	RangeProperty->ContainerPtrToValuePtr<FMovieSceneFrameRange>(&OpenUpperMark)->Value = TRange<FFrameNumber>::AtLeast(10);
	OpenUpperMark.RepairRange();
	TestEqual(TEXT("Open upper bound keeps the lower bound's start frame")
		, OpenUpperMark.GetStartFrame(), FFrameNumber(10));
	TestEqual(TEXT("Open upper bound falls back to the lower bound's frame")
		, OpenUpperMark.GetEndFrame(), FFrameNumber(10));

	FMovieSceneMarkedFrame AllOpenMark(10, 20);
	RangeProperty->ContainerPtrToValuePtr<FMovieSceneFrameRange>(&AllOpenMark)->Value = TRange<FFrameNumber>::All();
	AllOpenMark.RepairRange();
	TestEqual(TEXT("Fully open bounds fall back to frame zero"), AllOpenMark.GetStartFrame(), FFrameNumber(0));
	TestEqual(TEXT("Fully open bounds fall back to a single mark at frame zero")
		, AllOpenMark.GetEndFrame(), FFrameNumber(0));
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	TestEqual(TEXT("RepairRange refreshes the legacy mirror to the repaired start frame")
		, AllOpenMark.FrameNumber, FFrameNumber(0));
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	// PostSerialize repairs an inverted-but-closed range on load and must leave a legacy (unserialized)
	// range untouched so the migration sentinel still reports false
	// A loading archive with no versions set reports every currently registered version, so the pre-range
	// version has to be set explicitly to exercise the legacy path
	TArray<uint8> EmptyBytes;
	FMemoryReader LoadingArchive(EmptyBytes);
	LoadingArchive.SetCustomVersion(FUE5MainStreamObjectVersion::GUID
		, FUE5MainStreamObjectVersion::MarkedFrameRangeAdded - 1
		, TEXT("UE5-Main"));

	FMovieSceneMarkedFrame InvertedMark(10, 20);
	RangeProperty->ContainerPtrToValuePtr<FMovieSceneFrameRange>(&InvertedMark)->Value =
		TRange<FFrameNumber>(TRangeBound<FFrameNumber>::Inclusive(20), TRangeBound<FFrameNumber>::Exclusive(10));

	// Two inverted ranges are both empty and compare equal as TRanges, so before repair only the frame bounds
	// tell the marks apart
	FMovieSceneMarkedFrame OtherInvertedMark(10, 20);
	RangeProperty->ContainerPtrToValuePtr<FMovieSceneFrameRange>(&OtherInvertedMark)->Value =
		TRange<FFrameNumber>(TRangeBound<FFrameNumber>::Inclusive(30), TRangeBound<FFrameNumber>::Exclusive(10));
	TestFalse(TEXT("Marks with different inverted ranges are not identical")
		, InvertedMark.IsIdenticalTo(OtherInvertedMark));

	InvertedMark.PostSerialize(LoadingArchive);
	TestEqual(TEXT("Inverted serialized range start is repaired"), InvertedMark.GetStartFrame(), FFrameNumber(10));
	TestEqual(TEXT("Inverted serialized range end is repaired"), InvertedMark.GetEndFrame(), FFrameNumber(20));

	// In pre-range data, a diverged mirror is a legacy FrameNumber delta
	// applied over an archetype-inherited canonical range, so the saved FrameNumber wins and the
	// range translates rigidly onto it
	FMovieSceneMarkedFrame DivergedMirrorMark(10, 20);
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	DivergedMirrorMark.FrameNumber = 99;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	DivergedMirrorMark.PostSerialize(LoadingArchive);
	TestEqual(TEXT("Diverged mirror moves the range start to the saved FrameNumber")
		, DivergedMirrorMark.GetStartFrame(), FFrameNumber(99));
	TestEqual(TEXT("Diverged mirror preserves the range duration")
		, DivergedMirrorMark.GetEndFrame(), FFrameNumber(109));
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	TestEqual(TEXT("Diverged mirror keeps the saved FrameNumber"), DivergedMirrorMark.FrameNumber, FFrameNumber(99));
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FMovieSceneMarkedFrame LegacyMark;
	LegacyMark.FrameNumber = 35;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	LegacyMark.PostSerialize(LoadingArchive);
	TestTrue(TEXT("PostSerialize migrates an unserialized legacy mark"), LegacyMark.HasSerializedRange());
	TestEqual(TEXT("PostSerialize places a legacy mark at its FrameNumber")
		, LegacyMark.GetStartFrame(), FFrameNumber(35));

	// In data saved since MarkedFrameRangeAdded, the serialized range is authoritative and a diverged
	// mirror is only a stale reflection-write artifact, so the range is kept and the mirror re-synced
	TArray<uint8> NewFormatBytes;
	FMemoryReader NewFormatArchive(NewFormatBytes);
	NewFormatArchive.SetCustomVersion(FUE5MainStreamObjectVersion::GUID, FUE5MainStreamObjectVersion::MarkedFrameRangeAdded, TEXT("UE5-Main"));

	FMovieSceneMarkedFrame ReflectionWrittenMark(10, 20);
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	ReflectionWrittenMark.FrameNumber = 99;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	ReflectionWrittenMark.PostSerialize(NewFormatArchive);
	TestEqual(TEXT("New-format diverged mirror keeps the serialized range start")
		, ReflectionWrittenMark.GetStartFrame(), FFrameNumber(10));
	TestEqual(TEXT("New-format diverged mirror keeps the serialized range end")
		, ReflectionWrittenMark.GetEndFrame(), FFrameNumber(20));
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	TestEqual(TEXT("New-format diverged mirror is re-synced to the range start")
		, ReflectionWrittenMark.FrameNumber, FFrameNumber(10));
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	// A single-frame mark must store a NON-empty range (inclusive [S, S], not exclusive [S, S)). All
	// empty TRanges compare equal, so an empty shape would let per-member delta serialization against
	// an archetype skip the Range or its FrameNumber mirror independently and diverge the two on load.
	FMovieSceneMarkedFrame FirstSingleMark(10);
	FMovieSceneMarkedFrame SecondSingleMark(30);
	const FMovieSceneFrameRange* const FirstSingleRange = RangeProperty->ContainerPtrToValuePtr<FMovieSceneFrameRange>(&FirstSingleMark);
	const FMovieSceneFrameRange* const SecondSingleRange = RangeProperty->ContainerPtrToValuePtr<FMovieSceneFrameRange>(&SecondSingleMark);
	TestFalse(TEXT("A single-frame mark stores a non-empty range"), FirstSingleRange->Value.IsEmpty());
	TestNotEqual(TEXT("Distinct single-frame marks store unequal ranges")
		, FirstSingleRange->Value, SecondSingleRange->Value);

	FMovieSceneMarkedFrame TransformedMark(10, 20);
	TransformedMark.TransformFrames(FFrameRate(30, 1), FFrameRate(60, 1));
	TestEqual(TEXT("Transformed range start"), TransformedMark.GetStartFrame(), FFrameNumber(20));
	TestEqual(TEXT("Transformed range end"), TransformedMark.GetEndFrame(), FFrameNumber(40));

	FMovieSceneMarkedFrame RoundedMark(11, 21);
	RoundedMark.TransformFrames(FFrameRate(30, 1), FFrameRate(24, 1));
	TestEqual(TEXT("Transformed start rounds to nearest frame"), RoundedMark.GetStartFrame(), FFrameNumber(9));
	TestEqual(TEXT("Transformed end rounds to nearest frame"), RoundedMark.GetEndFrame(), FFrameNumber(17));

	// Both bounds round to frame 0 at 1 fps, which must not collapse the range
	FMovieSceneMarkedFrame CollapsingMark(10, 11);
	CollapsingMark.TransformFrames(FFrameRate(30, 1), FFrameRate(1, 1));
	TestEqual(TEXT("Collapsing transform keeps the rounded start"), CollapsingMark.GetStartFrame(), FFrameNumber(0));
	TestEqual(TEXT("Collapsing transform keeps the range one frame wide")
		, CollapsingMark.GetEndFrame(), FFrameNumber(1));

	FMovieSceneMarkedFrame CollapsingSingleMark(10);
	CollapsingSingleMark.TransformFrames(FFrameRate(30, 1), FFrameRate(1, 1));
	TestFalse(TEXT("A transformed single-frame mark never widens"), CollapsingSingleMark.IsRange());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneMarkedFrameSerializationTest
	, "System.Engine.Sequencer.MarkedFrames.Serialization"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneMarkedFrameSerializationTest::RunTest(const FString& InParameters)
{
	UScriptStruct* const MarkedFrameStruct = FMovieSceneMarkedFrame::StaticStruct();

	// A reflection write leaves the deprecated mirror stale, which only the custom version distinguishes
	// from a legacy FrameNumber delta
	FMovieSceneMarkedFrame SavedMark(10, 20);
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	SavedMark.FrameNumber = 99;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	TArray<uint8> SavedBytes;
	FMemoryWriter SavingArchive(SavedBytes);
	MarkedFrameStruct->SerializeItem(SavingArchive, &SavedMark, /*Defaults=*/nullptr);

	// Saving must record the version even with no UMovieScene in the archive, or a package holding only
	// marks (a Blueprint variable, a data asset) would load them through the legacy FrameNumber path
	const FCustomVersion* const SavedVersion = SavingArchive.GetCustomVersions().GetVersion(FUE5MainStreamObjectVersion::GUID);
	TestTrue(TEXT("Saving a mark records the marked frame range version")
		, SavedVersion && SavedVersion->Version >= FUE5MainStreamObjectVersion::MarkedFrameRangeAdded);

	// A package summary carries only the versions its save registered, which is what the load-time gate reads
	FMemoryReader LoadingArchive(SavedBytes);
	LoadingArchive.SetCustomVersions(SavingArchive.GetCustomVersions());

	FMovieSceneMarkedFrame LoadedMark;
	MarkedFrameStruct->SerializeItem(LoadingArchive, &LoadedMark, /*Defaults=*/nullptr);
	TestEqual(TEXT("Round-tripped range keeps its start frame"), LoadedMark.GetStartFrame(), FFrameNumber(10));
	TestEqual(TEXT("Round-tripped range keeps its end frame"), LoadedMark.GetEndFrame(), FFrameNumber(20));
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	TestEqual(TEXT("Round-tripped mark re-syncs the stale mirror"), LoadedMark.FrameNumber, FFrameNumber(10));
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneMarkedFrameMigrationTest
	, "System.Engine.Sequencer.MarkedFrames.Migration"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneMarkedFrameMigrationTest::RunTest(const FString& InParameters)
{
	// A mark saved before marked frame ranges existed deserializes with FrameNumber set and Range never
	// written to the archive (TRange::Empty(), see HasSerializedRange), which is exactly the state a
	// default-constructed mark holds
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FMovieSceneMarkedFrame LateLegacyMark;
	LateLegacyMark.FrameNumber = 30;
	LateLegacyMark.Label = TEXT("A");

	FMovieSceneMarkedFrame EarlyLegacyMark;
	EarlyLegacyMark.FrameNumber = 15;
	EarlyLegacyMark.Label = TEXT("B");
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	TestFalse(TEXT("Legacy mark reads as not yet migrated"), LateLegacyMark.HasSerializedRange());

	UMovieScene* const MovieScene = NewObject<UMovieScene>(GetTransientPackage());

	// Inject directly because AddMarkedFrame now migrates legacy marks eagerly, and this test needs the
	// pre-PostLoad serialized state (Range never written) to reach the array intact
	const FArrayProperty* const MarkedFramesProperty = CastFieldChecked<FArrayProperty>(
		UMovieScene::StaticClass()->FindPropertyByName(TEXT("MarkedFrames")));
	TArray<FMovieSceneMarkedFrame>* const RawMarkedFrames =
		MarkedFramesProperty->ContainerPtrToValuePtr<TArray<FMovieSceneMarkedFrame>>(MovieScene);
	RawMarkedFrames->Add(LateLegacyMark);
	RawMarkedFrames->Add(EarlyLegacyMark);

#if WITH_EDITORONLY_DATA
	// Before PostLoad both marks carry no id, so this is the one state where the invalid-id guard decides the answer
	TestEqual(TEXT("An invalid identity finds nothing even when a mark carries none")
		, MovieScene->FindMarkedFrameById(FGuid()), INDEX_NONE);
#endif // WITH_EDITORONLY_DATA

	MovieScene->PostLoad();

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();
	TestEqual(TEXT("Both marks survive migration"), MarkedFrames.Num(), 2);
	if (MarkedFrames.Num() == 2)
	{
		const FMovieSceneMarkedFrame& FirstMark = MarkedFrames[0];
		TestTrue(TEXT("Migrated mark has a serialized range"), FirstMark.HasSerializedRange());
		TestEqual(TEXT("Marks are sorted by their migrated time, not label")
			, FirstMark.GetStartFrame(), FFrameNumber(15));
		TestEqual(TEXT("Migrated mark keeps its legacy frame as a single-frame mark")
			, FirstMark.GetEndFrame(), FFrameNumber(15));
		TestFalse(TEXT("Migrated single-frame mark is not a range"), FirstMark.IsRange());

#if WITH_EDITORONLY_DATA
		const FGuid FirstMarkId = FirstMark.GetId();

		// The injected marks carry no id, so PostLoad is the only thing that could have given them one
		TestTrue(TEXT("PostLoad stamps an identity onto a mark saved before identities existed")
			, FirstMarkId.IsValid());
		TestNotEqual(TEXT("PostLoad stamps a distinct identity onto each mark"), FirstMarkId, MarkedFrames[1].GetId());

		// Re-running PostLoad must not re-mint, so anything that captured an id keeps resolving
		MovieScene->PostLoad();
		TestEqual(TEXT("PostLoad keeps an identity a mark already carries"), MarkedFrames[0].GetId(), FirstMarkId);

		// The stamp is derived from the scene's path, so a second load of the same asset lands on the same id.
		// The frame-15 mark was injected second, so the stamp loop reached it with seed 1 before the sort.
		const FString ScenePath = MovieScene->GetPathName();
		TestEqual(TEXT("PostLoad stamps a legacy mark deterministically")
			, FirstMarkId, FGuid::NewDeterministicGuid(ScenePath, 1));

		// A later mark whose stamp collides with an id the scene already holds is retried. The marks hold seeds
		// 1 and 0, so a copy at index 2 collides on seed 0, collides again on seed 1, and lands on seed 2.
		const FMovieSceneMarkedFrame CollidingCopy = MarkedFrames[0];
		RawMarkedFrames->Add(CollidingCopy);
		RawMarkedFrames->Last().SetRange(50, 50);
		MovieScene->PostLoad();
		const FGuid RetriedId = MarkedFrames[2].GetId();
		TestEqual(TEXT("A stamp that collides is retried until unique"), MovieScene->FindMarkedFrameById(RetriedId), 2);
		TestEqual(TEXT("The retried stamp takes the next free seed")
			, RetriedId, FGuid::NewDeterministicGuid(ScenePath, 2));
#endif // WITH_EDITORONLY_DATA
	}

	// A mark whose Range was genuinely serialized must not be re-migrated from the FrameNumber mirror
	// by canonicalization or PostLoad - load-time divergence repair lives in PostSerialize instead
	FMovieSceneMarkedFrame RangedMark(10, 20);
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	RangedMark.FrameNumber = 99;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	UMovieScene* const SentinelMovieScene = NewObject<UMovieScene>(GetTransientPackage());
	SentinelMovieScene->AddMarkedFrame(RangedMark);
	SentinelMovieScene->PostLoad();

	const TArray<FMovieSceneMarkedFrame>& SentinelMarkedFrames = SentinelMovieScene->GetMarkedFrames();
	TestEqual(TEXT("Ranged mark survives PostLoad"), SentinelMarkedFrames.Num(), 1);
	if (SentinelMarkedFrames.Num() == 1)
	{
		TestEqual(TEXT("Serialized range start is not re-migrated from the FrameNumber mirror")
			, SentinelMarkedFrames[0].GetStartFrame(), FFrameNumber(10));
		TestEqual(TEXT("Serialized range keeps its end frame")
			, SentinelMarkedFrames[0].GetEndFrame(), FFrameNumber(20));
	}

	// Two saved marks sharing an id. PostLoad must keep the id on the first and re-mint the second, or
	// FindMarkedFrameById would resolve both to the first for the whole session.
#if WITH_EDITORONLY_DATA
	UMovieScene* const DuplicateIdMovieScene = NewObject<UMovieScene>(GetTransientPackage());
	const TArray<FMovieSceneMarkedFrame>& DuplicateIdFrames = DuplicateIdMovieScene->GetMarkedFrames();
	const int32 SourceIndex = DuplicateIdMovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(10, 20));
	TestTrue(TEXT("The source mark lands at a valid index"), DuplicateIdFrames.IsValidIndex(SourceIndex));
	if (DuplicateIdFrames.IsValidIndex(SourceIndex))
	{
		const FGuid SharedId = DuplicateIdFrames[SourceIndex].GetId();

		// Inject the copy raw so the id is not re-minted on the way in, as a hand-edited asset would carry it. A
		// later range keeps the copy sorted after its source, so index 0 is the holder PostLoad must leave alone.
		TArray<FMovieSceneMarkedFrame>* const RawDuplicateFrames =
			MarkedFramesProperty->ContainerPtrToValuePtr<TArray<FMovieSceneMarkedFrame>>(DuplicateIdMovieScene);
		const FMovieSceneMarkedFrame SourceCopy = DuplicateIdFrames[SourceIndex];
		RawDuplicateFrames->Add(SourceCopy);
		RawDuplicateFrames->Last().SetRange(30, 40);

		DuplicateIdMovieScene->PostLoad();

		const FGuid RemintedId = DuplicateIdFrames[1].GetId();
		TestEqual(TEXT("PostLoad keeps the id on the first holder"), DuplicateIdFrames[0].GetId(), SharedId);
		TestNotEqual(TEXT("PostLoad re-mints the later holder of a shared id"), RemintedId, SharedId);
		TestTrue(TEXT("The re-minted id is valid"), RemintedId.IsValid());
	}
#endif // WITH_EDITORONLY_DATA

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FMovieSceneMarkedFrame EagerLegacyMark;
	EagerLegacyMark.FrameNumber = 25;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	UMovieScene* const EagerMovieScene = NewObject<UMovieScene>(GetTransientPackage());
	const int32 EagerIndex = EagerMovieScene->AddMarkedFrame(EagerLegacyMark);
	const TArray<FMovieSceneMarkedFrame>& EagerMarkedFrames = EagerMovieScene->GetMarkedFrames();
	TestTrue(TEXT("AddMarkedFrame returns a valid index"), EagerMarkedFrames.IsValidIndex(EagerIndex));
	if (EagerMarkedFrames.IsValidIndex(EagerIndex))
	{
		TestEqual(TEXT("AddMarkedFrame migrates a legacy mark to its FrameNumber")
			, EagerMarkedFrames[EagerIndex].GetStartFrame(), FFrameNumber(25));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneMarkedFrameLabelTest
	, "System.Engine.Sequencer.MarkedFrames.Labels"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneMarkedFrameLabelTest::RunTest(const FString& InParameters)
{
	UMovieScene* const MovieScene = NewObject<UMovieScene>(GetTransientPackage());
	const int32 FirstIndex = MovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(10));
	const int32 SecondIndex = MovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(20));

	FMovieSceneMarkedFrame NamedMark(30);
	NamedMark.Label = TEXT("Keep");
	const int32 NamedIndex = MovieScene->AddMarkedFrame(NamedMark);

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();
	TestEqual(TEXT("All label marks are present"), MarkedFrames.Num(), 3);
	if (MarkedFrames.Num() == 3)
	{
		TestFalse(TEXT("An empty label is auto-generated"), MarkedFrames[FirstIndex].Label.IsEmpty());
		TestNotEqual(TEXT("Generated labels are unique")
			, MarkedFrames[FirstIndex].Label, MarkedFrames[SecondIndex].Label);
		TestEqual(TEXT("A provided label is kept"), MarkedFrames[NamedIndex].Label, FString(TEXT("Keep")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneMarkedFrameAddIndexTest
	, "System.Engine.Sequencer.MarkedFrames.AddIndex"
	// Not EditorContext only. The returned index has to be right without an id, and that case only exists
	// in a target built without editor data.
	, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMovieSceneMarkedFrameAddIndexTest::RunTest(const FString& InParameters)
{
	// AddMarkedFrame appends and then sorts, so its return has to follow the mark through that sort. These
	// cover the two paths: the array already sorted after the append, and the append leaving it unsorted.
	UMovieScene* const MovieScene = NewObject<UMovieScene>(GetTransientPackage());
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();

	// Appending in order leaves the array sorted, so the appended position is already final
	UTEST_EQUAL(TEXT("First mark lands at zero"), MovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(10, 20)), 0);
	UTEST_EQUAL(TEXT("A later mark appends without a sort")
		, MovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(30, 40)), 1);

	// Appending out of order forces the sort, and the return must follow the mark to its sorted position
	const int32 EarliestIndex = MovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(1, 2));
	UTEST_EQUAL(TEXT("An out-of-order mark reports its sorted index, not where it was appended"), EarliestIndex, 0);
	UTEST_EQUAL(TEXT("The sorted mark is the one reported")
		, MarkedFrames[EarliestIndex].GetStartFrame(), FFrameNumber(1));

	// Equal ranges tie under the comparator. A new mark sorts after the marks already there, and the
	// returned index has to name the new one rather than its twin.
	FMovieSceneMarkedFrame FirstTwin(50, 60);
	FirstTwin.Label = TEXT("Twin");
	const int32 FirstTwinIndex = MovieScene->AddMarkedFrame(FirstTwin);
	UTEST_TRUE(TEXT("The first twin lands at a valid index"), MarkedFrames.IsValidIndex(FirstTwinIndex));

	FMovieSceneMarkedFrame SecondTwin(50, 60);
	SecondTwin.Label = TEXT("Twin");
	const int32 SecondTwinIndex = MovieScene->AddMarkedFrame(SecondTwin);
	UTEST_TRUE(TEXT("The second twin lands at a valid index"), MarkedFrames.IsValidIndex(SecondTwinIndex));
	UTEST_NOT_EQUAL(TEXT("A content-identical mark does not report its twin's index"), SecondTwinIndex, FirstTwinIndex);
	UTEST_EQUAL(TEXT("A tied mark sorts after the marks already there"), SecondTwinIndex, FirstTwinIndex + 1);

	// The same tie, but with the array left unsorted first, so the remap path runs instead of the early-out.
	// This is the case a content search gets wrong, because a twin already present sorts ahead of the new one.
	MovieScene->SetMarkedFrame(0, FFrameNumber(99), FFrameNumber(100));
	UTEST_FALSE(TEXT("The write left the array unsorted"), MovieScene->AreMarkedFramesSorted());

	// Sorted, the array reads [(10,20), (30,40), (50,60), (50,60), (50,60), (99,100)], so the new twin lands at 4
	FMovieSceneMarkedFrame ThirdTwin(50, 60);
	ThirdTwin.Label = TEXT("Twin");
	const int32 ThirdTwinIndex = MovieScene->AddMarkedFrame(ThirdTwin);
	UTEST_EQUAL(TEXT("The remap reports the new twin's own index, after the two already there"), ThirdTwinIndex, 4);
	UTEST_TRUE(TEXT("Adding settled the array"), MovieScene->AreMarkedFramesSorted());

	return true;
}

// The sequence data event API (TDataEventContainer::Link and the handler lists) only exists when
// UE_MOVIESCENE_EVENTS is enabled, which defaults to editor builds. Non-editor targets still compile
// this file through WITH_DEV_AUTOMATION_TESTS, so the event test must compile away with the API.
#if UE_MOVIESCENE_EVENTS

struct FMarkedFrameEventTestHandler final : UE::MovieScene::TIntrusiveEventHandler<UE::MovieScene::ISequenceDataEventHandler>
{
	virtual void OnMarkedFrameAdded(const FMovieSceneMarkedFrame& InAddedMarkedFrame, const int32 InMarkIndex) override
	{
		++AddedCount;
		LastAddedRange = InAddedMarkedFrame.GetRange();
		LastAddedIndex = InMarkIndex;
	}

	virtual void OnMarkedFrameRemoved(const FMovieSceneMarkedFrame& InRemovedMarkedFrame, const int32 InMarkIndex) override
	{
		++RemovedCount;
		LastRemovedRange = InRemovedMarkedFrame.GetRange();
		RemovedIndices.Add(InMarkIndex);
	}

	virtual void OnMarkedFrameChanged(const FMovieSceneMarkedFrame& InPreEditMarkedFrame, const FMovieSceneMarkedFrame& InPostEditMarkedFrame, const int32 InMarkIndex) override
	{
		++BroadcastCount;
		LastPreEditRange = InPreEditMarkedFrame.GetRange();
		LastPostEditRange = InPostEditMarkedFrame.GetRange();
		LastMarkIndex = InMarkIndex;
	}

	int32 AddedCount = 0;
	TRange<FFrameNumber> LastAddedRange;
	int32 LastAddedIndex = INDEX_NONE;

	int32 RemovedCount = 0;
	TRange<FFrameNumber> LastRemovedRange;
	TArray<int32> RemovedIndices;

	int32 BroadcastCount = 0;
	TRange<FFrameNumber> LastPreEditRange;
	TRange<FFrameNumber> LastPostEditRange;
	int32 LastMarkIndex = INDEX_NONE;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneMarkedFrameEventTest
	, "System.Engine.Sequencer.MarkedFrames.Events"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneMarkedFrameEventTest::RunTest(const FString& InParameters)
{
	UMovieScene* const MovieScene = NewObject<UMovieScene>(GetTransientPackage());
	const int32 MarkIndex = MovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(10, 20));

	FMarkedFrameEventTestHandler Handler;
	MovieScene->EventHandlers.Link(&Handler);

	MovieScene->SetMarkedFrame(MarkIndex, FFrameNumber(30), FFrameNumber(40));
	TestEqual(TEXT("Frames overload broadcasts once"), Handler.BroadcastCount, 1);
	TestEqual(TEXT("Frames overload pre-edit range"), Handler.LastPreEditRange, TRange<FFrameNumber>(10, 20));
	TestEqual(TEXT("Frames overload post-edit range"), Handler.LastPostEditRange, TRange<FFrameNumber>(30, 40));

	MovieScene->SetMarkedFrame(MarkIndex, FMovieSceneMarkedFrame(50, 60));
	TestEqual(TEXT("Struct overload broadcasts once"), Handler.BroadcastCount, 2);
	TestEqual(TEXT("Struct overload pre-edit range"), Handler.LastPreEditRange, TRange<FFrameNumber>(30, 40));
	TestEqual(TEXT("Struct overload post-edit range"), Handler.LastPostEditRange, TRange<FFrameNumber>(50, 60));

	// A write followed by a sort fires exactly once, and the sort itself fires nothing
	MovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(100, 110));
	TestEqual(TEXT("AddMarkedFrame does not broadcast OnMarkedFrameChanged"), Handler.BroadcastCount, 2);
	TestEqual(TEXT("AddMarkedFrame broadcasts OnMarkedFrameAdded once"), Handler.AddedCount, 1);
	TestEqual(TEXT("Added mark reported at its post-sort index"), Handler.LastAddedIndex, 1);
	TestEqual(TEXT("Added mark reported by value"), Handler.LastAddedRange, TRange<FFrameNumber>(100, 110));
	MovieScene->SetMarkedFrame(0, FMovieSceneMarkedFrame(200, 210));
	MovieScene->SortMarkedFrames();
	TestEqual(TEXT("Write then sort broadcasts exactly once"), Handler.BroadcastCount, 3);
	TestEqual(TEXT("Write pre-edit range"), Handler.LastPreEditRange, TRange<FFrameNumber>(50, 60));
	TestEqual(TEXT("Write post-edit range"), Handler.LastPostEditRange, TRange<FFrameNumber>(200, 210));
	TestEqual(TEXT("Edited mark lands at the post-sort index")
		, MovieScene->FindMarkedFrameByFrameNumber(FFrameNumber(200)), 1);

	MovieScene->SetMarkedFrame(99, FFrameNumber(1), FFrameNumber(2));
	MovieScene->DeleteMarkedFrame(99);
	TestEqual(TEXT("Invalid-index writes and deletes do not broadcast"), Handler.BroadcastCount, 3);
	TestEqual(TEXT("Invalid-index deletes do not broadcast OnMarkedFrameRemoved"), Handler.RemovedCount, 0);

	MovieScene->DeleteMarkedFrame(0);
	TestEqual(TEXT("Valid deletes do not broadcast OnMarkedFrameChanged"), Handler.BroadcastCount, 3);
	TestEqual(TEXT("DeleteMarkedFrame broadcasts OnMarkedFrameRemoved once"), Handler.RemovedCount, 1);
	TestEqual(TEXT("Removed mark reported by value"), Handler.LastRemovedRange, TRange<FFrameNumber>(100, 110));
	TestEqual(TEXT("Removed mark reported at its index at removal"), Handler.RemovedIndices.Last(), 0);

	// Bulk delete reports every mark by value, back to front, so each index was valid at its removal
	MovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(300, 310));
	MovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(400, 410));
	Handler.RemovedIndices.Empty();
	MovieScene->DeleteMarkedFrames();
	TestEqual(TEXT("DeleteMarkedFrames broadcasts OnMarkedFrameRemoved per mark"), Handler.RemovedCount, 4);
	TestEqual(TEXT("Bulk delete reports back to front"), Handler.RemovedIndices, TArray<int32>({2, 1, 0}));
	TestEqual(TEXT("Bulk delete reports marks by value"), Handler.LastRemovedRange, TRange<FFrameNumber>(200, 210));
	TestEqual(TEXT("Bulk delete does not broadcast OnMarkedFrameChanged"), Handler.BroadcastCount, 3);

	// An add that sorts away from the end reports its post-sort index to handlers, not where it was appended
	MovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(100, 110));
	MovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(1, 2));
	TestEqual(TEXT("Out-of-order add reports its sorted index"), Handler.LastAddedIndex, 0);
	TestEqual(TEXT("Out-of-order add reports the added mark by value")
		, Handler.LastAddedRange, TRange<FFrameNumber>(1, 2));

	return true;
}

#endif // UE_MOVIESCENE_EVENTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneMarkedFrameDecorationTest
	, "System.Engine.Sequencer.MarkedFrames.Decorations"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneMarkedFrameDecorationTest::RunTest(const FString& InParameters)
{
	UMovieScene* const MovieScene = NewObject<UMovieScene>(GetTransientPackage());
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();

	FMovieSceneMarkedFrame LateRange(30, 40);
	LateRange.Label = TEXT("Late");
	FTestMovieSceneDecorationStruct* const Decoration = LateRange.GetOrCreateDecoration<FTestMovieSceneDecorationStruct>();
	UTEST_NOT_NULL(TEXT("A struct decoration can be created on a mark"), Decoration);
	Decoration->Value = 7;

	const int32 LateIndex = MovieScene->AddMarkedFrame(LateRange);
	{
		const FTestMovieSceneDecorationStruct* const Stored =
			MarkedFrames[LateIndex].FindDecoration<FTestMovieSceneDecorationStruct>();
		UTEST_NOT_NULL(TEXT("AddMarkedFrame keeps the decoration"), Stored);
		UTEST_EQUAL(TEXT("AddMarkedFrame keeps the decoration's data"), Stored->Value, 7);
	}

	// Decoration edits copy the stored mark, change the copy and set it back
	{
		FMovieSceneMarkedFrame Edited = MarkedFrames[LateIndex];
		Edited.GetOrCreateDecoration<FTestMovieSceneDecorationStruct>()->Value = 8;
		MovieScene->SetMarkedFrame(LateIndex, Edited);
		UTEST_EQUAL(TEXT("A decoration edit set back through SetMarkedFrame is stored")
			, MarkedFrames[LateIndex].FindDecoration<FTestMovieSceneDecorationStruct>()->Value, 8);
		UTEST_EQUAL(TEXT("Setting the mark back does not move it")
			, MarkedFrames[LateIndex].GetRange(), TRange<FFrameNumber>(30, 40));
	}

	// A range edit keeps the decoration
	MovieScene->SetMarkedFrame(LateIndex, FFrameNumber(31), FFrameNumber(41));
	UTEST_NOT_NULL(TEXT("A range edit keeps the decoration")
		, MarkedFrames[LateIndex].FindDecoration<FTestMovieSceneDecorationStruct>());

	// Sorting moves the decoration with its mark
	FMovieSceneMarkedFrame EarlyRange(10, 20);
	EarlyRange.Label = TEXT("Early");
	MovieScene->AddMarkedFrame(EarlyRange);
	MovieScene->SortMarkedFrames();
	const int32 SortedLateIndex = MovieScene->FindMarkedFrameByLabel(TEXT("Late"));
	const int32 SortedEarlyIndex = MovieScene->FindMarkedFrameByLabel(TEXT("Early"));
	UTEST_TRUE(TEXT("Sorting placed the early range first"), SortedEarlyIndex < SortedLateIndex);
	UTEST_NOT_NULL(TEXT("Sorting keeps the decoration on its mark")
		, MarkedFrames[SortedLateIndex].FindDecoration<FTestMovieSceneDecorationStruct>());
	UTEST_NULL(TEXT("Sorting does not spread the decoration to other marks")
		, MarkedFrames[SortedEarlyIndex].FindDecoration<FTestMovieSceneDecorationStruct>());

	// The copy overload replaces the decorations along with the rest of the mark
	MovieScene->SetMarkedFrame(SortedLateIndex, FMovieSceneMarkedFrame(31, 41));
	UTEST_NULL(TEXT("SetMarkedFrame's copy overload replaces the decorations")
		, MarkedFrames[SortedLateIndex].FindDecoration<FTestMovieSceneDecorationStruct>());

	// A struct decoration serializes with its mark. Take the mark from the scene so it carries an identity,
	// which has to survive the archive as well. Its range sits past the marks above so it sorts last and
	// leaves their indices alone.
	const int32 SavedIndex = MovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(100, 110));
	UTEST_TRUE(TEXT("The mark to serialize lands at a valid index"), MarkedFrames.IsValidIndex(SavedIndex));

	FMovieSceneMarkedFrame SavedMark = MarkedFrames[SavedIndex];
	SavedMark.GetOrCreateDecoration<FTestMovieSceneDecorationStruct>()->Value = 42;

	UScriptStruct* const MarkedFrameStruct = FMovieSceneMarkedFrame::StaticStruct();
	TArray<uint8> SavedBytes;
	FMemoryWriter SavingArchive(SavedBytes);
	// A decoration's FInstancedStruct writes its script struct as an object reference, which a plain
	// memory archive rejects, so names stand in for object pointers like the decoration tests do
	FObjectAndNameAsStringProxyArchive SavingProxy(SavingArchive, /*bInLoadIfFindFails=*/false);
	MarkedFrameStruct->SerializeItem(SavingProxy, &SavedMark, /*Defaults=*/nullptr);

	FMemoryReader LoadingArchive(SavedBytes);
	LoadingArchive.SetCustomVersions(SavingArchive.GetCustomVersions());
	FObjectAndNameAsStringProxyArchive LoadingProxy(LoadingArchive, /*bInLoadIfFindFails=*/true);
	FMovieSceneMarkedFrame LoadedMark;
	MarkedFrameStruct->SerializeItem(LoadingProxy, &LoadedMark, /*Defaults=*/nullptr);

	const FTestMovieSceneDecorationStruct* const LoadedDecoration = LoadedMark.FindDecoration<FTestMovieSceneDecorationStruct>();
	UTEST_NOT_NULL(TEXT("A struct decoration round-trips through serialization"), LoadedDecoration);
	UTEST_EQUAL(TEXT("A round-tripped decoration keeps its data"), LoadedDecoration->Value, 42);
	UTEST_EQUAL(TEXT("A round-tripped decorated mark keeps its range"), LoadedMark.GetEndFrame(), FFrameNumber(110));

#if WITH_EDITORONLY_DATA
	const FGuid SavedMarkId = SavedMark.GetId();

	// The id is what a captured reference resolves against after a load, so it has to survive the archive
	UTEST_TRUE(TEXT("The mark to serialize carries an identity"), SavedMarkId.IsValid());
	UTEST_EQUAL(TEXT("A round-tripped mark keeps its identity"), LoadedMark.GetId(), SavedMarkId);
#endif // WITH_EDITORONLY_DATA

	return true;
}

#if WITH_EDITORONLY_DATA

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneMarkedFrameIdentityTest
	, "System.Engine.Sequencer.MarkedFrames.Identity"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneMarkedFrameIdentityTest::RunTest(const FString& InParameters)
{
	UMovieScene* const MovieScene = NewObject<UMovieScene>(GetTransientPackage());
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();

	// A second scene, used below for a mark carrying an identity this scene does not own
	UMovieScene* const OtherMovieScene = NewObject<UMovieScene>(GetTransientPackage());
	const TArray<FMovieSceneMarkedFrame>& OtherMarkedFrames = OtherMovieScene->GetMarkedFrames();

	// A mark outside a scene has no identity. Adding it mints one.
	FMovieSceneMarkedFrame LateRange(30, 40);
	LateRange.Label = TEXT("Late");
	UTEST_FALSE(TEXT("A mark no scene has added carries no identity"), LateRange.GetId().IsValid());

	const int32 LateIndex = MovieScene->AddMarkedFrame(LateRange);
	UTEST_TRUE(TEXT("AddMarkedFrame returns a valid index"), MarkedFrames.IsValidIndex(LateIndex));

	const FGuid LateId = MarkedFrames[LateIndex].GetId();
	UTEST_TRUE(TEXT("AddMarkedFrame mints an identity"), LateId.IsValid());

	// Duplicating the scene copies the id, so a duplicated sequence's marks keep naming the same things
	const UMovieScene* const DuplicateMovieScene = DuplicateObject(MovieScene, GetTransientPackage());
	const TArray<FMovieSceneMarkedFrame>& DuplicateMarkedFrames = DuplicateMovieScene->GetMarkedFrames();
	UTEST_TRUE(TEXT("The duplicate holds the mark"), DuplicateMarkedFrames.IsValidIndex(LateIndex));
	UTEST_EQUAL(TEXT("A duplicated scene keeps its marks' ids"), DuplicateMarkedFrames[LateIndex].GetId(), LateId);

	// LateRange still carries no id, so content alone decides and it matches the stored mark it was added as
	UTEST_TRUE(TEXT("A mark built by value matches a stored mark by content alone")
		, LateRange.IsIdenticalTo(MarkedFrames[LateIndex]));
	UTEST_TRUE(TEXT("The comparison is symmetric when only one side carries an id")
		, MarkedFrames[LateIndex].IsIdenticalTo(LateRange));

	// Decorations live on the base struct, so they have to count as content too
	FMovieSceneMarkedFrame Decorated = MarkedFrames[LateIndex];
	Decorated.GetOrCreateDecoration<FTestMovieSceneDecorationStruct>();
	UTEST_FALSE(TEXT("A decoration makes a copy differ from its mark")
		, Decorated.IsIdenticalTo(MarkedFrames[LateIndex]));
	UTEST_EQUAL(TEXT("The identity finds its mark"), MovieScene->FindMarkedFrameById(LateId), LateIndex);
	UTEST_EQUAL(TEXT("An invalid identity finds nothing"), MovieScene->FindMarkedFrameById(FGuid()), INDEX_NONE);
	UTEST_EQUAL(TEXT("An unknown identity finds nothing")
		, MovieScene->FindMarkedFrameById(FGuid::NewGuid()), INDEX_NONE);

	// Edits keep the identity, whichever SetMarkedFrame overload stores them and whatever id the copy carries
	MovieScene->SetMarkedFrame(LateIndex, FFrameNumber(31), FFrameNumber(41));
	UTEST_EQUAL(TEXT("A range edit keeps the identity"), MarkedFrames[LateIndex].GetId(), LateId);

	FMovieSceneMarkedFrame Edited = MarkedFrames[LateIndex];
	Edited.Label = TEXT("Late edited");
	MovieScene->SetMarkedFrame(LateIndex, Edited);
	UTEST_EQUAL(TEXT("A copy stored back over its mark keeps the identity"), MarkedFrames[LateIndex].GetId(), LateId);

	MovieScene->SetMarkedFrame(LateIndex, FMovieSceneMarkedFrame(31, 41));
	UTEST_EQUAL(TEXT("A fresh struct stored over a mark takes the mark's identity, never an unassigned one")
		, MarkedFrames[LateIndex].GetId(), LateId);

	// The case that would actually corrupt identity: a copy carrying a different valid id, as a mark taken
	// from another scene does. The stored mark keeps its own id whatever the incoming copy claims.
	FMovieSceneMarkedFrame Foreign(31, 41);
	Foreign.Label = TEXT("Foreign");
	const int32 ForeignIndex = OtherMovieScene->AddMarkedFrame(Foreign);
	UTEST_TRUE(TEXT("The foreign mark lands at a valid index"), OtherMarkedFrames.IsValidIndex(ForeignIndex));
	UTEST_NOT_EQUAL(TEXT("The foreign mark carries a different identity")
		, OtherMarkedFrames[ForeignIndex].GetId(), LateId);

	MovieScene->SetMarkedFrame(LateIndex, OtherMarkedFrames[ForeignIndex]);
	UTEST_EQUAL(TEXT("A copy carrying another mark's identity does not overwrite this one")
		, MarkedFrames[LateIndex].GetId(), LateId);

	// Adding a copy of a mark this scene already holds is a new mark, so it is re-minted. The mark carries
	// the foreign mark's non-empty label from the store above, so AddMarkedFrame generates no new one and
	// the copy matches its source in every field but the id, so only the id tells the two apart
	// afterwards.
	const FMovieSceneMarkedFrame Pasted = MarkedFrames[LateIndex];
	const int32 PastedIndex = MovieScene->AddMarkedFrame(Pasted);
	UTEST_TRUE(TEXT("The paste lands at a valid index"), MarkedFrames.IsValidIndex(PastedIndex));

	const FGuid PastedId = MarkedFrames[PastedIndex].GetId();
	UTEST_TRUE(TEXT("A pasted copy gets an identity"), PastedId.IsValid());
	UTEST_NOT_EQUAL(TEXT("A pasted copy gets a new identity"), PastedId, LateId);

	const int32 LateIndexAfterPaste = MovieScene->FindMarkedFrameById(LateId);
	UTEST_TRUE(TEXT("The original keeps its identity beside the paste")
		, MarkedFrames.IsValidIndex(LateIndexAfterPaste));
	UTEST_NOT_EQUAL(TEXT("The paste landed beside the original, not over it"), PastedIndex, LateIndexAfterPaste);

	// The two differ in nothing but the id, so this is exactly the comparison the sidebar relies on to tell them apart.
	// Pasted was copied before the add and still carries LateId, so it matches the stored original on every field.
	UTEST_TRUE(TEXT("A copy carrying a mark's id is identical to that mark")
		, Pasted.IsIdenticalTo(MarkedFrames[LateIndexAfterPaste]));
	UTEST_FALSE(TEXT("A content-identical mark is not identical once ids differ")
		, MarkedFrames[PastedIndex].IsIdenticalTo(MarkedFrames[LateIndexAfterPaste]));
	UTEST_TRUE(TEXT("Reflected equality compares content only and ignores the ids")
		, FMovieSceneMarkedFrame::StaticStruct()->CompareScriptStruct(
			&MarkedFrames[PastedIndex], &MarkedFrames[LateIndexAfterPaste], 0));

	// And a shared id alone is not enough, the content has to match too
	FMovieSceneMarkedFrame Relabelled = MarkedFrames[LateIndexAfterPaste];
	Relabelled.Label = TEXT("Relabelled");
	UTEST_FALSE(TEXT("A mark sharing an id is not identical once its content differs")
		, Relabelled.IsIdenticalTo(MarkedFrames[LateIndexAfterPaste]));

	// A mark added with an identity no mark here holds keeps it, so a mark moved between scenes stays traceable
	const int32 MovedIndex = OtherMovieScene->AddMarkedFrame(MarkedFrames[LateIndexAfterPaste]);
	UTEST_TRUE(TEXT("The moved mark lands at a valid index"), OtherMarkedFrames.IsValidIndex(MovedIndex));
	UTEST_EQUAL(TEXT("A mark added to another scene keeps its identity there")
		, OtherMarkedFrames[MovedIndex].GetId(), LateId);

	// Identities follow their marks through a sort, which is the whole point
	FMovieSceneMarkedFrame EarlyRange(10, 20);
	EarlyRange.Label = TEXT("Early");
	const int32 EarlyIndexAtAdd = MovieScene->AddMarkedFrame(EarlyRange);
	UTEST_TRUE(TEXT("The early mark lands at a valid index"), MarkedFrames.IsValidIndex(EarlyIndexAtAdd));

	const FGuid EarlyId = MarkedFrames[EarlyIndexAtAdd].GetId();
	MovieScene->SetMarkedFrame(EarlyIndexAtAdd, FFrameNumber(50), FFrameNumber(60));
	MovieScene->SortMarkedFrames();

	const int32 EarlyIndexAfterSort = MovieScene->FindMarkedFrameById(EarlyId);
	UTEST_TRUE(TEXT("The identity still finds the mark after the sort")
		, MarkedFrames.IsValidIndex(EarlyIndexAfterSort));
	UTEST_NOT_EQUAL(TEXT("The moved mark re-sorted to a new index"), EarlyIndexAfterSort, EarlyIndexAtAdd);
	UTEST_EQUAL(TEXT("The identity re-finds the moved mark")
		, MarkedFrames[EarlyIndexAfterSort].Label, FString(TEXT("Early")));

	// Deleting a mark retires its identity
	MovieScene->DeleteMarkedFrame(EarlyIndexAfterSort);
	UTEST_EQUAL(TEXT("A deleted mark's identity finds nothing"), MovieScene->FindMarkedFrameById(EarlyId), INDEX_NONE);

	// A tick resolution change rebuilds the array through DeleteMarkedFrames and AddMarkedFrame. Every id
	// has to come through it, which is what AddMarkedFrame keeping an unheld id is for.
	TArray<FGuid> IdsBeforeRetime;
	for (const FMovieSceneMarkedFrame& MarkedFrame : MarkedFrames)
	{
		IdsBeforeRetime.Add(MarkedFrame.GetId());
	}
	UE::MovieScene::TimeHelpers::MigrateFrameTimes(FFrameRate(24, 1), FFrameRate(48, 1), MovieScene);
	UTEST_EQUAL(TEXT("A retime keeps every mark"), MarkedFrames.Num(), IdsBeforeRetime.Num());
	for (const FGuid& Id : IdsBeforeRetime)
	{
		UTEST_TRUE(TEXT("A retime keeps a mark's identity"), MovieScene->FindMarkedFrameById(Id) != INDEX_NONE);
	}

	return true;
}

#endif // WITH_EDITORONLY_DATA

#if WITH_EDITOR

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneMarkedFramePostEditDuplicateTest
	, "System.Engine.Sequencer.MarkedFrames.PostEditDuplicate"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneMarkedFramePostEditDuplicateTest::RunTest(const FString& InParameters)
{
	UMovieScene* const MovieScene = NewObject<UMovieScene>(GetTransientPackage());
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();

	// A leading mark keeps the duplicated one off index 0, so a Duplicate branch that ignored the event's index
	// and used 0 would re-mint the wrong mark and fail below
	MovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(0, 5));
	const int32 SourceIndex = MovieScene->AddMarkedFrame(FMovieSceneMarkedFrame(10, 20));
	UTEST_EQUAL(TEXT("The source lands after the leading mark"), SourceIndex, 1);
	const FGuid SourceId = MarkedFrames[SourceIndex].GetId();
	const FGuid LeadingId = MarkedFrames[0].GetId();

	// Mirror the property editor's Duplicate exactly. DuplicateArrayEntry inserts a new element at the duplicated
	// index and copies the source, which has shifted to Index+1, into it. So the copy sits at SourceIndex and the
	// source at SourceIndex+1, both carrying SourceId.
	FProperty* const MarkedFramesProperty = UMovieScene::StaticClass()->FindPropertyByName(TEXT("MarkedFrames"));
	UTEST_NOT_NULL(TEXT("MarkedFrames is reflected"), MarkedFramesProperty);
	const FArrayProperty* const MarkedFramesArrayProperty = CastFieldChecked<FArrayProperty>(MarkedFramesProperty);
	TArray<FMovieSceneMarkedFrame>* const RawMarkedFrames =
		MarkedFramesArrayProperty->ContainerPtrToValuePtr<TArray<FMovieSceneMarkedFrame>>(MovieScene);
	// Copy first. TArray::Insert and Add check that the item does not live inside the array they grow.
	const FMovieSceneMarkedFrame SourceCopy = MarkedFrames[SourceIndex];
	RawMarkedFrames->Insert(SourceCopy, SourceIndex);
	UTEST_EQUAL(TEXT("The copy carries the source's id before the fix-up")
		, MarkedFrames[SourceIndex].GetId(), SourceId);
	UTEST_EQUAL(TEXT("The source still carries its id at the shifted index")
		, MarkedFrames[SourceIndex + 1].GetId(), SourceId);

	FPropertyChangedEvent DuplicateEvent(MarkedFramesProperty, EPropertyChangeType::Duplicate);
	TMap<FPropertyChangeEventContainerKey, int32> ArrayIndices;
	ArrayIndices.Add(FPropertyChangeEventContainerKey(MarkedFramesProperty), SourceIndex);
	DuplicateEvent.SetArrayIndexPerObject(MakeArrayView(&ArrayIndices, 1));
	DuplicateEvent.ObjectIteratorIndex = 0;
	MovieScene->PostEditChangeProperty(DuplicateEvent);

	// The copy at the duplicated index is re-minted. The source, now one past it, keeps its id.
	const FGuid CopyIdAfterDuplicate = MarkedFrames[SourceIndex].GetId();
	UTEST_NOT_EQUAL(TEXT("The duplicate's copy gets a new id"), CopyIdAfterDuplicate, SourceId);
	UTEST_TRUE(TEXT("The new id is valid"), CopyIdAfterDuplicate.IsValid());
	UTEST_EQUAL(TEXT("The duplicate's source keeps its id"), MarkedFrames[SourceIndex + 1].GetId(), SourceId);
	UTEST_EQUAL(TEXT("The leading mark is untouched by the duplicate"), MarkedFrames[0].GetId(), LeadingId);

	// A Duplicate whose Property is not the MarkedFrames array, a nested array inside a mark, must not touch ids,
	// even though MarkedFrames is still the member property and an index is reported for it
	FProperty* const DecorationsProperty =
		FMovieSceneDecorationContainer::StaticStruct()->FindPropertyByName(TEXT("Decorations"));
	UTEST_NOT_NULL(TEXT("Decorations is reflected"), DecorationsProperty);
	FPropertyChangedEvent NestedEvent(DecorationsProperty, EPropertyChangeType::Duplicate);
	NestedEvent.SetActiveMemberProperty(MarkedFramesProperty);
	NestedEvent.SetArrayIndexPerObject(MakeArrayView(&ArrayIndices, 1));
	NestedEvent.ObjectIteratorIndex = 0;
	MovieScene->PostEditChangeProperty(NestedEvent);
	UTEST_EQUAL(TEXT("A duplicate inside a mark does not re-mint the mark")
		, MarkedFrames[SourceIndex].GetId(), CopyIdAfterDuplicate);
	UTEST_EQUAL(TEXT("A duplicate inside a mark does not re-mint its neighbour")
		, MarkedFrames[SourceIndex + 1].GetId(), SourceId);

	// Editing a field of a mark reports the mark's index with ValueSet. Only a Duplicate may re-mint at an index.
	FPropertyChangedEvent IndexedEditEvent(MarkedFramesProperty, EPropertyChangeType::ValueSet);
	IndexedEditEvent.SetArrayIndexPerObject(MakeArrayView(&ArrayIndices, 1));
	IndexedEditEvent.ObjectIteratorIndex = 0;
	MovieScene->PostEditChangeProperty(IndexedEditEvent);
	UTEST_EQUAL(TEXT("A non-duplicate event carrying an index does not re-mint")
		, MarkedFrames[SourceIndex].GetId(), CopyIdAfterDuplicate);

	// A Duplicate that reports no index has nothing to re-mint and must not read past the array
	FPropertyChangedEvent BareDuplicateEvent(MarkedFramesProperty, EPropertyChangeType::Duplicate);
	MovieScene->PostEditChangeProperty(BareDuplicateEvent);
	UTEST_EQUAL(TEXT("A duplicate without an index leaves the copy alone")
		, MarkedFrames[SourceIndex].GetId(), CopyIdAfterDuplicate);
	UTEST_EQUAL(TEXT("A duplicate without an index leaves the source alone")
		, MarkedFrames[SourceIndex + 1].GetId(), SourceId);

	// A non-Duplicate write that pastes a shared id is caught by the dedupe scan instead
	const FMovieSceneMarkedFrame PastedCopy = MarkedFrames[SourceIndex + 1];
	RawMarkedFrames->Add(PastedCopy);
	FPropertyChangedEvent PasteEvent(MarkedFramesProperty, EPropertyChangeType::ValueSet);
	MovieScene->PostEditChangeProperty(PasteEvent);
	const FGuid PastedId = MarkedFrames.Last().GetId();
	UTEST_EQUAL(TEXT("The pasted source keeps its id as the first holder")
		, MarkedFrames[SourceIndex + 1].GetId(), SourceId);
	UTEST_NOT_EQUAL(TEXT("The pasted copy is re-minted as the later holder"), PastedId, SourceId);
	UTEST_TRUE(TEXT("The re-minted paste carries a valid id"), PastedId.IsValid());

	// A reflection append supplies no id at all, and the same scan stamps one
	RawMarkedFrames->Add(FMovieSceneMarkedFrame(70, 80));
	MovieScene->PostEditChangeProperty(PasteEvent);
	const FGuid StampedId = MarkedFrames.Last().GetId();
	UTEST_TRUE(TEXT("A reflection append without an id is stamped"), StampedId.IsValid());
	UTEST_EQUAL(TEXT("The stamped id is unique in the scene")
		, MovieScene->FindMarkedFrameById(StampedId), MarkedFrames.Num() - 1);

	return true;
}

#endif // WITH_EDITOR

#endif // WITH_DEV_AUTOMATION_TESTS
