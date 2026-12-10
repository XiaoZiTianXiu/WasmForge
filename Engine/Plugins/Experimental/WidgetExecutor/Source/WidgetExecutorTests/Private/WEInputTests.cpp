// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CQTest.h"
#include "Components/CQTestSlateComponent.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "Layout/WidgetPath.h"
#include "Misc/App.h"
#include "Misc/Optional.h"
#include "Misc/ScopeExit.h"
#include "SWEInputRecorder.h"
#include "SWEInputTestPanel.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "WESubsystem.h"
#include "WETestUtils.h"
#include "WHRefCache.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SWindow.h"

#include <limits>

/** The split and extended input tools, against a panel built to record what they send. */
using namespace UE::WidgetExecutorTests;

namespace UE::WidgetExecutorTests::Input
{
	/** A Slate user registered for the scope when it did not exist, so focus and keys can target a second user. */
	struct FScopedSlateUser
	{
		explicit FScopedSlateUser(int32 InUserIndex)
			: UserIndex(InUserIndex)
			, bCreated(!FSlateApplication::Get().GetUser(InUserIndex).IsValid())
		{
			// A non-cursor pointer index keeps the reply off the branch that would synthesize a mouse event.
			constexpr int32 NonCursorPointerIndex = 0;
			FSlateApplication::Get().ProcessExternalReply(FWidgetPath(), FReply::Unhandled(), UserIndex, NonCursorPointerIndex);
		}

		~FScopedSlateUser()
		{
			if (bCreated && FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().UnregisterUser(UserIndex);
			}
		}

		FScopedSlateUser(const FScopedSlateUser&) = delete;
		FScopedSlateUser& operator=(const FScopedSlateUser&) = delete;

	private:
		int32 UserIndex;
		bool bCreated;
	};

	/** A Slate user index no device maps to, for a second user in the tests. */
	constexpr int32 SecondaryUserIndex = 5;
}

using UE::WidgetExecutorTests::Input::FScopedSlateUser;
using UE::WidgetExecutorTests::Input::SecondaryUserIndex;

