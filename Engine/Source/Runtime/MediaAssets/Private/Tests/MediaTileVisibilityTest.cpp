// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Assets/MediaSequenceInfo.h"
#include "Assets/MediaTileSelection.h"
#include "Assets/MediaTileVisibility.h"
#include "Containers/Array.h"
#include "CoreTypes.h"
#include "MediaTexture.h"
#include "MediaTextureTracker.h"
#include "Misc/AutomationTest.h"
#include "Templates/SharedPointer.h"
#include "UObject/GCObjectScopeGuard.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace MediaTileVisibilityTest
{
	using FProviderPtr = TSharedPtr<IMediaTileVisibilityProvider, ESPMode::ThreadSafe>;

	/** A 16K, 8-mip, 512px-tile sequence - the shape the 16K TMV/EXR repros use. */
	static FMediaSequenceInfo Make16KSequenceInfo()
	{
		FMediaSequenceInfo Info;
		Info.Name = TEXT("TileVisibilityTestSeq");
		Info.Dim = FIntPoint(16384, 8192);
		Info.NumMipLevels = 8;
		Info.TilingDescription.TileSize = FIntPoint(512, 512);
		Info.TilingDescription.TileNum = FIntPoint(32, 16);
		Info.TilingDescription.TileBorderSize = 0;
		return Info;
	}

	/** Requests whole mips, the way a viewport-sized provider does. */
	class FFullMipProvider final : public FMediaTileVisibilityProvider
	{
	public:
		explicit FFullMipProvider(TArray<int32> InMipLevels, int32 InMipLevelToUpscale = -1, bool bInIsAlive = true)
			: MipLevels(MoveTemp(InMipLevels))
			, MipLevelToUpscale(InMipLevelToUpscale)
			, bIsAlive(bInIsAlive)
		{
		}

		//~ Begin IMediaTileVisibilityProvider
		virtual void GatherVisibleTiles(const FMediaSequenceInfo& InSequenceInfo,
			FMediaTileVisibilityRequest& OutRequest) const override
		{
			for (int32 MipLevel : MipLevels)
			{
				OutRequest.VisibleTiles.Add(MipLevel,
					FMediaTileSelection::CreateForTargetMipLevel(InSequenceInfo.Dim,
						InSequenceInfo.TilingDescription.TileSize, MipLevel, /*bInDefaultVisibility=*/ true));
			}
			OutRequest.MipLevelToUpscale = MipLevelToUpscale;
		}

		virtual bool IsAlive() const override
		{
			return bIsAlive;
		}
		//~ End IMediaTileVisibilityProvider

	private:
		const TArray<int32> MipLevels;
		const int32 MipLevelToUpscale;
		const bool bIsAlive;
	};

	/** Requests a tile range of one mip, the way a provider that only sees part of the frame does. */
	class FTileRangeProvider final : public FMediaTileVisibilityProvider
	{
	public:
		FTileRangeProvider(int32 InMipLevel, int32 InFirstTileX, int32 InLastTileX, int32 InMipLevelToUpscale = -1)
			: MipLevel(InMipLevel)
			, FirstTileX(InFirstTileX)
			, LastTileX(InLastTileX)
			, MipLevelToUpscale(InMipLevelToUpscale)
		{
		}

		//~ Begin IMediaTileVisibilityProvider
		virtual void GatherVisibleTiles(const FMediaSequenceInfo& InSequenceInfo,
			FMediaTileVisibilityRequest& OutRequest) const override
		{
			FMediaTileSelection Selection = FMediaTileSelection::CreateForTargetMipLevel(
				InSequenceInfo.Dim, InSequenceInfo.TilingDescription.TileSize, MipLevel,
				/*bInDefaultVisibility=*/ false);

			const FIntPoint TileDim = Selection.GetDimensions();
			for (int32 TileY = 0; TileY < TileDim.Y; ++TileY)
			{
				for (int32 TileX = FirstTileX; (TileX <= LastTileX) && (TileX < TileDim.X); ++TileX)
				{
					Selection.SetVisible(TileX, TileY);
				}
			}

			OutRequest.VisibleTiles.Add(MipLevel, MoveTemp(Selection));
			OutRequest.MipLevelToUpscale = MipLevelToUpscale;
		}

		virtual bool IsAlive() const override
		{
			return true;
		}
		//~ End IMediaTileVisibilityProvider

	private:
		const int32 MipLevel;
		const int32 FirstTileX;
		const int32 LastTileX;
		const int32 MipLevelToUpscale;
	};

	/** Registers a provider against a texture for the lifetime of the scope. */
	class FScopedRegistration
	{
	public:
		FScopedRegistration(UMediaTexture* InTexture, const FProviderPtr& InProvider)
			: Texture(InTexture)
			, TrackerObject(MakeShared<FMediaTextureTrackerObject, ESPMode::ThreadSafe>())
		{
			TrackerObject->TileVisibilityProvider = InProvider;
			FMediaTextureTracker::Get().RegisterTexture(TrackerObject, Texture);
		}

		~FScopedRegistration()
		{
			FMediaTextureTracker::Get().UnregisterTexture(TrackerObject, Texture);
		}

		FScopedRegistration(const FScopedRegistration&) = delete;
		FScopedRegistration& operator=(const FScopedRegistration&) = delete;

	private:
		UMediaTexture* Texture = nullptr;
		TSharedPtr<FMediaTextureTrackerObject, ESPMode::ThreadSafe> TrackerObject;
	};

	/** Number of tiles across one axis of the 16K test sequence at the given mip. */
	static int32 NumTilesXAtMip(int32 InMipLevel)
	{
		const FMediaSequenceInfo Info = Make16KSequenceInfo();
		return FMediaTileSelection::CreateForTargetMipLevel(Info.Dim,
			Info.TilingDescription.TileSize, InMipLevel, false).GetDimensions().X;
	}
}

