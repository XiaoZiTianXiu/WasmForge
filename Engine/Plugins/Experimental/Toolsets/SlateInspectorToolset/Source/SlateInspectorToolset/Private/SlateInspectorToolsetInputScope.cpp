// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SlateInspectorToolsetInputScope.h"

#include "Editor.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Layout/WidgetPath.h"
#include "Widgets/SWidget.h"

#if PLATFORM_MAC
#include "Mac/CocoaThread.h"
#include "Mac/MacApplication.h"
#endif

namespace UE::SlateInspectorToolset::Private
{

#if PLATFORM_MAC
static void MoveMacCursorAndRefreshWindowUnderCursor(const FVector2D& ScreenPosition)
{
	FSlateApplication::Get().SetCursorPos(ScreenPosition);

	// FMacApplication caches the window under the cursor and only re-reads it when Cocoa delivers
	// the next event, which is after this tool call has hit-tested and routed its input. DeferEvent
	// re-reads it first; a nil object queues an empty event that ProcessEvent ignores.
	if (MacApplication)
	{
		MainThreadCall(^{ MacApplication->DeferEvent(nil); }, /* bWait */ true, NSDefaultRunLoopMode);
	}
}
#endif

/** Capture a scope could not restore because the press it opened was still held, handed to the release path instead. */
static TWeakPtr<SWidget> DeferredCaptor;
static bool bDeferredCursorVisible = true;
static bool bHasDeferredCapture = false;

/** Restore a saved capture and cursor visibility, unless a new owner took capture meanwhile or the saved captor is gone. */
static void RestoreSavedCapture(const TWeakPtr<SWidget>& SavedCaptor, bool bSavedCursorVisible)
{
	// An owner the synthetic input left behind -- an open menu, a live drag and drop -- keeps both capture and cursor state.
	TSharedPtr<FSlateUser> CursorUser = FSlateApplication::Get().GetCursorUser();
	if (!CursorUser.IsValid() || CursorUser->HasCursorCapture())
	{
		return;
	}

	if (TSharedPtr<SWidget> Captor = SavedCaptor.Pin())
	{
		FWidgetPath CaptorPath;
		if (FSlateApplication::Get().FindPathToWidget(Captor.ToSharedRef(), CaptorPath))
		{
			CursorUser->SetCursorCaptor(Captor.ToSharedRef(), CaptorPath);
		}
	}

	CursorUser->SetCursorVisibility(bSavedCursorVisible);
}

} // namespace UE::SlateInspectorToolset::Private

FScopedSlateInputRedirect::FScopedSlateInputRedirect(TSharedRef<SWidget> TargetWidget)
{
	if (!FSlateApplication::IsInitialized())
	{
		return;
	}

	// Only intervene during a PIE/SIE session. The persistent mouse capture this
	// scope works around is specific to the game viewport (FInputModeGameOnly);
	// editor widgets only capture transiently during a live user drag, which cannot
	// be in flight between synchronous tool calls. Restricting to PIE guarantees we
	// never disturb editor capture state.
	if (GEditor == nullptr || GEditor->PlayWorld == nullptr)
	{
		return;
	}

	// A held button means its captor owns an in-flight press or drag, and taking that capture away would cancel it mid-gesture.
	if (!FSlateApplication::Get().GetPressedMouseButtons().IsEmpty())
	{
		return;
	}

	TSharedPtr<FSlateUser> CursorUser = FSlateApplication::Get().GetCursorUser();
	if (!CursorUser.IsValid() || !CursorUser->HasCursorCapture())
	{
		return;
	}

	TSharedPtr<SWidget> Captor = CursorUser->GetCursorCaptor();
	if (!Captor.IsValid())
	{
		return;
	}

	// Only the target itself holding capture already routes the click to the right
	// place. For anything else -- including an ancestor such as the PIE game viewport
	// that hosts the target UMG widget -- capture routing delivers to the captor, not
	// the descendant under the cursor, so we must release for the click to land.
	if (Captor == TargetWidget)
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

	using namespace UE::SlateInspectorToolset::Private;

	// Hardware never hands capture back mid-press, and doing so here would steer the rest of the gesture to the old captor.
	if (!FSlateApplication::Get().GetPressedMouseButtons().IsEmpty())
	{
		DeferredCaptor = SavedCaptor;
		bDeferredCursorVisible = bSavedCursorVisible;
		bHasDeferredCapture = true;
		return;
	}

	// Restore the capture we released so the game keeps receiving pointer input once the synthetic events are done.
	RestoreSavedCapture(SavedCaptor, bSavedCursorVisible);
}

void FScopedSlateInputRedirect::RestoreDeferredCapture()
{
	using namespace UE::SlateInspectorToolset::Private;

	if (!bHasDeferredCapture || !FSlateApplication::IsInitialized())
	{
		return;
	}

	bHasDeferredCapture = false;
	const TWeakPtr<SWidget> Captor = DeferredCaptor;
	DeferredCaptor.Reset();

	RestoreSavedCapture(Captor, bDeferredCursorVisible);
}

FScopedSlateDetachedCursor::FScopedSlateDetachedCursor()
{
	// Mac hit-tests against the window under the OS cursor, so it has to keep moving that cursor;
	// see MovePlatformCursorForPointerInput.
	if (PLATFORM_MAC || !FSlateApplication::IsInitialized())
	{
		return;
	}

	// Leave a cursor user that is already on a faux cursor alone (e.g. CommonInput in PIE), so the
	// destructor does not force the platform cursor back and desync whoever swapped it.
	if (!FSlateApplication::Get().IsUsingPlatformCursorForCursorUser())
	{
		return;
	}

	// Save the pointer position before detaching; afterwards synthetic input moves Slate's tracked
	// position and the platform cursor position is no longer readable.
	SavedPosition = FSlateApplication::Get().GetCursorPos();

	FSlateApplication::Get().UsePlatformCursorForCursorUser(false);
	bDetached = true;
}

