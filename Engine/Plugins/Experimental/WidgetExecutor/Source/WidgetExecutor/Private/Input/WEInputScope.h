// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Math/Vector2D.h"
#include "Templates/SharedPointer.h"

class SWidget;

namespace UE::WidgetExecutor::Private
{
	/**
	 * RAII scope that lets synthetic pointer events hit-test normally while another widget holds mouse capture.
	 *
	 * Slate routes pointer events straight to the captor and skips hit-testing, so with the game viewport holding
	 * capture (eg: FInputModeGameOnly, in PIE, -game or a packaged build) a synthetic click on a UMG widget would be
	 * swallowed by the viewport, even though the viewport is that widget's ancestor. The scope therefore releases
	 * capture held by anything but the target, and restores it on exit unless the synthetic input handed capture
	 * to something new (a held button, an open menu, a started drag), which then keeps it. Nothing is released while
	 * a mouse button is down, since that captor owns an in-flight press or drag. A scope that ends while its own
	 * press is still held (MouseDown, TouchStart) parks the captor instead, because handing capture back mid-press
	 * would steer the rest of the gesture away. RestoreDeferredCapture completes it once the last button is up.
	 * Saved cursor visibility is restored even when the captor is gone.
	 */
	class FScopedSlateInputRedirect
	{
	public:
		explicit FScopedSlateInputRedirect(const TSharedRef<SWidget>& TargetWidget);
		~FScopedSlateInputRedirect();

		/** Hands back capture a scope parked because its press was still held. Call once no mouse button is down. */
		static void RestoreDeferredCapture();

		FScopedSlateInputRedirect(const FScopedSlateInputRedirect&) = delete;
		FScopedSlateInputRedirect& operator=(const FScopedSlateInputRedirect&) = delete;

	private:
		/** Weak so the scope never keeps a destroyed captor alive. */
		TWeakPtr<SWidget> SavedCaptor;

		/** True only when this scope released capture and owns restoring it. */
		bool bReleasedCapture = false;

		bool bSavedCursorVisible = true;
	};

	/**
	 * RAII scope that lets synthetic input move Slate's pointer without moving the OS cursor, by swapping the cursor
	 * user onto FFauxSlateCursor. On exit Slate's pointer is restored to its entry position, and the next tick
	 * synthesizes a move there, so hover state set inside the scope is dropped. Hover therefore moves the OS cursor
	 * instead. When the cursor user is already on a faux cursor, only its position is put back, so the scope never
	 * reattaches a platform cursor someone else detached. On Mac it never detaches. See MovePlatformCursorForPointerInput.
	 */
	class FScopedSlateDetachedCursor
	{
	public:
		FScopedSlateDetachedCursor();
		~FScopedSlateDetachedCursor();

		/** Moves Slate's pointer. Does nothing while the platform cursor is attached, except on Mac, where it moves it. */
		void SetCursorPos(const FVector2D& Position) const;

		FScopedSlateDetachedCursor(const FScopedSlateDetachedCursor&) = delete;
		FScopedSlateDetachedCursor& operator=(const FScopedSlateDetachedCursor&) = delete;

	private:
		/** Where the pointer really is, to re-sync Slate on the way out. */
		FVector2D SavedPosition = FVector2D::ZeroVector;

		/** True only when this scope detached the cursor and owns reattaching it. */
		bool bDetached = false;

		/** True when the cursor user was already on a faux cursor, whose position is put back but which stays detached. */
		bool bWasFaux = false;
	};

	/**
	 * On Mac, moves the OS cursor to ScreenPosition and leaves it there. Elsewhere does nothing. Call before
	 * hit-testing. Mac only searches the window the OS reports under the real cursor, a cache Cocoa refreshes from
	 * later events, so this refreshes it before returning and never moves the cursor back.
	 */
	void MovePlatformCursorForPointerInput(const FVector2D& ScreenPosition);
}
