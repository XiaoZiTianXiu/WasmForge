// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasPreviewWidgetRegistry.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "SUnrealCanvasScenePreview.h"
#include "Widgets/SNullWidget.h"

/**
 * The controls contract: a host draws a bar it knows nothing about, and gets it right.
 *
 * Two properties are worth pinning, and both are ones that would fail *silently* in a running editor.
 *
 * The first is that availability is answered by `IsAvailable` and never by omission. It is tempting to
 * leave the skeleton entries out of the list until something rigged is on screen, and a hand test would
 * never catch the difference -- the bar looks right at the moment you look at it. What breaks is the
 * case nobody re-opens the view for: the import that decides whether there is a skeleton finishes long
 * after the list was handed over, and a version step from a rigged mesh to an unrigged one changes the
 * answer with no rebuild at all. A list that answered by omission would then be stale in exactly the
 * direction that shows controls for bones that are not there.
 *
 * The second is the factory's `GetControls`. UE builds without RTTI, so a host holding a
 * `TSharedRef<SWidget>` cannot ask what it is -- the factory is the only thing that knows, and a
 * factory that forgot to override this returns null and the whole bar quietly disappears. Nothing else
 * in the editor would report that; the header would simply be empty, which is also what a viewer with
 * no controls looks like.
 *
 * Deliberately built on a path that resolves to nothing. What is under test is the *description* of the
 * controls, and a real conversion would drag in an importer, a cache entry and a live-media slot to
 * observe it through -- none of which the description depends on.
 */
namespace UnrealCanvasPreviewControlsTest
{
	/**
	 * A hash of the right *shape*, which is load-bearing rather than cosmetic.
	 *
	 * `UUnrealCanvasAssetConversionCache::IsValidArtifactHash` demands exactly 64 lowercase hex characters,
	 * and `FUnrealCanvasScenePreviewFactory::CanPreview` declines anything else -- so a plausible-looking
	 * short hash makes the registry hand back no factory at all, and the factory test below fails on
	 * its own fixture rather than on the thing it is testing. It addresses nothing: no such artifact
	 * exists, and it never will be looked up, because `EnsureResolved` checks `FPaths::FileExists`
	 * first and settles on `Missing` before the cache, the hash or a live-media slot are reached.
	 */
	const TCHAR* const FixtureHash =
		TEXT("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");

	const FUnrealCanvasPreviewControl* FindById(const TArray<FUnrealCanvasPreviewControl>& Controls, const TCHAR* Id)
	{
		return Controls.FindByPredicate(
			[Id](const FUnrealCanvasPreviewControl& Control) { return Control.Id == FName(Id); });
	}

	/** A viewer with nothing resolved: no file, so no viewport and no content. */
	TSharedRef<SUnrealCanvasScenePreview> MakeEmptyPreview()
	{
		return SNew(SUnrealCanvasScenePreview)
			.FilePath(TEXT("D:/fixture-test/does-not-exist/model.glb"))
			.ContentHash(UnrealCanvasPreviewControlsTest::FixtureHash)
			.NodeId(TEXT("node-controls"));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasScenePreviewControlsTest, "UnrealCanvas.PreviewControls.Scene", UnrealCanvasTest::Flags)

bool FUnrealCanvasScenePreviewControlsTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasPreviewControlsTest;

	const TSharedRef<SUnrealCanvasScenePreview> Preview = MakeEmptyPreview();
	const TArray<FUnrealCanvasPreviewControl> Controls = Preview->GetPreviewControls();

	// ── Every control is offered, always ───────────────────────────────────────
	// The list does not shrink when a capability is missing. See the class comment: a host asks on
	// rebuild, which is precisely when nothing has changed.
	if (!TestEqual(TEXT("the scene viewer offers eight controls"), Controls.Num(), 8))
	{
		return false;
	}

	const FUnrealCanvasPreviewControl* Recenter = FindById(Controls, TEXT("Recenter"));
	const FUnrealCanvasPreviewControl* Bones = FindById(Controls, TEXT("Bones"));
	const FUnrealCanvasPreviewControl* Surface = FindById(Controls, TEXT("Surface"));
	const FUnrealCanvasPreviewControl* Elevation = FindById(Controls, TEXT("LightPitch"));
	const FUnrealCanvasPreviewControl* Direction = FindById(Controls, TEXT("LightYaw"));
	const FUnrealCanvasPreviewControl* Intensity = FindById(Controls, TEXT("LightIntensity"));
	const FUnrealCanvasPreviewControl* Thumbnail = FindById(Controls, TEXT("SetThumbnail"));