TEST_CLASS_WITH_FLAGS(WidgetExecutorInput, "Editor.WidgetExecutor.Input", WidgetExecutorTestFlags)
{
	TUniquePtr<FCQTestSlateComponent> SlateComponent;
	TSharedPtr<SWindow> TestWindow;
	TSharedPtr<SWEInputTestPanel> TestPanel;

	/** The watchdog timeout before the test, restored after a test shortens it. */
	float SavedHeldInputTimeoutSeconds = 0.0f;

	/** A second Slate user for a test spanning several frames, removed after the test. */
	TUniquePtr<FScopedSlateUser> LatentSecondUser;

	BEFORE_EACH()
	{
		SlateComponent = MakeUnique<FCQTestSlateComponent>();
		SavedHeldInputTimeoutSeconds = GetHeldInputTimeoutVariable()->GetFloat();

		TestPanel = SNew(SWEInputTestPanel);
		TestWindow = OpenTestWindow(TEXT("WidgetExecutor Input Test Window"), FVector2D(400.0, 500.0), TestPanel.ToSharedRef());
	}

	AFTER_EACH()
	{
		// A test that failed mid-hold would otherwise hand the held input to the next test.
		Executor().ReleaseHeldInput();
		LatentSecondUser.Reset();
		GetHeldInputTimeoutVariable()->Set(SavedHeldInputTimeoutSeconds, ECVF_SetByCode);

		if (TestWindow.IsValid())
		{
			TestWindow->RequestDestroyWindow();
			TestWindow.Reset();
		}
		TestPanel.Reset();
		SlateComponent.Reset();
	}

	static IConsoleVariable* GetHeldInputTimeoutVariable()
	{
		return IConsoleManager::Get().FindConsoleVariable(TEXT("WidgetExecutor.HeldInputTimeoutSeconds"));
	}

	static FVector2D ScreenPointIn(const TSharedPtr<SWidget>& Widget, double X = 0.5, double Y = 0.5)
	{
		return FVector2D(Widget->GetTickSpaceGeometry().GetAbsolutePositionAtCoordinates(FVector2D(X, Y)));
	}

	/** Pointer events carry float positions, so allow for the round trip from double. */
	static bool IsNearlyAt(const FVector2D& Actual, const FVector2D& Expected)
	{
		return Actual.Equals(Expected, 1.0);
	}

	const FWERecordedInput& Recorded() const
	{
		return TestPanel->InputRecorder->GetRecorded();
	}

	static FWidgetExecutorPressKeyRequest PressKeySpec(const TCHAR* Key, int32 UserIndex = -1)
	{
		FWidgetExecutorPressKeyRequest Request;
		Request.Key = Key;
		Request.UserIndex = UserIndex;
		return Request;
	}

	FWidgetExecutorFocusRequest FocusOnRecorder(int32 UserIndex) const
	{
		FWidgetExecutorFocusRequest Request;
		Request.Ref = RefOf(TestPanel->InputRecorder);
		Request.UserIndex = UserIndex;
		return Request;
	}

	/** The Slate user gamepad and analog input route to by default, or INDEX_NONE when none is mapped. */
	static int32 GetDefaultControllerUser()
	{
		const FInputDeviceId DefaultDevice = IPlatformInputDeviceMapper::Get().GetDefaultInputDevice();
		const TOptional<int32> UserIndex = FSlateApplication::Get().GetUserIndexForInputDevice(DefaultDevice);
		return UserIndex.IsSet() ? UserIndex.GetValue() : INDEX_NONE;
	}

	/** Focuses the recorder for the keyboard's user and the default controller's, so key and analog events reach it. */
	bool FocusRecorder()
	{
		FSlateApplication& SlateApp = FSlateApplication::Get();
		/**
		 * SetUserFocus returns false for a widget the user already focuses, as when the controller's user is the
		 * keyboard's, so the focus is read back instead.
		 */
		const auto FocusFor = [this, &SlateApp](int32 UserIndex)
		{
			SlateApp.SetUserFocus(UserIndex, TestPanel->InputRecorder, EFocusCause::SetDirectly);
			return SlateApp.GetUserFocusedWidget(UserIndex) == TestPanel->InputRecorder;
		};

		bool bFocused = FocusFor(SlateApp.GetUserIndexForKeyboard());
		if (const int32 ControllerUser = GetDefaultControllerUser(); ControllerUser != INDEX_NONE)
		{
			bFocused &= FocusFor(ControllerUser);
		}
		return bFocused;
	}

	static FWidgetExecutorMouseDownRequest MouseDownOn(const TSharedPtr<SWidget>& Widget,
		EWidgetExecutorMouseButton Button = EWidgetExecutorMouseButton::Left)
	{
		FWidgetExecutorMouseDownRequest Request;
		Request.Ref = RefOf(Widget);
		Request.Button = Button;
		return Request;
	}

	static FWidgetExecutorMouseUpRequest MouseUp(EWidgetExecutorMouseButton Button = EWidgetExecutorMouseButton::Left)
	{
		FWidgetExecutorMouseUpRequest Request;
		Request.Button = Button;
		return Request;
	}

	static FWidgetExecutorMouseMoveRequest MouseMoveTo(const TSharedPtr<SWidget>& Widget)
	{
		FWidgetExecutorMouseMoveRequest Request;
		Request.Ref = RefOf(Widget);
		return Request;
	}

	static FWidgetExecutorMouseDownRequest MouseDownAt(const FVector2D& ScreenPoint)
	{
		FWidgetExecutorMouseDownRequest Request;
		Request.ScreenPosition = ScreenPoint;
		return Request;
	}

	static FWidgetExecutorMouseMoveRequest MouseMoveTo(const FVector2D& ScreenPoint)
	{
		FWidgetExecutorMouseMoveRequest Request;
		Request.ScreenPosition = ScreenPoint;
		return Request;
	}

	static FWidgetExecutorTouchRequest TouchOn(const TSharedPtr<SWidget>& Widget, int32 TouchIndex = 0)
	{
		FWidgetExecutorTouchRequest Request;
		Request.Ref = RefOf(Widget);
		Request.TouchIndex = TouchIndex;
		return Request;
	}

	static FWidgetExecutorTouchRequest TouchAt(const FVector2D& ScreenPoint, int32 TouchIndex = 0)
	{
		FWidgetExecutorTouchRequest Request;
		Request.ScreenPosition = ScreenPoint;
		Request.TouchIndex = TouchIndex;
		return Request;
	}

	static FWidgetExecutorTouchEndRequest TouchEnd(int32 TouchIndex = 0)
	{
		FWidgetExecutorTouchEndRequest Request;
		Request.TouchIndex = TouchIndex;
		return Request;
	}

	static FWidgetExecutorKeyRequest KeySpec(const TCHAR* Key, int32 UserIndex = -1)
	{
		FWidgetExecutorKeyRequest Request;
		Request.Key = Key;
		Request.UserIndex = UserIndex;
		return Request;
	}


	static FWidgetExecutorAnalogInputRequest Analog(const TCHAR* Key, float Value, double DurationSeconds)
	{
		FWidgetExecutorAnalogInputRequest Request;
		Request.Key = Key;
		Request.Value = Value;
		Request.DurationSeconds = DurationSeconds;
		return Request;
	}

	static int32 StartAnalog(const FWidgetExecutorAnalogInputRequest& Request, const TSharedRef<TOptional<FWidgetExecutorInputResponse>>& Result)
	{
		return Executor().StartAnalogInput(Request,
			UWidgetExecutorSubsystem::FOnInputResolved::CreateLambda([Result](const FWidgetExecutorInputResponse& Response)
			{
				*Result = Response;
			}));
	}

	// -- MouseMove -----------------------------------------------------

	TEST_METHOD(MouseMove_ScreenPointMovesHover)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				const FVector2D RecorderCenter = ScreenPointIn(TestPanel->InputRecorder);
				ASSERT_THAT(IsTrue(!Executor().MouseMove(MouseMoveTo(RecorderCenter)).WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().bMouseInside));
				ASSERT_THAT(AreEqual(1, Recorded().MouseEnterCount));
				ASSERT_THAT(IsTrue(IsNearlyAt(Recorded().LastMouseMovePosition, RecorderCenter)));

				// Moving onto another widget takes hover away again.
				ASSERT_THAT(IsTrue(!Executor().MouseMove(MouseMoveTo(ScreenPointIn(TestPanel->Button))).WasRefused()));
				ASSERT_THAT(IsTrue(!Recorded().bMouseInside));
				ASSERT_THAT(AreEqual(1, Recorded().MouseLeaveCount));
				ASSERT_THAT(IsTrue(TestPanel->Button->IsHovered()));
			});
	}

	TEST_METHOD(MouseMove_RefMovesToPosition)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorMouseMoveRequest Request = MouseMoveTo(TestPanel->InputRecorder);
				Request.Position.X = 0.25f;
				const FWidgetExecutorPointerResponse Response = Executor().MouseMove(Request);
				ASSERT_THAT(IsTrue(!Response.WasRefused()));

				const FVector2D Expected = ScreenPointIn(TestPanel->InputRecorder, 0.25, 0.5);
				ASSERT_THAT(IsTrue(IsNearlyAt(FVector2D(Response.ScreenPosition.X, Response.ScreenPosition.Y), Expected)));
				ASSERT_THAT(IsTrue(IsNearlyAt(Recorded().LastMouseMovePosition, Expected)));
			});
	}

	TEST_METHOD(MouseMove_InvalidRefRefused)
	{
		FWidgetExecutorMouseMoveRequest Request;
		Request.Ref = "nonexistent_ref";
		ASSERT_THAT(IsTrue(Executor().MouseMove(Request).WasRefused()));
	}

	// -- MouseDown / MouseUp -------------------------------------------

	TEST_METHOD(MouseDown_HoldsUntilMouseUp)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(!Executor().MouseDown(MouseDownOn(TestPanel->Button)).WasRefused()));
				ASSERT_THAT(IsTrue(FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton)));
				ASSERT_THAT(IsTrue(TestPanel->Button->IsPressed()));
				ASSERT_THAT(AreEqual(0, TestPanel->ButtonClickCount));

				ASSERT_THAT(IsTrue(!Executor().MouseUp(MouseUp()).WasRefused()));
				ASSERT_THAT(IsTrue(!TestPanel->Button->IsPressed()));
				ASSERT_THAT(AreEqual(1, TestPanel->ButtonClickCount));
			});
	}

	TEST_METHOD(MouseDown_AtAScreenPointPressesTheWidgetThere)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				const FVector2D Point = ScreenPointIn(TestPanel->Button);
				const FWidgetExecutorPointerResponse Pressed = Executor().MouseDown(MouseDownAt(Point));
				ASSERT_THAT(IsTrue(!Pressed.WasRefused()));
				ASSERT_THAT(IsTrue(IsNearlyAt(Pressed.ScreenPosition, Point)));
				ASSERT_THAT(IsTrue(TestPanel->Button->IsPressed()));
				ASSERT_THAT(AreEqual(0, TestPanel->ButtonClickCount));

				// A second press at the same point is refused and sends nothing, as it is for a ref.
				ASSERT_THAT(IsTrue(Executor().MouseDown(MouseDownAt(Point)).WasRefused()));
				ASSERT_THAT(IsTrue(TestPanel->Button->IsPressed()));

				ASSERT_THAT(IsTrue(!Executor().MouseUp(MouseUp()).WasRefused()));
				ASSERT_THAT(AreEqual(1, TestPanel->ButtonClickCount));
			});
	}

	TEST_METHOD(MouseDown_OffEveryWindowRefusedAndLeavesTheCursor)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				const FVector2D CursorBefore = FSlateApplication::Get().GetCursorPos();
				const FWidgetExecutorPointerResponse Response = Executor().MouseDown(MouseDownAt(FVector2D(-20000.0, -20000.0)));
				ASSERT_THAT(IsTrue(Response.WasRefused()));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("is not on any window"))));
				ASSERT_THAT(IsTrue(IsNearlyAt(FSlateApplication::Get().GetCursorPos(), CursorBefore)));
				ASSERT_THAT(IsTrue(FSlateApplication::Get().GetPressedMouseButtons().IsEmpty()));
			});
	}

	TEST_METHOD(MouseDown_ModifiersTravelInTheEventNotInSlatesGlobalState)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorMouseDownRequest Request = MouseDownOn(TestPanel->InputRecorder);
				Request.Modifiers.bShift = true;
				ASSERT_THAT(IsTrue(!Executor().MouseDown(Request).WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastMouseButtonDownModifiers.IsShiftDown()));

				/**
				 * A known limit, documented on FWidgetExecutorModifierKeys: Slate's global state comes from the
				 * platform, which no tool overrides. This fails once one does, and the documentation then goes.
				 */
				ASSERT_THAT(IsTrue(!Recorded().LastMouseButtonDownGlobalModifiers.IsShiftDown()));
				ASSERT_THAT(IsTrue(!Executor().MouseUp(MouseUp()).WasRefused()));
			});
	}

	TEST_METHOD(MouseDown_MoveAwayCancelsPreciseClick)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(!Executor().MouseDown(MouseDownOn(TestPanel->PreciseButton)).WasRefused()));
				ASSERT_THAT(IsTrue(TestPanel->PreciseButton->IsPressed()));

				// A precise press cancels through OnMouseLeave, which fires because a precise button does not capture.
				ASSERT_THAT(IsTrue(!Executor().MouseMove(MouseMoveTo(TestPanel->InputRecorder)).WasRefused()));
				ASSERT_THAT(IsTrue(!TestPanel->PreciseButton->IsPressed()));

				ASSERT_THAT(IsTrue(!Executor().MouseUp(MouseUp()).WasRefused()));
				ASSERT_THAT(AreEqual(0, TestPanel->PreciseButtonClickCount));
			});
	}

	TEST_METHOD(MouseDown_RightButtonRecorded)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(!Executor().MouseDown(MouseDownOn(TestPanel->InputRecorder, EWidgetExecutorMouseButton::Right)).WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastMouseButtonDown == EKeys::RightMouseButton));
				ASSERT_THAT(AreEqual(0, Recorded().MouseButtonUpCount));

				ASSERT_THAT(IsTrue(!Executor().MouseUp(MouseUp(EWidgetExecutorMouseButton::Right)).WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastMouseButtonUp == EKeys::RightMouseButton));
			});
	}

	TEST_METHOD(MouseUp_WithoutDownRefusedAndSendsNothing)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				// A button that clicks on release, as menu entries do, runs on a lone release while hovered.
				TestPanel->Button->SetClickMethod(EButtonClickMethod::MouseUp);
				ASSERT_THAT(IsTrue(!Executor().MouseMove(MouseMoveTo(TestPanel->Button)).WasRefused()));

				const FWidgetExecutorPointerResponse Response = Executor().MouseUp(MouseUp());
				ASSERT_THAT(IsTrue(Response.WasRefused()));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("is not held by MouseDown"))));
				ASSERT_THAT(AreEqual(0, TestPanel->ButtonClickCount));

				// Nor after the hold ended some other way, as the watchdog ends it.
				ASSERT_THAT(IsTrue(!Executor().MouseDown(MouseDownOn(TestPanel->InputRecorder)).WasRefused()));
				ASSERT_THAT(AreEqual(1, Executor().ReleaseHeldInput().ReleasedCount));
				ASSERT_THAT(AreEqual(1, Recorded().MouseButtonUpCount));
				ASSERT_THAT(IsTrue(Executor().MouseUp(MouseUp()).WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().MouseButtonUpCount));
			});
	}

	TEST_METHOD(MouseDown_TwiceThenUp_ClicksOnce)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(!Executor().MouseDown(MouseDownOn(TestPanel->Button)).WasRefused()));
				// The widget already holds the button, so the second press sends nothing.
				ASSERT_THAT(IsTrue(Executor().MouseDown(MouseDownOn(TestPanel->Button)).WasRefused()));
				ASSERT_THAT(IsTrue(TestPanel->Button->IsPressed()));

				ASSERT_THAT(IsTrue(!Executor().MouseUp(MouseUp()).WasRefused()));
				ASSERT_THAT(AreEqual(1, TestPanel->ButtonClickCount));
			});
	}

	TEST_METHOD(MouseDown_HeldByAnotherWidgetRefused)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(!Executor().MouseDown(MouseDownOn(TestPanel->InputRecorder)).WasRefused()));
				const FWidgetExecutorPointerResponse Response = Executor().MouseDown(MouseDownOn(TestPanel->Button));
				ASSERT_THAT(IsTrue(Response.WasRefused()));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("already held"))));
			});
	}

	TEST_METHOD(Click_WhileButtonHeldRefused)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(!Executor().MouseDown(MouseDownOn(TestPanel->InputRecorder)).WasRefused()));

				FWidgetExecutorClickRequest Request;
				Request.Ref = RefOf(TestPanel->Button);
				const FWidgetExecutorPointerResponse Response = ClickNow(Request);
				ASSERT_THAT(IsTrue(Response.WasRefused()));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("MouseUp"))));
				ASSERT_THAT(AreEqual(0, TestPanel->ButtonClickCount));
			});
	}

	// -- ReleaseHeldInput / watchdog -----------------------------------

	TEST_METHOD(ReleaseHeldInput_ReleasesButtonFingerKeyAndAxis)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(GetDefaultControllerUser() != INDEX_NONE));
				ASSERT_THAT(IsTrue(FocusRecorder()));

				ASSERT_THAT(IsTrue(!Executor().MouseDown(MouseDownOn(TestPanel->InputRecorder, EWidgetExecutorMouseButton::Right)).WasRefused()));
				ASSERT_THAT(IsTrue(!Executor().TouchStart(TouchOn(TestPanel->InputRecorder, 1)).WasRefused()));
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("A"))).WasRefused()));

				const TSharedRef<TOptional<FWidgetExecutorInputResponse>> AnalogResult = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
				ASSERT_THAT(AreEqual(INDEX_NONE, StartAnalog(Analog(TEXT("Gamepad_LeftX"), 0.5f, 0.0), AnalogResult)));
				ASSERT_THAT(IsTrue(AnalogResult->IsSet() && !AnalogResult->GetValue().WasRefused()));

				const FWidgetExecutorReleaseHeldInputResponse Response = Executor().ReleaseHeldInput();
				ASSERT_THAT(IsTrue(Response.bSuccess));
				ASSERT_THAT(AreEqual(4, Response.ReleasedCount));
				ASSERT_THAT(IsTrue(FSlateApplication::Get().GetPressedMouseButtons().IsEmpty()));
				ASSERT_THAT(AreEqual(1, Recorded().MouseButtonUpCount));
				ASSERT_THAT(AreEqual(1, Recorded().TouchEndCount));
				ASSERT_THAT(AreEqual(1, Recorded().KeyUpCount));
				ASSERT_THAT(IsTrue(Recorded().LastAnalogValue == 0.0f));

				ASSERT_THAT(AreEqual(0, Executor().ReleaseHeldInput().ReleasedCount));
			});
	}

	TEST_METHOD(HeldInputWatchdog_ReleasesButtonAfterTimeout)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				GetHeldInputTimeoutVariable()->Set(0.01f, ECVF_SetByCode);
				ASSERT_THAT(IsTrue(!Executor().MouseDown(MouseDownOn(TestPanel->Button)).WasRefused()));
				ASSERT_THAT(IsTrue(TestPanel->Button->IsPressed()));
			})
			// The watchdog polls once per frame, so the release lands a frame or two after the timeout.
			.Until([]() { return !FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton); })
			.Then([this]()
			{
				// The release lands on the button the press captured, completing a click.
				ASSERT_THAT(IsTrue(!TestPanel->Button->IsPressed()));
				ASSERT_THAT(AreEqual(1, TestPanel->ButtonClickCount));
			});
	}

	TEST_METHOD(HeldInputWatchdog_ReleasesHeldKeyAfterTimeout)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				GetHeldInputTimeoutVariable()->Set(0.01f, ECVF_SetByCode);
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("LeftControl"))).WasRefused()));
				ASSERT_THAT(AreEqual(0, Recorded().KeyUpCount));
			})
			.Until([this]() { return Recorded().KeyUpCount == 1; })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(Recorded().LastKeyUp == EKeys::LeftControl));

				// Released, so a later press reports no Control.
				ASSERT_THAT(IsTrue(!PressKeyNow(PressKeySpec(TEXT("C"))).WasRefused()));
				ASSERT_THAT(IsTrue(!Recorded().LastKeyDownModifiers.IsControlDown()));
				ASSERT_THAT(AreEqual(0, Executor().ReleaseHeldInput().ReleasedCount));
			});
	}

	TEST_METHOD(ReleaseHeldInput_ReleasesLatestKeyFirstWithHeldModifiers)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("LeftShift"))).WasRefused()));
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("A"))).WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastKeyDownModifiers.IsLeftShiftDown()));

				// A first, still carrying the Shift pressed before it, then Shift itself.
				ASSERT_THAT(AreEqual(2, Executor().ReleaseHeldInput().ReleasedCount));
				ASSERT_THAT(AreEqual(2, Recorded().KeyUpCount));
				ASSERT_THAT(IsTrue(Recorded().LastKeyUp == EKeys::LeftShift));
				ASSERT_THAT(IsTrue(!Recorded().LastKeyUpModifiers.IsShiftDown()));

				// Released, so a later press reports no Shift.
				ASSERT_THAT(IsTrue(!PressKeyNow(PressKeySpec(TEXT("B"))).WasRefused()));
				ASSERT_THAT(IsTrue(!Recorded().LastKeyDownModifiers.IsShiftDown()));
			});
	}

	TEST_METHOD(ReleaseHeldInput_SendsHeldKeysPrefixModifiers)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("Ctrl+A"))).WasRefused()));
				ASSERT_THAT(AreEqual(1, Executor().ReleaseHeldInput().ReleasedCount));

				// Released as KeyUp("Ctrl+A") would release it.
				ASSERT_THAT(IsTrue(Recorded().LastKeyUp == EKeys::A));
				ASSERT_THAT(IsTrue(Recorded().LastKeyUpModifiers.IsControlDown()));
			});
	}

	TEST_METHOD(GameWorldTeardown_ReleasesHeldInput)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				ASSERT_THAT(IsTrue(!Executor().MouseDown(MouseDownOn(TestPanel->InputRecorder)).WasRefused()));
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("A"))).WasRefused()));

				// Tearing down a game world is what ending PIE, or a map change under -game, does.
				UWorld* GameWorld = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false);
				ASSERT_THAT(IsTrue(GameWorld != nullptr));
				GameWorld->DestroyWorld(/*bInformEngineOfWorld*/ false);

				ASSERT_THAT(AreEqual(1, Recorded().MouseButtonUpCount));
				ASSERT_THAT(AreEqual(1, Recorded().KeyUpCount));
				ASSERT_THAT(AreEqual(0, Executor().ReleaseHeldInput().ReleasedCount));
			});
	}

	TEST_METHOD(NonGameWorldTeardown_KeepsHeldInput)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("A"))).WasRefused()));

				// Editor and preview worlds come and go with asset editors, which must not drop an agent's hold.
				UWorld* InactiveWorld = UWorld::CreateWorld(EWorldType::Inactive, /*bInformEngineOfWorld*/ false);
				ASSERT_THAT(IsTrue(InactiveWorld != nullptr));
				InactiveWorld->DestroyWorld(/*bInformEngineOfWorld*/ false);

				ASSERT_THAT(AreEqual(0, Recorded().KeyUpCount));
				ASSERT_THAT(AreEqual(1, Executor().ReleaseHeldInput().ReleasedCount));
			});
	}

	// -- Drag ----------------------------------------------------------

	TEST_METHOD(Drag_RightButtonRecorded)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> Result = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				FWidgetExecutorDragRequest Request;
				Request.StartRef = RefOf(TestPanel->InputRecorder);
				Request.Button = EWidgetExecutorMouseButton::Right;
				Request.MoveBy.X = 30.0;
				StartDrag(Request, Result);
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]()
			{
				ASSERT_THAT(IsTrue(!Result->GetValue().WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastMouseButtonDown == EKeys::RightMouseButton));
				ASSERT_THAT(IsTrue(Recorded().LastMouseButtonUp == EKeys::RightMouseButton));
				ASSERT_THAT(IsTrue(Recorded().LastDragButton == EKeys::RightMouseButton));
			});
	}

	TEST_METHOD(Drag_WaypointsVisitedInOrderEndingAtLast)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> Result = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();
		const TSharedRef<FVector2D> Center = MakeShared<FVector2D>();
		const FVector2D FirstOffset(60.0, 0.0);
		const FVector2D SecondOffset(60.0, 40.0);
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result, Center, FirstOffset, SecondOffset]()
			{
				*Center = ScreenPointIn(TestPanel->InputRecorder);

				FWidgetExecutorDragRequest Request;
				Request.StartRef = RefOf(TestPanel->InputRecorder);
				Request.Waypoints = { FirstOffset, SecondOffset };
				StartDrag(Request, Result);
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result, Center, FirstOffset, SecondOffset]()
			{
				ASSERT_THAT(IsTrue(!Result->GetValue().WasRefused()));

				/**
				 * The recorder captures on press, so moves outside it still reach it. Each leg is several moves, so
				 * look for the waypoints in order instead of counting.
				 */
				const TArray<FVector2D>& Moves = Recorded().PressedMovePositions;
				const FVector2D FirstPoint = *Center + FirstOffset;
				const FVector2D SecondPoint = *Center + SecondOffset;
				const int32 FirstIndex = Moves.IndexOfByPredicate([&FirstPoint](const FVector2D& Point) { return IsNearlyAt(Point, FirstPoint); });
				const int32 SecondIndex = Moves.IndexOfByPredicate([&SecondPoint](const FVector2D& Point) { return IsNearlyAt(Point, SecondPoint); });
				ASSERT_THAT(IsTrue(FirstIndex != INDEX_NONE));
				ASSERT_THAT(IsTrue(SecondIndex > FirstIndex));
				ASSERT_THAT(IsTrue(IsNearlyAt(Moves.Last(), SecondPoint)));
			});
	}

	TEST_METHOD(Drag_TouchSwipesWithAFinger)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> Result = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				FWidgetExecutorDragRequest Request;
				Request.StartRef = RefOf(TestPanel->InputRecorder);
				Request.MoveBy.X = 20.0;
				Request.bTouch = true;
				StartDrag(Request, Result);
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]()
			{
				ASSERT_THAT(IsTrue(!Result->GetValue().WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().TouchStartCount));
				ASSERT_THAT(IsTrue(Recorded().TouchMoveCount > 0));
				ASSERT_THAT(AreEqual(1, Recorded().TouchEndCount));
				ASSERT_THAT(AreEqual(0, Recorded().MouseButtonDownCount));
			});
	}

	TEST_METHOD(Drag_TooManyWaypointsRefused)
	{
		FWidgetExecutorDragRequest Request;
		Request.StartRef = RefOf(TestPanel->InputRecorder);
		Request.Waypoints.Init(FVector2D(10.0, 0.0), 65);
		const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> Result = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();
		ASSERT_THAT(AreEqual(INDEX_NONE, StartDrag(Request, Result)));
		ASSERT_THAT(IsTrue(Result->IsSet() && Result->GetValue().WasRefused()));
		ASSERT_THAT(IsTrue(Result->GetValue().ErrorMessage.ToString().Contains(TEXT("65 waypoints is more than the 64 allowed"))));
	}

	// -- Scroll / Click ------------------------------------------------

	TEST_METHOD(Scroll_ChangesScrollBoxOffset)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FMath::IsNearlyZero(TestPanel->ScrollBox->GetScrollOffset(), 0.5f)));

				// The row ignores the wheel, so it bubbles to the scroll box.
				FWidgetExecutorScrollRequest Request;
				Request.Ref = RefOf(TestPanel->FirstRow);
				Request.Ticks = -3;
				ASSERT_THAT(IsTrue(!Executor().Scroll(Request).WasRefused()));
				ASSERT_THAT(IsTrue(TestPanel->ScrollBox->GetScrollOffset() > 0.0f));
			});
	}

	TEST_METHOD(Scroll_WithModifiersRecorded)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorScrollRequest Request;
				Request.Ref = RefOf(TestPanel->InputRecorder);
				Request.Ticks = -1;
				Request.Modifiers.bShift = true;
				ASSERT_THAT(IsTrue(Executor().Scroll(Request).Result == EWidgetExecutorInputResult::Handled));
				ASSERT_THAT(AreEqual(1, Recorded().MouseWheelCount));
				ASSERT_THAT(IsTrue(Recorded().LastWheelDelta == -1.0f));
				ASSERT_THAT(IsTrue(Recorded().LastWheelModifiers.IsShiftDown()));
				ASSERT_THAT(IsTrue(!Recorded().LastWheelModifiers.IsControlDown()));
			});
	}

	TEST_METHOD(Scroll_GestureReachesTouchGestureHandler)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorScrollRequest Request;
				Request.Ref = RefOf(TestPanel->InputRecorder);
				Request.Ticks = 0;
				Request.GestureDelta.X = 12.0;
				ASSERT_THAT(IsTrue(!Executor().Scroll(Request).WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().TouchGestureCount));
				ASSERT_THAT(IsTrue(Recorded().LastGestureType == EGestureEvent::Scroll));
				ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(Recorded().LastGestureDelta.X, 12.0)));

				// The gesture rides a zero-delta wheel event, which is never a notch.
				ASSERT_THAT(AreEqual(0, Recorded().MouseWheelCount));
			});
	}

	TEST_METHOD(Click_TouchTapsButton)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorClickRequest Request;
				Request.Ref = RefOf(TestPanel->Button);
				Request.bTouch = true;
				ASSERT_THAT(IsTrue(!ClickNow(Request).WasRefused()));
				ASSERT_THAT(AreEqual(1, TestPanel->ButtonClickCount));
				ASSERT_THAT(IsTrue(FSlateApplication::Get().GetPressedMouseButtons().IsEmpty()));
			});
	}

	// -- Keys ----------------------------------------------------------

	TEST_METHOD(KeyDown_HeldUntilKeyUp)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("A"))).WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastKeyDown == EKeys::A));
				ASSERT_THAT(AreEqual(0, Recorded().KeyUpCount));

				ASSERT_THAT(IsTrue(!Executor().KeyUp(KeySpec(TEXT("A"))).WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastKeyUp == EKeys::A));
				ASSERT_THAT(AreEqual(0, Executor().ReleaseHeldInput().ReleasedCount));
			});
	}

	TEST_METHOD(KeyUp_WithoutKeyDownRefusedAndSendsNothing)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				const FWidgetExecutorInputResponse Response = Executor().KeyUp(KeySpec(TEXT("A")));
				ASSERT_THAT(IsTrue(Response.WasRefused()));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("is not held by KeyDown or PressKey"))));
				ASSERT_THAT(AreEqual(0, Recorded().KeyUpCount));

				// Nor a second release of a key already released.
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("A"))).WasRefused()));
				ASSERT_THAT(IsTrue(!Executor().KeyUp(KeySpec(TEXT("A"))).WasRefused()));
				ASSERT_THAT(IsTrue(Executor().KeyUp(KeySpec(TEXT("A"))).WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().KeyUpCount));
			});
	}

	TEST_METHOD(KeyDown_TwiceSendsAutoRepeat)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				Executor().KeyDown(KeySpec(TEXT("A")));
				Executor().KeyDown(KeySpec(TEXT("A")));
				ASSERT_THAT(AreEqual(2, Recorded().KeyDownCount));
				ASSERT_THAT(AreEqual(1, Recorded().RepeatKeyDownCount));
			});
	}

	TEST_METHOD(KeyDown_ModifierPrefixApplied)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("Ctrl+Shift+B"))).WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastKeyDown == EKeys::B));
				ASSERT_THAT(IsTrue(Recorded().LastKeyDownModifiers.IsControlDown()));
				ASSERT_THAT(IsTrue(Recorded().LastKeyDownModifiers.IsShiftDown()));
				ASSERT_THAT(IsTrue(!Recorded().LastKeyDownModifiers.IsAltDown()));
			});
	}

	TEST_METHOD(KeyDown_UnknownUserIndexRefused)
	{
		int32 UnusedUserIndex = INDEX_NONE;
		for (int32 Candidate = 31; Candidate > 0 && UnusedUserIndex == INDEX_NONE; --Candidate)
		{
			if (!FSlateApplication::Get().GetUser(Candidate).IsValid())
			{
				UnusedUserIndex = Candidate;
			}
		}
		ASSERT_THAT(IsTrue(UnusedUserIndex != INDEX_NONE));

		const FWidgetExecutorInputResponse Response = Executor().KeyDown(KeySpec(TEXT("A"), UnusedUserIndex));
		ASSERT_THAT(IsTrue(Response.WasRefused()));
		ASSERT_THAT(IsTrue(!FSlateApplication::Get().GetUser(UnusedUserIndex).IsValid()));
	}

	TEST_METHOD(PressKey_RefFocusesTheWidgetFirst)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				// Focus starts on the button, where a key sent without Ref goes.
				FSlateApplication& SlateApp = FSlateApplication::Get();
				const int32 KeyboardUser = SlateApp.GetUserIndexForKeyboard();
				SlateApp.SetUserFocus(KeyboardUser, TestPanel->Button, EFocusCause::SetDirectly);
				ASSERT_THAT(IsTrue(SlateApp.GetUserFocusedWidget(KeyboardUser) == TestPanel->Button));
				ASSERT_THAT(IsTrue(!PressKeyNow(PressKeySpec(TEXT("A"))).WasRefused()));
				ASSERT_THAT(AreEqual(0, Recorded().KeyDownCount));

				FWidgetExecutorPressKeyRequest Press = PressKeySpec(TEXT("A"));
				Press.Ref = RefOf(TestPanel->InputRecorder);
				const FWidgetExecutorInputResponse Pressed = PressKeyNow(Press);
				ASSERT_THAT(IsTrue(!Pressed.WasRefused()));
				ASSERT_THAT(IsTrue(SlateApp.GetUserFocusedWidget(KeyboardUser) == TestPanel->InputRecorder));
				ASSERT_THAT(IsTrue(ResolveTarget(Pressed.Target) == TestPanel->InputRecorder));
				ASSERT_THAT(AreEqual(1, Recorded().KeyDownCount));
				ASSERT_THAT(AreEqual(1, Recorded().KeyUpCount));
			});
	}

	TEST_METHOD(PressKey_RefLosingFocusBeforeThePressRefused)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				FWidgetExecutorPressKeyRequest Press = PressKeySpec(TEXT("A"));
				Press.Ref = RefOf(TestPanel->InputRecorder);
				ASSERT_THAT(IsTrue(StartPressKey(Press, Result) != INDEX_NONE));
				ASSERT_THAT(IsTrue(!Result->IsSet()));

				// Something takes the focus before the frame the press goes out on.
				FSlateApplication& SlateApp = FSlateApplication::Get();
				SlateApp.SetUserFocus(SlateApp.GetUserIndexForKeyboard(), TestPanel->Button, EFocusCause::SetDirectly);
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]()
			{
				ASSERT_THAT(IsTrue(Result->GetValue().WasRefused()));
				ASSERT_THAT(IsTrue(Result->GetValue().ErrorMessage.ToString().Contains(TEXT("lost the focus"))));
				ASSERT_THAT(AreEqual(0, Recorded().KeyDownCount));
				ASSERT_THAT(IsTrue(!Executor().GetInputState().bHoldsInput));
			});
	}

	TEST_METHOD(PressKey_PressAndReleaseOnSeparateFrames)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				ASSERT_THAT(IsTrue(StartPressKey(PressKeySpec(TEXT("A")), Result) != INDEX_NONE));
				ASSERT_THAT(AreEqual(0, Recorded().KeyDownCount));

				// One frame presses, and the key is down until the next.
				FSlateApplication::Get().Tick();
				ASSERT_THAT(AreEqual(1, Recorded().KeyDownCount));
				ASSERT_THAT(AreEqual(0, Recorded().KeyUpCount));
				ASSERT_THAT(IsTrue(!Result->IsSet()));
				const FWidgetExecutorInputStateResponse State = Executor().GetInputState();
				ASSERT_THAT(AreEqual(1, State.Keys.Num()));
				ASSERT_THAT(AreEqual(FString(TEXT("A")), State.Keys[0].Key));

				FSlateApplication::Get().Tick();
				ASSERT_THAT(AreEqual(1, Recorded().KeyUpCount));
				ASSERT_THAT(IsTrue(Result->IsSet() && !Result->GetValue().WasRefused()));
				ASSERT_THAT(AreEqual(2, Result->GetValue().ElapsedFrames));
				ASSERT_THAT(IsTrue(Executor().GetInputState().Keys.IsEmpty()));
			});
	}

	TEST_METHOD(PressKey_DurationHoldsTheKey)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		const TSharedRef<double> StartTime = MakeShared<double>(0.0);
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result, StartTime]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				FWidgetExecutorPressKeyRequest Press = PressKeySpec(TEXT("A"));
				Press.DurationSeconds = 0.2;
				*StartTime = FPlatformTime::Seconds();
				ASSERT_THAT(IsTrue(StartPressKey(Press, Result) != INDEX_NONE));
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result, StartTime]()
			{
				ASSERT_THAT(IsTrue(!Result->GetValue().WasRefused()));
				ASSERT_THAT(IsTrue(FPlatformTime::Seconds() - *StartTime >= 0.2));
				ASSERT_THAT(AreEqual(1, Recorded().KeyDownCount));
				ASSERT_THAT(AreEqual(0, Recorded().RepeatKeyDownCount));
				ASSERT_THAT(AreEqual(1, Recorded().KeyUpCount));
			});
	}

	TEST_METHOD(PressKey_HeldKeyReleasedEarlyOrCancelledIsReleasedOnce)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Released = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Cancelled = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Released]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				FWidgetExecutorPressKeyRequest Press = PressKeySpec(TEXT("A"));
				Press.DurationSeconds = 30.0;
				ASSERT_THAT(IsTrue(StartPressKey(Press, Released) != INDEX_NONE));
				FSlateApplication::Get().Tick();
				ASSERT_THAT(AreEqual(1, Recorded().KeyDownCount));

				// ReleaseHeldInput lifts the key, and the call then ends without lifting it again.
				ASSERT_THAT(AreEqual(1, Executor().ReleaseHeldInput().ReleasedCount));
				ASSERT_THAT(AreEqual(1, Recorded().KeyUpCount));
			})
			.Until([Released]() { return Released->IsSet(); })
			.Then([this, Released, Cancelled]()
			{
				ASSERT_THAT(IsTrue(!Released->GetValue().WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().KeyUpCount));

				// A cancelled call lifts the key too, and never resolves.
				FWidgetExecutorPressKeyRequest Press = PressKeySpec(TEXT("B"));
				Press.DurationSeconds = 30.0;
				const int32 PressKeyId = StartPressKey(Press, Cancelled);
				ASSERT_THAT(IsTrue(PressKeyId != INDEX_NONE));
				FSlateApplication::Get().Tick();
				ASSERT_THAT(AreEqual(2, Recorded().KeyDownCount));
				Executor().CancelPressKey(PressKeyId);
				ASSERT_THAT(AreEqual(2, Recorded().KeyUpCount));
				ASSERT_THAT(IsTrue(Recorded().LastKeyUp == EKeys::B));
				ASSERT_THAT(IsTrue(!Cancelled->IsSet()));
				ASSERT_THAT(IsTrue(!Executor().GetInputState().bHoldsInput));
			});
	}

	TEST_METHOD(PressKey_DurationOutOfRangeRefused)
	{
		FWidgetExecutorPressKeyRequest Request = PressKeySpec(TEXT("A"));
		Request.DurationSeconds = -1.0;
		ASSERT_THAT(IsTrue(PressKeyNow(Request).WasRefused()));
		Request.DurationSeconds = 61.0;
		ASSERT_THAT(IsTrue(PressKeyNow(Request).WasRefused()));
	}

	TEST_METHOD(AnalogInput_RefFocusesTheWidgetFirst)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				FSlateApplication& SlateApp = FSlateApplication::Get();
				const int32 ControllerUser = GetDefaultControllerUser();
				ASSERT_THAT(IsTrue(ControllerUser != INDEX_NONE));
				SlateApp.SetUserFocus(ControllerUser, TestPanel->Button, EFocusCause::SetDirectly);
				ASSERT_THAT(IsTrue(SlateApp.GetUserFocusedWidget(ControllerUser) == TestPanel->Button));

				// The widget is focused at once, and the value follows on the next frame.
				FWidgetExecutorAnalogInputRequest Request = Analog(TEXT("Gamepad_LeftX"), 0.5f, 0.0);
				Request.Ref = RefOf(TestPanel->InputRecorder);
				ASSERT_THAT(IsTrue(StartAnalog(Request, Result) != INDEX_NONE));
				ASSERT_THAT(IsTrue(SlateApp.GetUserFocusedWidget(ControllerUser) == TestPanel->InputRecorder));
				ASSERT_THAT(AreEqual(0, Recorded().AnalogEventCount));
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]()
			{
				ASSERT_THAT(IsTrue(!Result->GetValue().WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().AnalogEventCount));
				ASSERT_THAT(IsTrue(Recorded().LastAnalogValue == 0.5f));
				ASSERT_THAT(AreEqual(1, Executor().ReleaseHeldInput().ReleasedCount));
			});
	}

	TEST_METHOD(PressKeyAndAnalogInput_RefNamingNoWidgetRefusedSendNothing)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				const FName StaleRef(TEXT("we_test_no_such_ref"));

				FWidgetExecutorPressKeyRequest Press = PressKeySpec(TEXT("A"));
				Press.Ref = StaleRef;
				ASSERT_THAT(IsTrue(PressKeyNow(Press).WasRefused()));

				FWidgetExecutorAnalogInputRequest Axis = Analog(TEXT("Gamepad_LeftX"), 0.5f, 0.0);
				Axis.Ref = StaleRef;
				const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
				ASSERT_THAT(AreEqual(INDEX_NONE, StartAnalog(Axis, Result)));
				ASSERT_THAT(IsTrue(Result->IsSet() && Result->GetValue().WasRefused()));

				// The recorder still has focus and got nothing, and nothing is left held.
				ASSERT_THAT(AreEqual(0, Recorded().KeyDownCount));
				ASSERT_THAT(AreEqual(0, Recorded().AnalogEventCount));
				ASSERT_THAT(IsTrue(!Executor().GetInputState().bHoldsInput));
			});
	}

	TEST_METHOD(PressKey_RepeatCountSendsRepeats)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));

				FWidgetExecutorPressKeyRequest Request;
				Request.Key = TEXT("Down");
				Request.RepeatCount = 3;
				ASSERT_THAT(IsTrue(!PressKeyNow(Request).WasRefused()));
				ASSERT_THAT(AreEqual(4, Recorded().KeyDownCount));
				ASSERT_THAT(AreEqual(3, Recorded().RepeatKeyDownCount));
				ASSERT_THAT(AreEqual(1, Recorded().KeyUpCount));
			});
	}

	TEST_METHOD(PressKey_RepeatCountOutOfRangeRefused)
	{
		FWidgetExecutorPressKeyRequest Request;
		Request.Key = TEXT("Down");
		Request.RepeatCount = -1;
		ASSERT_THAT(IsTrue(PressKeyNow(Request).WasRefused()));
		Request.RepeatCount = 1001;
		ASSERT_THAT(IsTrue(PressKeyNow(Request).WasRefused()));
	}

	TEST_METHOD(PressKey_HeldModifierApplied)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));

				// A modifier's own press reports it down, as a keyboard's does.
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("LeftControl"))).WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastKeyDownModifiers.IsLeftControlDown()));

				ASSERT_THAT(IsTrue(!PressKeyNow(PressKeySpec(TEXT("C"))).WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastKeyDown == EKeys::C));
				ASSERT_THAT(IsTrue(Recorded().LastKeyDownModifiers.IsLeftControlDown()));
				ASSERT_THAT(IsTrue(!Recorded().LastKeyDownModifiers.IsShiftDown()));

				// Its own release reports it up, and later presses no longer carry it.
				ASSERT_THAT(IsTrue(!Executor().KeyUp(KeySpec(TEXT("LeftControl"))).WasRefused()));
				ASSERT_THAT(IsTrue(!Recorded().LastKeyUpModifiers.IsControlDown()));
				ASSERT_THAT(IsTrue(!PressKeyNow(PressKeySpec(TEXT("C"))).WasRefused()));
				ASSERT_THAT(IsTrue(!Recorded().LastKeyDownModifiers.IsControlDown()));
			});
	}

	TEST_METHOD(PressKey_ReleasesKeyHeldByKeyDown)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("LeftControl"))).WasRefused()));
				ASSERT_THAT(IsTrue(!PressKeyNow(PressKeySpec(TEXT("LeftControl"))).WasRefused()));

				// The press's release ended the hold, so a later press reports no Control and nothing is left to release.
				ASSERT_THAT(IsTrue(!PressKeyNow(PressKeySpec(TEXT("C"))).WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastKeyDown == EKeys::C));
				ASSERT_THAT(IsTrue(!Recorded().LastKeyDownModifiers.IsControlDown()));
				ASSERT_THAT(AreEqual(0, Executor().ReleaseHeldInput().ReleasedCount));
			});
	}

	TEST_METHOD(KeyDown_HeldModifierAppliesOnlyToThatUser)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				FScopedSlateUser SecondUser(SecondaryUserIndex);
				ASSERT_THAT(IsTrue(Executor().Focus(FocusOnRecorder(SecondaryUserIndex)).bSuccess));

				const int32 KeyboardUser = FSlateApplication::Get().GetUserIndexForKeyboard();
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("LeftControl"), KeyboardUser)).WasRefused()));

				ASSERT_THAT(IsTrue(!PressKeyNow(PressKeySpec(TEXT("C"), SecondaryUserIndex)).WasRefused()));
				ASSERT_THAT(AreEqual(SecondaryUserIndex, Recorded().LastKeyUserIndex));
				ASSERT_THAT(IsTrue(!Recorded().LastKeyDownModifiers.IsControlDown()));

				ASSERT_THAT(IsTrue(!PressKeyNow(PressKeySpec(TEXT("C"), KeyboardUser)).WasRefused()));
				ASSERT_THAT(AreEqual(KeyboardUser, Recorded().LastKeyUserIndex));
				ASSERT_THAT(IsTrue(Recorded().LastKeyDownModifiers.IsControlDown()));
			});
	}

	TEST_METHOD(KeyUp_ReleasesOnlyThatUsersHold)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				FScopedSlateUser SecondUser(SecondaryUserIndex);
				ASSERT_THAT(IsTrue(Executor().Focus(FocusOnRecorder(SecondaryUserIndex)).bSuccess));

				const int32 KeyboardUser = FSlateApplication::Get().GetUserIndexForKeyboard();
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("B"), KeyboardUser)).WasRefused()));
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("B"), SecondaryUserIndex)).WasRefused()));
				ASSERT_THAT(IsTrue(!Executor().KeyUp(KeySpec(TEXT("B"), KeyboardUser)).WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().KeyUpCount));
				ASSERT_THAT(AreEqual(KeyboardUser, Recorded().LastKeyUserIndex));

				// The second user's hold outlives the first user's release, so the sweep still releases it, for that user.
				ASSERT_THAT(AreEqual(1, Executor().ReleaseHeldInput().ReleasedCount));
				ASSERT_THAT(AreEqual(2, Recorded().KeyUpCount));
				ASSERT_THAT(AreEqual(SecondaryUserIndex, Recorded().LastKeyUserIndex));
			});
	}

	TEST_METHOD(KeyDown_GamepadKeyRoutedToSecondUser)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				// Only the second user focuses the recorder, so the key arrives there only when routed to that user.
				FScopedSlateUser SecondUser(SecondaryUserIndex);
				ASSERT_THAT(IsTrue(Executor().Focus(FocusOnRecorder(SecondaryUserIndex)).bSuccess));

				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("Gamepad_FaceButton_Bottom"), SecondaryUserIndex)).WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastKeyDown == EKeys::Gamepad_FaceButton_Bottom));
				ASSERT_THAT(AreEqual(SecondaryUserIndex, Recorded().LastKeyUserIndex));
				ASSERT_THAT(AreEqual(1, Recorded().KeyDownCount));
				ASSERT_THAT(AreEqual(0, Recorded().KeyUpCount));

				ASSERT_THAT(IsTrue(!Executor().KeyUp(KeySpec(TEXT("Gamepad_FaceButton_Bottom"), SecondaryUserIndex)).WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastKeyUp == EKeys::Gamepad_FaceButton_Bottom));
				ASSERT_THAT(AreEqual(1, Recorded().KeyUpCount));
			});
	}

	// -- AnalogInput ---------------------------------------------------

	TEST_METHOD(AnalogInput_RoutedToSecondUser)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FScopedSlateUser SecondUser(SecondaryUserIndex);
				ASSERT_THAT(IsTrue(Executor().Focus(FocusOnRecorder(SecondaryUserIndex)).bSuccess));

				FWidgetExecutorAnalogInputRequest Request = Analog(TEXT("Gamepad_LeftTriggerAxis"), 0.5f, 0.0);
				Request.UserIndex = SecondaryUserIndex;
				const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
				ASSERT_THAT(AreEqual(INDEX_NONE, StartAnalog(Request, Result)));
				ASSERT_THAT(IsTrue(Result->IsSet() && !Result->GetValue().WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().AnalogEventCount));
				ASSERT_THAT(IsTrue(Recorded().LastAnalogKey == EKeys::Gamepad_LeftTriggerAxis));
				ASSERT_THAT(IsTrue(Recorded().LastAnalogValue == 0.5f));
				ASSERT_THAT(AreEqual(SecondaryUserIndex, Recorded().LastAnalogUserIndex));

				// The axis returns to rest for the user it was pushed for.
				ASSERT_THAT(AreEqual(1, Executor().ReleaseHeldInput().ReleasedCount));
				ASSERT_THAT(IsTrue(Recorded().LastAnalogValue == 0.0f));
				ASSERT_THAT(AreEqual(SecondaryUserIndex, Recorded().LastAnalogUserIndex));
			});
	}

	TEST_METHOD(AnalogInput_NoDurationLeavesValueUntilReleased)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				const int32 ControllerUser = GetDefaultControllerUser();
				ASSERT_THAT(IsTrue(ControllerUser != INDEX_NONE));
				ASSERT_THAT(IsTrue(FocusRecorder()));

				const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
				ASSERT_THAT(AreEqual(INDEX_NONE, StartAnalog(Analog(TEXT("Gamepad_LeftX"), 0.75f, 0.0), Result)));
				ASSERT_THAT(IsTrue(Result->IsSet() && !Result->GetValue().WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().AnalogEventCount));
				ASSERT_THAT(IsTrue(Recorded().LastAnalogKey == EKeys::Gamepad_LeftX));
				ASSERT_THAT(IsTrue(Recorded().LastAnalogValue == 0.75f));
				ASSERT_THAT(AreEqual(ControllerUser, Recorded().LastAnalogUserIndex));

				ASSERT_THAT(AreEqual(1, Executor().ReleaseHeldInput().ReleasedCount));
				ASSERT_THAT(IsTrue(Recorded().LastAnalogValue == 0.0f));
			});
	}

	TEST_METHOD(AnalogInput_TimedHoldReturnsToRest)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				ASSERT_THAT(IsTrue(GetDefaultControllerUser() != INDEX_NONE));
				ASSERT_THAT(IsTrue(FocusRecorder()));
				ASSERT_THAT(IsTrue(StartAnalog(Analog(TEXT("Gamepad_LeftY"), -1.0f, 0.5), Result) != INDEX_NONE));
				ASSERT_THAT(IsTrue(Recorded().LastAnalogValue == -1.0f));
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]()
			{
				ASSERT_THAT(IsTrue(!Result->GetValue().WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().AnalogEventCount > 2));
				ASSERT_THAT(IsTrue(Recorded().LastAnalogValue == 0.0f));
				ASSERT_THAT(AreEqual(0, Executor().ReleaseHeldInput().ReleasedCount));
			});
	}

	TEST_METHOD(AnalogInput_NonAxisRefused)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		StartAnalog(Analog(TEXT("Gamepad_FaceButton_Bottom"), 1.0f, 0.0), Result);
		ASSERT_THAT(IsTrue(Result->IsSet() && Result->GetValue().WasRefused()));
		ASSERT_THAT(IsTrue(Result->GetValue().ErrorMessage.ToString().Contains(TEXT("1D axis"))));
	}

	// -- Touch ---------------------------------------------------------

	TEST_METHOD(TouchStartMoveEnd_RecordedOnFinger)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				constexpr int32 TouchIndex = 2;
				ASSERT_THAT(IsTrue(!Executor().TouchStart(TouchOn(TestPanel->InputRecorder, TouchIndex)).WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().TouchStartCount));
				ASSERT_THAT(AreEqual(TouchIndex, Recorded().LastTouchPointerIndex));

				const FVector2D MovedTo = ScreenPointIn(TestPanel->InputRecorder, 0.75, 0.5);
				ASSERT_THAT(IsTrue(!Executor().TouchMove(TouchAt(MovedTo, TouchIndex)).WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().TouchMoveCount));
				ASSERT_THAT(IsTrue(IsNearlyAt(Recorded().LastTouchPosition, MovedTo)));

				ASSERT_THAT(IsTrue(!Executor().TouchEnd(TouchEnd(TouchIndex)).WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().TouchEndCount));
				ASSERT_THAT(IsTrue(IsNearlyAt(Recorded().LastTouchPosition, MovedTo)));
			});
	}

	TEST_METHOD(TouchStart_ScreenPointHitsWidgetUnderIt)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(!Executor().TouchStart(TouchAt(ScreenPointIn(TestPanel->InputRecorder))).WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().TouchStartCount));
			});
	}

	TEST_METHOD(TouchStartEnd_ClicksButton)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				// SButton has no touch handlers, so the touch reaches its mouse press and holds it until the finger lifts.
				ASSERT_THAT(IsTrue(!Executor().TouchStart(TouchOn(TestPanel->Button)).WasRefused()));
				ASSERT_THAT(IsTrue(TestPanel->Button->IsPressed()));
				ASSERT_THAT(AreEqual(0, TestPanel->ButtonClickCount));

				ASSERT_THAT(IsTrue(!Executor().TouchEnd(TouchEnd()).WasRefused()));
				ASSERT_THAT(AreEqual(1, TestPanel->ButtonClickCount));
				ASSERT_THAT(IsTrue(!TestPanel->Button->IsPressed()));
			});
	}

	TEST_METHOD(TouchStart_FingerAlreadyDownRefused)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(!Executor().TouchStart(TouchOn(TestPanel->InputRecorder)).WasRefused()));
				ASSERT_THAT(IsTrue(Executor().TouchStart(TouchOn(TestPanel->InputRecorder)).WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().TouchStartCount));
			});
	}

	TEST_METHOD(TouchStart_WhileMouseDownHoldsLeftRefused)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(!Executor().MouseDown(MouseDownOn(TestPanel->InputRecorder)).WasRefused()));
				ASSERT_THAT(IsTrue(Executor().TouchStart(TouchOn(TestPanel->InputRecorder, 1)).WasRefused()));
				ASSERT_THAT(AreEqual(0, Recorded().TouchStartCount));
			});
	}

	TEST_METHOD(TouchStart_IndexOutOfRangeRefused)
	{
		ASSERT_THAT(IsTrue(Executor().TouchStart(TouchOn(TestPanel->InputRecorder, -1)).WasRefused()));
		ASSERT_THAT(IsTrue(Executor().TouchStart(TouchOn(TestPanel->InputRecorder, ETouchIndex::CursorPointerIndex)).WasRefused()));
	}

	TEST_METHOD(TouchMoveAndEnd_WithoutStartRefused)
	{
		const FWidgetExecutorPointerResponse Moved = Executor().TouchMove(TouchAt(FVector2D(150.0, 150.0), 3));
		ASSERT_THAT(IsTrue(Moved.WasRefused()));
		ASSERT_THAT(IsTrue(Moved.ErrorMessage.ToString().Contains(TEXT("finger 3 is not down"))));

		const FWidgetExecutorPointerResponse Ended = Executor().TouchEnd(TouchEnd(3));
		ASSERT_THAT(IsTrue(Ended.WasRefused()));
		ASSERT_THAT(IsTrue(Ended.ErrorMessage.ToString().Contains(TEXT("finger 3 is not down"))));
	}

	TEST_METHOD(Click_DoubleClickSendsADoubleClickEvent)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorClickRequest Request;
				Request.Ref = RefOf(TestPanel->InputRecorder);
				Request.bDoubleClick = true;
				ASSERT_THAT(IsTrue(ClickNow(Request).Result == EWidgetExecutorInputResult::Handled));
				// As on hardware: a first press and release, then the double-click standing in for the second press.
				ASSERT_THAT(AreEqual(1, Recorded().MouseDoubleClickCount));
				ASSERT_THAT(AreEqual(1, Recorded().MouseButtonDownCount));
				ASSERT_THAT(AreEqual(2, Recorded().MouseButtonUpCount));
			});
	}

	TEST_METHOD(Click_RightButtonWithModifiersReachesTheWidget)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorClickRequest Request;
				Request.Ref = RefOf(TestPanel->InputRecorder);
				Request.Button = EWidgetExecutorMouseButton::Right;
				Request.Modifiers.bCtrl = true;
				Request.Modifiers.bShift = true;
				ASSERT_THAT(IsTrue(!ClickNow(Request).WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().MouseButtonDownCount));
				ASSERT_THAT(IsTrue(Recorded().LastMouseButtonDown == EKeys::RightMouseButton));
				ASSERT_THAT(IsTrue(Recorded().LastMouseButtonUp == EKeys::RightMouseButton));

				const FModifierKeysState& Modifiers = Recorded().LastMouseButtonDownModifiers;
				ASSERT_THAT(IsTrue(Modifiers.IsControlDown() && Modifiers.IsShiftDown() && !Modifiers.IsAltDown()));
			});
	}

	TEST_METHOD(Click_TouchSendsATouchNotAMouseClick)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorClickRequest Request;
				Request.Ref = RefOf(TestPanel->InputRecorder);
				Request.bTouch = true;
				ASSERT_THAT(IsTrue(!ClickNow(Request).WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().TouchStartCount));
				ASSERT_THAT(AreEqual(1, Recorded().TouchEndCount));
				ASSERT_THAT(AreEqual(0, Recorded().MouseButtonDownCount));
			});
	}

	TEST_METHOD(ClickAndDrag_TouchWhileLeftButtonHeldRefused)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				// A finger lifts the left button with it, which would end the hold without the tracker knowing.
				ASSERT_THAT(IsTrue(!Executor().MouseDown(MouseDownOn(TestPanel->InputRecorder)).WasRefused()));

				FWidgetExecutorClickRequest Tap;
				Tap.Ref = RefOf(TestPanel->Button);
				Tap.bTouch = true;
				const FWidgetExecutorPointerResponse TapResponse = ClickNow(Tap);
				ASSERT_THAT(IsTrue(TapResponse.WasRefused()));
				ASSERT_THAT(IsTrue(TapResponse.ErrorMessage.ToString().Contains(TEXT("is already held"))));

				FWidgetExecutorDragRequest Swipe;
				Swipe.StartRef = RefOf(TestPanel->Button);
				Swipe.MoveBy.X = 20.0;
				Swipe.bTouch = true;
				const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> SwipeResult = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();
				ASSERT_THAT(AreEqual(INDEX_NONE, StartDrag(Swipe, SwipeResult)));
				ASSERT_THAT(IsTrue(SwipeResult->IsSet() && SwipeResult->GetValue().WasRefused()));

				// The hold is intact, so the sweep still finds and releases it.
				ASSERT_THAT(AreEqual(0, TestPanel->ButtonClickCount));
				ASSERT_THAT(AreEqual(1, Executor().ReleaseHeldInput().ReleasedCount));
				ASSERT_THAT(AreEqual(1, Recorded().MouseButtonUpCount));
			});
	}

	TEST_METHOD(Drag_DropsOnTheTargetWidget)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> Result = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				TestPanel->InputRecorder->bStartsDragDrop = true;

				FWidgetExecutorDragRequest Request;
				Request.StartRef = RefOf(TestPanel->InputRecorder);
				Request.EndRef = RefOf(TestPanel->DropRecorder);
				ASSERT_THAT(IsTrue(StartDrag(Request, Result) != INDEX_NONE));
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]()
			{
				const FWidgetExecutorPointerResponse& Response = Result->GetValue();
				ASSERT_THAT(IsTrue(Response.Result == EWidgetExecutorInputResult::Handled));
				ASSERT_THAT(AreEqual(1, Recorded().DragDetectedCount));

				const FWERecordedInput& Dropped = TestPanel->DropRecorder->GetRecorded();
				ASSERT_THAT(IsTrue(Dropped.DragOverCount > 0));
				ASSERT_THAT(AreEqual(1, Dropped.DropCount));
				ASSERT_THAT(IsTrue(IsNearlyAt(Response.ScreenPosition, ScreenPointIn(TestPanel->DropRecorder))));
				ASSERT_THAT(IsTrue(ResolveTarget(Response.Handler) == TestPanel->DropRecorder));
			});
	}

	TEST_METHOD(Drag_DurationsTimeThePressTheTravelAndTheRelease)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> Result = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();
		const TSharedRef<double> StartTime = MakeShared<double>(0.0);
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result, StartTime]()
			{
				TestPanel->InputRecorder->bStartsDragDrop = true;

				FWidgetExecutorDragRequest Request;
				Request.StartRef = RefOf(TestPanel->InputRecorder);
				Request.EndRef = RefOf(TestPanel->DropRecorder);
				Request.PressDurationSeconds = 0.15;
				Request.TravelDurationSeconds = 0.2;
				Request.ReleaseDurationSeconds = 0.15;
				*StartTime = FPlatformTime::Seconds();
				ASSERT_THAT(IsTrue(StartDrag(Request, Result) != INDEX_NONE));

				// Held in place first: the press is in, and no move follows it on the next frame.
				FSlateApplication::Get().Tick();
				ASSERT_THAT(AreEqual(1, Recorded().MouseButtonDownCount));
				ASSERT_THAT(AreEqual(0, Recorded().DragDetectedCount));
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result, StartTime]()
			{
				const FWidgetExecutorPointerResponse& Response = Result->GetValue();
				ASSERT_THAT(IsTrue(Response.Result == EWidgetExecutorInputResult::Handled));
				ASSERT_THAT(IsTrue(FPlatformTime::Seconds() - *StartTime >= 0.5));
				ASSERT_THAT(IsTrue(Response.ElapsedFrames > 2));
				ASSERT_THAT(AreEqual(1, Recorded().DragDetectedCount));

				const FWERecordedInput& Dropped = TestPanel->DropRecorder->GetRecorded();
				ASSERT_THAT(IsTrue(Dropped.DragOverCount > 0));
				ASSERT_THAT(AreEqual(1, Dropped.DropCount));
				ASSERT_THAT(IsTrue(IsNearlyAt(Response.ScreenPosition, ScreenPointIn(TestPanel->DropRecorder))));
			});
	}

	TEST_METHOD(Drag_DurationOutOfRangeRefused)
	{
		FWidgetExecutorDragRequest Request;
		Request.StartRef = RefOf(TestPanel->InputRecorder);
		Request.MoveBy.X = 40.0;
		const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> Result = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();

		Request.PressDurationSeconds = -1.0;
		ASSERT_THAT(AreEqual(INDEX_NONE, StartDrag(Request, Result)));
		ASSERT_THAT(IsTrue(Result->IsSet() && Result->GetValue().WasRefused()));

		Request.PressDurationSeconds = 0.0;
		Request.TravelDurationSeconds = 61.0;
		Result->Reset();
		ASSERT_THAT(AreEqual(INDEX_NONE, StartDrag(Request, Result)));
		ASSERT_THAT(IsTrue(Result->IsSet() && Result->GetValue().WasRefused()));

		Request.TravelDurationSeconds = 0.0;
		Request.ReleaseDurationSeconds = 61.0;
		Result->Reset();
		ASSERT_THAT(AreEqual(INDEX_NONE, StartDrag(Request, Result)));
		ASSERT_THAT(IsTrue(Result->IsSet() && Result->GetValue().WasRefused()));
		ASSERT_THAT(IsTrue(Result->GetValue().ErrorMessage.ToString().Contains(TEXT("ReleaseDurationSeconds 61 is out of range"))));
	}

	TEST_METHOD(Click_RowScrolledOutOfViewRefused)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorClickRequest Request;
				Request.Ref = RefOf(TestPanel->LastRow);
				const FWidgetExecutorPointerResponse Response = ClickNow(Request);
				ASSERT_THAT(IsTrue(Response.WasRefused()));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("scrolled out of view"))));

				// The first row is in view, so the refusal is about the row and not the scroll box.
				Request.Ref = RefOf(TestPanel->FirstRow);
				ASSERT_THAT(IsTrue(!ClickNow(Request).WasRefused()));
			});
	}

	TEST_METHOD(Click_WhileAnotherWidgetHoldsADifferentButtonRefused)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				// The recorder captures on press. Slate would route a left click anywhere to it while the right button is down.
				ASSERT_THAT(IsTrue(!Executor().MouseDown(MouseDownOn(TestPanel->InputRecorder, EWidgetExecutorMouseButton::Right)).WasRefused()));

				FWidgetExecutorClickRequest Request;
				Request.Ref = RefOf(TestPanel->Button);
				const FWidgetExecutorPointerResponse Response = ClickNow(Request);
				ASSERT_THAT(IsTrue(Response.WasRefused()));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("holds the pointer while a mouse button is down"))));
				ASSERT_THAT(AreEqual(0, TestPanel->ButtonClickCount));
				ASSERT_THAT(AreEqual(1, Recorded().MouseButtonDownCount));

				ASSERT_THAT(IsTrue(!Executor().MouseUp(MouseUp(EWidgetExecutorMouseButton::Right)).WasRefused()));
				ASSERT_THAT(IsTrue(ClickNow(Request).Result == EWidgetExecutorInputResult::Handled));
				ASSERT_THAT(AreEqual(1, TestPanel->ButtonClickCount));
			});
	}

	TEST_METHOD(MouseDownAndClick_AfterATouchTapOnTheSameButtonStillClick)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				// The cursor rests on the button, as after any earlier action there.
				FWidgetExecutorHoverRequest Hover;
				Hover.Ref = RefOf(TestPanel->Button);
				ASSERT_THAT(IsTrue(!Executor().Hover(Hover).WasRefused()));

				// A finger lifting from the button clears its hovered flag, though the cursor never left.
				FWidgetExecutorClickRequest Tap;
				Tap.Ref = RefOf(TestPanel->Button);
				Tap.bTouch = true;
				ASSERT_THAT(IsTrue(!ClickNow(Tap).WasRefused()));
				ASSERT_THAT(AreEqual(1, TestPanel->ButtonClickCount));

				// A button only clicks on release while hovered, so the press must have hovered it again.
				ASSERT_THAT(IsTrue(!Executor().MouseDown(MouseDownOn(TestPanel->Button)).WasRefused()));
				ASSERT_THAT(IsTrue(TestPanel->Button->IsHovered()));
				ASSERT_THAT(IsTrue(!Executor().MouseUp(MouseUp()).WasRefused()));
				ASSERT_THAT(AreEqual(2, TestPanel->ButtonClickCount));

				ASSERT_THAT(IsTrue(!ClickNow(Tap).WasRefused()));
				FWidgetExecutorClickRequest Click;
				Click.Ref = RefOf(TestPanel->Button);
				ASSERT_THAT(IsTrue(ClickNow(Click).Result == EWidgetExecutorInputResult::Handled));
				ASSERT_THAT(AreEqual(4, TestPanel->ButtonClickCount));
			});
	}

	TEST_METHOD(GetInputState_ListsHeldKeysAxesAndFocus)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> TimedHold = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> SecondTimedHold = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, TimedHold]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				const FWidgetExecutorInputStateResponse Idle = Executor().GetInputState();
				ASSERT_THAT(IsTrue(Idle.bSuccess && !Idle.bHoldsInput));
				ASSERT_THAT(IsTrue(Idle.Keys.IsEmpty() && Idle.Axes.IsEmpty() && Idle.Touches.IsEmpty()));
				ASSERT_THAT(AreEqual(0, Idle.PendingActionCount));
				ASSERT_THAT(IsTrue(Idle.SecondsUntilAutoRelease == 0.0));

				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("LeftShift"))).WasRefused()));
				ASSERT_THAT(IsTrue(!Executor().KeyDown(KeySpec(TEXT("Gamepad_FaceButton_Bottom"))).WasRefused()));
				const TSharedRef<TOptional<FWidgetExecutorInputResponse>> LeftAxis = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
				ASSERT_THAT(AreEqual(INDEX_NONE, StartAnalog(Analog(TEXT("Gamepad_LeftX"), 0.5f, 0.0), LeftAxis)));
				ASSERT_THAT(IsTrue(StartAnalog(Analog(TEXT("Gamepad_LeftY"), -1.0f, 30.0), TimedHold) != INDEX_NONE));

				const FWidgetExecutorInputStateResponse State = Executor().GetInputState();
				ASSERT_THAT(IsTrue(State.bSuccess && State.bHoldsInput));
				ASSERT_THAT(IsTrue(State.SecondsUntilAutoRelease > 0.0));
				ASSERT_THAT(AreEqual(1, State.PendingActionCount));

				// In press order, each telling keyboard from gamepad.
				ASSERT_THAT(AreEqual(2, State.Keys.Num()));
				ASSERT_THAT(AreEqual(FString(TEXT("LeftShift")), State.Keys[0].Key));
				ASSERT_THAT(IsTrue(!State.Keys[0].bGamepad));
				ASSERT_THAT(AreEqual(FSlateApplication::Get().GetUserIndexForKeyboard(), State.Keys[0].UserIndex));
				ASSERT_THAT(AreEqual(FString(TEXT("Gamepad_FaceButton_Bottom")), State.Keys[1].Key));
				ASSERT_THAT(IsTrue(State.Keys[1].bGamepad));

				// The axis left at a value has no end, the timed one counts down.
				ASSERT_THAT(AreEqual(2, State.Axes.Num()));
				ASSERT_THAT(AreEqual(FString(TEXT("Gamepad_LeftX")), State.Axes[0].Key));
				ASSERT_THAT(IsTrue(State.Axes[0].Value == 0.5f && State.Axes[0].SecondsRemaining == 0.0));
				ASSERT_THAT(AreEqual(FString(TEXT("Gamepad_LeftY")), State.Axes[1].Key));
				ASSERT_THAT(IsTrue(State.Axes[1].Value == -1.0f && State.Axes[1].SecondsRemaining > 20.0));

				const FWidgetExecutorUserFocus* KeyboardFocus = State.Users.FindByPredicate([](const FWidgetExecutorUserFocus& Focus)
				{
					return Focus.UserIndex == FSlateApplication::Get().GetUserIndexForKeyboard();
				});
				ASSERT_THAT(IsTrue(KeyboardFocus != nullptr));
				CA_ASSUME(KeyboardFocus != nullptr);
				ASSERT_THAT(IsTrue(ResolveTarget(KeyboardFocus->FocusedWidget) == TestPanel->InputRecorder));

				// Reading the state changes nothing: everything is still there to release.
				ASSERT_THAT(AreEqual(4, Executor().ReleaseHeldInput().ReleasedCount));
				const FWidgetExecutorInputStateResponse Released = Executor().GetInputState();
				ASSERT_THAT(IsTrue(!Released.bHoldsInput && Released.Keys.IsEmpty() && Released.Axes.IsEmpty()));
			})
			.Until([TimedHold]() { return TimedHold->IsSet(); })
			.Then([this, SecondTimedHold]()
			{
				ASSERT_THAT(AreEqual(0, Executor().GetInputState().PendingActionCount));

				// A timed hold alone counts as held, since ReleaseHeldInput releases it, though the watchdog leaves it to end by itself.
				ASSERT_THAT(IsTrue(StartAnalog(Analog(TEXT("Gamepad_LeftY"), 1.0f, 30.0), SecondTimedHold) != INDEX_NONE));
				const FWidgetExecutorInputStateResponse State = Executor().GetInputState();
				ASSERT_THAT(IsTrue(State.bHoldsInput));
				ASSERT_THAT(IsTrue(State.SecondsUntilAutoRelease == 0.0));
				ASSERT_THAT(AreEqual(1, Executor().ReleaseHeldInput().ReleasedCount));
				ASSERT_THAT(IsTrue(!Executor().GetInputState().bHoldsInput));
			})
			.Until([SecondTimedHold]() { return SecondTimedHold->IsSet(); });
	}

	TEST_METHOD(GetInputState_ListsMouseButtonsCaptorAndFingers)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(Executor().GetInputState().MouseButtons.IsEmpty()));

				// The recorder captures the pointer on press.
				ASSERT_THAT(IsTrue(!Executor().MouseDown(MouseDownOn(TestPanel->InputRecorder, EWidgetExecutorMouseButton::Right)).WasRefused()));
				constexpr int32 TouchIndex = 2;
				ASSERT_THAT(IsTrue(!Executor().TouchStart(TouchOn(TestPanel->DropRecorder, TouchIndex)).WasRefused()));

				const FWidgetExecutorInputStateResponse State = Executor().GetInputState();
				ASSERT_THAT(IsTrue(State.bSuccess && State.bHoldsInput));

				const FWidgetExecutorHeldMouseButton* Right = State.MouseButtons.FindByPredicate([](const FWidgetExecutorHeldMouseButton& Held)
				{
					return Held.Button == EWidgetExecutorMouseButton::Right;
				});
				ASSERT_THAT(IsTrue(Right != nullptr));
				CA_ASSUME(Right != nullptr);
				ASSERT_THAT(IsTrue(Right->bHeldByMouseDown));
				ASSERT_THAT(IsTrue(ResolveTarget(State.MouseCaptor) == TestPanel->InputRecorder));

				ASSERT_THAT(AreEqual(1, State.Touches.Num()));
				ASSERT_THAT(AreEqual(TouchIndex, State.Touches[0].TouchIndex));
				ASSERT_THAT(IsTrue(IsNearlyAt(State.Touches[0].ScreenPosition, ScreenPointIn(TestPanel->DropRecorder))));

				Executor().ReleaseHeldInput();
				const FWidgetExecutorInputStateResponse Released = Executor().GetInputState();
				ASSERT_THAT(IsTrue(!Released.bHoldsInput && Released.Touches.IsEmpty()));
				ASSERT_THAT(IsTrue(Released.MouseCaptor.Type == EWidgetExecutorInputRecipientType::None));
			});
	}

	TEST_METHOD(PressKey_ModifierKeyReportsItselfDown)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				ASSERT_THAT(IsTrue(!PressKeyNow(PressKeySpec(TEXT("LeftShift"))).WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastKeyDown == EKeys::LeftShift));
				ASSERT_THAT(IsTrue(Recorded().LastKeyDownModifiers.IsLeftShiftDown()));
				ASSERT_THAT(IsTrue(!Recorded().LastKeyUpModifiers.IsShiftDown()));
				ASSERT_THAT(AreEqual(0, Executor().ReleaseHeldInput().ReleasedCount));

				// A prefix holds the left key only: both sides at once would read as AltGr for Ctrl+Alt.
				ASSERT_THAT(IsTrue(!PressKeyNow(PressKeySpec(TEXT("Ctrl+Alt+A"))).WasRefused()));
				const FModifierKeysState& Modifiers = Recorded().LastKeyDownModifiers;
				ASSERT_THAT(IsTrue(Modifiers.IsLeftControlDown() && Modifiers.IsLeftAltDown()));
				ASSERT_THAT(IsTrue(!Modifiers.IsRightControlDown() && !Modifiers.IsRightAltDown()));
			});
	}

	TEST_METHOD(Click_UnderADisabledAncestorRefused)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorClickRequest Request;
				Request.Ref = RefOf(TestPanel->ButtonInDisabledBox);
				const FWidgetExecutorPointerResponse Response = ClickNow(Request);
				ASSERT_THAT(IsTrue(Response.WasRefused()));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("is disabled, so nothing inside it can receive input"))));
			});
	}

	TEST_METHOD(HitTestAndClick_HalfCoveredWidgetReachedOnItsFreeHalf)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorHitTestRequest HitTest;
				HitTest.Ref = RefOf(TestPanel->HalfCoveredButton);
				HitTest.Grid = 4;
				const FWidgetExecutorHitTestResponse Lattice = Executor().HitTest(HitTest);
				ASSERT_THAT(IsTrue(Lattice.bSuccess && !Lattice.bReached));
				ASSERT_THAT(AreEqual(16, Lattice.Samples));
				ASSERT_THAT(AreEqual(8, Lattice.ReachedSamples));
				ASSERT_THAT(IsTrue(Lattice.MissReason.ToString().Contains(TEXT("belongs to SButton"))));

				FWidgetExecutorClickRequest Click;
				Click.Ref = HitTest.Ref;
				Click.Position.X = 0.75f;
				const FWidgetExecutorPointerResponse Covered = ClickNow(Click);
				ASSERT_THAT(IsTrue(Covered.WasRefused()));
				ASSERT_THAT(IsTrue(Covered.ErrorMessage.ToString().Contains(TEXT("belongs to SButton"))));

				Click.Position.X = 0.25f;
				ASSERT_THAT(IsTrue(ClickNow(Click).Result == EWidgetExecutorInputResult::Handled));
			});
	}

	TEST_METHOD(HitTest_PositionValidatedOnlyForASingleSample)
	{
		FWidgetExecutorHitTestRequest Request;
		Request.Ref = RefOf(TestPanel->Button);
		Request.Position.X = 2.0f;
		const FWidgetExecutorHitTestResponse Single = Executor().HitTest(Request);
		ASSERT_THAT(IsTrue(!Single.bSuccess));
		ASSERT_THAT(IsTrue(Single.ErrorMessage.ToString().Contains(TEXT("Position (2, 0.5) must be in [0, 1]"))));

		Request.Grid = 4;
		ASSERT_THAT(IsTrue(Executor().HitTest(Request).bSuccess));

		// A bad ref is reported before a bad position, as the other tools do.
		Request.Grid = 1;
		Request.Ref = "nonexistent";
		ASSERT_THAT(IsTrue(Executor().HitTest(Request).ErrorMessage.ToString().Contains(TEXT("could not resolve ref"))));
	}

	TEST_METHOD(Click_NotANumberPositionRefused)
	{
		FWidgetExecutorClickRequest Request;
		Request.Ref = RefOf(TestPanel->Button);
		Request.Position.Y = std::numeric_limits<float>::quiet_NaN();
		const FWidgetExecutorPointerResponse Response = ClickNow(Request);
		ASSERT_THAT(IsTrue(Response.WasRefused()));
		ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("must be in [0, 1]"))));
	}

	TEST_METHOD(Click_WithoutPaintingRefusedForLackOfGeometry)
	{
		if (FApp::CanEverRender())
		{
			TestRunner->AddInfo(TEXT("Skipped: covers a process that does not paint (-nullrhi)."));
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorClickRequest Click;
				Click.Ref = RefOf(TestPanel->Button);
				const FWidgetExecutorPointerResponse Response = ClickNow(Click);
				ASSERT_THAT(IsTrue(Response.WasRefused()));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("has no arranged size"))));
				ASSERT_THAT(AreEqual(0, TestPanel->ButtonClickCount));

				FWidgetExecutorHitTestRequest HitTest;
				HitTest.Ref = Click.Ref;
				const FWidgetExecutorHitTestResponse Miss = Executor().HitTest(HitTest);
				ASSERT_THAT(IsTrue(Miss.bSuccess && !Miss.bReached));
				ASSERT_THAT(IsTrue(Miss.MissReason.ToString().Contains(TEXT("has no arranged size"))));
			});
	}

	TEST_METHOD(Click_WhileAnotherWidgetHoldsCaptureReachesItsTarget)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				// As a game viewport does: it holds capture, yet a click on a widget must hit-test and reach that widget.
				FSlateApplication& SlateApp = FSlateApplication::Get();
				const TSharedPtr<FSlateUser> CursorUser = SlateApp.GetCursorUser();
				ASSERT_THAT(IsTrue(CursorUser.IsValid()));
				FWidgetPath RecorderPath;
				ASSERT_THAT(IsTrue(SlateApp.FindPathToWidget(TestPanel->InputRecorder.ToSharedRef(), RecorderPath)));
				ASSERT_THAT(IsTrue(CursorUser->SetCursorCaptor(TestPanel->InputRecorder.ToSharedRef(), RecorderPath)));
				ON_SCOPE_EXIT
				{
					CursorUser->ReleaseCursorCapture();
				};

				FWidgetExecutorClickRequest Request;
				Request.Ref = RefOf(TestPanel->Button);
				ASSERT_THAT(IsTrue(ClickNow(Request).Result == EWidgetExecutorInputResult::Handled));
				ASSERT_THAT(AreEqual(1, TestPanel->ButtonClickCount));
				ASSERT_THAT(AreEqual(0, Recorded().MouseButtonDownCount));
				ASSERT_THAT(IsTrue(CursorUser->GetCursorCaptor() == TestPanel->InputRecorder));
			});
	}

	TEST_METHOD(ClickAndDrag_RefusedWhileAnotherWidgetHoldsCaptureReleaseNothing)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FSlateApplication& SlateApp = FSlateApplication::Get();
				const TSharedPtr<FSlateUser> CursorUser = SlateApp.GetCursorUser();
				ASSERT_THAT(IsTrue(CursorUser.IsValid()));
				FWidgetPath RecorderPath;
				ASSERT_THAT(IsTrue(SlateApp.FindPathToWidget(TestPanel->InputRecorder.ToSharedRef(), RecorderPath)));
				ASSERT_THAT(IsTrue(CursorUser->SetCursorCaptor(TestPanel->InputRecorder.ToSharedRef(), RecorderPath)));
				ON_SCOPE_EXIT
				{
					CursorUser->ReleaseCursorCapture();
				};

				// The captor is told when capture is taken from it, even when it is handed back at once.
				FWidgetExecutorClickRequest Reachable;
				Reachable.Ref = RefOf(TestPanel->Button);
				ASSERT_THAT(IsTrue(!ClickNow(Reachable).WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().MouseCaptureLostCount));
				ASSERT_THAT(IsTrue(CursorUser->GetCursorCaptor() == TestPanel->InputRecorder));

				// A refused click takes nothing from it.
				FWidgetExecutorClickRequest Unreachable;
				Unreachable.Ref = RefOf(TestPanel->ButtonInDisabledBox);
				ASSERT_THAT(IsTrue(ClickNow(Unreachable).WasRefused()));
				ASSERT_THAT(AreEqual(1, Recorded().MouseCaptureLostCount));

				// Nor does a drag refused for its drop target, which is checked before the pointer session starts.
				TestPanel->DropRecorder->SetVisibility(EVisibility::Hidden);
				SlateApp.Tick();
				FWidgetExecutorDragRequest Drag;
				Drag.StartRef = RefOf(TestPanel->Button);
				Drag.EndRef = RefOf(TestPanel->DropRecorder);
				const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> Result = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();
				ASSERT_THAT(AreEqual(INDEX_NONE, StartDrag(Drag, Result)));
				ASSERT_THAT(IsTrue(Result->IsSet() && Result->GetValue().WasRefused()));
				ASSERT_THAT(IsTrue(Result->GetValue().ErrorMessage.ToString().Contains(TEXT("target unreachable"))));
				ASSERT_THAT(AreEqual(1, Recorded().MouseCaptureLostCount));
				ASSERT_THAT(IsTrue(CursorUser->GetCursorCaptor() == TestPanel->InputRecorder));
				ASSERT_THAT(AreEqual(1, TestPanel->ButtonClickCount));
			});
	}

	TEST_METHOD(Click_PressAndReleaseOnSeparateFrames)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> Result = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				FWidgetExecutorClickRequest Request;
				Request.Ref = RefOf(TestPanel->InputRecorder);
				ASSERT_THAT(IsTrue(StartClick(Request, Result) != INDEX_NONE));

				// The press goes out with the call, and the button is down until the next frame.
				ASSERT_THAT(AreEqual(1, Recorded().MouseButtonDownCount));
				ASSERT_THAT(AreEqual(0, Recorded().MouseButtonUpCount));
				ASSERT_THAT(IsTrue(FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton)));
				ASSERT_THAT(IsTrue(!Result->IsSet()));

				FSlateApplication::Get().Tick();
				ASSERT_THAT(AreEqual(1, Recorded().MouseButtonUpCount));
				ASSERT_THAT(IsTrue(FSlateApplication::Get().GetPressedMouseButtons().IsEmpty()));
				ASSERT_THAT(IsTrue(Result->IsSet() && !Result->GetValue().WasRefused()));
				ASSERT_THAT(AreEqual(1, Result->GetValue().ElapsedFrames));

				// A double-click is a press, a release, the double-click press and its release, each on its own frame.
				FWidgetExecutorClickRequest DoubleClick = Request;
				DoubleClick.bDoubleClick = true;
				const FWidgetExecutorPointerResponse Doubled = ClickNow(DoubleClick);
				ASSERT_THAT(IsTrue(!Doubled.WasRefused()));
				ASSERT_THAT(AreEqual(3, Doubled.ElapsedFrames));
			});
	}

	TEST_METHOD(Click_DurationHoldsTheButton)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> Result = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();
		const TSharedRef<double> StartTime = MakeShared<double>(0.0);
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result, StartTime]()
			{
				FWidgetExecutorClickRequest Request;
				Request.Ref = RefOf(TestPanel->InputRecorder);
				Request.DurationSeconds = 0.2;
				*StartTime = FPlatformTime::Seconds();
				ASSERT_THAT(IsTrue(StartClick(Request, Result) != INDEX_NONE));
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result, StartTime]()
			{
				ASSERT_THAT(IsTrue(!Result->GetValue().WasRefused()));
				ASSERT_THAT(IsTrue(FPlatformTime::Seconds() - *StartTime >= 0.2));
				ASSERT_THAT(AreEqual(1, Recorded().MouseButtonDownCount));
				ASSERT_THAT(AreEqual(1, Recorded().MouseButtonUpCount));
			});
	}

	TEST_METHOD(Click_CancelledWhileHeldReleasesTheButton)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> Result = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				FWidgetExecutorClickRequest Request;
				Request.Ref = RefOf(TestPanel->InputRecorder);
				Request.DurationSeconds = 30.0;
				const int32 ClickId = StartClick(Request, Result);
				ASSERT_THAT(IsTrue(ClickId != INDEX_NONE));
				FSlateApplication::Get().Tick();
				ASSERT_THAT(AreEqual(0, Recorded().MouseButtonUpCount));

				Executor().CancelClick(ClickId);
				ASSERT_THAT(AreEqual(1, Recorded().MouseButtonUpCount));
				ASSERT_THAT(IsTrue(FSlateApplication::Get().GetPressedMouseButtons().IsEmpty()));
				ASSERT_THAT(IsTrue(!Result->IsSet()));
			});
	}

	TEST_METHOD(Click_DurationOutOfRangeRefused)
	{
		FWidgetExecutorClickRequest Request;
		Request.Ref = RefOf(TestPanel->InputRecorder);
		Request.DurationSeconds = -1.0;
		ASSERT_THAT(IsTrue(ClickNow(Request).WasRefused()));
		Request.DurationSeconds = 61.0;
		const FWidgetExecutorPointerResponse Refused = ClickNow(Request);
		ASSERT_THAT(IsTrue(Refused.WasRefused()));
		ASSERT_THAT(AreEqual(0, Refused.ElapsedFrames));
	}

	TEST_METHOD(ClickAndHover_OnlyHoverMovesTheCursor)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FSlateApplication& SlateApp = FSlateApplication::Get();
				const FVector2D CursorBefore = SlateApp.GetCursorPos();

				FWidgetExecutorClickRequest Click;
				Click.Ref = RefOf(TestPanel->Button);
				ASSERT_THAT(IsTrue(!ClickNow(Click).WasRefused()));

				// Mac hit-tests the window under the real cursor, so a click moves it there too.
				if (!PLATFORM_MAC)
				{
					ASSERT_THAT(IsTrue(IsNearlyAt(SlateApp.GetCursorPos(), CursorBefore)));
				}

				FWidgetExecutorHoverRequest Hover;
				Hover.Ref = RefOf(TestPanel->InputRecorder);
				ASSERT_THAT(IsTrue(!Executor().Hover(Hover).WasRefused()));
				ASSERT_THAT(IsTrue(IsNearlyAt(SlateApp.GetCursorPos(), ScreenPointIn(TestPanel->InputRecorder))));
			});
	}

	TEST_METHOD(Type_AsSecondUserFocusesAndTypesForThatUser)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				// The keyboard's user focuses elsewhere, so the recorder only gets the text when the second user focused it.
				LatentSecondUser = MakeUnique<FScopedSlateUser>(SecondaryUserIndex);
				FSlateApplication::Get().SetKeyboardFocus(TestPanel->Button);

				FWidgetExecutorTypeRequest Request;
				Request.Ref = RefOf(TestPanel->InputRecorder);
				Request.Text = TEXT("ab");
				Request.UserIndex = SecondaryUserIndex;
				Executor().StartType(Request,
					UWidgetExecutorSubsystem::FOnInputResolved::CreateLambda([Result](const FWidgetExecutorInputResponse& Response)
					{
						*Result = Response;
					}));
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]()
			{
				ASSERT_THAT(IsTrue(Result->GetValue().Result == EWidgetExecutorInputResult::Handled));
				ASSERT_THAT(AreEqual(2, Recorded().CharCount));
				ASSERT_THAT(AreEqual(SecondaryUserIndex, Recorded().LastCharUserIndex));
				ASSERT_THAT(IsTrue(FSlateApplication::Get().GetUserFocusedWidget(SecondaryUserIndex) == TestPanel->InputRecorder));
			});
	}

	TEST_METHOD(Focus_UnknownUserRefused)
	{
		const int32 UnusedUser = FindUnusedSlateUserIndex();
		const FWidgetExecutorResponseBase Response = Executor().Focus(FocusOnRecorder(UnusedUser));
		ASSERT_THAT(IsTrue(!Response.bSuccess));
		ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(FString::Printf(TEXT("there is no Slate user %d"), UnusedUser))));
	}

	TEST_METHOD(AnalogInput_NotANumberValueRefused)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		ASSERT_THAT(AreEqual(INDEX_NONE, StartAnalog(Analog(TEXT("Gamepad_LeftX"), std::numeric_limits<float>::quiet_NaN(), 0.0), Result)));
		ASSERT_THAT(IsTrue(Result->IsSet() && Result->GetValue().WasRefused()));
		ASSERT_THAT(IsTrue(Result->GetValue().ErrorMessage.ToString().Contains(TEXT("Value must be a finite number"))));
	}

	TEST_METHOD(AnalogInput_NewValueEndsTheTimedHoldOnThatAxis)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Held = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Replaced = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Held, Replaced]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				ASSERT_THAT(IsTrue(StartAnalog(Analog(TEXT("Gamepad_LeftX"), 1.0f, 30.0), Held) != INDEX_NONE));

				// The axis is left at the new value, which the first hold must not overwrite on the next frame.
				ASSERT_THAT(AreEqual(INDEX_NONE, StartAnalog(Analog(TEXT("Gamepad_LeftX"), 0.5f, 0.0), Replaced)));
				ASSERT_THAT(IsTrue(Replaced->IsSet() && !Replaced->GetValue().WasRefused()));
			})
			.Until([Held]() { return Held->IsSet(); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(Recorded().LastAnalogValue == 0.5f));
				ASSERT_THAT(AreEqual(1, Executor().ReleaseHeldInput().ReleasedCount));
				ASSERT_THAT(IsTrue(Recorded().LastAnalogValue == 0.0f));
			});
	}

	TEST_METHOD(MouseMoveTouchStartAndMouseDown_NotANumberScreenPointRefused)
	{
		FWidgetExecutorMouseMoveRequest Move;
		Move.ScreenPosition.X = std::numeric_limits<double>::quiet_NaN();
		const FWidgetExecutorPointerResponse Moved = Executor().MouseMove(Move);
		ASSERT_THAT(IsTrue(Moved.WasRefused()));
		ASSERT_THAT(IsTrue(Moved.ErrorMessage.ToString().Contains(TEXT("ScreenPosition must be finite numbers"))));

		FWidgetExecutorTouchRequest Touch;
		Touch.ScreenPosition.Y = std::numeric_limits<double>::infinity();
		ASSERT_THAT(IsTrue(Executor().TouchStart(Touch).WasRefused()));

		FWidgetExecutorMouseDownRequest Press;
		Press.ScreenPosition.X = std::numeric_limits<double>::quiet_NaN();
		ASSERT_THAT(IsTrue(Executor().MouseDown(Press).WasRefused()));
		ASSERT_THAT(IsTrue(FSlateApplication::Get().GetPressedMouseButtons().IsEmpty()));
	}

	TEST_METHOD(TouchStart_OffEveryWindowRefusedAndLeavesTheCursor)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				const FVector2D CursorBefore = FSlateApplication::Get().GetCursorPos();
				const FWidgetExecutorPointerResponse Response = Executor().TouchStart(TouchAt(FVector2D(-20000.0, -20000.0)));
				ASSERT_THAT(IsTrue(Response.WasRefused()));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("is not on any window"))));
				ASSERT_THAT(IsTrue(IsNearlyAt(FSlateApplication::Get().GetCursorPos(), CursorBefore)));
			});
	}

	TEST_METHOD(Drag_NotANumberOffsetRefused)
	{
		FWidgetExecutorDragRequest Request;
		Request.StartRef = RefOf(TestPanel->InputRecorder);
		Request.MoveBy.X = std::numeric_limits<double>::quiet_NaN();
		const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> Result = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();
		ASSERT_THAT(AreEqual(INDEX_NONE, StartDrag(Request, Result)));
		ASSERT_THAT(IsTrue(Result->IsSet() && Result->GetValue().WasRefused()));
		ASSERT_THAT(IsTrue(Result->GetValue().ErrorMessage.ToString().Contains(TEXT("must be finite numbers"))));
	}

	TEST_METHOD(ReleaseHeldInput_EndsATimedAnalogHold)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));
				ASSERT_THAT(IsTrue(StartAnalog(Analog(TEXT("Gamepad_LeftX"), 1.0f, 30.0), Result) != INDEX_NONE));
				ASSERT_THAT(IsTrue(Recorded().LastAnalogValue == 1.0f));

				ASSERT_THAT(AreEqual(1, Executor().ReleaseHeldInput().ReleasedCount));
				ASSERT_THAT(IsTrue(Recorded().LastAnalogValue == 0.0f));
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]()
			{
				// Long before its 30 seconds: the release ended the hold, which then resolved without sending more.
				ASSERT_THAT(IsTrue(!Result->GetValue().WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastAnalogValue == 0.0f));
			});
	}

	TEST_METHOD(AnalogInput_SlateTickedWhileHandlingKeepsEveryHold)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> FirstResult = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> SecondResult = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, FirstResult, SecondResult]()
			{
				ASSERT_THAT(IsTrue(FocusRecorder()));

				// As a handler opening a modal window does: Slate's post-tick event fires while a hold's own step is running.
				const TSharedRef<bool> bInsideNestedTick = MakeShared<bool>(false);
				TestPanel->InputRecorder->OnAnalog = [bInsideNestedTick]()
				{
					if (!*bInsideNestedTick)
					{
						TGuardValue<bool> NestedGuard(*bInsideNestedTick, true);
						FSlateApplication::Get().OnPostTick().Broadcast(0.0f);
					}
				};

				ASSERT_THAT(IsTrue(StartAnalog(Analog(TEXT("Gamepad_LeftX"), 1.0f, 0.1), FirstResult) != INDEX_NONE));
				ASSERT_THAT(IsTrue(StartAnalog(Analog(TEXT("Gamepad_LeftY"), 1.0f, 0.1), SecondResult) != INDEX_NONE));
			})
			.Until([FirstResult, SecondResult]() { return FirstResult->IsSet() && SecondResult->IsSet(); })
			.Then([this, FirstResult, SecondResult]()
			{
				TestPanel->InputRecorder->OnAnalog = nullptr;
				ASSERT_THAT(IsTrue(!FirstResult->GetValue().WasRefused()));
				ASSERT_THAT(IsTrue(!SecondResult->GetValue().WasRefused()));
				ASSERT_THAT(IsTrue(Recorded().LastAnalogValue == 0.0f));
				ASSERT_THAT(AreEqual(0, Executor().ReleaseHeldInput().ReleasedCount));
			});
	}
};
