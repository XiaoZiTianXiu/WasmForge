// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Query/WEReachability.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericApplication.h"
#include "GenericPlatform/GenericWindow.h"
#include "Layout/Clipping.h"
#include "Layout/Geometry.h"
#include "Layout/WidgetPath.h"
#include "Math/UnrealMathUtility.h"
#include "WECommon.h"
#include "WESubsystem.h"
#include "WETypes.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"

namespace UE::WidgetExecutor::Private
{
	bool HasArrangedSize(const SWidget& Widget, FString& OutReason)
	{
		const FVector2f LocalSize = Widget.GetTickSpaceGeometry().GetLocalSize();
		if (LocalSize.X <= 0.0f || LocalSize.Y <= 0.0f)
		{
			OutReason = FString::Printf(
				TEXT("%s has no arranged size (%gx%g) -- it is collapsed, culled or scrolled out of view, or its window has not painted, so there ")
					TEXT("is no point to aim at"),
				*DescribeWidget(Widget), LocalSize.X, LocalSize.Y);
			return false;
		}
		return true;
	}

	bool PointReachesWidget(const TSharedRef<SWidget>& Widget, const FVector2D& Point, const TArray<TSharedRef<SWindow>>& Windows, FString* OutReason)
	{
		FSlateApplication& SlateApp = FSlateApplication::Get();
		const FWidgetPath PathUnderPoint = SlateApp.LocateWindowUnderMouse(Point, Windows, /*bIgnoreEnabledStatus*/ false,
			SlateApp.GetUserIndexForMouse());

		if (!PathUnderPoint.IsValid())
		{
			if (OutReason)
			{
				*OutReason = FString::Printf(
					TEXT("nothing is under (%g, %g) -- the widget's window is offscreen, hidden or minimized"), Point.X, Point.Y);
			}
			return false;
		}

		/**
		 * Hidden and Collapsed are checked before the hit path, which is only rebuilt when the window paints and may
		 * still hold a widget hidden since. Unlike HitTestInvisible, nothing of such a target is painted, so an
		 * ancestor hit would take the event alone. A Collapsed widget also keeps its last arranged geometry.
		 */
		for (TSharedPtr<SWidget> Walk = Widget; Walk.IsValid(); Walk = Walk->GetParentWidget())
		{
			if (Walk->GetVisibility().IsVisible())
			{
				continue;
			}
			if (OutReason)
			{
				*OutReason = Walk == Widget
					? FString::Printf(TEXT("%s is %s, so it cannot receive input"),
						*DescribeWidget(*Widget), *Walk->GetVisibility().ToString())
					: FString::Printf(TEXT("%s is inside %s, which is %s, so nothing inside it can receive input"),
						*DescribeWidget(*Widget), *DescribeWidget(*Walk), *Walk->GetVisibility().ToString());
			}
			return false;
		}

		// On the path, the target receives the event or a descendant deeper under the point does: both its branch.
		if (PathUnderPoint.ContainsWidget(&Widget.Get()))
		{
			return true;
		}

		/**
		 * Slate truncates the hit path at the first disabled widget, so a disabled target or ancestor shows up as a
		 * hit on the nearest enabled ancestor. Walking up to it tells the cases apart. A target that is not hit-test
		 * visible is never on the path, so its own enabled state does not matter.
		 */
		const TSharedRef<SWidget> HitWidget = PathUnderPoint.GetLastWidget();
		const bool bTargetIsHitTestVisible = Widget->GetVisibility().IsHitTestVisible();
		TSharedPtr<SWidget> DisabledWidget;
		bool bPointIsOutsideAnIntermediate = false;
		bool bHitIsAncestorOfTarget = false;
		for (TSharedPtr<SWidget> Walk = Widget; Walk.IsValid(); Walk = Walk->GetParentWidget())
		{
			if (Walk == HitWidget)
			{
				bHitIsAncestorOfTarget = true;
				break;
			}

			const bool bCountsForEnabled = Walk != Widget || bTargetIsHitTestVisible;
			if (bCountsForEnabled && !DisabledWidget.IsValid() && !Walk->IsEnabled())
			{
				DisabledWidget = Walk;
			}

			/**
			 * A widget in between that clips, or would itself have been hit, hides the target wherever the point is
			 * outside it (eg: a scroll panel with the target scrolled out of view).
			 */
			const bool bCanHideTarget = Walk->GetVisibility().IsHitTestVisible() || Walk->GetClipping() != EWidgetClipping::Inherit;
			if (Walk != Widget && bCanHideTarget && !Walk->GetTickSpaceGeometry().IsUnderLocation(Point))
			{
				bPointIsOutsideAnIntermediate = true;
			}
		}

		const FString WindowTitle = PathUnderPoint.GetDeepestWindow()->GetTitle().ToString();
		if (bHitIsAncestorOfTarget && DisabledWidget.IsValid())
		{
			if (OutReason)
			{
				*OutReason = DisabledWidget == Widget
					? FString::Printf(TEXT("%s at (%g, %g) is disabled, so it cannot receive input"), *DescribeWidget(*Widget), Point.X, Point.Y)
					: FString::Printf(
						TEXT("(%g, %g) is inside %s, but its ancestor %s in window '%s' is disabled, so nothing inside it can receive input"),
						Point.X, Point.Y, *DescribeWidget(*Widget), *DescribeWidget(*DisabledWidget), *WindowTitle);
			}
			return false;
		}

		// The point must be over the target itself: one that only lands on the ancestor, beside the target, is not on it.
		if (bHitIsAncestorOfTarget && !bTargetIsHitTestVisible && !bPointIsOutsideAnIntermediate
			&& Widget->GetTickSpaceGeometry().IsUnderLocation(Point))
		{
			return true;
		}

		if (OutReason)
		{
			*OutReason = bHitIsAncestorOfTarget
				? FString::Printf(
					TEXT("(%g, %g) is inside %s, but the point resolves to its ancestor %s in window '%s' ")
					TEXT("-- the widget is not under that point, so it is clipped, culled or scrolled out of view"),
					Point.X, Point.Y, *DescribeWidget(*Widget), *DescribeWidget(*HitWidget), *WindowTitle)
				: FString::Printf(
					TEXT("(%g, %g) belongs to %s in window '%s', not to %s"),
					Point.X, Point.Y, *DescribeWidget(*HitWidget), *WindowTitle, *DescribeWidget(*Widget));
		}
		return false;
	}