/** Nothing registered leaves the reader unconstrained, which is what makes mip 0 safe to read. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaTileVisibilityNoProvidersTest,
	"System.Media.Assets.TileVisibility.NoProvidersIsUnconstrained",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMediaTileVisibilityNoProvidersTest::RunTest(const FString&)
{
	using namespace MediaTileVisibilityTest;

	int32 MipLevel = INDEX_NONE;
	TestTrue(TEXT("no providers means unconstrained"),
		UE::MediaAssets::FindFinestCompleteMipLevel(Make16KSequenceInfo(), {}, MipLevel)
			== UE::MediaAssets::EMediaCompleteMipResult::Unconstrained);

	return true;
}

/** A provider asking for whole mips must yield the finest of them. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaTileVisibilityFullMipsTest,
	"System.Media.Assets.TileVisibility.FinestCompleteMipFromWholeMipRequest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMediaTileVisibilityFullMipsTest::RunTest(const FString&)
{
	using namespace MediaTileVisibilityTest;

	const TArray<FProviderPtr> Providers = {
		MakeShared<FFullMipProvider, ESPMode::ThreadSafe>(TArray<int32>{ 4, 5 }) };

	int32 MipLevel = INDEX_NONE;
	TestTrue(TEXT("a whole-mip request is complete"),
		UE::MediaAssets::FindFinestCompleteMipLevel(Make16KSequenceInfo(), Providers, MipLevel)
			== UE::MediaAssets::EMediaCompleteMipResult::Complete);
	TestEqual(TEXT("the finer mip of the requested pair"), MipLevel, 4);

	return true;
}

/** A partly requested mip holds a partly written frame, so it is not a capture candidate. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaTileVisibilityPartialCoverageTest,
	"System.Media.Assets.TileVisibility.FinestCompleteMipSkipsPartiallyCoveredMips",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMediaTileVisibilityPartialCoverageTest::RunTest(const FString&)
{
	using namespace MediaTileVisibilityTest;

	int32 MipLevel = INDEX_NONE;

	const TArray<FProviderPtr> PartialOnly = {
		MakeShared<FTileRangeProvider, ESPMode::ThreadSafe>(2, 0, 3) };
	TestTrue(TEXT("a partially covered mip is not a capture candidate"),
		UE::MediaAssets::FindFinestCompleteMipLevel(Make16KSequenceInfo(), PartialOnly, MipLevel)
			== UE::MediaAssets::EMediaCompleteMipResult::Incomplete);

	const TArray<FProviderPtr> PartialAndFull = {
		MakeShared<FTileRangeProvider, ESPMode::ThreadSafe>(2, 0, 3),
		MakeShared<FFullMipProvider, ESPMode::ThreadSafe>(TArray<int32>{ 5 }) };
	TestTrue(TEXT("a complete mip alongside a partial one is still complete"),
		UE::MediaAssets::FindFinestCompleteMipLevel(Make16KSequenceInfo(), PartialAndFull, MipLevel)
			== UE::MediaAssets::EMediaCompleteMipResult::Complete);
	TestEqual(TEXT("the coarser complete mip wins over the finer partial one"), MipLevel, 5);

	return true;
}

/** Two providers each covering part of a mip leave it complete between them. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaTileVisibilityMergedCoverageTest,
	"System.Media.Assets.TileVisibility.FinestCompleteMipMergesCoverageAcrossProviders",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMediaTileVisibilityMergedCoverageTest::RunTest(const FString&)
{
	using namespace MediaTileVisibilityTest;

	const int32 MipLevel = 3;
	const int32 LastTileX = NumTilesXAtMip(MipLevel) - 1;
	TestTrue(TEXT("the test mip has more than one tile column to split"), LastTileX > 0);

	const TArray<FProviderPtr> Providers = {
		MakeShared<FTileRangeProvider, ESPMode::ThreadSafe>(MipLevel, 0, 0),
		MakeShared<FTileRangeProvider, ESPMode::ThreadSafe>(MipLevel, 1, LastTileX) };

	int32 CompleteMip = INDEX_NONE;
	TestTrue(TEXT("the two halves together complete the mip"),
		UE::MediaAssets::FindFinestCompleteMipLevel(Make16KSequenceInfo(), Providers, CompleteMip)
			== UE::MediaAssets::EMediaCompleteMipResult::Complete);
	TestEqual(TEXT("and it is the mip they split"), CompleteMip, MipLevel);

	return true;
}

/**
 * The upscale level is covered, and the finer mips synthesized from it carry no more detail -
 * so reporting mip 0 here would only make the caller allocate a full-resolution surface.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaTileVisibilityUpscaleTest,
	"System.Media.Assets.TileVisibility.FinestCompleteMipIsTheUpscaleLevel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMediaTileVisibilityUpscaleTest::RunTest(const FString&)
{
	using namespace MediaTileVisibilityTest;

	int32 MipLevel = INDEX_NONE;

	const TArray<FProviderPtr> Providers = {
		MakeShared<FFullMipProvider, ESPMode::ThreadSafe>(TArray<int32>{ 5, 6, 7 }, /*InMipLevelToUpscale=*/ 5) };
	TestTrue(TEXT("upscaling completes a mip"),
		UE::MediaAssets::FindFinestCompleteMipLevel(Make16KSequenceInfo(), Providers, MipLevel)
			== UE::MediaAssets::EMediaCompleteMipResult::Complete);
	TestEqual(TEXT("and it is the upscale level, not mip 0"), MipLevel, 5);

	// Readers fill the upscale level whatever the provider listed, so it counts even when the
	// request covers only part of it. Mip 2 is an 8x4 grid and only column 0 is asked for, so
	// the fully-visible scan finds nothing and this reaches the upscale handling - which is the
	// only sub-case here that does. The coverage is asserted rather than assumed: were it ever
	// to become full, the scan would answer first and this would pass without exercising it.
	const TArray<FProviderPtr> PartialAtUpscaleLevel = {
		MakeShared<FTileRangeProvider, ESPMode::ThreadSafe>(2, 0, 0, /*InMipLevelToUpscale=*/ 2) };
	{
		FMediaTileVisibilityRequest Probe;
		PartialAtUpscaleLevel[0]->GatherVisibleTiles(Make16KSequenceInfo(), Probe);
		const FMediaTileSelection& Selection = Probe.VisibleTiles[2];
		const FIntPoint TileDim = Selection.GetDimensions();
		TestTrue(TEXT("the upscale level is genuinely only part-requested"),
			Selection.NumVisibleTiles() < (TileDim.X * TileDim.Y));
	}
	TestTrue(TEXT("a partially requested upscale level still completes"),
		UE::MediaAssets::FindFinestCompleteMipLevel(Make16KSequenceInfo(), PartialAtUpscaleLevel, MipLevel)
			== UE::MediaAssets::EMediaCompleteMipResult::Complete);
	TestEqual(TEXT("at the upscale level"), MipLevel, 2);

	// A fully covered mip finer than the upscale level is real data, so it wins.
	const TArray<FProviderPtr> FinerFullMip = {
		MakeShared<FFullMipProvider, ESPMode::ThreadSafe>(TArray<int32>{ 2 }),
		MakeShared<FFullMipProvider, ESPMode::ThreadSafe>(TArray<int32>{ 6 }, /*InMipLevelToUpscale=*/ 6) };
	TestTrue(TEXT("a finer covered mip is still complete"),
		UE::MediaAssets::FindFinestCompleteMipLevel(Make16KSequenceInfo(), FinerFullMip, MipLevel)
			== UE::MediaAssets::EMediaCompleteMipResult::Complete);
	TestEqual(TEXT("and beats the upscale level"), MipLevel, 2);

	return true;
}

