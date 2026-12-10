// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/FakeProvenanceReaders.h"
#include "Viewer/ProvenanceViewModel.h"

namespace UE::AssetProvenanceUI::Tests::TimelineDetail
{
static const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

static void TestTimeline(
	FAutomationTestBase& InTest,
	const TArray<int32>& InParents,
	int32 InActiveIndex,
	const TArray<int32>& InExpectedVersions,
	const TArray<int32>& InExpectedFromIngredients,
	bool bInExpectedHasHistory)
{
	FFakeProvenanceReader Reader;
	Reader.Parents = InParents;
	Reader.ActiveIndex = InActiveIndex;

	const FProvenanceTimeline Timeline = ProvenanceViewModelUtils::BuildProvenanceTimeline(Reader);
	InTest.TestEqual(TEXT("VersionsNewestFirst"), Timeline.VersionsNewestFirst, InExpectedVersions);
	InTest.TestEqual(TEXT("FromIngredients"), Timeline.FromIngredients, InExpectedFromIngredients);
	InTest.TestEqual(TEXT("bHasHistory"), Timeline.bHasHistory, bInExpectedHasHistory);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceTimelineLinearChainTest, "AssetProvenance.UI.Timeline.LinearChain", UE::AssetProvenanceUI::Tests::TimelineDetail::TestFlags)
bool FProvenanceTimelineLinearChainTest::RunTest(const FString& Parameters)
{
	UE::AssetProvenanceUI::Tests::TimelineDetail::TestTimeline(*this, { 2, INDEX_NONE, 1 }, 0, { 0, 2, 1 }, {}, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceTimelineIngredientManifestsTest, "AssetProvenance.UI.Timeline.IngredientManifests", UE::AssetProvenanceUI::Tests::TimelineDetail::TestFlags)
bool FProvenanceTimelineIngredientManifestsTest::RunTest(const FString& Parameters)
{
	UE::AssetProvenanceUI::Tests::TimelineDetail::TestTimeline(*this, { 1, INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE }, 0, { 0, 1 }, { 2, 3, 4 }, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceTimelineNoActiveTest, "AssetProvenance.UI.Timeline.NoActive", UE::AssetProvenanceUI::Tests::TimelineDetail::TestFlags)
bool FProvenanceTimelineNoActiveTest::RunTest(const FString& Parameters)
{
	UE::AssetProvenanceUI::Tests::TimelineDetail::TestTimeline(*this, { INDEX_NONE, INDEX_NONE }, INDEX_NONE, {}, { 0, 1 }, false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceTimelineActiveOutOfRangeTest, "AssetProvenance.UI.Timeline.ActiveOutOfRange", UE::AssetProvenanceUI::Tests::TimelineDetail::TestFlags)
bool FProvenanceTimelineActiveOutOfRangeTest::RunTest(const FString& Parameters)
{
	UE::AssetProvenanceUI::Tests::TimelineDetail::TestTimeline(*this, { INDEX_NONE, INDEX_NONE }, 5, {}, { 0, 1 }, false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceTimelineCycleTest, "AssetProvenance.UI.Timeline.Cycle", UE::AssetProvenanceUI::Tests::TimelineDetail::TestFlags)
bool FProvenanceTimelineCycleTest::RunTest(const FString& Parameters)
{
	UE::AssetProvenanceUI::Tests::TimelineDetail::TestTimeline(*this, { 1, 0 }, 0, { 0, 1 }, {}, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceTimelineParentOutOfRangeTest, "AssetProvenance.UI.Timeline.ParentOutOfRange", UE::AssetProvenanceUI::Tests::TimelineDetail::TestFlags)
bool FProvenanceTimelineParentOutOfRangeTest::RunTest(const FString& Parameters)
{
	UE::AssetProvenanceUI::Tests::TimelineDetail::TestTimeline(*this, { 7, INDEX_NONE }, 0, { 0 }, { 1 }, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceTimelineEmptyTest, "AssetProvenance.UI.Timeline.Empty", UE::AssetProvenanceUI::Tests::TimelineDetail::TestFlags)
bool FProvenanceTimelineEmptyTest::RunTest(const FString& Parameters)
{
	UE::AssetProvenanceUI::Tests::TimelineDetail::TestTimeline(*this, {}, INDEX_NONE, {}, {}, false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
