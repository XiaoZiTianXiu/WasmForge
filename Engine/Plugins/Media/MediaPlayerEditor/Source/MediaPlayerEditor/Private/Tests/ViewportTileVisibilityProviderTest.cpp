// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Assets/MediaSequenceInfo.h"
#include "Assets/MediaTileSelection.h"
#include "Assets/MediaTileVisibility.h"
#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Misc/AutomationTest.h"
#include "Providers/ViewportTileVisibilityProvider.h"
#include "Templates/SharedPointer.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ViewportTileVisibilityTest
{
	using FProvider = UE::MediaPlayerEditor::FViewportTileVisibilityProvider;

	/** A 16K, 8-mip, 512px-tile sequence - the shape the 16K TMV/EXR repros use. */
	static FMediaSequenceInfo Make16KSequenceInfo()
	{
		FMediaSequenceInfo Info;
		Info.Name = TEXT("ViewportTestSeq");
		Info.Dim = FIntPoint(16384, 8192);
		Info.NumMipLevels = 8;
		Info.TilingDescription.TileSize = FIntPoint(512, 512);
		Info.TilingDescription.TileNum = FIntPoint(32, 16);
		Info.TilingDescription.TileBorderSize = 0;
		return Info;
	}

	/** What the thumbnail capture would resolve for a preview driven by this provider alone. */
	static UE::MediaAssets::EMediaCompleteMipResult FindCaptureMip(
		const TSharedPtr<FProvider, ESPMode::ThreadSafe>& InProvider, int32& OutMipLevel)
	{
		const TArray<TSharedPtr<IMediaTileVisibilityProvider, ESPMode::ThreadSafe>> Providers = { InProvider };
		return UE::MediaAssets::FindFinestCompleteMipLevel(Make16KSequenceInfo(), Providers, OutMipLevel);
	}
}

