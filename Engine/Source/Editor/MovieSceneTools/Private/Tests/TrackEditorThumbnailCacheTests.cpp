// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "Math/IntPoint.h"
#include "Math/Range.h"
#include "Math/RangeBound.h"
#include "Misc/AutomationTest.h"
#include "MovieSceneToolsUserSettings.h"
#include "Templates/SharedPointer.h"
#include "TrackEditorThumbnail/TrackEditorThumbnail.h"
#include "TrackEditorThumbnail/TrackEditorThumbnailPool.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::Sequencer::TrackEditorThumbnailCacheTests
{

/** Never draws anything: the test only checks which thumbnails the cache lays out, not their contents */
struct FStubThumbnailClient : ICustomThumbnailClient
{
};

/** Lays out a fully visible 16 second section that is 1024 pixels wide, so a 128 pixel thumbnail spans exactly two seconds */
static void UpdateCache(FTrackEditorThumbnailCache& InOutCache, const FIntPoint& InDesiredSize, const EThumbnailQuality InQuality, const double InCurrentTime)
{
	const TRange<double> SectionRange(0.0, 16.0);
	InOutCache.Update(SectionRange, SectionRange, FIntPoint(1024, 72), InDesiredSize, InQuality, InCurrentTime);
}

} // namespace UE::Sequencer::TrackEditorThumbnailCacheTests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackEditorThumbnailCacheOpenRangeTest
	, "System.Engine.Sequencer.Thumbnails.OpenRangeDoesNotAssert"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackEditorThumbnailCacheOpenRangeTest::RunTest(const FString& InParameters)
{
	using namespace UE::Sequencer::TrackEditorThumbnailCacheTests;

	const TRange<double> VisibleRange(0.0, 10.0);
	const FIntPoint AllottedSize(100, 50);
	const FIntPoint DesiredSize(32, 18);

	// Declared before the cache so it outlives it: the cache unregisters its thumbnails from the pool on destruction
	const TSharedRef<FTrackEditorThumbnailPool> Pool = MakeShared<FTrackEditorThumbnailPool>(nullptr);
	FStubThumbnailClient Client;
	FTrackEditorThumbnailCache Cache(Pool, &Client);

	// Unbounded camera cut and shot sections report an open total range. The cache cannot lay out thumbnails over it,
	// and must not ask it for its size. Times are spaced past the cache's 0.25s recompute throttle.
	Cache.Update(TRange<double>(0.0, TRangeBound<double>::Open()), VisibleRange, AllottedSize, DesiredSize, EThumbnailQuality::Normal, 1.0);
	UTEST_EQUAL(TEXT("No thumbnails for an open upper bound"), Cache.GetThumbnails().Num(), 0);

	Cache.Update(TRange<double>(TRangeBound<double>::Open(), 10.0), VisibleRange, AllottedSize, DesiredSize, EThumbnailQuality::Normal, 2.0);
	UTEST_EQUAL(TEXT("No thumbnails for an open lower bound"), Cache.GetThumbnails().Num(), 0);

	// Bounding the section again compares against the previous, open, range
	Cache.Update(TRange<double>(0.0, 10.0), VisibleRange, AllottedSize, DesiredSize, EThumbnailQuality::Normal, 3.0);
	UTEST_TRUE(TEXT("Thumbnails are generated once the range is bounded again"), Cache.GetThumbnails().Num() > 0);

	Cache.Update(TRange<double>(0.0, TRangeBound<double>::Open()), VisibleRange, AllottedSize, DesiredSize, EThumbnailQuality::Normal, 4.0);
	UTEST_EQUAL(TEXT("Thumbnails are dropped when the range opens up again"), Cache.GetThumbnails().Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackEditorThumbnailCacheLayoutTest
	, "System.Engine.Sequencer.Thumbnails.Layout"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackEditorThumbnailCacheLayoutTest::RunTest(const FString& InParameters)
{
	using namespace UE::Sequencer::TrackEditorThumbnailCacheTests;

	// Declared before the cache so it outlives it, as the cache removes its thumbnails from the pool on destruction
	const TSharedRef<FTrackEditorThumbnailPool> Pool = MakeShared<FTrackEditorThumbnailPool>(nullptr);
	FStubThumbnailClient Client;
	FTrackEditorThumbnailCache Cache(Pool, &Client);
	const TArray<TSharedPtr<FTrackEditorThumbnail>>& Thumbnails = Cache.GetThumbnails();

	// Each update is more than the cache's quarter second throttle after the last, so it lays out at once
	UpdateCache(Cache, FIntPoint(128, 72), EThumbnailQuality::Normal, 1.0);
	UTEST_EQUAL(TEXT("A valid width lays out one thumbnail per width across the section"), Thumbnails.Num(), 8);

	// A width that cannot step the layout forwards generates nothing, where it used to loop forever
	UpdateCache(Cache, FIntPoint(0, 72), EThumbnailQuality::Normal, 2.0);
	UTEST_EQUAL(TEXT("A width of zero lays out no thumbnails"), Thumbnails.Num(), 0);

	UpdateCache(Cache, FIntPoint(-8, 72), EThumbnailQuality::Normal, 3.0);
	UTEST_EQUAL(TEXT("A negative width lays out no thumbnails"), Thumbnails.Num(), 0);

	UpdateCache(Cache, FIntPoint(128, 72), EThumbnailQuality::Normal, 4.0);
	UTEST_EQUAL(TEXT("A valid width lays the thumbnails out again"), Thumbnails.Num(), 8);

	// A quality change replaces every thumbnail, as the ones already laid out were drawn at the old quality
	const TSharedPtr<FTrackEditorThumbnail> NormalThumbnail = Thumbnails[0];
	UpdateCache(Cache, FIntPoint(128, 72), EThumbnailQuality::Best, 5.0);
	UTEST_EQUAL(TEXT("A quality change lays out the same number of thumbnails"), Thumbnails.Num(), 8);
	UTEST_TRUE(TEXT("A quality change replaces the thumbnails"), Thumbnails[0] != NormalThumbnail);

	// An update that changes nothing keeps what is there
	const TSharedPtr<FTrackEditorThumbnail> BestThumbnail = Thumbnails[0];
	UpdateCache(Cache, FIntPoint(128, 72), EThumbnailQuality::Best, 6.0);
	UTEST_EQUAL(TEXT("An unchanged update keeps the thumbnail count"), Thumbnails.Num(), 8);
	UTEST_TRUE(TEXT("An unchanged update keeps the thumbnails"), Thumbnails[0] == BestThumbnail);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
