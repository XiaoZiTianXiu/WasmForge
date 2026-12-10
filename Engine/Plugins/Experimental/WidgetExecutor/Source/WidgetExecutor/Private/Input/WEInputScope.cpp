// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Input/WEInputScope.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Layout/WidgetPath.h"
#include "Misc/Optional.h"
#include "Widgets/SWidget.h"

#if PLATFORM_MAC
#include "Mac/CocoaThread.h"
#include "Mac/MacApplication.h"
#endif

namespace UE::WidgetExecutor::Private
{
#if PLATFORM_MAC
	static void MoveMacCursorAndRefreshWindowUnderCursor(const FVector2D& ScreenPosition)
	{
		FSlateApplication::Get().SetCursorPos(ScreenPosition);

		/**
		 * FMacApplication re-reads the window under the cursor only on Cocoa's next event, after this call has
		 * hit-tested. DeferEvent re-reads it now. A nil object queues an empty event that ProcessEvent ignores.
		 */
		if (MacApplication)
		{
			MainThreadCall(^{ MacApplication->DeferEvent(nil); }, /*bWait*/ true, NSDefaultRunLoopMode);
		}
	}
#endif

	struct FDeferredCapture
	{
		TWeakPtr<SWidget> Captor;
		bool bCursorVisible = true;
	};

	/** Capture a scope could not restore because its press was still held, handed to RestoreDeferredCapture. */
	static TOptional<FDeferredCapture> GDeferredCapture;

	static void RestoreSavedCapture(const TWeakPtr<SWidget>& SavedCaptor, bool bSavedCursorVisible)
	{
		const TSharedPtr<FSlateUser> CursorUser = FSlateApplication::Get().GetCursorUser();
		if (!CursorUser.IsValid() || CursorUser->HasCursorCapture())
		{
			return;
		}

		if (const TSharedPtr<SWidget> Captor = SavedCaptor.Pin())
		{
			FWidgetPath CaptorPath;
			if (FSlateApplication::Get().FindPathToWidget(Captor.ToSharedRef(), CaptorPath))
			{
				CursorUser->SetCursorCaptor(Captor.ToSharedRef(), CaptorPath);
			}
		}

		CursorUser->SetCursorVisibility(bSavedCursorVisible);
	}

	FScopedSlateInputRedirect::FScopedSlateInputRedirect(const TSharedRef<SWidget>& TargetWidget)
	{
		if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetPressedMouseButtons().IsEmpty())
		{
			return;
		}

		const TSharedPtr<FSlateUser> CursorUser = FSlateApplication::Get().GetCursorUser();
		if (!CursorUser.IsValid() || !CursorUser->HasCursorCapture())
		{
			return;
		}

		/**
		 * Only the target holding capture already routes to the right place. Any other captor, ancestors included,
		 * receives the event instead of the widget under the cursor.
		 */
		const TSharedPtr<SWidget> Captor = CursorUser->GetCursorCaptor();
		if (!Captor.IsValid() || Captor == TargetWidget)
		{
			return;
		}

		SavedCaptor = Captor;
		bSavedCursorVisible = CursorUser->IsCursorVisible();

		CursorUser->ReleaseCursorCapture();
		bReleasedCapture = true;
	}

	FScopedSlateInputRedirect::~FScopedSlateInputRedirect()
	{
		if (!bReleasedCapture || !FSlateApplication::IsInitialized())
		{
			return;
		}

		// Hardware never hands capture back mid-press. Doing so would route the rest of the gesture to the old captor.
		if (!FSlateApplication::Get().GetPressedMouseButtons().IsEmpty())
		{
			GDeferredCapture = FDeferredCapture{ SavedCaptor, bSavedCursorVisible };
			return;
		}

		RestoreSavedCapture(SavedCaptor, bSavedCursorVisible);
	}

	void FScopedSlateInputRedirect::RestoreDeferredCapture()
	{
		if (!GDeferredCapture.IsSet() || !FSlateApplication::IsInitialized())
		{
			return;
		}

		const FDeferredCapture Deferred = MoveTemp(GDeferredCapture.GetValue());
		GDeferredCapture.Reset();
		RestoreSavedCapture(Deferred.Captor, Deferred.bCursorVisible);
	}

	FScopedSlateDetachedCursor::FScopedSlateDetachedCursor()
	{
		if (PLATFORM_MAC || !FSlateApplication::IsInitialized())
		{
			return;
		}

		// Read before detaching: afterwards the platform cursor position is no longer what Slate reports.
		SavedPosition = FSlateApplication::Get().GetCursorPos();
		if (!FSlateApplication::Get().IsUsingPlatformCursorForCursorUser())
		{
			bWasFaux = true;
			return;
		}

		FSlateApplication::Get().UsePlatformCursorForCursorUser(false);
		bDetached = true;
	}

	FScopedSlateDetachedCursor::~FScopedSlateDetachedCursor()
	{
		// Input inside the scope may have reattached the platform cursor. Restoring the position would then move it.
		if (!FSlateApplication::IsInitialized() || FSlateApplication::Get().IsUsingPlatformCursorForCursorUser())
		{
			return;
		}
		if (bWasFaux)
		{
			FSlateApplication::Get().SetCursorPos(SavedPosition);
			return;
		}
		if (!bDetached)
		{
			return;
		}

		// Position first, so the write lands on the faux cursor and the OS cursor never moves.
		FSlateApplication::Get().SetCursorPos(SavedPosition);
		FSlateApplication::Get().UsePlatformCursorForCursorUser(true);
	}

	void FScopedSlateDetachedCursor::SetCursorPos(const FVector2D& Position) const
	{
		if (!FSlateApplication::IsInitialized())
		{
			return;
		}

#if PLATFORM_MAC
		MoveMacCursorAndRefreshWindowUnderCursor(Position);
#else
		if (!FSlateApplication::Get().IsUsingPlatformCursorForCursorUser())
		{
			FSlateApplication::Get().SetCursorPos(Position);
		}
#endif
	}

	void MovePlatformCursorForPointerInput(const FVector2D& ScreenPosition)
	{
#if PLATFORM_MAC
		if (FSlateApplication::IsInitialized())
		{
			MoveMacCursorAndRefreshWindowUnderCursor(ScreenPosition);
		}
#endif
	}
}