/** Without a player there is nothing to describe, which is not the same as a degenerate one. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaTileVisibilityTextureWithoutTiledPlayerTest,
	"System.Media.Assets.TileVisibility.SequenceInfoRejectsTextureWithoutTiledPlayer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMediaTileVisibilityTextureWithoutTiledPlayerTest::RunTest(const FString&)
{
	UMediaTexture* Texture = NewObject<UMediaTexture>();
	FGCObjectScopeGuard TextureGuard(Texture);

	FMediaSequenceInfo SequenceInfo;
	TestFalse(TEXT("a null texture has no sequence info"),
		UE::MediaAssets::GetSequenceInfoForTexture(nullptr, SequenceInfo));
	TestFalse(TEXT("a texture with no player has no sequence info"),
		UE::MediaAssets::GetSequenceInfoForTexture(Texture, SequenceInfo));

	int32 MipLevel = INDEX_NONE;
	TestTrue(TEXT("a null texture is unconstrained"),
		UE::MediaAssets::FindFinestCompleteMipLevel(nullptr, MipLevel)
			== UE::MediaAssets::EMediaCompleteMipResult::Unconstrained);
	TestTrue(TEXT("a texture with no player is unconstrained"),
		UE::MediaAssets::FindFinestCompleteMipLevel(Texture, MipLevel)
			== UE::MediaAssets::EMediaCompleteMipResult::Unconstrained);

	return true;
}

/**
 * The tracker walk behind the texture-driven overload: providers whose consumer has gone away
 * are dropped, since the reader's resolver stops honouring their requests too.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaTileVisibilityGatherProvidersTest,
	"System.Media.Assets.TileVisibility.GatherSkipsDeadAndEmptyRegistrations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMediaTileVisibilityGatherProvidersTest::RunTest(const FString&)
{
	using namespace MediaTileVisibilityTest;

	TStrongObjectPtr<UMediaTexture> Texture(NewObject<UMediaTexture>());

	TArray<FProviderPtr> Gathered;
	UE::MediaAssets::GatherLiveTileVisibilityProviders(Texture.Get(), Gathered);
	TestEqual(TEXT("an untracked texture yields no providers"), Gathered.Num(), 0);

	const FProviderPtr Live = MakeShared<FFullMipProvider, ESPMode::ThreadSafe>(TArray<int32>{ 4 });
	const FProviderPtr Dead = MakeShared<FFullMipProvider, ESPMode::ThreadSafe>(
		TArray<int32>{ 1 }, /*InMipLevelToUpscale=*/ -1, /*bInIsAlive=*/ false);

	const FScopedRegistration LiveRegistration(Texture.Get(), Live);
	const FScopedRegistration DeadRegistration(Texture.Get(), Dead);
	const FScopedRegistration EmptyRegistration(Texture.Get(), nullptr);

	Gathered.Reset();
	UE::MediaAssets::GatherLiveTileVisibilityProviders(Texture.Get(), Gathered);
	TestEqual(TEXT("only the live provider is gathered"), Gathered.Num(), 1);
	TestTrue(TEXT("and it is the live one"), Gathered.Num() == 1 && Gathered[0] == Live);

	// The dead provider asked for a finer mip; it must not influence the result.
	int32 MipLevel = INDEX_NONE;
	TestTrue(TEXT("the gathered set resolves to the live provider's mip"),
		UE::MediaAssets::FindFinestCompleteMipLevel(Make16KSequenceInfo(), Gathered, MipLevel)
			== UE::MediaAssets::EMediaCompleteMipResult::Complete);
	TestEqual(TEXT("mip 4, not the dead provider's mip 1"), MipLevel, 4);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