/**
 * A registered provider emitting no tiles is Incomplete, not Unconstrained. Capturing mip 0 here
 * would reproduce the black thumbnail.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FViewportTileVisibilityNoDisplaySizeTest,
	"System.Plugins.MediaPlayerEditor.ViewportTileVisibility.NoTilesBeforeDisplaySizeIsPushed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FViewportTileVisibilityNoDisplaySizeTest::RunTest(const FString&)
{
	using namespace ViewportTileVisibilityTest;

	const TSharedPtr<FProvider, ESPMode::ThreadSafe> Provider = MakeShared<FProvider, ESPMode::ThreadSafe>();

	FMediaTileVisibilityRequest Request;
	Provider->GatherVisibleTiles(Make16KSequenceInfo(), Request);

	TestEqual(TEXT("pre-paint gather emits no tiles"), Request.VisibleTiles.Num(), 0);

	int32 MipLevel = INDEX_NONE;
	TestTrue(TEXT("and so holds no complete mip"),
		FindCaptureMip(Provider, MipLevel) == UE::MediaAssets::EMediaCompleteMipResult::Incomplete);

	return true;
}

/** The thumbnail copies a whole mip, so a mip left partly requested would read unfilled tiles. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FViewportTileVisibilityFullCoverageTest,
	"System.Plugins.MediaPlayerEditor.ViewportTileVisibility.RequestsEveryTileOfEachMip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FViewportTileVisibilityFullCoverageTest::RunTest(const FString&)
{
	using namespace ViewportTileVisibilityTest;

	// 16384x8192 shown at 1024x512: both axis ratios are exactly 16, so log2 = 4 and the
	// floor/ceil pair collapses onto mip 4.
	const TSharedPtr<FProvider, ESPMode::ThreadSafe> Provider = MakeShared<FProvider, ESPMode::ThreadSafe>();
	Provider->SetDisplaySizePx(FIntPoint(1024, 512));

	FMediaTileVisibilityRequest Request;
	Provider->GatherVisibleTiles(Make16KSequenceInfo(), Request);

	TestTrue(TEXT("mip 4 emitted for a 16x downscale"), Request.VisibleTiles.Contains(4));
	for (const TPair<int32, FMediaTileSelection>& MipAndTiles : Request.VisibleTiles)
	{
		const FIntPoint TileDim = MipAndTiles.Value.GetDimensions();
		TestEqual(*FString::Printf(TEXT("every tile of mip %d is visible"), MipAndTiles.Key),
			MipAndTiles.Value.NumVisibleTiles(), TileDim.X * TileDim.Y);
	}

	int32 MipLevel = INDEX_NONE;
	TestTrue(TEXT("the mip is complete"),
		FindCaptureMip(Provider, MipLevel) == UE::MediaAssets::EMediaCompleteMipResult::Complete);
	TestEqual(TEXT("capture mip is 4"), MipLevel, 4);

	return true;
}

/** Both mips of a floor/ceil pair are written, so the capture takes the finer one. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FViewportTileVisibilityMipPairTest,
	"System.Plugins.MediaPlayerEditor.ViewportTileVisibility.CaptureMipIsFinerOfTheMipPair",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FViewportTileVisibilityMipPairTest::RunTest(const FString&)
{
	using namespace ViewportTileVisibilityTest;

	// 16384x8192 shown at 700x350: ratio ~23.4, log2 ~4.55, so mips 4 and 5 are both emitted.
	const TSharedPtr<FProvider, ESPMode::ThreadSafe> Provider = MakeShared<FProvider, ESPMode::ThreadSafe>();
	Provider->SetDisplaySizePx(FIntPoint(700, 350));

	FMediaTileVisibilityRequest Request;
	Provider->GatherVisibleTiles(Make16KSequenceInfo(), Request);

	TestEqual(TEXT("both bracketing mips emitted"), Request.VisibleTiles.Num(), 2);
	TestTrue(TEXT("finer mip 4 emitted"), Request.VisibleTiles.Contains(4));
	TestTrue(TEXT("coarser mip 5 emitted"), Request.VisibleTiles.Contains(5));
	int32 MipLevel = INDEX_NONE;
	TestTrue(TEXT("the pair yields a complete mip"),
		FindCaptureMip(Provider, MipLevel) == UE::MediaAssets::EMediaCompleteMipResult::Complete);
	TestEqual(TEXT("capture takes the finer of the pair"), MipLevel, 4);

	return true;
}

/** A resized preview must not be captured at the mip it was showing before the resize. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FViewportTileVisibilityResizeTest,
	"System.Plugins.MediaPlayerEditor.ViewportTileVisibility.CaptureMipFollowsResize",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FViewportTileVisibilityResizeTest::RunTest(const FString&)
{
	using namespace ViewportTileVisibilityTest;

	const TSharedPtr<FProvider, ESPMode::ThreadSafe> Provider = MakeShared<FProvider, ESPMode::ThreadSafe>();

	int32 MipLevel = INDEX_NONE;

	Provider->SetDisplaySizePx(FIntPoint(1024, 512));
	FindCaptureMip(Provider, MipLevel);
	TestEqual(TEXT("mip 4 at 1024x512"), MipLevel, 4);

	// Shrink the preview by 4x: ratio 64, log2 = 6.
	Provider->SetDisplaySizePx(FIntPoint(256, 128));
	FindCaptureMip(Provider, MipLevel);
	TestEqual(TEXT("mip 6 after shrinking to 256x128"), MipLevel, 6);

	return true;
}

/** A single-mip source resolves to mip 0 as a complete mip, not as an unconstrained fallback. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FViewportTileVisibilitySingleMipTest,
	"System.Plugins.MediaPlayerEditor.ViewportTileVisibility.CaptureMipIsZeroForSingleMipSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FViewportTileVisibilitySingleMipTest::RunTest(const FString&)
{
	using namespace ViewportTileVisibilityTest;

	FMediaSequenceInfo Info;
	Info.Name = TEXT("ViewportTestSingleMip");
	Info.Dim = FIntPoint(1920, 1080);
	Info.NumMipLevels = 1;
	Info.TilingDescription.TileNum = FIntPoint(1, 1);
	Info.TilingDescription.TileSize = Info.Dim;

	const TSharedPtr<FProvider, ESPMode::ThreadSafe> Provider = MakeShared<FProvider, ESPMode::ThreadSafe>();
	Provider->SetDisplaySizePx(FIntPoint(256, 144));

	int32 MipLevel = INDEX_NONE;
	const TArray<TSharedPtr<IMediaTileVisibilityProvider, ESPMode::ThreadSafe>> Providers = { Provider };
	TestTrue(TEXT("a single-mip source yields a complete mip"),
		UE::MediaAssets::FindFinestCompleteMipLevel(Info, Providers, MipLevel)
			== UE::MediaAssets::EMediaCompleteMipResult::Complete);
	TestEqual(TEXT("and it is mip 0"), MipLevel, 0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
