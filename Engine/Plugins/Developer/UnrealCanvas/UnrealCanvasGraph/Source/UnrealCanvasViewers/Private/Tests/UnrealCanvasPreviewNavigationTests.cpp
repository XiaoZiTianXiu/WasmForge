// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasPreviewWidgetRegistry.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "SUnrealCanvasImagePreview.h"
#include "SUnrealCanvasScenePreview.h"

/**
 * The navigation carrier: a host moves "where the user is looking" between two viewers it cannot read.
 *
 * The mechanism exists because a version step throws the body away and builds a new one, so the camera
 * you orbited to and the zoom you pushed in are destroyed unless something outside the viewer remembers
 * them. What makes it safe is that the *receiver* decides whether a state is meaningful, by comparing a
 * schema tag -- the host carries one payload and offers it to whatever it just built, which on a history
 * mixing meshes and images means a 3D orbit is routinely offered to a picture.
 *
 * Three properties are pinned here, all of which fail silently in a running editor.
 *
 * **Foreign states are declined.** This is the one with teeth. Both payloads are JSON objects of
 * numbers, so a receiver that skipped the tag and read fields positionally, or by `TryGetNumberField`
 * on names that happen to be absent, would not crash -- it would restore a default and look like the
 * feature working badly rather than like a contract being violated. And it only shows up on a canvas
 * whose node has both a mesh and an image version, which is not the canvas anyone tests on.
 *
 * **A viewer with nothing to say says nothing.** An invalid state is how a viewer declines to
 * participate, and the host relies on it: it only overwrites what it is carrying with a *valid* save,
 * so stepping through a version whose viewer has no view leaves the user's camera intact. A viewer that
 * returned its defaults instead would silently erase the carried camera on the way past.
 *
 * **Restore is accepted before there is anything to look at.** `RestoreNavigation` runs the frame the
 * host builds the widget -- before the conversion cache has been asked, and many seconds before an
 * import lands. An implementation that only applied to a live viewport would return false here, and the
 * host would read that as "this viewer does not want it".
 *
 * Built on paths that resolve to nothing, deliberately: none of the above depends on a decode, an
 * import, a live-media slot or an RHI, and dragging one in would make the test unrunnable headless for
 * no assertion gained.
 */
namespace UnrealCanvasPreviewNavigationTest
{
	/** 64 lowercase hex, which is what `IsValidArtifactHash` demands -- see the controls tests for why a
	 *  plausible-looking short hash makes the factory decline and the fixture fail instead of the code. */
	const TCHAR* const FixtureHash =
		TEXT("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");

	TSharedRef<SUnrealCanvasScenePreview> MakeScenePreview()
	{
		return SNew(SUnrealCanvasScenePreview)
			.FilePath(TEXT("D:/fixture-test/does-not-exist/model.glb"))
			.ContentHash(FixtureHash)
			.NodeId(TEXT("node-nav"))
			.AllowNavigation(true);
	}

	TSharedRef<SUnrealCanvasImagePreview> MakeImagePreview()
	{
		return SNew(SUnrealCanvasImagePreview)
			.FilePath(TEXT("D:/fixture-test/does-not-exist/frame.png"))
			.AllowZoomPan(true);
	}

	/** A well-formed orbit, in the scene viewer's own vocabulary. Hand-built rather than obtained from a
	 *  save, because a save needs a framed viewport and the point here is what the *reader* accepts. */
	FUnrealCanvasNavigationState MakeOrbitState()
	{
		const TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
		Data->SetNumberField(TEXT("pitch"), -20.0);
		Data->SetNumberField(TEXT("yaw"), 135.0);
		Data->SetNumberField(TEXT("roll"), 0.0);
		Data->SetNumberField(TEXT("distanceRatio"), 0.5);
		Data->SetNumberField(TEXT("pivotX"), 0.25);
		Data->SetNumberField(TEXT("pivotY"), 0.0);
		Data->SetNumberField(TEXT("pivotZ"), -0.125);

		FUnrealCanvasNavigationState State;
		State.Schema = FName(TEXT("UnrealCanvas.Scene.Orbit.v1"));
		State.Data = Data;
		return State;
	}

