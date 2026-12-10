// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericApplication.h"
#include "Layout/Visibility.h"
#include "Layout/WidgetPath.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Types/SlateEnums.h"
#include "WECommon.h"
#include "WESubsystem.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"

namespace UE::WidgetExecutor::Private
{
	/** The window holding the widget Ref names, which may be the window itself. */
	static TSharedPtr<SWindow> ResolveWindow(FName Ref, FString& OutReason)
	{
		if (!IsSlateRunning(OutReason))
		{
			return nullptr;
		}

		const TSharedPtr<SWidget> Widget = ResolveRef(Ref, OutReason);
		if (!Widget.IsValid())
		{
			return nullptr;
		}

		TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(Widget.ToSharedRef());
		if (!Window.IsValid())
		{
			OutReason = FString::Printf(TEXT("%s is not in any window"), *DescribeWidget(*Widget));
			return nullptr;
		}

		// A closed window something still holds keeps its widgets parented to it, so it is looked up among the live ones.
		FWidgetPath WindowPath;
		if (!FSlateApplication::Get().FindPathToWidget(Window.ToSharedRef(), WindowPath, EVisibility::All))
		{
			OutReason = FString::Printf(TEXT("%s is not in any window: its window '%s' is closed"), *DescribeWidget(*Widget),
				*Window->GetTitle().ToString());
			return nullptr;
		}
		return Window;
	}
}

FWidgetExecutorResponseBase UWidgetExecutorSubsystem::ActivateWindow(const FWidgetExecutorRefRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	FString Reason;
	const TSharedPtr<SWindow> Window = ResolveWindow(Request.Ref, Reason);
	if (!Window.IsValid())
	{
		return Refuse<FWidgetExecutorResponseBase>(TEXT("ActivateWindow"), Request.Ref, Reason);
	}

	// Focus already inside the window stays where it is, eg: in a text box being edited.
	Window->BringToFront();
	if (!Window->HasAnyUserFocusOrFocusedDescendants())
	{
		FSlateApplication::Get().SetAllUserFocus(Window, EFocusCause::SetDirectly);
	}
	if (!Window->HasAnyUserFocusOrFocusedDescendants())
	{
		return Refuse<FWidgetExecutorResponseBase>(TEXT("ActivateWindow"), Request.Ref, FString::Printf(
			TEXT("Slate did not give focus to window '%s' -- a modal window may be open in front of it"), *Window->GetTitle().ToString()));
	}

	FWidgetExecutorResponseBase Response;
	Response.bSuccess = true;
	return Response;
}

FWidgetExecutorResponseBase UWidgetExecutorSubsystem::CloseWindow(const FWidgetExecutorRefRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	FString Reason;
	const TSharedPtr<SWindow> Window = ResolveWindow(Request.Ref, Reason);
	if (!Window.IsValid())
	{
		return Refuse<FWidgetExecutorResponseBase>(TEXT("CloseWindow"), Request.Ref, Reason);
	}

	// A request, as the title bar's close button makes, so the window's close handlers can still veto it.
	Window->RequestDestroyWindow();

	FWidgetExecutorResponseBase Response;
	Response.bSuccess = true;
	return Response;
}

FWidgetExecutorResizeWindowResponse UWidgetExecutorSubsystem::ResizeWindow(const FWidgetExecutorResizeWindowRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("ResizeWindow");
	FString Reason;
	const TSharedPtr<SWindow> Window = ResolveWindow(Request.Ref, Reason);
	if (!Window.IsValid())
	{
		return Refuse<FWidgetExecutorResizeWindowResponse>(Tool, Request.Ref, Reason);
	}

	FVector2D NewPosition = Window->GetPositionInScreen();
	FVector2D NewSize(Request.Width, Request.Height);
	if (Request.bMaximize)
	{
		/**
		 * Sized to the work area rather than SWindow::Maximize, which needs a native window and does nothing
		 * under -RenderOffScreen. The work area excludes taskbars, so its origin is not (0, 0) with one top or left.
		 */
		FDisplayMetrics DisplayMetrics;
		FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);
		const FPlatformRect& WorkArea = DisplayMetrics.PrimaryDisplayWorkAreaRect;
		NewPosition = FVector2D(WorkArea.Left, WorkArea.Top);
		NewSize = FVector2D(WorkArea.Right - WorkArea.Left, WorkArea.Bottom - WorkArea.Top);
	}

	if (NewSize.X < 1.0 || NewSize.Y < 1.0)
	{
		return Refuse<FWidgetExecutorResizeWindowResponse>(Tool, Request.Ref, Request.bMaximize
			? FString(TEXT("the primary display reports no work area to fill, as when the process runs without a display"))
			: FString::Printf(TEXT("Width and Height must be positive (got %dx%d), or set bMaximize"), Request.Width, Request.Height));
	}

	Window->ReshapeWindow(NewPosition, NewSize);

	/**
	 * Mac records a window's new position only once the OS reports the move, on a later frame, so the window still
	 * answers its old one here. The position asked for is reported there, which is what other platforms record at once.
	 */
#if PLATFORM_MAC
	const FVector2D AppliedPosition(FMath::TruncToDouble(NewPosition.X), FMath::TruncToDouble(NewPosition.Y));
#else
	const FVector2D AppliedPosition = Window->GetPositionInScreen();
#endif
	const FVector2D AppliedSize = Window->GetSizeInScreen();
	FWidgetExecutorResizeWindowResponse Response;
	Response.bSuccess = true;
	Response.X = FMath::RoundToInt32(AppliedPosition.X);
	Response.Y = FMath::RoundToInt32(AppliedPosition.Y);
	Response.Width = FMath::RoundToInt32(AppliedSize.X);
	Response.Height = FMath::RoundToInt32(AppliedSize.Y);
	return Response;
}