	/**
	 * Some platforms (Linux, Mac) hit-test the window the OS reports under the real cursor before any other, so a
	 * miss there may only mean the cursor is over another window. Says so, with what to do about it.
	 */
	static void AppendCursorWindowHint(const SWidget& Widget, FString& InOutReason)
	{
		FSlateApplication& SlateApp = FSlateApplication::Get();
		const TSharedPtr<GenericApplication> PlatformApplication = SlateApp.GetPlatformApplication();
		const TSharedPtr<FGenericWindow> WindowUnderCursor = PlatformApplication.IsValid() ? PlatformApplication->GetWindowUnderCursor() : nullptr;
		const TSharedPtr<SWindow> WidgetWindow = SlateApp.FindWidgetWindow(Widget.AsShared());
		if (WindowUnderCursor.IsValid() && WidgetWindow.IsValid() && WidgetWindow->GetNativeWindow() != WindowUnderCursor)
		{
			InOutReason += TEXT(". The real cursor is over another window, which this platform hit-tests first: MouseMove to the widget, which ")
				TEXT("moves the cursor without a hit test, then retry");
		}
	}

	bool PointReachesWidget(const TSharedRef<SWidget>& Widget, const FVector2D& Point, FString& OutReason)
	{
		if (!HasArrangedSize(*Widget, OutReason))
		{
			return false;
		}
		if (PointReachesWidget(Widget, Point, FSlateApplication::Get().GetInteractiveTopLevelWindows(), &OutReason))
		{
			return true;
		}
		AppendCursorWindowHint(*Widget, OutReason);
		return false;
	}

	bool IsPointOnAnyWindow(const FVector2D& Point)
	{
		FSlateApplication& SlateApp = FSlateApplication::Get();
		return SlateApp.LocateWindowUnderMouse(Point, SlateApp.GetInteractiveTopLevelWindows(), /*bIgnoreEnabledStatus*/ false,
			SlateApp.GetUserIndexForMouse()).IsValid();
	}

