// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CQTest.h"
#include "Components/CQTestSlateComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericApplication.h"
#include "Misc/App.h"
#include "Misc/Optional.h"
#include "Misc/ScopeExit.h"
#include "SWETestPanel.h"
#include "UObject/StrongObjectPtr.h"
#include "WEAsyncResult.h"
#include "WESubsystem.h"
#include "WETestUtils.h"
#include "WHRefCache.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCanvas.h"
#include "Widgets/SInvalidationPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

using namespace UE::WidgetExecutorTests;

TEST_CLASS_WITH_FLAGS(WidgetExecutorActions, "Editor.WidgetExecutor.Actions", WidgetExecutorTestFlags)
{
	TUniquePtr<FCQTestSlateComponent> SlateComponent;
	TSharedPtr<SWindow> TestWindow;
	TSharedPtr<SWETestPanel> TestPanel;

	/** A window a test opens besides TestWindow, destroyed after the test even when it fails partway. */
	TSharedPtr<SWindow> ExtraWindow;

	/** Results of the tool forms under test, kept alive across the frames they take to complete. */
	TStrongObjectPtr<UWidgetExecutorInputAsyncResult> InputAsyncResult;
	TStrongObjectPtr<UWidgetExecutorPointerAsyncResult> PointerAsyncResult;

	BEFORE_EACH()
	{
		SlateComponent = MakeUnique<FCQTestSlateComponent>();
		TestPanel = SNew(SWETestPanel);
		TestWindow = OpenTestWindow(TEXT("WidgetExecutor Test Window"), FVector2D(400.0, 600.0), TestPanel.ToSharedRef());
	}

	AFTER_EACH()
	{
		// A test that failed partway would otherwise hand held input or an open popup to the next test.
		Executor().ReleaseHeldInput();
		FSlateApplication::Get().DismissAllMenus();
		InputAsyncResult.Reset();
		PointerAsyncResult.Reset();

		if (ExtraWindow.IsValid())
		{
			FSlateApplication::Get().DestroyWindowImmediately(ExtraWindow.ToSharedRef());
			ExtraWindow.Reset();
		}
		if (TestWindow.IsValid())
		{
			TestWindow->RequestDestroyWindow();
			TestWindow.Reset();
		}
		TestPanel.Reset();
		SlateComponent.Reset();
	}

	static FWidgetExecutorClickRequest ClickOn(const TSharedPtr<SWidget>& Widget)
	{
		FWidgetExecutorClickRequest Request;
		Request.Ref = RefOf(Widget);
		return Request;
	}

	/**
	 * Whether the pointer reaches Widget yet. The OS does not always report a window under the cursor in the frame
	 * it opens, as on Mac, so a test that clicks in a window it just opened waits for this first.
	 */
	static bool PointerReaches(const TSharedPtr<SWidget>& Widget)
	{
		FWidgetExecutorHoverRequest Request;
		Request.Ref = RefOf(Widget);
		return !Executor().Hover(Request).WasRefused();
	}

	static FWidgetExecutorTypeRequest TypeInto(const TSharedPtr<SWidget>& Widget, const TCHAR* Text)
	{
		FWidgetExecutorTypeRequest Request;
		Request.Ref = RefOf(Widget);
		Request.Text = Text;
		return Request;
	}

	/** Starts Type, storing its response in Result once it resolves. */
	static void StartType(const FWidgetExecutorTypeRequest& Request, const TSharedRef<TOptional<FWidgetExecutorInputResponse>>& Result)
	{
		Executor().StartType(Request,
			UWidgetExecutorSubsystem::FOnInputResolved::CreateLambda([Result](const FWidgetExecutorInputResponse& Response)
			{
				*Result = Response;
			}));
	}

	static FWidgetExecutorPressKeyRequest Key(const TCHAR* KeyName)
	{
		FWidgetExecutorPressKeyRequest Request;
		Request.Key = KeyName;
		return Request;
	}

	/** Records, during a press, whether preprocessors may handle input while the application is not active. */
	class FRecordInactiveInputProcessor : public IInputProcessor
	{
	public:
		virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override
		{
		}

		virtual bool HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
		{
			bSawPress = true;
			bHandleInputWhenNotActiveDuringPress = SlateApp.GetHandleDeviceInputWhenApplicationNotActive();
			return false;
		}

		bool bSawPress = false;
		bool bHandleInputWhenNotActiveDuringPress = false;
	};

	/** Consumes one key before any widget sees it, as CommonUI's action router does with bound keys. */
	class FConsumeKeyProcessor : public IInputProcessor
	{
	public:
		explicit FConsumeKeyProcessor(FKey InKey)
			: Key(InKey)
		{
		}

		virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override
		{
		}

		virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override
		{
			return InKeyEvent.GetKey() == Key;
		}

		virtual const TCHAR* GetDebugName() const override
		{
			return TEXT("WidgetExecutorTestProcessor");
		}

	private:
		FKey Key;
	};

	// -- Refs ----------------------------------------------------------

	TEST_METHOD(Ref_FromSharedCacheResolves)
	{
		const FName Ref = UE::WidgetHelper::FWidgetRefCache::Get().GetOrAssignRef(TestPanel->Button.ToSharedRef(), "q");
		ASSERT_THAT(IsTrue(Ref.ToString().StartsWith(TEXT("q_"))));
		ASSERT_THAT(IsTrue(UE::WidgetHelper::FWidgetRefCache::Get().ResolveRef(FStringView(Ref.ToString())) == TestPanel->Button));
		ASSERT_THAT(IsTrue(RefOf(TestPanel->Button) == Ref));
	}

	TEST_METHOD(Ref_UnknownTextNeverResolves)
	{
		ASSERT_THAT(IsTrue(!UE::WidgetHelper::FWidgetRefCache::Get().ResolveRef(FStringView(TEXT("zzz_does_not_exist_999"))).IsValid()));
		ASSERT_THAT(IsTrue(UE::WidgetHelper::FWidgetRefCache::Get().FindRef(SNew(STextBlock)).IsNone()));
	}

	TEST_METHOD(Ref_PurgeExpiredDropsDeadWidgets)
	{
		TSharedPtr<STextBlock> Ephemeral = SNew(STextBlock);
		const FName Ref = RefOf(Ephemeral);
		ASSERT_THAT(IsTrue(UE::WidgetHelper::FWidgetRefCache::Get().ResolveRef(Ref).IsValid()));

		Ephemeral.Reset();
		UE::WidgetHelper::FWidgetRefCache::Get().PurgeExpired();
		ASSERT_THAT(IsTrue(!UE::WidgetHelper::FWidgetRefCache::Get().ResolveRef(Ref).IsValid()));
	}

	// -- Click ---------------------------------------------------------

	TEST_METHOD(Click_PressesButton)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				const FWidgetExecutorPointerResponse Response = ClickNow(ClickOn(TestPanel->Button));
				ASSERT_THAT(IsTrue(!Response.WasRefused()));
				ASSERT_THAT(IsTrue(Response.Result == EWidgetExecutorInputResult::Handled));
				ASSERT_THAT(AreEqual(1, TestPanel->ButtonClickCount));
			});
	}

	TEST_METHOD(Click_MultipleButtons)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ClickNow(ClickOn(TestPanel->Button));
				ClickNow(ClickOn(TestPanel->SecondButton));
				ClickNow(ClickOn(TestPanel->Button));
				ASSERT_THAT(AreEqual(2, TestPanel->ButtonClickCount));
				ASSERT_THAT(AreEqual(1, TestPanel->SecondButtonClickCount));
			});
	}

	TEST_METHOD(Click_DoubleClickAndRightClick)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorClickRequest DoubleClick = ClickOn(TestPanel->Button);
				DoubleClick.bDoubleClick = true;
				ASSERT_THAT(IsTrue(!ClickNow(DoubleClick).WasRefused()));

				FWidgetExecutorClickRequest RightClick = ClickOn(TestPanel->Button);
				RightClick.Button = EWidgetExecutorMouseButton::Right;
				ASSERT_THAT(IsTrue(!ClickNow(RightClick).WasRefused()));
			});
	}

	TEST_METHOD(Click_WithModifiers)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorClickRequest Request = ClickOn(TestPanel->Button);
				Request.Modifiers.bShift = true;
				Request.Modifiers.bCtrl = true;
				Request.Modifiers.bAlt = true;
				ASSERT_THAT(IsTrue(!ClickNow(Request).WasRefused()));
				ASSERT_THAT(AreEqual(1, TestPanel->ButtonClickCount));
			});
	}

	TEST_METHOD(Click_TogglesCheckbox)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(!TestPanel->CheckBox->IsChecked()));
				ClickNow(ClickOn(TestPanel->CheckBox));
				ASSERT_THAT(IsTrue(TestPanel->CheckBox->IsChecked()));
				ClickNow(ClickOn(TestPanel->CheckBox));
				ASSERT_THAT(IsTrue(!TestPanel->CheckBox->IsChecked()));
			});
	}

	TEST_METHOD(Click_InvalidRefRefused)
	{
		FWidgetExecutorClickRequest Request;
		Request.Ref = "nonexistent_ref";
		const FWidgetExecutorPointerResponse Response = ClickNow(Request);
		ASSERT_THAT(IsTrue(Response.WasRefused()));
		ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("could not resolve ref"))));
	}

	TEST_METHOD(Click_OutOfRangePositionRefused)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorClickRequest Request = ClickOn(TestPanel->Button);
				Request.Position.X = 1.5f;
				const FWidgetExecutorPointerResponse Response = ClickNow(Request);
				ASSERT_THAT(IsTrue(Response.WasRefused()));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("Position"))));
				ASSERT_THAT(AreEqual(0, TestPanel->ButtonClickCount));
			});
	}

	TEST_METHOD(Click_DisabledButtonRefusedWithReason)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				const FWidgetExecutorPointerResponse Response = ClickNow(ClickOn(TestPanel->DisabledButton));
				ASSERT_THAT(IsTrue(Response.WasRefused()));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("disabled"))));
				ASSERT_THAT(AreEqual(0, TestPanel->DisabledButtonClickCount));
			});
	}

	TEST_METHOD(Click_ImageInButtonRoutesToImageHandledByButton)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				const FWidgetExecutorPointerResponse Response = ClickNow(ClickOn(TestPanel->ButtonImage));
				ASSERT_THAT(IsTrue(Response.Result == EWidgetExecutorInputResult::Handled));
				ASSERT_THAT(AreEqual(1, TestPanel->ImageButtonClickCount));
				ASSERT_THAT(IsTrue(ResolveTarget(Response.Target) == TestPanel->ButtonImage));
				ASSERT_THAT(IsTrue(ResolveTarget(Response.Handler) == TestPanel->ImageButton));

				// The press tunnels to the image unhandled, then bubbles from it to the button.
				ASSERT_THAT(IsTrue(Response.Routes.ContainsByPredicate([](const FWidgetExecutorInputRoute& Route)
				{
					return Route.Event == TEXT("PreviewMouseButtonDown") && Route.Handler.Type == EWidgetExecutorInputRecipientType::None;
				})));
				ASSERT_THAT(IsTrue(Response.Routes.ContainsByPredicate([this](const FWidgetExecutorInputRoute& Route)
				{
					return Route.Event == TEXT("MouseButtonDown") && ResolveTarget(Route.Handler) == TestPanel->ImageButton;
				})));
			});
	}

	TEST_METHOD(Click_CountsForPreprocessorsWhileApplicationInactive)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				/**
				 * CommonInput only reads input while the app is active or this is set, so a click from an agent's
				 * terminal would leave CommonUI in gamepad mode.
				 */
				FSlateApplication& SlateApp = FSlateApplication::Get();
				const bool bSettingBefore = SlateApp.GetHandleDeviceInputWhenApplicationNotActive();
				const TSharedRef<FRecordInactiveInputProcessor> Processor = MakeShared<FRecordInactiveInputProcessor>();
				ASSERT_THAT(IsTrue(SlateApp.RegisterInputPreProcessor(Processor, 0)));
				ON_SCOPE_EXIT { SlateApp.UnregisterInputPreProcessor(Processor); };

				ASSERT_THAT(IsTrue(!ClickNow(ClickOn(TestPanel->Button)).WasRefused()));
				ASSERT_THAT(IsTrue(Processor->bSawPress));
				ASSERT_THAT(IsTrue(Processor->bHandleInputWhenNotActiveDuringPress));
				// Only for the plugin's own events: the application's setting is back as it was.
				ASSERT_THAT(AreEqual(bSettingBefore, SlateApp.GetHandleDeviceInputWhenApplicationNotActive()));
			});
	}

	TEST_METHOD(Click_RoutesLeaveOutUnhandledMoves)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				const FWidgetExecutorPointerResponse Response = ClickNow(ClickOn(TestPanel->Button));
				ASSERT_THAT(IsTrue(!Response.Routes.IsEmpty() && !Response.bRoutesTruncated));
				ASSERT_THAT(IsTrue(!Response.Routes.ContainsByPredicate([](const FWidgetExecutorInputRoute& Route)
				{
					return Route.Event == TEXT("MouseMove") && Route.Handler.Type == EWidgetExecutorInputRecipientType::None;
				})));
			});
	}

	// -- HitTest -------------------------------------------------------

	TEST_METHOD(HitTest_ReachesVisibleButton)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorHitTestRequest Request;
				Request.Ref = RefOf(TestPanel->Button);
				Request.Grid = 3;
				const FWidgetExecutorHitTestResponse Response = Executor().HitTest(Request);
				ASSERT_THAT(IsTrue(Response.bSuccess));
				ASSERT_THAT(IsTrue(Response.bReached));
				ASSERT_THAT(AreEqual(9, Response.Samples));
				ASSERT_THAT(AreEqual(9, Response.ReachedSamples));
			});
	}

	TEST_METHOD(HitTest_DisabledButtonReportsMiss)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorHitTestRequest Request;
				Request.Ref = RefOf(TestPanel->DisabledButton);
				const FWidgetExecutorHitTestResponse Response = Executor().HitTest(Request);
				ASSERT_THAT(IsTrue(Response.bSuccess));
				ASSERT_THAT(IsTrue(!Response.bReached));
				ASSERT_THAT(IsTrue(Response.MissReason.ToString().Contains(TEXT("disabled"))));
			});
	}

	TEST_METHOD(HitTestAndClick_HiddenTargetRefused)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				// Hidden keeps the slot, so its center hits an ancestor, which the not-hit-test-visible rule alone would accept.
				TestPanel->Button->SetVisibility(EVisibility::Hidden);
				FSlateApplication::Get().Tick();

				FWidgetExecutorHitTestRequest Request;
				Request.Ref = RefOf(TestPanel->Button);
				const FWidgetExecutorHitTestResponse HitTestResponse = Executor().HitTest(Request);
				ASSERT_THAT(IsTrue(HitTestResponse.bSuccess));
				ASSERT_THAT(IsTrue(!HitTestResponse.bReached));
				ASSERT_THAT(IsTrue(HitTestResponse.MissReason.ToString().Contains(TEXT("is Hidden, so it cannot receive input"),
					ESearchCase::CaseSensitive)));

				const FWidgetExecutorPointerResponse ClickResponse = ClickNow(ClickOn(TestPanel->Button));
				ASSERT_THAT(IsTrue(ClickResponse.WasRefused()));
				ASSERT_THAT(IsTrue(ClickResponse.ErrorMessage.ToString().Contains(TEXT("is Hidden, so it cannot receive input"),
					ESearchCase::CaseSensitive)));
				ASSERT_THAT(AreEqual(0, TestPanel->ButtonClickCount));
			});
	}

	TEST_METHOD(Click_CollapsedAncestorRefused)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				// A collapsed widget keeps its last arranged geometry, so the button still has a size to aim at.
				const TSharedPtr<SWidget> ButtonParent = TestPanel->Button->GetParentWidget();
				ASSERT_THAT(IsTrue(ButtonParent.IsValid()));
				ButtonParent->SetVisibility(EVisibility::Collapsed);
				FSlateApplication::Get().Tick();

				const FWidgetExecutorPointerResponse Response = ClickNow(ClickOn(TestPanel->Button));
				ASSERT_THAT(IsTrue(Response.WasRefused()));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("which is Collapsed"), ESearchCase::CaseSensitive)));
				ASSERT_THAT(AreEqual(0, TestPanel->ButtonClickCount));
			});
	}

	TEST_METHOD(HitTestAndClick_TargetHiddenSinceLastPaintRefused)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				// No tick after the change: the hit-test grid is from the last paint and still holds the button.
				TestPanel->Button->SetVisibility(EVisibility::Hidden);

				FWidgetExecutorHitTestRequest Request;
				Request.Ref = RefOf(TestPanel->Button);
				const FWidgetExecutorHitTestResponse HitTestResponse = Executor().HitTest(Request);
				ASSERT_THAT(IsTrue(HitTestResponse.bSuccess));
				ASSERT_THAT(IsTrue(!HitTestResponse.bReached));
				ASSERT_THAT(IsTrue(HitTestResponse.MissReason.ToString().Contains(TEXT("is Hidden, so it cannot receive input"),
					ESearchCase::CaseSensitive)));

				const FWidgetExecutorPointerResponse ClickResponse = ClickNow(ClickOn(TestPanel->Button));
				ASSERT_THAT(IsTrue(ClickResponse.WasRefused()));
				ASSERT_THAT(IsTrue(ClickResponse.ErrorMessage.ToString().Contains(TEXT("is Hidden, so it cannot receive input"),
					ESearchCase::CaseSensitive)));
				ASSERT_THAT(AreEqual(0, TestPanel->ButtonClickCount));
			});
	}

	// -- Hover / Scroll / Drag -----------------------------------------

	TEST_METHOD(Hover_HoversButton)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorHoverRequest Request;
				Request.Ref = RefOf(TestPanel->Button);
				ASSERT_THAT(IsTrue(!Executor().Hover(Request).WasRefused()));
				ASSERT_THAT(IsTrue(TestPanel->Button->IsHovered()));
			});
	}

	TEST_METHOD(Scroll_ZeroTicksRefused)
	{
		FWidgetExecutorScrollRequest Request;
		Request.Ref = RefOf(TestPanel->Button);
		Request.Ticks = 0;
		const FWidgetExecutorPointerResponse Response = Executor().Scroll(Request);
		ASSERT_THAT(IsTrue(Response.WasRefused()));
		ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("nothing to scroll"))));
	}

	TEST_METHOD(Drag_BySelfWithoutMoveRefusedBeforeReturning)
	{
		FWidgetExecutorDragRequest Request;
		Request.StartRef = RefOf(TestPanel->Button);
		const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> Result = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();
		ASSERT_THAT(AreEqual(INDEX_NONE, StartDrag(Request, Result)));
		ASSERT_THAT(IsTrue(Result->IsSet()));
		ASSERT_THAT(IsTrue(Result->GetValue().WasRefused()));
		ASSERT_THAT(IsTrue(Result->GetValue().ErrorMessage.ToString().Contains(TEXT("never leaves its start point"))));
		ASSERT_THAT(AreEqual(0, TestPanel->ButtonClickCount));
	}

	TEST_METHOD(Drag_BetweenButtonsWithModifiers)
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
				Request.StartRef = RefOf(TestPanel->Button);
				Request.EndRef = RefOf(TestPanel->SecondButton);
				Request.Modifiers.bShift = true;
				StartDrag(Request, Result);
				ASSERT_THAT(IsTrue(!Result->IsSet()));
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]() { ASSERT_THAT(IsTrue(!Result->GetValue().WasRefused())); });
	}

	TEST_METHOD(Drag_SliderChangesValueAcrossFrames)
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
				ASSERT_THAT(IsTrue(TestPanel->SliderValue == 0.0f));

				FWidgetExecutorDragRequest Request;
				Request.StartRef = RefOf(TestPanel->Slider);
				Request.StartPosition.X = 0.0f;
				Request.MoveBy.X = 150.0;
				StartDrag(Request, Result);
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]()
			{
				ASSERT_THAT(IsTrue(!Result->GetValue().WasRefused()));
				ASSERT_THAT(IsTrue(TestPanel->SliderValue > 0.0f));
			});
	}

	TEST_METHOD(Drag_CancelReleasesButton)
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
				Request.StartRef = RefOf(TestPanel->Slider);
				Request.StartPosition.X = 0.0f;
				Request.MoveBy.X = 150.0;
				const int32 DragId = StartDrag(Request, Result);
				ASSERT_THAT(IsTrue(DragId != INDEX_NONE));

				// The press captured the pointer to the slider. Abandoning the drag must hand it back.
				ASSERT_THAT(IsTrue(TestPanel->Slider->HasMouseCapture()));
				Executor().CancelDrag(DragId);
			})
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(2); })
			.Then([this, Result]()
			{
				ASSERT_THAT(IsTrue(!Result->IsSet()));
				ASSERT_THAT(IsTrue(!TestPanel->Slider->HasMouseCapture()));
			});
	}

	TEST_METHOD(Drag_InvalidStartRefRefused)
	{
		FWidgetExecutorDragRequest Request;
		Request.StartRef = "nonexistent";
		Request.EndRef = "nonexistent2";
		const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> Result = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();
		ASSERT_THAT(AreEqual(INDEX_NONE, StartDrag(Request, Result)));
		ASSERT_THAT(IsTrue(Result->IsSet()));
		ASSERT_THAT(IsTrue(Result->GetValue().WasRefused()));
		ASSERT_THAT(IsTrue(Result->GetValue().ErrorMessage.ToString().Contains(TEXT("could not resolve ref 'nonexistent'"))));
	}

	// -- Keyboard ------------------------------------------------------

	TEST_METHOD(Type_EntersAndAppendsText)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> First = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Second = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, First]()
			{
				StartType(TypeInto(TestPanel->TextBox, TEXT("foo")), First);
				ASSERT_THAT(IsTrue(!First->IsSet()));
			})
			.Until([First]() { return First->IsSet(); })
			.Then([this, First, Second]()
			{
				ASSERT_THAT(IsTrue(!First->GetValue().WasRefused()));
				StartType(TypeInto(TestPanel->TextBox, TEXT("b@r#")), Second);
			})
			.Until([Second]() { return Second->IsSet(); })
			.Then([this, Second]()
			{
				ASSERT_THAT(IsTrue(!Second->GetValue().WasRefused()));
				ASSERT_THAT(AreEqual(FString(TEXT("foob@r#")), TestPanel->TextBox->GetText().ToString()));
			});
	}

	TEST_METHOD(Type_IntoSearchBoxWithSubmit)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				FWidgetExecutorTypeRequest Request = TypeInto(TestPanel->SearchBox, TEXT("search query"));
				Request.bSubmit = true;
				StartType(Request, Result);
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]()
			{
				ASSERT_THAT(IsTrue(!Result->GetValue().WasRefused()));
				ASSERT_THAT(AreEqual(FString(TEXT("search query")), TestPanel->SearchBox->GetText().ToString()));
			});
	}

	TEST_METHOD(Type_CommitsIntoFieldRevealedOnFocus)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				// Typing in the frame that focus reveals the spin box's text field commits an empty string, which parses as 0.
				FWidgetExecutorTypeRequest Request = TypeInto(TestPanel->SpinBox, TEXT("50"));
				Request.bSubmit = true;
				StartType(Request, Result);
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]()
			{
				ASSERT_THAT(IsTrue(!Result->GetValue().WasRefused()));
				ASSERT_THAT(IsTrue(TestPanel->SpinBoxValue == 50.0f));
			});
	}

	TEST_METHOD(Type_InvalidRefRefusedBeforeReturning)
	{
		FWidgetExecutorTypeRequest Request;
		Request.Ref = "nonexistent_ref";
		Request.Text = TEXT("hello");
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		StartType(Request, Result);
		ASSERT_THAT(IsTrue(Result->IsSet()));
		ASSERT_THAT(IsTrue(Result->GetValue().WasRefused()));
		ASSERT_THAT(IsTrue(Result->GetValue().ErrorMessage.ToString().Contains(TEXT("could not resolve ref 'nonexistent_ref'"))));
	}

	TEST_METHOD(Click_OnAWidgetThatHandlesNothingIsUnhandled)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				// A label takes no click and neither does anything above it, so the click is sent and nothing consumes it.
				const FWidgetExecutorPointerResponse Response = ClickNow(ClickOn(TestPanel->StaticLabel));
				ASSERT_THAT(IsTrue(Response.Result == EWidgetExecutorInputResult::Unhandled));
				ASSERT_THAT(IsTrue(Response.Handler.Type == EWidgetExecutorInputRecipientType::None));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("nothing handled the input"))));

				ASSERT_THAT(IsTrue(ClickNow(ClickOn(TestPanel->Button)).Result == EWidgetExecutorInputResult::Handled));
			});
	}

	TEST_METHOD(Type_TooLongTextRefused)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		FWidgetExecutorTypeRequest Request = TypeInto(TestPanel->TextBox, TEXT(""));
		Request.Text = FString::ChrN(10001, TEXT('a'));
		StartType(Request, Result);
		ASSERT_THAT(IsTrue(Result->IsSet() && Result->GetValue().WasRefused()));
		ASSERT_THAT(IsTrue(Result->GetValue().ErrorMessage.ToString().Contains(TEXT("more than the 10000 allowed"))));
	}

	TEST_METHOD(Type_StopsWhenFocusLeavesTheWidget)
	{
		/** A text box that hands focus to a button as soon as its text changes. */
		struct FFocusThief
		{
			TSharedPtr<SEditableTextBox> TextBox;
			TSharedPtr<SButton> Button;
			TOptional<FWidgetExecutorInputResponse> Result;
			TOptional<FWidgetExecutorInputResponse> SubmitResult;
			int32 ButtonClickCount = 0;
		};
		const TSharedRef<FFocusThief> Thief = MakeShared<FFocusThief>();

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Thief]()
			{
				ExtraWindow = SNew(SWindow)
					.Title(FText::FromString(TEXT("WidgetExecutor Focus Thief Window")))
					.ClientSize(FVector2D(220.0, 120.0))
					.SupportsMaximize(false)
					.SupportsMinimize(false)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SAssignNew(Thief->TextBox, SEditableTextBox)
							.OnTextChanged_Lambda([WeakThief = Thief.ToWeakPtr()](const FText&)
							{
								if (const TSharedPtr<FFocusThief> PinnedThief = WeakThief.Pin())
								{
									FSlateApplication::Get().SetKeyboardFocus(PinnedThief->Button);
								}
							})
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SAssignNew(Thief->Button, SButton)
						.OnClicked_Lambda([WeakThief = Thief.ToWeakPtr()]()
						{
							if (const TSharedPtr<FFocusThief> PinnedThief = WeakThief.Pin())
							{
								++PinnedThief->ButtonClickCount;
							}
							return FReply::Handled();
						})
						]
					];
				FSlateApplication::Get().AddWindow(ExtraWindow.ToSharedRef());
				ExtraWindow->MoveWindowTo(FVector2D(550.0, 100.0));
				FSlateApplication::Get().Tick();

				Executor().StartType(TypeInto(Thief->TextBox, TEXT("abc")),
					UWidgetExecutorSubsystem::FOnInputResolved::CreateLambda(
						[WeakThief = Thief.ToWeakPtr()](const FWidgetExecutorInputResponse& Response)
						{
							if (const TSharedPtr<FFocusThief> PinnedThief = WeakThief.Pin())
							{
								PinnedThief->Result = Response;
							}
						}));
			})
			.Until([Thief]() { return Thief->Result.IsSet(); })
			.Then([this, Thief]()
			{
				// The rest of the text would have gone to the button, so it is not sent, and the response says how far it got.
				ASSERT_THAT(IsTrue(Thief->Result->Result == EWidgetExecutorInputResult::Unhandled));
				ASSERT_THAT(IsTrue(Thief->Result->ErrorMessage.ToString().Contains(TEXT("lost keyboard focus after 1 of 3 characters"))));
				ASSERT_THAT(AreEqual(FString(TEXT("a")), Thief->TextBox->GetText().ToString()));

				FWidgetExecutorTypeRequest Submit = TypeInto(Thief->TextBox, TEXT("b"));
				Submit.bSubmit = true;
				Executor().StartType(Submit,
					UWidgetExecutorSubsystem::FOnInputResolved::CreateLambda(
						[WeakThief = Thief.ToWeakPtr()](const FWidgetExecutorInputResponse& Response)
						{
							if (const TSharedPtr<FFocusThief> PinnedThief = WeakThief.Pin())
							{
								PinnedThief->SubmitResult = Response;
							}
						}));
			})
			.Until([Thief]() { return Thief->SubmitResult.IsSet(); })
			.Then([this, Thief]()
			{
				// Focus left on the last character: Enter would have clicked the button, so it is not sent either.
				ASSERT_THAT(IsTrue(Thief->SubmitResult->Result == EWidgetExecutorInputResult::Unhandled));
				ASSERT_THAT(IsTrue(Thief->SubmitResult->ErrorMessage.ToString().Contains(TEXT("so Enter was not sent"))));
				ASSERT_THAT(AreEqual(FString(TEXT("ab")), Thief->TextBox->GetText().ToString()));
				ASSERT_THAT(AreEqual(0, Thief->ButtonClickCount));
			});
	}

	TEST_METHOD(Type_EmptyTextWithoutSubmitRefused)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		StartType(TypeInto(TestPanel->TextBox, TEXT("")), Result);
		ASSERT_THAT(IsTrue(Result->IsSet() && Result->GetValue().WasRefused()));
		ASSERT_THAT(IsTrue(Result->GetValue().ErrorMessage.ToString().Contains(TEXT("nothing to type"))));
	}

	TEST_METHOD(Type_UnknownUserRefused)
	{
		FWidgetExecutorTypeRequest Request = TypeInto(TestPanel->TextBox, TEXT("hello"));
		Request.UserIndex = FindUnusedSlateUserIndex();
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		StartType(Request, Result);
		ASSERT_THAT(IsTrue(Result->IsSet() && Result->GetValue().WasRefused()));
		ASSERT_THAT(IsTrue(Result->GetValue().ErrorMessage.ToString().Contains(FString::Printf(TEXT("there is no Slate user %d"),
			Request.UserIndex))));
	}

	TEST_METHOD(Type_ToolFormCompletesWithTheResponseAsJson)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				InputAsyncResult.Reset(Executor().Type(TypeInto(TestPanel->TextBox, TEXT("abc"))));
				ASSERT_THAT(IsTrue(InputAsyncResult.IsValid()));
			})
			.Until([this]() { return InputAsyncResult.IsValid() && InputAsyncResult->bIsComplete; })
			.Then([this]()
			{
				const TSharedPtr<FJsonValue> Value = InputAsyncResult->GetValueAsJson();
				ASSERT_THAT(IsTrue(Value.IsValid() && Value->Type == EJson::Object));
				ASSERT_THAT(AreEqual(FString(TEXT("Handled")), Value->AsObject()->GetStringField(TEXT("result"))));
				ASSERT_THAT(AreEqual(FString(TEXT("abc")), TestPanel->TextBox->GetText().ToString()));
			});
	}

	TEST_METHOD(Drag_ToolFormCompletesAtOnceWhenRefused)
	{
		FWidgetExecutorDragRequest Request;
		Request.StartRef = "nonexistent";
		PointerAsyncResult.Reset(Executor().Drag(Request));
		ASSERT_THAT(IsTrue(PointerAsyncResult.IsValid() && PointerAsyncResult->bIsComplete));

		const TSharedPtr<FJsonValue> Value = PointerAsyncResult->GetValueAsJson();
		ASSERT_THAT(IsTrue(Value.IsValid() && Value->Type == EJson::Object));
		ASSERT_THAT(AreEqual(FString(TEXT("Refused")), Value->AsObject()->GetStringField(TEXT("result"))));
		ASSERT_THAT(IsTrue(Value->AsObject()->GetStringField(TEXT("errorMessage")).Contains(TEXT("could not resolve ref"))));
	}

	TEST_METHOD(PressKey_EditsFocusedText)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Typed = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Typed]() { StartType(TypeInto(TestPanel->TextBox, TEXT("abc")), Typed); })
			.Until([Typed]() { return Typed->IsSet(); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(!PressKeyNow(Key(TEXT("BackSpace"))).WasRefused()));
				ASSERT_THAT(AreEqual(FString(TEXT("ab")), TestPanel->TextBox->GetText().ToString()));

				PressKeyNow(Key(TEXT("Ctrl+A")));
				PressKeyNow(Key(TEXT("Delete")));
				ASSERT_THAT(IsTrue(TestPanel->TextBox->GetText().IsEmpty()));
			});
	}

	TEST_METHOD(PressKey_KnownKeysSucceed)
	{
		ASSERT_THAT(IsTrue(!PressKeyNow(Key(TEXT("Escape"))).WasRefused()));
		ASSERT_THAT(IsTrue(!PressKeyNow(Key(TEXT("Tab"))).WasRefused()));
		ASSERT_THAT(IsTrue(!PressKeyNow(Key(TEXT("Gamepad_FaceButton_Bottom"))).WasRefused()));
		ASSERT_THAT(IsTrue(!PressKeyNow(Key(TEXT("Gamepad_DPad_Down"))).WasRefused()));
	}

	TEST_METHOD(PressKey_UnknownKeyRefused)
	{
		const FWidgetExecutorInputResponse Response = PressKeyNow(Key(TEXT("Ctrl+NotARealKey")));
		ASSERT_THAT(IsTrue(Response.WasRefused()));
		ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("not a known key"))));
	}

	TEST_METHOD(PressKey_UnhandledReportsFocusedWidgetAndHint)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(FSlateApplication::Get().SetKeyboardFocus(TestPanel->Button, EFocusCause::SetDirectly)));

				const FWidgetExecutorInputResponse Response = PressKeyNow(Key(TEXT("J")));
				ASSERT_THAT(IsTrue(Response.Result == EWidgetExecutorInputResult::Unhandled));
				ASSERT_THAT(IsTrue(ResolveTarget(Response.Target) == TestPanel->Button));
				ASSERT_THAT(IsTrue(Response.Handler.Type == EWidgetExecutorInputRecipientType::None));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("use Type"))));
			});
	}

	TEST_METHOD(PressKey_ConsumedByPreprocessorNamesIt)
	{
		const TSharedRef<FConsumeKeyProcessor> Processor = MakeShared<FConsumeKeyProcessor>(EKeys::Pause);
		ASSERT_THAT(IsTrue(FSlateApplication::Get().RegisterInputPreProcessor(Processor, 0)));
		const FWidgetExecutorInputResponse Response = PressKeyNow(Key(TEXT("Pause")));
		FSlateApplication::Get().UnregisterInputPreProcessor(Processor);

		ASSERT_THAT(IsTrue(Response.Result == EWidgetExecutorInputResult::Handled));
		ASSERT_THAT(IsTrue(Response.Handler.Type == EWidgetExecutorInputRecipientType::Preprocessor));
		ASSERT_THAT(AreEqual(FString(TEXT("WidgetExecutorTestProcessor")), Response.Handler.Value));
	}

	TEST_METHOD(Focus_SetsKeyboardFocus)
	{
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				FWidgetExecutorFocusRequest Request;
				Request.Ref = RefOf(TestPanel->TextBox);
				ASSERT_THAT(IsTrue(Executor().Focus(Request).bSuccess));
				ASSERT_THAT(IsTrue(TestPanel->TextBox->HasKeyboardFocus() || TestPanel->TextBox->HasFocusedDescendants()));
			});
	}

	// -- SelectOption --------------------------------------------------

	TEST_METHOD(SelectOption_ChangesComboboxAcrossFrames)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		const TSharedRef<TOptional<FWidgetExecutorSelectOptionResponse>> Result = MakeShared<TOptional<FWidgetExecutorSelectOptionResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				FWidgetExecutorSelectOptionRequest Request;
				Request.Ref = RefOf(TestPanel->ComboBox);
				Request.Option = TEXT("Beta");
				Executor().StartSelectOption(Request,
					UWidgetExecutorSubsystem::FOnSelectOptionResolved::CreateLambda([Result](const FWidgetExecutorSelectOptionResponse& Response)
					{
						*Result = Response;
					}));
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]()
			{
				ASSERT_THAT(IsTrue(!Result->GetValue().WasRefused()));
				ASSERT_THAT(AreEqual(FString(TEXT("Beta")), Result->GetValue().SelectedOption));
				ASSERT_THAT(AreEqual(FString(TEXT("Beta")), *TestPanel->SelectedComboOption));
			});
	}

	TEST_METHOD(SelectOption_ClicksPressAndReleaseOnSeparateFrames)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		const TSharedRef<TOptional<FWidgetExecutorSelectOptionResponse>> Result = MakeShared<TOptional<FWidgetExecutorSelectOptionResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				FWidgetExecutorSelectOptionRequest Request;
				Request.Ref = RefOf(TestPanel->ComboBox);
				Request.Option = TEXT("Beta");
				const int32 SelectOptionId = Executor().StartSelectOption(Request,
					UWidgetExecutorSubsystem::FOnSelectOptionResolved::CreateLambda([Result](const FWidgetExecutorSelectOptionResponse& Response)
					{
						*Result = Response;
					}));
				ASSERT_THAT(IsTrue(SelectOptionId != INDEX_NONE));

				// The opening click has only pressed so far. A combo button opens on the press, so the button is what tells.
				ASSERT_THAT(IsTrue(FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton)));
				ASSERT_THAT(IsTrue(!Result->IsSet()));
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]()
			{
				// Two presses and two releases, each on its own frame, with the wait for the list in between.
				ASSERT_THAT(IsTrue(!Result->GetValue().WasRefused()));
				ASSERT_THAT(IsTrue(Result->GetValue().ElapsedFrames >= 3));
				ASSERT_THAT(IsTrue(FSlateApplication::Get().GetPressedMouseButtons().IsEmpty()));
				ASSERT_THAT(AreEqual(FString(TEXT("Beta")), *TestPanel->SelectedComboOption));
			});
	}

	TEST_METHOD(SelectOption_MatchSubstringPicksContainingOption)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		const TSharedRef<TOptional<FWidgetExecutorSelectOptionResponse>> Result = MakeShared<TOptional<FWidgetExecutorSelectOptionResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				// Lower case and partial: only a case-insensitive substring match finds "Gamma".
				FWidgetExecutorSelectOptionRequest Request;
				Request.Ref = RefOf(TestPanel->ComboBox);
				Request.Option = TEXT("amm");
				Request.bMatchSubstring = true;
				Executor().StartSelectOption(Request,
					UWidgetExecutorSubsystem::FOnSelectOptionResolved::CreateLambda([Result](const FWidgetExecutorSelectOptionResponse& Response)
					{
						*Result = Response;
					}));
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]()
			{
				ASSERT_THAT(IsTrue(!Result->GetValue().WasRefused()));
				ASSERT_THAT(AreEqual(FString(TEXT("Gamma")), Result->GetValue().SelectedOption));
				ASSERT_THAT(AreEqual(FString(TEXT("Gamma")), *TestPanel->SelectedComboOption));
			});
	}

	TEST_METHOD(SelectOption_MissingOptionReportsWhatAppearedInstead)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		const TSharedRef<TOptional<FWidgetExecutorSelectOptionResponse>> Result = MakeShared<TOptional<FWidgetExecutorSelectOptionResponse>>();
		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Result]()
			{
				FWidgetExecutorSelectOptionRequest Request;
				Request.Ref = RefOf(TestPanel->ComboBox);
				Request.Option = TEXT("Nonexistent");
				Request.TimeoutSeconds = 0.5;
				Executor().StartSelectOption(Request,
					UWidgetExecutorSubsystem::FOnSelectOptionResolved::CreateLambda([Result](const FWidgetExecutorSelectOptionResponse& Response)
					{
						*Result = Response;
					}));
			})
			.Until([Result]() { return Result->IsSet(); })
			.Then([this, Result]()
			{
				// The combo was clicked, so this is not a refusal: the popup is open, and the reason lists its options.
				const FWidgetExecutorSelectOptionResponse& Response = Result->GetValue();
				ASSERT_THAT(IsTrue(Response.Result == EWidgetExecutorInputResult::Unhandled));
				ASSERT_THAT(IsTrue(Response.SelectedOption.IsEmpty()));
				const FString Reason = Response.ErrorMessage.ToString();
				ASSERT_THAT(IsTrue(Reason.Contains(TEXT("No option with text 'Nonexistent' appeared"))));
				ASSERT_THAT(IsTrue(Reason.Contains(TEXT("'Beta'")) && Reason.Contains(TEXT("'Gamma'"))));
				ASSERT_THAT(IsTrue(FSlateApplication::Get().AnyMenusVisible()));
				ASSERT_THAT(AreEqual(FString(TEXT("Alpha")), *TestPanel->SelectedComboOption));
			});
	}

	TEST_METHOD(SelectOption_EmptyOptionRefused)
	{
		const TSharedRef<TOptional<FWidgetExecutorSelectOptionResponse>> Result = MakeShared<TOptional<FWidgetExecutorSelectOptionResponse>>();
		FWidgetExecutorSelectOptionRequest Request;
		Request.Ref = RefOf(TestPanel->ComboBox);
		Executor().StartSelectOption(Request,
			UWidgetExecutorSubsystem::FOnSelectOptionResolved::CreateLambda([Result](const FWidgetExecutorSelectOptionResponse& Response)
			{
				*Result = Response;
			}));
		ASSERT_THAT(IsTrue(Result->IsSet() && Result->GetValue().WasRefused()));
		ASSERT_THAT(IsTrue(Result->GetValue().ErrorMessage.ToString().Contains(TEXT("Option is required"))));
	}

	TEST_METHOD(SelectOption_TimeoutOutOfRangeRefused)
	{
		const TSharedRef<TOptional<FWidgetExecutorSelectOptionResponse>> Result = MakeShared<TOptional<FWidgetExecutorSelectOptionResponse>>();
		FWidgetExecutorSelectOptionRequest Request;
		Request.Ref = RefOf(TestPanel->ComboBox);
		Request.Option = TEXT("Beta");
		Request.TimeoutSeconds = 3600.0;
		Executor().StartSelectOption(Request,
			UWidgetExecutorSubsystem::FOnSelectOptionResolved::CreateLambda([Result](const FWidgetExecutorSelectOptionResponse& Response)
			{
				*Result = Response;
			}));
		ASSERT_THAT(IsTrue(Result->IsSet() && Result->GetValue().WasRefused()));
		ASSERT_THAT(IsTrue(Result->GetValue().ErrorMessage.ToString().Contains(TEXT("TimeoutSeconds 3600 is out of range"))));
	}

	TEST_METHOD(SelectOption_FindsOptionInAPopupHostedInTheSameWindow)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		/** A combo whose popup opens inside its own window, as every popup under a game viewport does. */
		struct FInWindowCombo
		{
			TArray<TSharedPtr<FString>> Options;
			TSharedPtr<FString> Selected;
			TSharedPtr<SComboBox<TSharedPtr<FString>>> ComboBox;
			int32 WindowCountBefore = 0;
			TOptional<FWidgetExecutorSelectOptionResponse> Result;
		};
		const TSharedRef<FInWindowCombo> Combo = MakeShared<FInWindowCombo>();
		Combo->Options = { MakeShared<FString>(TEXT("Low")), MakeShared<FString>(TEXT("Medium")), MakeShared<FString>(TEXT("High")) };
		Combo->Selected = Combo->Options[0];

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Combo]()
			{
				// The selected value shows "Low" too, which was there before the click and must not be picked as the option.
				ExtraWindow = SNew(SWindow)
					.Title(FText::FromString(TEXT("WidgetExecutor In-Window Combo")))
					.ClientSize(FVector2D(220.0, 220.0))
					.SupportsMaximize(false)
					.SupportsMinimize(false)
					[
						SNew(SBox)
						.VAlign(VAlign_Top)
						[
							SAssignNew(Combo->ComboBox, SComboBox<TSharedPtr<FString>>)
							.Method(EPopupMethod::UseCurrentWindow)
							.OptionsSource(&Combo->Options)
							.OnSelectionChanged_Lambda([WeakCombo = Combo.ToWeakPtr()](TSharedPtr<FString> NewValue, ESelectInfo::Type)
							{
								if (const TSharedPtr<FInWindowCombo> PinnedCombo = WeakCombo.Pin())
								{
									PinnedCombo->Selected = NewValue;
								}
							})
							.OnGenerateWidget_Lambda([](TSharedPtr<FString> Item)
							{
								return SNew(STextBlock).Text(FText::FromString(*Item));
							})
							[
								SNew(STextBlock).Text_Lambda([WeakCombo = Combo.ToWeakPtr()]()
								{
									const TSharedPtr<FInWindowCombo> PinnedCombo = WeakCombo.Pin();
									return PinnedCombo.IsValid() ? FText::FromString(*PinnedCombo->Selected) : FText::GetEmpty();
								})
							]
						]
					];
				FSlateApplication::Get().AddWindow(ExtraWindow.ToSharedRef());
				ExtraWindow->MoveWindowTo(FVector2D(550.0, 100.0));
				ExtraWindow->BringToFront();
				FSlateApplication::Get().Tick();
			})
			.Until([Combo]() { return PointerReaches(Combo->ComboBox); })
			.Then([Combo]()
			{
				TArray<TSharedRef<SWindow>> Windows;
				FSlateApplication::Get().GetAllVisibleWindowsOrdered(Windows);
				Combo->WindowCountBefore = Windows.Num();

				FWidgetExecutorSelectOptionRequest Request;
				Request.Ref = RefOf(Combo->ComboBox);
				Request.Option = TEXT("High");
				Executor().StartSelectOption(Request,
					UWidgetExecutorSubsystem::FOnSelectOptionResolved::CreateLambda(
						[WeakCombo = Combo.ToWeakPtr()](const FWidgetExecutorSelectOptionResponse& Response)
						{
							if (const TSharedPtr<FInWindowCombo> PinnedCombo = WeakCombo.Pin())
							{
								// The popup must not have opened a window, or the test would not cover the in-window search.
								TArray<TSharedRef<SWindow>> WindowsNow;
								FSlateApplication::Get().GetAllVisibleWindowsOrdered(WindowsNow);
								PinnedCombo->WindowCountBefore -= WindowsNow.Num();
								PinnedCombo->Result = Response;
							}
						}));
			})
			.Until([Combo]() { return Combo->Result.IsSet(); })
			.Then([this, Combo]()
			{
				ASSERT_THAT(IsTrue(Combo->Result->Result == EWidgetExecutorInputResult::Handled));
				ASSERT_THAT(AreEqual(FString(TEXT("High")), Combo->Result->SelectedOption));
				ASSERT_THAT(AreEqual(FString(TEXT("High")), *Combo->Selected));
				ASSERT_THAT(AreEqual(0, Combo->WindowCountBefore));
			});
	}

	TEST_METHOD(SelectOption_FindsOptionInsideCachingInvalidationPanel)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		/** Options whose rows sit under a caching SInvalidationPanel, which reports no children through GetChildren. */
		struct FCachedCombo
		{
			TArray<TSharedPtr<FString>> Options;
			TSharedPtr<FString> Selected;
			TSharedPtr<SWindow> Window;
			TSharedPtr<SComboBox<TSharedPtr<FString>>> ComboBox;
			bool bPanelsCanCache = false;
			bool bGeneratedARow = false;
			TOptional<FWidgetExecutorSelectOptionResponse> Result;
		};
		const TSharedRef<FCachedCombo> Combo = MakeShared<FCachedCombo>();
		Combo->Options = { MakeShared<FString>(TEXT("Cached Alpha")), MakeShared<FString>(TEXT("Cached Beta")) };
		Combo->Selected = Combo->Options[0];

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, Combo]()
			{
				Combo->Window = SNew(SWindow)
					.Title(FText::FromString(TEXT("WidgetExecutor Cached Combo Window")))
					.ClientSize(FVector2D(200.0, 100.0))
					.SupportsMaximize(false)
					.SupportsMinimize(false)
					[
						SAssignNew(Combo->ComboBox, SComboBox<TSharedPtr<FString>>)
						.OptionsSource(&Combo->Options)
						.OnSelectionChanged_Lambda([WeakCombo = Combo.ToWeakPtr()](TSharedPtr<FString> NewValue, ESelectInfo::Type)
						{
							if (const TSharedPtr<FCachedCombo> PinnedCombo = WeakCombo.Pin())
							{
								PinnedCombo->Selected = NewValue;
							}
						})
						.OnGenerateWidget_Lambda([WeakCombo = Combo.ToWeakPtr()](TSharedPtr<FString> Item)
						{
							const TSharedRef<SInvalidationPanel> Panel = SNew(SInvalidationPanel)
							[
								SNew(STextBlock).Text(FText::FromString(*Item))
							];
							Panel->SetCanCache(true);
							if (const TSharedPtr<FCachedCombo> PinnedCombo = WeakCombo.Pin())
							{
								PinnedCombo->bGeneratedARow = true;
								PinnedCombo->bPanelsCanCache = Panel->GetCanCache() && Panel->GetChildren()->Num() == 0;
							}
							return Panel;
						})
						[
							SNew(STextBlock).Text(FText::FromString(TEXT("Cached Combo")))
						]
					];
				FSlateApplication::Get().AddWindow(Combo->Window.ToSharedRef());
				ExtraWindow = Combo->Window;
				Combo->Window->MoveWindowTo(FVector2D(550.0, 100.0));
				Combo->Window->BringToFront();
				FSlateApplication::Get().Tick();
			})
			.Until([Combo]() { return PointerReaches(Combo->ComboBox); })
			.Then([Combo]()
			{
				FWidgetExecutorSelectOptionRequest Request;
				Request.Ref = RefOf(Combo->ComboBox);
				Request.Option = TEXT("Cached Beta");
				Request.TimeoutSeconds = 2.0;
				Executor().StartSelectOption(Request,
					UWidgetExecutorSubsystem::FOnSelectOptionResolved::CreateLambda(
						[WeakCombo = Combo.ToWeakPtr()](const FWidgetExecutorSelectOptionResponse& Response)
						{
							if (const TSharedPtr<FCachedCombo> PinnedCombo = WeakCombo.Pin())
							{
								PinnedCombo->Result = Response;
							}
						}));
			})
			.Until([Combo]() { return Combo->Result.IsSet(); })
			.Then([this, Combo]()
			{
				// Without a row the popup never opened, which is a failure rather than a reason to skip.
				ASSERT_THAT(IsTrue(Combo->bGeneratedARow));
				if (!Combo->bPanelsCanCache)
				{
					TestRunner->AddInfo(TEXT("Skipped: invalidation panels cannot cache (Slate.EnableInvalidationPanels or global invalidation)."));
					return;
				}
				ASSERT_THAT(IsTrue(!Combo->Result->WasRefused()));
				ASSERT_THAT(AreEqual(FString(TEXT("Cached Beta")), Combo->Result->SelectedOption));
				ASSERT_THAT(AreEqual(FString(TEXT("Cached Beta")), *Combo->Selected));
			});
	}

	// -- Windows -------------------------------------------------------

	TEST_METHOD(ResizeWindow_AppliesSize)
	{
		FWidgetExecutorResizeWindowRequest Request;
		Request.Ref = RefOf(TestPanel->Button);
		Request.Width = 500;
		Request.Height = 650;
		const FWidgetExecutorResizeWindowResponse Response = Executor().ResizeWindow(Request);
		ASSERT_THAT(IsTrue(Response.bSuccess));
		ASSERT_THAT(AreEqual(500, Response.Width));
		ASSERT_THAT(AreEqual(650, Response.Height));
		ASSERT_THAT(IsTrue(TestWindow->GetSizeInScreen().Equals(FVector2D(500.0, 650.0), 1.0)));
	}

	TEST_METHOD(ResizeWindow_NonPositiveSizeRefused)
	{
		FWidgetExecutorResizeWindowRequest Request;
		Request.Ref = RefOf(TestPanel->Button);
		const FWidgetExecutorResizeWindowResponse Response = Executor().ResizeWindow(Request);
		ASSERT_THAT(IsTrue(!Response.bSuccess));
		ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("Width and Height must be positive"))));
	}

	TEST_METHOD(ResizeWindow_MaximizeFillsPrimaryWorkArea)
	{
		FDisplayMetrics DisplayMetrics;
		FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);
		const FPlatformRect& WorkArea = DisplayMetrics.PrimaryDisplayWorkAreaRect;

		// Width and Height stay 0, which only bMaximize makes valid.
		FWidgetExecutorResizeWindowRequest Request;
		Request.Ref = RefOf(TestPanel->Button);
		Request.bMaximize = true;
		const FWidgetExecutorResizeWindowResponse Response = Executor().ResizeWindow(Request);
		ASSERT_THAT(IsTrue(Response.bSuccess));
		ASSERT_THAT(AreEqual(WorkArea.Left, Response.X));
		ASSERT_THAT(AreEqual(WorkArea.Top, Response.Y));
		ASSERT_THAT(AreEqual(WorkArea.Right - WorkArea.Left, Response.Width));
		ASSERT_THAT(AreEqual(WorkArea.Bottom - WorkArea.Top, Response.Height));
	}

	TEST_METHOD(CloseWindow_ClosesTheWindowOfAnyWidgetInIt)
	{
		const TSharedRef<TSharedPtr<SButton>> CanvasButton = MakeShared<TSharedPtr<SButton>>();
		ExtraWindow = AddCanvasWindow(FVector2D(10.0, 10.0), FVector2D(50.0, 30.0), *CanvasButton);
		const TWeakPtr<SWindow> WeakWindow = ExtraWindow;

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this, CanvasButton]()
			{
				FWidgetExecutorRefRequest Request;
				Request.Ref = RefOf(*CanvasButton);
				ASSERT_THAT(IsTrue(Executor().CloseWindow(Request).bSuccess));
			})
			.Until([WeakWindow]()
			{
				// The close is a request, carried out on a later Slate tick.
				const TSharedPtr<SWindow> Window = WeakWindow.Pin();
				return !Window.IsValid() || !FSlateApplication::Get().GetInteractiveTopLevelWindows().Contains(Window.ToSharedRef());
			})
			.Then([this, CanvasButton]()
			{
				ExtraWindow.Reset();
				ASSERT_THAT(IsTrue(FSlateApplication::Get().GetInteractiveTopLevelWindows().Contains(TestWindow.ToSharedRef())));

				// The test still holds the button, so its ref resolves and the tool names the missing window.
				FWidgetExecutorRefRequest Request;
				Request.Ref = RefOf(*CanvasButton);
				const FWidgetExecutorResponseBase Response = Executor().CloseWindow(Request);
				ASSERT_THAT(IsTrue(!Response.bSuccess));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("not in any window"))));
			});
	}

	TEST_METHOD(ActivateWindow_KeepsTheFocusOfAWidgetInsideTheWindow)
	{
		FSlateApplication& SlateApp = FSlateApplication::Get();
		SlateApp.SetKeyboardFocus(TestPanel->Button);
		ASSERT_THAT(IsTrue(SlateApp.GetKeyboardFocusedWidget() == TestPanel->Button));

		FWidgetExecutorRefRequest Request;
		Request.Ref = RefOf(TestPanel->StaticLabel);
		ASSERT_THAT(IsTrue(Executor().ActivateWindow(Request).bSuccess));
		ASSERT_THAT(IsTrue(SlateApp.GetKeyboardFocusedWidget() == TestPanel->Button));
	}

	TEST_METHOD(ActivateWindow_MovesFocusIntoTheWindowOfAnyWidgetInIt)
	{
		// Focus starts in another window, so it only ends in the test window when the tool moved it there.
		const TSharedRef<TSharedPtr<SButton>> CanvasButton = MakeShared<TSharedPtr<SButton>>();
		ExtraWindow = AddCanvasWindow(FVector2D(10.0, 10.0), FVector2D(50.0, 30.0), *CanvasButton);
		FSlateApplication& SlateApp = FSlateApplication::Get();
		SlateApp.SetKeyboardFocus(*CanvasButton);
		ASSERT_THAT(IsTrue(SlateApp.GetKeyboardFocusedWidget() == *CanvasButton));

		FWidgetExecutorRefRequest Request;
		Request.Ref = RefOf(TestPanel->StaticLabel);
		ASSERT_THAT(IsTrue(Executor().ActivateWindow(Request).bSuccess));

		const TSharedPtr<SWidget> Focused = SlateApp.GetKeyboardFocusedWidget();
		ASSERT_THAT(IsTrue(Focused.IsValid()));
		ASSERT_THAT(IsTrue(SlateApp.FindWidgetWindow(Focused.ToSharedRef()) == TestWindow));
	}

	// -- Screenshot ----------------------------------------------------

	/** A 100x100 window holding a button at Position, of Size, on a canvas, so it can reach past the window's edges. */
	static TSharedRef<SWindow> AddCanvasWindow(const FVector2D& Position, const FVector2D& Size, TSharedPtr<SButton>& OutButton)
	{
		const TSharedRef<SWindow> Window = SNew(SWindow)
			.Title(FText::FromString(TEXT("WidgetExecutor Screenshot Window")))
			.ClientSize(FVector2D(100.0, 100.0))
			.SupportsMaximize(false)
			.SupportsMinimize(false)
			[
				SNew(SCanvas)
				+ SCanvas::Slot()
				.Position(Position)
				.Size(Size)
				[
					SAssignNew(OutButton, SButton)
					.Text(FText::FromString(TEXT("Canvas Button")))
				]
			];
		FSlateApplication::Get().AddWindow(Window);
		Window->MoveWindowTo(FVector2D(150.0, 150.0));
		FSlateApplication::Get().Tick();
		return Window;
	}

	static FWidgetExecutorScreenshotRequest ScreenshotOf(const TSharedPtr<SWidget>& Widget)
	{
		FWidgetExecutorScreenshotRequest Request;
		Request.Ref = RefOf(Widget);
		return Request;
	}

	static bool HasImage(const FWidgetExecutorScreenshotResponse& Response)
	{
		return Response.bSuccess && !Response.Image.Data.IsEmpty() && Response.Width > 0 && Response.Height > 0;
	}

	TEST_METHOD(Screenshot_CapturesWidget)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				const FWidgetExecutorScreenshotResponse Response = Executor().Screenshot(ScreenshotOf(TestPanel->Button));
				ASSERT_THAT(IsTrue(HasImage(Response)));
			});
	}

	TEST_METHOD(Screenshot_CropsWidgetReachingPastItsWindow)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				// Starts above and left of the window and ends past its right and bottom edges.
				TSharedPtr<SButton> OverflowButton;
				const TSharedRef<SWindow> SmallWindow = AddCanvasWindow(FVector2D(-40.0, -40.0), FVector2D(300.0, 300.0), OverflowButton);
				ON_SCOPE_EXIT { SmallWindow->RequestDestroyWindow(); };

				const FWidgetExecutorScreenshotResponse Response = Executor().Screenshot(ScreenshotOf(OverflowButton));
				ASSERT_THAT(IsTrue(HasImage(Response)));
				// Cropped to the window's pixels, which a DPI scale makes more than its 100x100 units, not the button's.
				const FVector2D WindowPixels = SmallWindow->GetViewportSize();
				ASSERT_THAT(IsTrue(Response.Width <= FMath::CeilToInt32(WindowPixels.X) && Response.Height <= FMath::CeilToInt32(WindowPixels.Y)));
			});
	}

	TEST_METHOD(Screenshot_CropsByLayoutPositionUnderRenderTransform)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				/**
				 * Laid out above and left of the window, but translated into it when rendered: the crop must follow the
				 * layout position TakeScreenshot offsets by, not where the button is drawn.
				 */
				TSharedPtr<SButton> TransformedButton;
				const TSharedRef<SWindow> SmallWindow = AddCanvasWindow(FVector2D(-40.0, -40.0), FVector2D(60.0, 60.0), TransformedButton);
				ON_SCOPE_EXIT { SmallWindow->RequestDestroyWindow(); };
				TransformedButton->SetRenderTransform(FSlateRenderTransform(FVector2f(50.0f, 50.0f)));
				FSlateApplication::Get().Tick();

				ASSERT_THAT(IsTrue(HasImage(Executor().Screenshot(ScreenshotOf(TransformedButton)))));
			});
	}

	TEST_METHOD(Screenshot_WidgetOutsideItsWindowFails)
	{
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		TestCommandBuilder
			.StartWhen([this]() { return SlateComponent->HaveTicksElapsed(3); })
			.Then([this]()
			{
				TSharedPtr<SButton> OutsideButton;
				const TSharedRef<SWindow> SmallWindow = AddCanvasWindow(FVector2D(500.0, 500.0), FVector2D(50.0, 50.0), OutsideButton);
				ON_SCOPE_EXIT { SmallWindow->RequestDestroyWindow(); };

				const FWidgetExecutorScreenshotResponse Response = Executor().Screenshot(ScreenshotOf(OutsideButton));
				ASSERT_THAT(IsTrue(!Response.bSuccess && Response.Image.Data.IsEmpty()));
				ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("no visible pixels"))));
			});
	}

	TEST_METHOD(Screenshot_WithoutRenderingFails)
	{
		if (FApp::CanEverRender())
		{
			TestRunner->AddInfo(TEXT("Skipped: only runs without rendering (-nullrhi), where the capture would be all black."));
			return;
		}

		const FWidgetExecutorScreenshotResponse Response = Executor().Screenshot(ScreenshotOf(TestPanel->Button));
		ASSERT_THAT(IsTrue(!Response.bSuccess));
		ASSERT_THAT(IsTrue(Response.Image.Data.IsEmpty()));
		ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("needs rendering"))));
	}

	TEST_METHOD(Screenshot_UnknownRefFails)
	{
		// Without rendering the tool fails earlier, for that reason.
		if (SkipWithoutPainting(*TestRunner))
		{
			return;
		}

		FWidgetExecutorScreenshotRequest Request;
		Request.Ref = FName(TEXT("t_999999999"));
		const FWidgetExecutorScreenshotResponse Response = Executor().Screenshot(Request);
		ASSERT_THAT(IsTrue(!Response.bSuccess && Response.Image.Data.IsEmpty()));
		ASSERT_THAT(IsTrue(Response.ErrorMessage.ToString().Contains(TEXT("could not resolve ref 't_999999999'"))));
	}
};
