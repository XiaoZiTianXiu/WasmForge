// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Framework/Application/SlateApplication.h"
#include "Layout/Visibility.h"
#include "Math/Color.h"
#include "Math/IntVector.h"
#include "Math/Vector2D.h"
#include "Misc/App.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SWindow.h"

namespace UE::Slate::Test::TakeScreenshot
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
		EAutomationTestFlags::ProgramContext | EAutomationTestFlags::LowPriority | EAutomationTestFlags::EngineFilter;

	/** Shows a small window around Content that never takes focus, so the test leaves the editor's focus alone. */
	TSharedRef<SWindow> AddTestWindow(const TSharedRef<SWidget>& Content)
	{
		const TSharedRef<SWindow> Window = SNew(SWindow)
			.Title(FText::FromString(TEXT("TakeScreenshot test")))
			.ClientSize(FVector2f(64.0f, 64.0f))
			.FocusWhenFirstShown(false)
			.ActivationPolicy(EWindowActivationPolicy::Never)
			[
				Content
			];
		return FSlateApplication::Get().AddWindow(Window, true);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlateTakeScreenshotSkippedWindowTest, "Slate.Application.TakeScreenshot.SkippedWindowKeepsNoRequest", UE::Slate::Test::TakeScreenshot::TestFlags)

bool FSlateTakeScreenshotSkippedWindowTest::RunTest(const FString& Parameters)
{
	using namespace UE::Slate::Test::TakeScreenshot;
	// Off-screen rendering draws hidden windows, and without rendering nothing is ever drawn
	if (!FSlateApplication::IsInitialized() || !FApp::CanEverRender() || FSlateApplication::Get().IsRenderingOffScreen())
	{
		AddInfo(TEXT("Skipped: needs Slate drawing to an on-screen window."));
		return true;
	}

	const TSharedRef<SWidget> Content = SNew(SSpacer).Size(FVector2D(64.0, 64.0));
	const TSharedRef<SWindow> Window = AddTestWindow(Content);
	FSlateApplication::Get().ForceRedrawWindow(Window);
	// A hidden window keeps the widget geometry of its last draw, so the screenshot request covers a real area
	Window->HideWindow();
	if (Window->IsVisible())
	{
		AddInfo(TEXT("Skipped: the platform did not hide the window."));
		FSlateApplication::Get().DestroyWindowImmediately(Window);
		return true;
	}

	// Pixels outlives the call so a late write from the renderer shows up as data instead of a stack overwrite
	TArray<FColor> Pixels;
	FIntVector Size;
	TestFalse(TEXT("A hidden window is not captured"), FSlateApplication::Get().TakeScreenshot(Content, Pixels, Size));

	Window->ShowWindow();
	FSlateApplication::Get().ForceRedrawWindow(Window);
	TestTrue(TEXT("Drawing the shown window writes nothing into the earlier screenshot buffer"), Pixels.IsEmpty());

	FSlateApplication::Get().DestroyWindowImmediately(Window);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlateTakeScreenshotNoVisiblePathTest, "Slate.Application.TakeScreenshot.WidgetWithoutVisiblePath", UE::Slate::Test::TakeScreenshot::TestFlags)

bool FSlateTakeScreenshotNoVisiblePathTest::RunTest(const FString& Parameters)
{
	using namespace UE::Slate::Test::TakeScreenshot;
	if (!FSlateApplication::IsInitialized())
	{
		AddInfo(TEXT("Skipped: needs the Slate application."));
		return true;
	}

	const TSharedRef<SWidget> Content = SNew(SSpacer).Size(FVector2D(64.0, 64.0)).Visibility(EVisibility::Collapsed);
	const TSharedRef<SWindow> Window = AddTestWindow(Content);

	TArray<FColor> Pixels;
	FIntVector Size;
	TestFalse(TEXT("A collapsed widget is not captured"), FSlateApplication::Get().TakeScreenshot(Content, Pixels, Size));
	TestTrue(TEXT("No pixels for a collapsed widget"), Pixels.IsEmpty());

	FSlateApplication::Get().DestroyWindowImmediately(Window);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
