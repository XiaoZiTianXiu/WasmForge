// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "Framework/Application/SlateApplication.h"
#include "ImageCore.h"
#include "Layout/ArrangedWidget.h"
#include "Layout/Geometry.h"
#include "Layout/WidgetPath.h"
#include "Math/Color.h"
#include "Math/IntRect.h"
#include "Math/IntVector.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/App.h"
#include "WECommon.h"
#include "WESubsystem.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"

namespace UE::WidgetExecutor::Private
{
	/** The active window when it is visible, else the first visible regular window, else the first visible one. */
	static TSharedPtr<SWindow> ResolveDefaultScreenshotWindow()
	{
		FSlateApplication& SlateApp = FSlateApplication::Get();

		TSharedPtr<SWindow> ActiveWindow = SlateApp.GetActiveTopLevelWindow();
		if (ActiveWindow.IsValid() && ActiveWindow->IsVisible() && !ActiveWindow->IsWindowMinimized())
		{
			return ActiveWindow;
		}

		TArray<TSharedRef<SWindow>> VisibleWindows;
		SlateApp.GetAllVisibleWindowsOrdered(VisibleWindows);
		for (const TSharedRef<SWindow>& Window : VisibleWindows)
		{
			if (Window->IsRegularWindow())
			{
				return Window;
			}
		}
		return VisibleWindows.IsEmpty() ? nullptr : TSharedPtr<SWindow>(VisibleWindows[0]);
	}

	static FWidgetExecutorScreenshotResponse FailScreenshot(FName Ref, const FString& Reason)
	{
		LogRefusal(TEXT("Screenshot"), Ref, Reason);

		FWidgetExecutorScreenshotResponse Response;
		Response.ErrorMessage = FText::AsCultureInvariant(Reason);
		return Response;
	}
}

FWidgetExecutorScreenshotResponse UWidgetExecutorSubsystem::Screenshot(const FWidgetExecutorScreenshotRequest& Request) const
{
	using namespace UE::WidgetExecutor::Private;

	FString Reason;
	if (!IsSlateRunning(Reason))
	{
		return FailScreenshot(Request.Ref, Reason);
	}

	/**
	 * Without rendering (-nullrhi, servers, commandlets) Slate draws through FSlateNullRenderer, which answers a
	 * screenshot with a zero-filled buffer, so TakeScreenshot would succeed with an all-black image.
	 */
	if (!FApp::CanEverRender())
	{
		return FailScreenshot(Request.Ref, TEXT(
			"Screenshot needs rendering, and this process renders nothing (it runs with -nullrhi, or as a server or commandlet). "
			"Restart without -nullrhi (add -RenderOffscreen to run without a visible window), or use WidgetFinder to read the widget tree."));
	}

	TSharedPtr<SWidget> Widget;
	if (Request.Ref.IsNone())
	{
		Widget = ResolveDefaultScreenshotWindow();
		Reason = TEXT("no window is visible to capture");
	}
	else
	{
		Widget = ResolveRef(Request.Ref, Reason);
	}

	if (!Widget.IsValid())
	{
		return FailScreenshot(Request.Ref, Reason);
	}

	// TakeScreenshot asserts on a widget no live window reaches, so check first.
	FWidgetPath WidgetPath;
	if (!FSlateApplication::Get().FindPathToWidget(Widget.ToSharedRef(), WidgetPath))
	{
		return FailScreenshot(Request.Ref, FString::Printf(TEXT("%s is not in any visible window"), *DescribeWidget(*Widget)));
	}

	/**
	 * The renderer reads back only the window's own pixels and fails the whole capture for a rect reaching past them,
	 * so the capture is cropped to the part of the widget inside its window. TakeScreenshot offsets the area by the
	 * widget's unrounded layout position in the window, ignoring any render transform, and truncates, so the
	 * window-side edges are rounded up to land on the window's edges after that truncation.
	 */
	const TSharedRef<SWindow> Window = WidgetPath.GetWindow();
	const FGeometry Geometry = WidgetPath.FindArrangedWidget(Widget.ToSharedRef()).Get(FArrangedWidget::GetNullWidget()).Geometry;
	const FVector2f WidgetSize = Geometry.GetDrawSize();
	const FVector2f WidgetOffset = FVector2f(Geometry.GetAccumulatedLayoutTransform().GetTranslation()) - FVector2f(Window->GetPositionInScreen());
	const FVector2f WindowSize = FVector2f(Window->GetViewportSize());
	const FIntRect CaptureArea(
		FMath::Max(0, FMath::CeilToInt32(-WidgetOffset.X)),
		FMath::Max(0, FMath::CeilToInt32(-WidgetOffset.Y)),
		FMath::Min(FMath::FloorToInt32(WidgetSize.X), FMath::CeilToInt32(WindowSize.X - WidgetOffset.X)),
		FMath::Min(FMath::FloorToInt32(WidgetSize.Y), FMath::CeilToInt32(WindowSize.Y - WidgetOffset.Y)));
	if (CaptureArea.Width() <= 0 || CaptureArea.Height() <= 0)
	{
		return FailScreenshot(Request.Ref, FString::Printf(
			TEXT("%s has no visible pixels in window '%s': it is %gx%g at (%g, %g) in a %gx%g window"),
			*DescribeWidget(*Widget), *Window->GetTitle().ToString(),
			WidgetSize.X, WidgetSize.Y, WidgetOffset.X, WidgetOffset.Y, WindowSize.X, WindowSize.Y));
	}

	TArray<FColor> Pixels;
	FIntVector Size = FIntVector::ZeroValue;
	if (!FSlateApplication::Get().TakeScreenshot(Widget.ToSharedRef(), CaptureArea, Pixels, Size))
	{
		return FailScreenshot(Request.Ref, FString::Printf(TEXT("Slate declined to capture %s in window '%s' (%dx%d requested, %d pixels read back)"),
			*DescribeWidget(*Widget), *Window->GetTitle().ToString(), Size.X, Size.Y, Pixels.Num()));
	}

	FWidgetExecutorScreenshotResponse Response;
	constexpr bool bForceOpaque = true;
	if (!Response.Image.SetFromImageView(FImageView(Pixels.GetData(), Size.X, Size.Y), bForceOpaque))
	{
		return FailScreenshot(Request.Ref, TEXT("the capture succeeded but could not be encoded as an image"));
	}

	Response.bSuccess = true;
	Response.Width = Size.X;
	Response.Height = Size.Y;
	return Response;
}