	if (!TestNotNull(TEXT("Recenter is offered"), Recenter)
		|| !TestNotNull(TEXT("Bones is offered"), Bones)
		|| !TestNotNull(TEXT("Surface is offered"), Surface)
		|| !TestNotNull(TEXT("light elevation is offered"), Elevation)
		|| !TestNotNull(TEXT("light direction is offered"), Direction)
		|| !TestNotNull(TEXT("light intensity is offered"), Intensity)
		|| !TestNotNull(TEXT("thumbnail capture is offered"), Thumbnail))
	{
		return false;
	}

	/**
	 * The distance-scaled fly speed, which must be ON before anyone touches anything.
	 *
	 * The default is the whole request: a preview scene has no fixed scale, so one constant fly speed
	 * cannot suit a 3cm ring and a 40m building, and a user should not have to find a setting before the
	 * camera is usable. Asserted through `IsChecked` rather than by reading a member, because the toggle
	 * reads through to the live viewport client -- which is what lets the engine's own global checkbox
	 * take over once it is touched, and what would otherwise let this control report a value the camera
	 * does not have.
	 */
	const FUnrealCanvasPreviewControl* SpeedScaling = FindById(Controls, TEXT("DistanceScaledCameraSpeed"));
	if (TestNotNull(TEXT("distance-scaled camera speed is offered"), SpeedScaling))
	{
		TestTrue(TEXT("it is a toggle"), SpeedScaling->Kind == EUnrealCanvasPreviewControlKind::Toggle);
		if (TestTrue(TEXT("and it can be read"), static_cast<bool>(SpeedScaling->IsChecked)))
		{
			TestTrue(TEXT("and it starts checked"), SpeedScaling->IsChecked());
		}
		TestTrue(TEXT("and written"), static_cast<bool>(SpeedScaling->SetChecked));
	}

	// ── And one that is deliberately NOT offered ──────────────────────────────
	// Framing belongs to `IUnrealCanvasNavigablePreview::ResetNavigation`, which the host already draws as a
	// shared "Reset view" for every viewer. Asserted rather than left implicit because re-adding it
	// here is the natural mistake -- the viewer does frame, and nothing about this list says where the
	// button already is -- and the result would be two buttons on one row calling one function.
	TestNull(TEXT("framing is not duplicated as a control"), FindById(Controls, TEXT("Frame")));

	// ── Kind, because the host draws from it and cannot ask ────────────────────
	// Recentring is a state the content stays in, so it latches. A toggle drawn as a button would lose
	// its own state, and a button drawn as a toggle would latch when it should not.
	TestTrue(TEXT("Recenter is a toggle"), Recenter->Kind == EUnrealCanvasPreviewControlKind::Toggle);
	TestTrue(TEXT("Bones is a toggle"), Bones->Kind == EUnrealCanvasPreviewControlKind::Toggle);
	TestTrue(TEXT("Surface is a toggle"), Surface->Kind == EUnrealCanvasPreviewControlKind::Toggle);

	// The lighting pair are the first Sliders, and the kind is the whole of what the host knows about
	// them -- so a slider handed over without a reader or a writer would draw a box that silently does
	// nothing, and a range of zero width would draw one that cannot be moved.
	TestTrue(TEXT("light elevation is a slider"), Elevation->Kind == EUnrealCanvasPreviewControlKind::Slider);
	TestTrue(TEXT("light direction is a slider"), Direction->Kind == EUnrealCanvasPreviewControlKind::Slider);