FScopedSlateDetachedCursor::~FScopedSlateDetachedCursor()
{
	// Synthetic input inside the scope may have reattached the platform cursor already; restoring
	// the position then would move the OS cursor.
	if (!bDetached || !FSlateApplication::IsInitialized() || FSlateApplication::Get().IsUsingPlatformCursorForCursorUser())
	{
		return;
	}

	// Restore Slate's pointer position before reattaching the platform cursor, so the write goes
	// to the faux cursor and the OS cursor never moves.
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
	UE::SlateInspectorToolset::Private::MoveMacCursorAndRefreshWindowUnderCursor(Position);
#else
	if (!FSlateApplication::Get().IsUsingPlatformCursorForCursorUser())
	{
		FSlateApplication::Get().SetCursorPos(Position);
	}
#endif
}

namespace UE::SlateInspectorToolset::Private
{

void MovePlatformCursorForPointerInput(const FVector2D& ScreenPosition)
{
#if PLATFORM_MAC
	if (FSlateApplication::IsInitialized())
	{
		MoveMacCursorAndRefreshWindowUnderCursor(ScreenPosition);
	}
#endif
}

} // namespace UE::SlateInspectorToolset::Private

namespace UE::SlateInspectorToolset::Private
{

/** How many FScopedInputWhileApplicationInactive are alive. Game thread only. */
static int32 GInputWhileInactiveScopeCount = 0;

/**
 * Input preprocessor that keeps input allowed while the application is inactive, for the life of the outermost scope.
 * It is registered last, so it runs once every other preprocessor has seen the event and before Slate routes it.
 */
class FInactiveInputHolder : public IInputProcessor
{
public:

	virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override
	{
	}

	virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override
	{
		return Hold(SlateApp);
	}

	virtual bool HandleKeyUpEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override
	{
		return Hold(SlateApp);
	}

	virtual bool HandleAnalogInputEvent(FSlateApplication& SlateApp, const FAnalogInputEvent& InAnalogInputEvent) override
	{
		return Hold(SlateApp);
	}

	virtual bool HandleMouseMoveEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
	{
		return Hold(SlateApp);
	}

	virtual bool HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
	{
		return Hold(SlateApp);
	}

	virtual bool HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
	{
		return Hold(SlateApp);
	}

	virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
	{
		return Hold(SlateApp);
	}

	virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication& SlateApp, const FPointerEvent& InWheelEvent,
		const FPointerEvent* InGestureEvent) override
	{
		return Hold(SlateApp);
	}

	virtual bool HandleMotionDetectedEvent(FSlateApplication& SlateApp, const FMotionEvent& MotionEvent) override
	{
		return Hold(SlateApp);
	}

	virtual const TCHAR* GetDebugName() const override
	{
		return TEXT("SlateInspectorToolsetInactiveInput");
	}

	/** True once another preprocessor turned the setting off during the scope. */
	bool bTurnedOff = false;

private:

	/** Turns the setting back on when another preprocessor turned it off. Never consumes the event. */
	bool Hold(FSlateApplication& SlateApp)
	{
		if (!SlateApp.GetHandleDeviceInputWhenApplicationNotActive())
		{
			bTurnedOff = true;
			SlateApp.SetHandleDeviceInputWhenApplicationNotActive(true);
		}
		return false;
	}
};

} // namespace UE::SlateInspectorToolset::Private

FScopedInputWhileApplicationInactive::FScopedInputWhileApplicationInactive()
{
	using namespace UE::SlateInspectorToolset::Private;

	if (!FSlateApplication::IsInitialized())
	{
		return;
	}

	// An outer scope already holds the setting.
	bCounted = true;
	if (GInputWhileInactiveScopeCount++ > 0)
	{
		return;
	}

	FSlateApplication& SlateApplication = FSlateApplication::Get();
	bSavedSetting = SlateApplication.GetHandleDeviceInputWhenApplicationNotActive();
	SlateApplication.SetHandleDeviceInputWhenApplicationNotActive(true);

	// The Game bucket runs last and this goes at its end, so after CommonInput's preprocessor.
	Holder = MakeShared<FInactiveInputHolder>();
	SlateApplication.RegisterInputPreProcessor(Holder, EInputPreProcessorType::Game);
}

FScopedInputWhileApplicationInactive::~FScopedInputWhileApplicationInactive()
{
	using namespace UE::SlateInspectorToolset::Private;

	if (!bCounted)
	{
		return;
	}

	--GInputWhileInactiveScopeCount;
	if (!Holder.IsValid() || !FSlateApplication::IsInitialized())
	{
		return;
	}

	FSlateApplication& SlateApplication = FSlateApplication::Get();
	SlateApplication.UnregisterInputPreProcessor(Holder);

	// Off, now or at any event, means a handler changed the setting during the scope, so off is the value to leave.
	const bool bTurnedOff = Holder->bTurnedOff || !SlateApplication.GetHandleDeviceInputWhenApplicationNotActive();
	SlateApplication.SetHandleDeviceInputWhenApplicationNotActive(bTurnedOff ? false : bSavedSetting);
}