	bool IsNormalizedPoint(const FWidgetExecutorNormalizedPoint& Point, const TCHAR* Name, FString& OutReason)
	{
		// Written so that NaN is refused too.
		if (!(Point.X >= 0.0f && Point.X <= 1.0f && Point.Y >= 0.0f && Point.Y <= 1.0f))
		{
			OutReason = FString::Printf(TEXT("%s (%g, %g) must be in [0, 1]: 0 = left/top edge, 0.5 = center, 1 = right/bottom edge"),
				Name, Point.X, Point.Y);
			return false;
		}
		return true;
	}

	FVector2D WidgetScreenPointAt(const SWidget& Widget, double NormalizedX, double NormalizedY)
	{
		const FGeometry& Geometry = Widget.GetTickSpaceGeometry();
		const FVector2D LocalSize(Geometry.GetLocalSize());

		// Half a screen pixel in local units, so the inset holds under DPI scale and zoomed panels alike.
		const double EdgeInset = 0.5 / FMath::Max(static_cast<double>(Geometry.Scale), UE_KINDA_SMALL_NUMBER);
		auto InsetAxis = [EdgeInset](double Normalized, double Size)
		{
			const double Local = FMath::Clamp(Normalized, 0.0, 1.0) * Size;
			return Size > 2.0 * EdgeInset ? FMath::Clamp(Local, EdgeInset, Size - EdgeInset) : Size * 0.5;
		};

		const FVector2D LocalPoint(InsetAxis(NormalizedX, LocalSize.X), InsetAxis(NormalizedY, LocalSize.Y));
		return FVector2D(Geometry.LocalToAbsolute(LocalPoint));
	}

	FVector2D WidgetScreenPointAt(const SWidget& Widget, const FWidgetExecutorNormalizedPoint& Point)
	{
		return WidgetScreenPointAt(Widget, Point.X, Point.Y);
	}
}

FWidgetExecutorHitTestResponse UWidgetExecutorSubsystem::HitTest(const FWidgetExecutorHitTestRequest& Request) const
{
	using namespace UE::WidgetExecutor::Private;

	// Failures to run come back in the response. A miss is an answer, not a refusal, so nothing is logged.
	FWidgetExecutorHitTestResponse Response;
	FString Reason;
	const TSharedPtr<SWidget> Widget = IsSlateRunning(Reason) ? ResolveRef(Request.Ref, Reason) : nullptr;
	if (!Widget.IsValid())
	{
		Response.ErrorMessage = FText::AsCultureInvariant(Reason);
		return Response;
	}

	// A lattice ignores Position, so only a single sample validates it.
	constexpr int32 MaxGridSide = 16;
	const int32 Side = FMath::Clamp(Request.Grid, 1, MaxGridSide);
	if (Side == 1 && !IsNormalizedPoint(Request.Position, TEXT("Position"), Reason))
	{
		Response.ErrorMessage = FText::AsCultureInvariant(Reason);
		return Response;
	}
	const FVector2D DefaultPoint = WidgetScreenPointAt(*Widget, Side == 1 ? Request.Position : FWidgetExecutorNormalizedPoint());

	Response.bSuccess = true;
	Response.Samples = Side * Side;
	Response.ScreenPosition = DefaultPoint;

	FString FirstReason;
	if (!HasArrangedSize(*Widget, FirstReason))
	{
		Response.MissReason = FText::AsCultureInvariant(FirstReason);
		return Response;
	}

	const TArray<TSharedRef<SWindow>> Windows = FSlateApplication::Get().GetInteractiveTopLevelWindows();
	for (int32 Row = 0; Row < Side; ++Row)
	{
		for (int32 Column = 0; Column < Side; ++Column)
		{
			// A lattice samples cell centers, inset half a cell from each edge.
			const double SampleX = Side == 1 ? Request.Position.X : (Column + 0.5) / Side;
			const double SampleY = Side == 1 ? Request.Position.Y : (Row + 0.5) / Side;
			const FVector2D Point = WidgetScreenPointAt(*Widget, SampleX, SampleY);

			// Only the first miss is reported, so later ones skip building a reason.
			FString* OutReason = FirstReason.IsEmpty() ? &FirstReason : nullptr;
			if (PointReachesWidget(Widget.ToSharedRef(), Point, Windows, OutReason))
			{
				++Response.ReachedSamples;
			}
			else if (OutReason)
			{
				Response.ScreenPosition = Point;
			}
		}
	}

	Response.bReached = Response.ReachedSamples == Response.Samples;
	Response.MissReason = FText::AsCultureInvariant(FirstReason);
	return Response;
}
