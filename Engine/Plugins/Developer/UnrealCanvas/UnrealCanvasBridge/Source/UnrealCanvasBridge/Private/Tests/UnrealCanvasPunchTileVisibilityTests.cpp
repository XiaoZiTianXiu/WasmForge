// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Assets/MediaSequenceInfo.h"
#include "Assets/MediaTileSelection.h"
#include "HolePunch/UnrealCanvasPunchTileVisibilityProvider.h"
#include "MediaTexture.h"
#include "MediaTextureTracker.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::UnrealCanvasBridge::Tests::TmvMipSelect
{
	const FIntPoint Uhd(3840, 2160);
	constexpr int32 UhdMips = 9;

	int32 Finest(double Width, double Height)
	{
		return UnrealCanvasPunchMipSelect::FinestSampled(Uhd, FVector2D(Width, Height), UhdMips);
	}

	/** The mip levels a request asks for, in order, as "3,4,5". */
	FString Levels(const FMediaTileVisibilityRequest& Request)
	{
		TArray<int32> Keys;
		Request.VisibleTiles.GetKeys(Keys);
		Keys.Sort();
		return FString::JoinBy(Keys, TEXT(","), [](int32 Mip) { return FString::FromInt(Mip); });
	}

	/** Whether every level in the request asks for every one of its tiles. */
	bool AllTiles(const FMediaTileVisibilityRequest& Request)
	{
		for (const TPair<int32, FMediaTileSelection>& Pair : Request.VisibleTiles)
		{
			const FIntPoint Tiles = Pair.Value.GetDimensions();
			if (Tiles.X * Tiles.Y <= 0 || Pair.Value.NumVisibleTiles() != Tiles.X * Tiles.Y)
			{
				return false;
			}
		}
		return true;
	}

	/** Tracker objects registered for a texture. */
	int32 ObjectsFor(UMediaTexture* Texture)
	{
		const TArray<TWeakPtr<FMediaTextureTrackerObject, ESPMode::ThreadSafe>>* Objects = FMediaTextureTracker::Get().GetObjects(Texture);
		return Objects ? Objects->Num() : 0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchTmvMipSelectLevel,
	"UnrealCanvas.HolePunch.TmvMipSelect.Level",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchTmvMipSelectLevel::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::TmvMipSelect;

	// At or above its own size a picture samples mip 0, zoomed in or not.
	TestEqual(TEXT("1:1 is mip 0"), Finest(3840.0, 2160.0), 0);
	TestEqual(TEXT("zoomed past 1:1 is mip 0"), Finest(7680.0, 4320.0), 0);
	TestEqual(TEXT("just under 1:1 is still mip 0"), Finest(3000.0, 1687.5), 0);

	// A halving is the next level, floor(LOD): the finest the GPU samples.
	TestEqual(TEXT("exact half is mip 1"), Finest(1920.0, 1080.0), 1);
	TestEqual(TEXT("float noise at a half is still mip 1"), Finest(1920.0002, 1080.0001), 1);
	TestEqual(TEXT("a few pixels over a half is mip 0"), Finest(1925.0, 1082.8125), 0);
	TestEqual(TEXT("a pixel under a half is mip 1"), Finest(1919.0, 1079.5), 1);
	TestEqual(TEXT("an eighth is mip 3"), Finest(480.0, 270.0), 3);
	TestEqual(TEXT("between an eighth and a sixteenth is mip 3"), Finest(400.0, 225.0), 3);

	// Clamped to the sequence's levels.
	TestEqual(TEXT("a thumbnail is the coarsest level"), Finest(10.0, 5.625), UhdMips - 1);
	TestEqual(TEXT("one level only"), UnrealCanvasPunchMipSelect::FinestSampled(Uhd, FVector2D(400.0, 225.0), 1), 0);

	// Squeezed on one axis: the denser axis decides.
	TestEqual(TEXT("the denser axis decides"), Finest(1920.0, 540.0), 1);

	// Nothing drawn, or nothing to draw.
	TestEqual(TEXT("no size is mip 0"), Finest(0.0, 0.0), 0);
	TestEqual(TEXT("no source is mip 0"), UnrealCanvasPunchMipSelect::FinestSampled(FIntPoint::ZeroValue, FVector2D(400.0, 225.0), UhdMips), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchTmvMipSelectDrawnSize,
	"UnrealCanvas.HolePunch.TmvMipSelect.DrawnSize",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchTmvMipSelectDrawnSize::RunTest(const FString& Parameters)
{
	using UnrealCanvasPunchMipSelect::DrawnSize;
	const FVector2D Image(3840.0, 2160.0);
	auto Near = [](const FVector2D& A, const FVector2D& B) { return A.Equals(B, 0.01); };

	TestTrue(TEXT("fitted by width in a square box"), Near(DrawnSize(Image, FVector2D(400.0, 400.0), false, 1.0, 1.0), FVector2D(400.0, 225.0)));
	TestTrue(TEXT("fitted by height in a wide box"), Near(DrawnSize(Image, FVector2D(1000.0, 225.0), false, 1.0, 1.0), FVector2D(400.0, 225.0)));
	// Turned a quarter: the frame's width stands along the box's height.
	TestTrue(TEXT("turned, in the frame's own axes"), Near(DrawnSize(Image, FVector2D(400.0, 800.0), true, 1.0, 1.0), FVector2D(711.11, 400.0)));
	TestTrue(TEXT("zoom and display scale multiply"), Near(DrawnSize(Image, FVector2D(400.0, 400.0), false, 2.0, 1.5), FVector2D(1200.0, 675.0)));
	TestTrue(TEXT("no zoom reads as 1"), Near(DrawnSize(Image, FVector2D(400.0, 400.0), false, 0.0, 1.0), FVector2D(400.0, 225.0)));
	TestTrue(TEXT("an empty box draws nothing"), DrawnSize(Image, FVector2D::ZeroVector, false, 1.0, 1.0).IsZero());
	TestTrue(TEXT("an empty image draws nothing"), DrawnSize(FVector2D::ZeroVector, FVector2D(400.0, 400.0), false, 1.0, 1.0).IsZero());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchTmvMipSelectHysteresis,
	"UnrealCanvas.HolePunch.TmvMipSelect.Hysteresis",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchTmvMipSelectHysteresis::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::TmvMipSelect;
	using UnrealCanvasPunchMipSelect::ShouldReport;
	const FVector2D Eighth(480.0, 270.0);
	const FVector2D OverEighth(481.0, 270.5625);

	TestTrue(TEXT("the first size is reported"), ShouldReport(Uhd, FVector2D::ZeroVector, FVector2D(400.0, 225.0)));
	TestFalse(TEXT("nothing drawn keeps what was reported"), ShouldReport(Uhd, Eighth, FVector2D::ZeroVector));

	// Growing into a finer level: at once, however little.
	TestTrue(TEXT("a pixel into a finer level"), ShouldReport(Uhd, Eighth, OverEighth));

	// Shrinking back out of it: held finer until past the hysteresis.
	TestFalse(TEXT("a pixel back is held"), ShouldReport(Uhd, OverEighth, Eighth));
	TestFalse(TEXT("5% smaller is held"), ShouldReport(Uhd, OverEighth, OverEighth * 0.95));
	TestTrue(TEXT("15% smaller is reported"), ShouldReport(Uhd, OverEighth, OverEighth * 0.85));

	// Within a level: past the hysteresis only.
	TestFalse(TEXT("5% larger in the same level is held"), ShouldReport(Uhd, FVector2D(400.0, 225.0), FVector2D(420.0, 236.25)));
	TestTrue(TEXT("15% larger is reported"), ShouldReport(Uhd, FVector2D(400.0, 225.0), FVector2D(460.0, 258.75)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchTmvMipSelectRequest,
	"UnrealCanvas.HolePunch.TmvMipSelect.Request",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchTmvMipSelectRequest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::TmvMipSelect;
	using FInputs = FUnrealCanvasPunchTileVisibilityProvider::FInputs;

	FMediaSequenceInfo Sequence;
	Sequence.Name = TEXT("MipSelectTest");
	Sequence.Dim = Uhd;
	Sequence.NumMipLevels = UhdMips;
	Sequence.TilingDescription.TileSize = FIntPoint(256, 256);

	FUnrealCanvasPunchTileVisibilityProvider Provider;
	FMediaTileVisibilityRequest Request;

	// Not drawn yet: every level, so the first frame decodes as it would with no provider.
	Provider.GatherVisibleTiles(Sequence, Request);
	TestEqual(TEXT("every level before the picture is drawn"), Levels(Request), FString(TEXT("0,1,2,3,4,5,6,7,8")));
	TestEqual(TEXT("nothing to fill from mip 0"), Request.MipLevelToUpscale, -1);

	// Drawn at an eighth: mip 3 and every coarser level, every tile of each.
	FInputs Inputs;
	Inputs.DrawnSizePx = FVector2D(480.0, 270.0);
	Provider.SetInputs(Inputs);
	Request.Reset();
	Provider.GatherVisibleTiles(Sequence, Request);
	TestEqual(TEXT("the finest sampled and coarser"), Levels(Request), FString(TEXT("3,4,5,6,7,8")));
	TestTrue(TEXT("every tile of each"), AllTiles(Request));
	TestEqual(TEXT("finer levels filled from the finest"), Request.MipLevelToUpscale, 3);
	TestTrue(TEXT("described"), Provider.Describe().StartsWith(TEXT("3..8 of 9")));

	// A plan: every level.
	Inputs.bFullResolution = true;
	Provider.SetInputs(Inputs);
	Request.Reset();
	Provider.GatherVisibleTiles(Sequence, Request);
	TestEqual(TEXT("every level under a plan"), Levels(Request), FString(TEXT("0,1,2,3,4,5,6,7,8")));

	// A sequence without tiles is one tile per level.
	Inputs.bFullResolution = false;
	Provider.SetInputs(Inputs);
	Sequence.TilingDescription.TileSize = FIntPoint::ZeroValue;
	Request.Reset();
	Provider.GatherVisibleTiles(Sequence, Request);
	TestEqual(TEXT("untiled levels"), Levels(Request), FString(TEXT("3,4,5,6,7,8")));
	TestTrue(TEXT("one visible tile per level"), AllTiles(Request) && Request.VisibleTiles.FindChecked(3).GetDimensions() == FIntPoint(1, 1));

	// No sequence yet: nothing to ask for.
	Sequence.Dim = FIntPoint::ZeroValue;
	Request.Reset();
	Provider.GatherVisibleTiles(Sequence, Request);
	TestEqual(TEXT("nothing without a sequence"), Request.VisibleTiles.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchTmvMipSelectRegistration,
	"UnrealCanvas.HolePunch.TmvMipSelect.Registration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchTmvMipSelectRegistration::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::TmvMipSelect;

	TStrongObjectPtr<UMediaTexture> A(NewObject<UMediaTexture>(GetTransientPackage(), NAME_None, RF_Transient));
	TStrongObjectPtr<UMediaTexture> B(NewObject<UMediaTexture>(GetTransientPackage(), NAME_None, RF_Transient));
	const TSharedRef<FUnrealCanvasPunchTileVisibilityProvider, ESPMode::ThreadSafe> Provider = MakeShared<FUnrealCanvasPunchTileVisibilityProvider, ESPMode::ThreadSafe>();
	const int32 LiveBefore = FUnrealCanvasPunchTileVisibilityRegistration::NumLive();
	{
		FUnrealCanvasPunchTileVisibilityRegistration Current;
		Current.Register(A.Get(), Provider);
		Current.Register(A.Get(), Provider);
		TestEqual(TEXT("registered once"), ObjectsFor(A.Get()), 1);
		TestTrue(TEXT("for its texture"), Current.IsFor(A.Get()) && !Current.IsFor(B.Get()));

		const TArray<TWeakPtr<FMediaTextureTrackerObject, ESPMode::ThreadSafe>>* Objects = FMediaTextureTracker::Get().GetObjects(A.Get());
		TSharedPtr<FMediaTextureTrackerObject, ESPMode::ThreadSafe> Object;
		if (Objects && Objects->Num() == 1)
		{
			Object = (*Objects)[0].Pin();
		}
		TestTrue(TEXT("points ImgMedia at the provider"), Object.IsValid()
			&& Object->TileVisibilityProvider.Get() == static_cast<IMediaTileVisibilityProvider*>(&Provider.Get()));

		// A carried switch: the held picture is registered again before the current one lets go.
		FUnrealCanvasPunchTileVisibilityRegistration Held;
		Held.Register(A.Get(), Provider);
		TestEqual(TEXT("both while handing over"), ObjectsFor(A.Get()), 2);
		Current.Reset();
		TestEqual(TEXT("the held one stays"), ObjectsFor(A.Get()), 1);
		TestEqual(TEXT("one live"), FUnrealCanvasPunchTileVisibilityRegistration::NumLive(), LiveBefore + 1);

		// Another texture: the first is let go.
		Current.Register(B.Get(), Provider);
		Held.Register(B.Get(), Provider);
		TestEqual(TEXT("the first texture is let go"), ObjectsFor(A.Get()), 0);
		TestEqual(TEXT("the second has both"), ObjectsFor(B.Get()), 2);
	}
	TestEqual(TEXT("let go when destroyed"), ObjectsFor(B.Get()), 0);
	TestEqual(TEXT("none live"), FUnrealCanvasPunchTileVisibilityRegistration::NumLive(), LiveBefore);
	TestFalse(TEXT("the tracker forgets the textures"), FMediaTextureTracker::Get().GetTextures().Contains(TWeakObjectPtr<UMediaTexture>(B.Get())));
	return true;
}

#endif // WITH_AUTOMATION_TESTS