	FUnrealCanvasNavigationState MakeImageViewState()
	{
		const TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
		Data->SetNumberField(TEXT("zoom"), 4.0);
		Data->SetNumberField(TEXT("panX"), 0.1);
		Data->SetNumberField(TEXT("panY"), -0.2);

		FUnrealCanvasNavigationState State;
		State.Schema = FName(TEXT("UnrealCanvas.Image.View.v1"));
		State.Data = Data;
		return State;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasNavigationStateTest, "UnrealCanvas.PreviewNavigation.State", UnrealCanvasTest::Flags)

bool FUnrealCanvasNavigationStateTest::RunTest(const FString& Parameters)
{
	// Validity is both halves, and the host tests it before offering or storing anything. A tagged state
	// with no payload is the shape a half-written producer emits.
	FUnrealCanvasNavigationState Empty;
	TestFalse(TEXT("a default state is not valid"), Empty.IsValid());

	FUnrealCanvasNavigationState TagOnly;
	TagOnly.Schema = FName(TEXT("UnrealCanvas.Scene.Orbit.v1"));
	TestFalse(TEXT("a tag with no data is not valid"), TagOnly.IsValid());

	FUnrealCanvasNavigationState DataOnly;
	DataOnly.Data = MakeShared<FJsonObject>();
	TestFalse(TEXT("data with no tag is not valid"), DataOnly.IsValid());

	TestTrue(TEXT("a tagged payload is valid"), UnrealCanvasPreviewNavigationTest::MakeOrbitState().IsValid());

	return true;
}

/**
 * The two viewers accept their own states and refuse each other's.
 *
 * Asserted as a matrix rather than one direction each, because the failure is asymmetric and the cheap
 * version of this test would miss half of it: a viewer that ignores the tag entirely still passes every
 * "accepts its own" assertion.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasNavigationSchemaTest, "UnrealCanvas.PreviewNavigation.Schema", UnrealCanvasTest::Flags)

bool FUnrealCanvasNavigationSchemaTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasPreviewNavigationTest;

	const TSharedRef<SUnrealCanvasScenePreview> Scene = MakeScenePreview();
	const TSharedRef<SUnrealCanvasImagePreview> Image = MakeImagePreview();

	const FUnrealCanvasNavigationState Orbit = MakeOrbitState();
	const FUnrealCanvasNavigationState View = MakeImageViewState();

	// Accepted with no viewport and no decoded picture -- see the file comment. This is the case the
	// whole mechanism runs on, not an edge.
	TestTrue(TEXT("the scene viewer takes an orbit before it has a viewport"), Scene->RestoreNavigation(Orbit));
	TestTrue(TEXT("the image viewer takes a view before it has a picture"), Image->RestoreNavigation(View));

	// The crossed pair. Both payloads are objects of plain numbers, so nothing but the tag distinguishes
	// them -- a receiver reading fields without checking would restore a default and look plausible.
	TestFalse(TEXT("the scene viewer refuses an image view"), Scene->RestoreNavigation(View));
	TestFalse(TEXT("the image viewer refuses a scene orbit"), Image->RestoreNavigation(Orbit));

	// A tag it knows with a body it does not. Bumping the schema on a shape change is only worth doing if
	// the reader is strict about the fields too, or a v1 state missing v2's rotation half-restores.
	FUnrealCanvasNavigationState Truncated;
	Truncated.Schema = Orbit.Schema;
	Truncated.Data = MakeShared<FJsonObject>();
	Truncated.Data->SetNumberField(TEXT("distanceRatio"), 0.5);
	TestFalse(TEXT("a partial orbit is refused rather than half-read"), Scene->RestoreNavigation(Truncated));

	FUnrealCanvasNavigationState Nothing;
	TestFalse(TEXT("the scene viewer refuses an empty state"), Scene->RestoreNavigation(Nothing));
	TestFalse(TEXT("the image viewer refuses an empty state"), Image->RestoreNavigation(Nothing));

	return true;
}

/**
 * A viewer with no view reports none, which is what protects a carried camera from a version it passed
 * through.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasNavigationSaveTest, "UnrealCanvas.PreviewNavigation.Save", UnrealCanvasTest::Flags)

bool FUnrealCanvasNavigationSaveTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasPreviewNavigationTest;

	// Nothing framed: there is no frame of reference for a relative pose, and inventing one would
	// produce a state that restores as "one times the size of nothing".
	TestFalse(TEXT("an unresolved scene viewer reports no camera"),
		MakeScenePreview()->SaveNavigation().IsValid());

	// Nothing decoded, and at fit even once it is. Fit is the default the next viewer will pick anyway,
	// so reporting it would only serve to overwrite whatever the host was carrying.
	TestFalse(TEXT("an image viewer at fit reports no view"),
		MakeImagePreview()->SaveNavigation().IsValid());

	// A tile is not navigable at all, so it has nothing to hand over even in principle. Worth pinning
	// separately: a tile-sized preview is what most of a canvas is made of, and a save that produced a
	// state here would let a node body's incidental view leak into the maximized one.
	const TSharedRef<SUnrealCanvasImagePreview> Tile = SNew(SUnrealCanvasImagePreview)
		.FilePath(TEXT("D:/fixture-test/does-not-exist/frame.png"))
		.AllowZoomPan(false);
	TestFalse(TEXT("a non-navigable tile reports no view"), Tile->SaveNavigation().IsValid());
	TestFalse(TEXT("and refuses a restore"), Tile->RestoreNavigation(MakeImageViewState()));

	// `HasNavigationState` and `SaveNavigation` must never disagree, because the header believes the
	// first and the carry believes the second: a viewer answering "yes" to one and "nothing" to the
	// other draws a Reset button that resets nothing, or drops a camera the header says exists. They
	// are checked as a pair rather than separately for that reason -- either alone would pass while
	// the two drifted apart.
	//
	// Only the false side is reachable headlessly (a view can only be moved off its default by a
	// viewport or a decoded picture, neither of which exists here), so what this pins is that the
	// *agreement* is structural. The live gate covers the true side, where it can actually scroll.
	TArray<TTuple<FString, TSharedRef<IUnrealCanvasNavigablePreview>>> Both;
	Both.Emplace(TEXT("scene"), MakeScenePreview());
	Both.Emplace(TEXT("image"), MakeImagePreview());
	Both.Emplace(TEXT("tile"), Tile);
	for (const TTuple<FString, TSharedRef<IUnrealCanvasNavigablePreview>>& Case : Both)
	{
		TestEqual(*FString::Printf(TEXT("%s: the header and the carry agree"), *Case.Get<0>()),
			Case.Get<1>()->HasNavigationState(), Case.Get<1>()->SaveNavigation().IsValid());
	}

	return true;
}

/**
 * The factory answers `GetNavigation` for the widget it made -- and the default answers null.
 *
 * There is no RTTI in UE builds, so a host holding a `TSharedRef<SWidget>` cannot ask what it is. A
 * factory that forgot this override returns null and every carry through it silently stops working:
 * the camera resets on each version step, the header's zoom readout disappears, and the reset button
 * vanishes. Nothing logs, and each symptom looks like a separate small bug.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasNavigationFactoryTest, "UnrealCanvas.PreviewNavigation.Factory", UnrealCanvasTest::Flags)

bool FUnrealCanvasNavigationFactoryTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasPreviewNavigationTest;

	// Resolved through the registry, because "whoever built this, can it be asked where the user is
	// looking" is the question the host actually asks.
	FUnrealCanvasPreviewContext SceneContext;
	SceneContext.CanvasId = TEXT("canvas-nav");
	SceneContext.NodeId = TEXT("node-nav");
	SceneContext.AbsoluteFilePath = TEXT("D:/fixture-test/does-not-exist/model.glb");
	SceneContext.FileExtension = TEXT("glb");
	SceneContext.OutputType = TEXT("mesh");
	SceneContext.ContentHash = FixtureHash;
	SceneContext.bAllowNavigation = true;

	if (const TSharedPtr<IUnrealCanvasPreviewWidgetFactory> Factory =
			FUnrealCanvasPreviewWidgetRegistry::Get().FindFactory(SceneContext))
	{
		const TSharedRef<SWidget> Widget = Factory->MakePreview(SceneContext);
		const TSharedPtr<IUnrealCanvasNavigablePreview> Nav = Factory->GetNavigation(Widget);
		if (TestValid(TEXT("the scene factory hands back a navigation face"), Nav))
		{
			// Through the interface, not the widget: what the host holds is this pointer, and a factory
			// that cast to the wrong type would still satisfy TestValid.
			TestTrue(TEXT("and it is the scene viewer's own"), Nav->RestoreNavigation(MakeOrbitState()));
		}
	}
	else
	{
		AddError(TEXT("no factory claims a hashed .glb -- the fixture is wrong, not the contract"));
	}

	// A text result cannot be navigated, and the base interface's null default is what makes that free.
	FUnrealCanvasPreviewContext TextContext;
	TextContext.CanvasId = TEXT("canvas-nav");
	TextContext.NodeId = TEXT("node-nav-text");
	TextContext.OutputType = TEXT("text");
	TextContext.Text = TEXT("a lighthouse at dusk");

	if (const TSharedPtr<IUnrealCanvasPreviewWidgetFactory> TextFactory =
			FUnrealCanvasPreviewWidgetRegistry::Get().FindFactory(TextContext))
	{
		const TSharedRef<SWidget> TextWidget = TextFactory->MakePreview(TextContext);
		TestFalse(TEXT("a viewer with no navigation offers none rather than an inert face"),
			TextFactory->GetNavigation(TextWidget).IsValid());
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