	/**
	 * Capture is an ACTION, and it is gated.
	 *
	 * Both halves are asserted because the failure modes are opposite and equally bad: an action with no
	 * Execute is a button that does nothing, and an ungated one offers to capture the empty grey void
	 * onto a result with no version to file it against. Nothing is resolved in this test, so "unavailable"
	 * is the correct answer here -- which also means the gate is being exercised rather than assumed.
	 */
	TestTrue(TEXT("thumbnail capture is an action"), Thumbnail->Kind == EUnrealCanvasPreviewControlKind::Action);
	TestTrue(TEXT("and it has something to run"), static_cast<bool>(Thumbnail->Execute));
	if (TestTrue(TEXT("thumbnail capture is gated"), static_cast<bool>(Thumbnail->IsAvailable)))
	{
		TestFalse(TEXT("and unavailable with nothing resolved"), Thumbnail->IsAvailable());
	}

	// Every lighting slider can say what its default is, or the host cannot offer a way back to it -- and
	// the way back is the half of the shipped Key Light UX that is easiest to leave out.
	TestTrue(TEXT("elevation has a default"), static_cast<bool>(Elevation->GetDefaultValue));
	TestTrue(TEXT("direction has a default"), static_cast<bool>(Direction->GetDefaultValue));
	TestTrue(TEXT("intensity has a default"), static_cast<bool>(Intensity->GetDefaultValue));
	TestTrue(TEXT("light intensity is a slider"), Intensity->Kind == EUnrealCanvasPreviewControlKind::Slider);
	TestTrue(TEXT("elevation has a usable range"), Elevation->MaxValue > Elevation->MinValue);
	TestTrue(TEXT("intensity has a usable range"), Intensity->MaxValue > Intensity->MinValue);

	// Round-trips through the WIDGET, not just through the descriptor: a setter that updated a captured
	// copy and never reached the viewer would satisfy every read here and change nothing on screen.
	if (TestTrue(TEXT("elevation reads and writes"),
		static_cast<bool>(Elevation->GetValue) && static_cast<bool>(Elevation->SetValue)))
	{
		Elevation->SetValue(-30.f);
		TestEqual(TEXT("the descriptor's reader sees the write"), Elevation->GetValue(), -30.f);
		TestEqual(TEXT("as does the widget"), Preview->GetLightPitch(), -30.f);

		// Direction is the control the first pass left out, having reasoned that camera orbit made it
		// redundant. Pinned so that reasoning cannot quietly return.
		Direction->SetValue(25.f);
		TestEqual(TEXT("direction reaches the widget"), Preview->GetLightYaw(), 25.f);
	}

	if (TestTrue(TEXT("intensity reads and writes"),
		static_cast<bool>(Intensity->GetValue) && static_cast<bool>(Intensity->SetValue)))
	{
		Intensity->SetValue(4.f);
		TestEqual(TEXT("the descriptor's reader sees the write"), Intensity->GetValue(), 4.f);
		TestEqual(TEXT("as does the widget"), Preview->GetLightIntensity(), 4.f);
	}

	// ── Nothing resolved: every control says so rather than vanishing ──────────
	if (TestTrue(TEXT("Bones is gated"), static_cast<bool>(Bones->IsAvailable)))
	{
		TestFalse(TEXT("and nothing with a skeleton, so bones is unavailable"), Bones->IsAvailable());
	}
	if (TestTrue(TEXT("Surface is gated"), static_cast<bool>(Surface->IsAvailable)))
	{
		TestFalse(TEXT("and the surface toggle with it"), Surface->IsAvailable());
	}

	// ── A toggle's closures round-trip through the widget ──────────────────────
	// Recenter is presentation, applied with no content, so its state is observable here. Asserted
	// through the descriptor rather than through the widget's own setter: what the host holds is the
	// closure, and a descriptor built with the reads and writes crossed would still pass a test that
	// called the widget directly.
	if (TestTrue(TEXT("Recenter reads and writes"),
		static_cast<bool>(Recenter->IsChecked) && static_cast<bool>(Recenter->SetChecked)))
	{
		TestFalse(TEXT("recentring starts off"), Recenter->IsChecked());
		Recenter->SetChecked(true);
		TestTrue(TEXT("and the descriptor's own reader sees the write"), Recenter->IsChecked());
		TestTrue(TEXT("as does the widget"), Preview->IsRecentered());
		Recenter->SetChecked(false);
		TestFalse(TEXT("and back"), Recenter->IsChecked());
	}

