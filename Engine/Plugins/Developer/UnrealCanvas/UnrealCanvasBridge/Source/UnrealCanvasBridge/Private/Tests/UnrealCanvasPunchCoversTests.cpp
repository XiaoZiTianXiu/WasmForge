// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "HolePunch/UnrealCanvasHolePunchBinding.h"
#include "HolePunch/SUnrealCanvasPunchCutout.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::UnrealCanvasBridge::Tests::PunchCovers
{
	/** The area the parts fill, which overlapping parts would count twice. */
	float AreaOf(const TArray<FBox2f>& Parts)
	{
		float Area = 0.0f;
		for (const FBox2f& Part : Parts)
		{
			Area += Part.GetArea();
		}
		return Area;
	}

	/** Whether two boxes match to within a rounding error. */
	bool SameBox(const FBox2f& Actual, const FBox2f& Expected)
	{
		return Actual.Min.Equals(Expected.Min, 1.e-4f) && Actual.Max.Equals(Expected.Max, 1.e-4f);
	}

	/** Whether any part reaches into the box by more than a rounding error. */
	bool AnyPartInside(const TArray<FBox2f>& Parts, const FBox2f& Box)
	{
		for (const FBox2f& Part : Parts)
		{
			const float Width = FMath::Min(Part.Max.X, Box.Max.X) - FMath::Max(Part.Min.X, Box.Min.X);
			const float Height = FMath::Min(Part.Max.Y, Box.Max.Y) - FMath::Max(Part.Min.Y, Box.Min.Y);
			if (Width > KINDA_SMALL_NUMBER && Height > KINDA_SMALL_NUMBER)
			{
				return true;
			}
		}
		return false;
	}

	const TCHAR* CoveredRect = TEXT("{\"seq\":1,\"x\":50,\"y\":60,\"w\":100,\"h\":200,\"dpr\":1,\"vis\":true,"
		"\"view\":\"live\",\"file\":\"UnrealCanvasViewport.1\",\"hash\":\"\","
		"\"covers\":[{\"x\":10,\"y\":20,\"w\":30,\"h\":40},{\"x\":0,\"y\":0,\"w\":0,\"h\":10},\"menu\",{\"x\":90,\"y\":180,\"w\":20,\"h\":40}],"
		"\"extra\":[{\"x\":200,\"y\":60,\"w\":50,\"h\":50,\"vis\":true,\"view\":\"video\",\"file\":\"C:/clips/a.mp4\",\"hash\":\"a\","
		"\"covers\":[{\"x\":25,\"y\":0,\"w\":25,\"h\":50}]}]}");

	// A primary under two cards, the second over a corner of the first that none of the page's cover samples hit, and
	// three tracks of one timeline stacked in one place: the second on from 0 to 5 s, the third from 10 to 20 s.
	const TCHAR* StackedRect = TEXT("{\"seq\":2,\"x\":0,\"y\":0,\"w\":400,\"h\":400,\"dpr\":1,\"vis\":true,"
		"\"view\":\"live\",\"file\":\"UnrealCanvasViewport.1\",\"hash\":\"\","
		"\"extra\":[{\"x\":0,\"y\":0,\"w\":200,\"h\":200,\"vis\":true,\"view\":\"video\",\"file\":\"C:/clips/low.mp4\",\"hash\":\"l\"},"
		"{\"x\":180,\"y\":180,\"w\":100,\"h\":100,\"vis\":true,\"view\":\"live\",\"file\":\"UnrealCanvasWindow.1.a.4\",\"hash\":\"\"},"
		"{\"x\":0,\"y\":300,\"w\":100,\"h\":100,\"vis\":true,\"view\":\"video\",\"file\":\"C:/clips/track1.mp4\",\"hash\":\"t1\",\"group\":\"cut\"},"
		"{\"x\":0,\"y\":300,\"w\":100,\"h\":100,\"vis\":true,\"view\":\"video\",\"file\":\"C:/clips/track2.mp4\",\"hash\":\"t2\",\"group\":\"cut\","
		"\"window\":{\"start\":0,\"end\":5}},"
		"{\"x\":50,\"y\":350,\"w\":50,\"h\":50,\"vis\":true,\"view\":\"video\",\"file\":\"C:/clips/track3.mp4\",\"hash\":\"t3\",\"group\":\"cut\","
		"\"window\":{\"start\":10,\"end\":20}}]}");

	/** The slot the binding gave the extra surface showing File, INDEX_NONE for none. */
	int32 SlotOf(const UUnrealCanvasHolePunchBinding& Binding, const TCHAR* File)
	{
		for (const FUnrealCanvasHolePunchRect& Surface : Binding.GetSurfaces())
		{
			if (Surface.File == File)
			{
				return Surface.SurfaceSlot;
			}
		}
		return INDEX_NONE;
	}

	bool HasBox(const TArray<FBox2f>& Covers, const FBox2f& Expected)
	{
		return Covers.ContainsByPredicate([&Expected](const FBox2f& Cover) { return SameBox(Cover, Expected); });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchCovers,
	"UnrealCanvas.HolePunch.Covers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchCovers::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::PunchCovers;

	const FBox2f Bounds(FVector2f(0.0f, 0.0f), FVector2f(100.0f, 100.0f));

	const TArray<FBox2f> Whole = SUnrealCanvasPunchCutout::Uncovered(Bounds, {});
	TestEqual(TEXT("No cover leaves one part"), Whole.Num(), 1);
	TestEqual(TEXT("No cover leaves the whole surface"), AreaOf(Whole), 10000.0f);

	const FBox2f Middle(FVector2f(40.0f, 40.0f), FVector2f(60.0f, 60.0f));
	const TArray<FBox2f> AroundMiddle = SUnrealCanvasPunchCutout::Uncovered(Bounds, { Middle });
	TestEqual(TEXT("A cover in the middle leaves four parts"), AroundMiddle.Num(), 4);
	TestEqual(TEXT("The parts fill all but the cover, once"), AreaOf(AroundMiddle), 10000.0f - 400.0f);
	TestFalse(TEXT("No part reaches into the cover"), AnyPartInside(AroundMiddle, Middle));

	const FBox2f OverEdge(FVector2f(90.0f, -10.0f), FVector2f(120.0f, 20.0f));
	const TArray<FBox2f> BesideEdge = SUnrealCanvasPunchCutout::Uncovered(Bounds, { OverEdge });
	TestEqual(TEXT("A cover over a corner leaves two parts"), BesideEdge.Num(), 2);
	TestEqual(TEXT("Only the cover's part on the surface is left out"), AreaOf(BesideEdge), 10000.0f - 200.0f);

	const FBox2f Overlapping(FVector2f(50.0f, 50.0f), FVector2f(70.0f, 70.0f));
	const TArray<FBox2f> AroundBoth = SUnrealCanvasPunchCutout::Uncovered(Bounds, { Middle, Overlapping });
	TestEqual(TEXT("Overlapping covers leave out their union once"), AreaOf(AroundBoth), 10000.0f - 700.0f);
	TestFalse(TEXT("No part reaches into the first cover"), AnyPartInside(AroundBoth, Middle));
	TestFalse(TEXT("No part reaches into the second cover"), AnyPartInside(AroundBoth, Overlapping));

	const FBox2f Everything(FVector2f(-1.0f, -1.0f), FVector2f(101.0f, 101.0f));
	TestTrue(TEXT("A cover over all of it leaves nothing"), SUnrealCanvasPunchCutout::Uncovered(Bounds, { Everything }).IsEmpty());

	const FBox2f Sliver(FVector2f(0.2f, 0.0f), FVector2f(100.0f, 100.0f));
	TestTrue(TEXT("A sliver thinner than half a unit is dropped"), SUnrealCanvasPunchCutout::Uncovered(Bounds, { Sliver }).IsEmpty());

	const FVector2f SurfaceSize(200.0f, 100.0f);
	const FBox2f MenuFraction(FVector2f(0.5f, 0.0f), FVector2f(0.75f, 0.5f));
	TestTrue(TEXT("The cursor in a cover is over it"), SUnrealCanvasPunchCutout::IsOverCover(FVector2f(120.0f, 20.0f), SurfaceSize, { MenuFraction }));
	TestFalse(TEXT("The cursor beside a cover is not"), SUnrealCanvasPunchCutout::IsOverCover(FVector2f(90.0f, 20.0f), SurfaceSize, { MenuFraction }));
	TestFalse(TEXT("The cursor is over no cover when there is none"), SUnrealCanvasPunchCutout::IsOverCover(FVector2f(120.0f, 20.0f), SurfaceSize, {}));

	TArray<FBox2f> Parts = SUnrealCanvasPunchCutout::Uncovered(Bounds, { Middle });
	const FVector2f BelowMiddle(50.0f, 80.0f);
	SUnrealCanvasPunchCutout::MovePartAtPointLast(Parts, BelowMiddle);
	TestTrue(TEXT("The part under the cursor paints last"), Parts.Last().IsInsideOrOn(BelowMiddle));
	TestEqual(TEXT("Moving a part keeps every part"), AreaOf(Parts), 10000.0f - 400.0f);

	TStrongObjectPtr<UUnrealCanvasHolePunchBinding> Binding(NewObject<UUnrealCanvasHolePunchBinding>());
	TestTrue(TEXT("The punch says it cuts covers"), Binding->GetPunchFeatures().Contains(TEXT("\"covers\"")));
	TestTrue(TEXT("The punch says it cuts covers out of 3D views"), Binding->GetPunchFeatures().Contains(TEXT("\"sceneCovers\"")));

	Binding->SetRect(CoveredRect);
	const FUnrealCanvasHolePunchRect Latest = Binding->GetLatest();
	if (TestEqual(TEXT("Covers without area or not boxes are skipped"), Latest.Covers.Num(), 2))
	{
		TestTrue(TEXT("A cover is a fraction of the surface's size"),
			SameBox(Latest.Covers[0], FBox2f(FVector2f(0.1f, 0.1f), FVector2f(0.4f, 0.3f))));
		TestTrue(TEXT("A cover past the surface's edge is kept, the cutout clips it"),
			SameBox(Latest.Covers[1], FBox2f(FVector2f(0.9f, 0.9f), FVector2f(1.1f, 1.1f))));
	}
	const TArray<FUnrealCanvasHolePunchRect> Surfaces = Binding->GetSurfaces();
	if (TestEqual(TEXT("The extra surface is parsed"), Surfaces.Num(), 1)
		&& TestEqual(TEXT("An extra surface takes covers too"), Surfaces[0].Covers.Num(), 1))
	{
		TestTrue(TEXT("An extra surface's cover is a fraction of its own size"),
			SameBox(Surfaces[0].Covers[0], FBox2f(FVector2f(0.5f, 0.0f), FVector2f(1.0f, 1.0f))));
	}
	TestEqual(TEXT("The primary leaves out the page's covers"), Binding->GetDelayedCovers(0, 0.0f).Num(), Latest.Covers.Num());
	if (Surfaces.Num() == 1)
	{
		TestEqual(TEXT("An extra surface leaves out the page's covers"), Binding->GetDelayedCovers(Surfaces[0].SurfaceSlot, 0.0f).Num(),
			Surfaces[0].Covers.Num());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchFailedSurfaceCovers,
	"UnrealCanvas.HolePunch.FailedSurfaceCovers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchFailedSurfaceCovers::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::PunchCovers;

	TStrongObjectPtr<UUnrealCanvasHolePunchBinding> Binding(NewObject<UUnrealCanvasHolePunchBinding>());
	Binding->SetRect(StackedRect);
	const int32 Low = SlotOf(*Binding, TEXT("C:/clips/low.mp4"));
	const int32 Window = SlotOf(*Binding, TEXT("UnrealCanvasWindow.1.a.4"));
	const int32 Track1 = SlotOf(*Binding, TEXT("C:/clips/track1.mp4"));
	const int32 Track2 = SlotOf(*Binding, TEXT("C:/clips/track2.mp4"));
	const int32 Track3 = SlotOf(*Binding, TEXT("C:/clips/track3.mp4"));
	if (!TestTrue(TEXT("Every surface has a slot"), Low != INDEX_NONE && Window != INDEX_NONE && Track1 != INDEX_NONE && Track2 != INDEX_NONE
		&& Track3 != INDEX_NONE))
	{
		return false;
	}
	TestTrue(TEXT("With nothing failed the lower card leaves nothing out"), Binding->GetDelayedCovers(Low, 0.0f).IsEmpty());
	TestTrue(TEXT("Nor does the primary"), Binding->GetDelayedCovers(0, 0.0f).IsEmpty());

	const uint64 Tier = 3;
	const FString WindowSig = TEXT("live|UnrealCanvasWindow.1.a.4|");
	Binding->SetSlotContentFailed(Window, Tier, WindowSig);
	const FBox2f WindowOverLow(FVector2f(0.9f, 0.9f), FVector2f(1.4f, 1.4f));
	TestTrue(TEXT("A failed card over the lower one is left out of it, where the page draws the failed one"),
		HasBox(Binding->GetDelayedCovers(Low, 0.0f), WindowOverLow));
	TestTrue(TEXT("And out of the primary under both"),
		HasBox(Binding->GetDelayedCovers(0, 0.0f), FBox2f(FVector2f(0.45f, 0.45f), FVector2f(0.7f, 0.7f))));
	TestTrue(TEXT("The failed card itself has nothing over it to leave out"), Binding->GetDelayedCovers(Window, 0.0f).IsEmpty());
	TestTrue(TEXT("A card it does not overlap leaves nothing out"), Binding->GetDelayedCovers(Track1, 0.0f).IsEmpty());

	Binding->SetSlotContentState(Window, Tier, WindowSig, true);
	TestTrue(TEXT("Shown again, it draws over the lower card itself"), Binding->GetDelayedCovers(Low, 0.0f).IsEmpty());

	FUnrealCanvasPunchSyncGroup::FClock Clock;
	if (!TestTrue(TEXT("The timeline has a clock"), Binding->GetGroupClock(TEXT("cut"), Clock)) || !TestEqual(TEXT("at 0 s"), Clock.Time, 0.0))
	{
		return false;
	}
	Binding->SetSlotContentFailed(Track2, Tier, TEXT("video|C:/clips/track2.mp4|t2"));
	TestTrue(TEXT("A failed track on at the timeline's time is left out of the track under it"),
		HasBox(Binding->GetDelayedCovers(Track1, 0.0f), FBox2f(FVector2f(0.0f, 0.0f), FVector2f(1.0f, 1.0f))));
	TestTrue(TEXT("And out of the primary"),
		HasBox(Binding->GetDelayedCovers(0, 0.0f), FBox2f(FVector2f(0.0f, 0.75f), FVector2f(0.25f, 1.0f))));
	Binding->SetSlotContentFailed(Track3, Tier, TEXT("video|C:/clips/track3.mp4|t3"));
	TestFalse(TEXT("One whose window is still ahead is not: the track under it draws there"),
		HasBox(Binding->GetDelayedCovers(Track1, 0.0f), FBox2f(FVector2f(0.5f, 0.5f), FVector2f(1.0f, 1.0f))));
	TestFalse(TEXT("Nor is it out of the primary"),
		HasBox(Binding->GetDelayedCovers(0, 0.0f), FBox2f(FVector2f(0.125f, 0.875f), FVector2f(0.25f, 1.0f))));
	return true;
}

#endif // WITH_AUTOMATION_TESTS