	// Bones defaults off: a mesh that opened wearing its skeleton would be a surprise, and the web
	// viewer's bones toggle starts off too.
	if (TestTrue(TEXT("Bones reads and writes"),
		static_cast<bool>(Bones->IsChecked) && static_cast<bool>(Bones->SetChecked)))
	{
		TestFalse(TEXT("the bone overlay starts off"), Bones->IsChecked());
		Bones->SetChecked(true);
		TestTrue(TEXT("and turns on even with nothing showing yet"), Preview->IsShowingSkeleton());
	}

	// The surface starts ON, which is the opposite default and the reason these are two toggles rather
	// than one three-way mode: bones draw in the foreground, so both can be on at once.
	if (TestTrue(TEXT("Surface reads"), static_cast<bool>(Surface->IsChecked)))
	{
		TestTrue(TEXT("the surface starts on"), Surface->IsChecked());
	}

	// ── The shared reset is safe with nothing on screen ────────────────────────
	// A disabled-looking button gets clicked anyway, and the header's reset is visibility-gated rather
	// than truly absent. Nothing observable happens; the assertion is that it does not reach through a
	// null viewport.
	Preview->ResetNavigation();

	// Ids are what a driven test aims at (`UnrealCanvas.PreviewControl.<Id>`), so they are API. Labels are
	// not, and are not asserted.
	for (const FUnrealCanvasPreviewControl& Control : Controls)
	{
		TestFalse(FString::Printf(TEXT("control '%s' has a label"), *Control.Id.ToString()),
			Control.Label.IsEmpty());
	}

	return true;
}

/**
 * The factory answers for the widget it made, and the default answers null.
 *
 * The null half matters as much as the positive one: `GetControls` has a working default so a viewer
 * with no controls needs no code, and a bar that appeared for the text preview would be a bug nobody
 * would think to look for.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasPreviewControlsFactoryTest, "UnrealCanvas.PreviewControls.Factory", UnrealCanvasTest::Flags)

bool FUnrealCanvasPreviewControlsFactoryTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasPreviewControlsTest;

	// Resolved through the registry rather than by constructing the concrete factory, because the
	// question a host asks is "whoever built this, can it be told anything" -- and the registry is
	// where that is answered. `.glb` with a hash is what the scene factory claims.
	FUnrealCanvasPreviewContext Context;
	Context.CanvasId = TEXT("canvas-controls");
	Context.NodeId = TEXT("node-controls");
	Context.AbsoluteFilePath = TEXT("D:/fixture-test/does-not-exist/model.glb");
	Context.FileExtension = TEXT("glb");
	Context.OutputType = TEXT("mesh");
	Context.ContentHash = UnrealCanvasPreviewControlsTest::FixtureHash;

	const TSharedPtr<IUnrealCanvasPreviewWidgetFactory> Factory =
		FUnrealCanvasPreviewWidgetRegistry::Get().FindFactory(Context);
	if (!TestValid(TEXT("a factory claims a hashed .glb"), Factory))
	{
		return false;
	}

	const TSharedRef<SWidget> Widget = Factory->MakePreview(Context);
	const TSharedPtr<IUnrealCanvasPreviewControls> Controls = Factory->GetControls(Widget);
	if (!TestValid(TEXT("the scene factory hands back a controls face"), Controls))
	{
		return false;
	}

	TestEqual(TEXT("and it is the same eight controls"), Controls->GetPreviewControls().Num(), 8);

	// A text result has nothing to be told. The default `GetControls` is what makes that free.
	FUnrealCanvasPreviewContext TextContext;
	TextContext.CanvasId = TEXT("canvas-controls");
	TextContext.NodeId = TEXT("node-controls-text");
	TextContext.OutputType = TEXT("text");
	TextContext.Text = TEXT("a lighthouse at dusk");

	if (const TSharedPtr<IUnrealCanvasPreviewWidgetFactory> TextFactory =
			FUnrealCanvasPreviewWidgetRegistry::Get().FindFactory(TextContext))
	{
		const TSharedRef<SWidget> TextWidget = TextFactory->MakePreview(TextContext);
		TestFalse(TEXT("a viewer with no controls offers none rather than an empty list"),
			TextFactory->GetControls(TextWidget).IsValid());
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
