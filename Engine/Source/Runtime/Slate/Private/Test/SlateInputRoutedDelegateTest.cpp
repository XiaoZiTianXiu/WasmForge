// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_WORKER && PLATFORM_DESKTOP

#include "Application/SlateApplicationBase.h"
#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Debugging/SlateDebugging.h"
#include "Delegates/IDelegateInstance.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericApplication.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Internationalization/Text.h"
#include "Layout/WidgetPath.h"
#include "Math/Vector2D.h"
#include "Misc/App.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Types/SlateEnums.h"
#include "UObject/NameTypes.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SWindow.h"

namespace UE::Slate::Test::InputRoutedDelegate
{
	/** One FSlateApplication::OnInputRouted broadcast, copied since the payload is only valid during it. */
	struct FRecordedRoute
	{
		ESlateDebuggingInputEvent Event{};
		FName RoutingPolicy;
		TSharedPtr<SWidget> Target;
		TSharedPtr<SWidget> Handler;
		FName PreprocessorName;
		bool bHandled = false;
		bool bCanBeHandled = true;
		int32 InputDepth = 0;
	};

	/** Records every broadcast while alive. */
	class FScopedRouteRecorder
	{
	public:
		FScopedRouteRecorder()
		{
			Handle = FSlateApplication::Get().OnInputRouted().AddLambda([this](const FSlateInputRoutedArgs& Args)
			{
				Routes.Add(FRecordedRoute{ Args.Event, Args.RoutingPolicy, Args.Target, Args.Handler, Args.PreprocessorName, Args.bHandled, Args.bCanBeHandled, Args.InputDepth });
			});
		}

		~FScopedRouteRecorder()
		{
			FSlateApplication::Get().OnInputRouted().Remove(Handle);
		}

		/** The recorded routes aimed at Widget, in broadcast order. */
		TArray<FRecordedRoute> RoutesTo(const TSharedRef<SWidget>& Widget) const
		{
			return Routes.FilterByPredicate([&Widget](const FRecordedRoute& Route)
			{
				return Route.Target == Widget;
			});
		}

		TArray<FRecordedRoute> Routes;

	private:
		FDelegateHandle Handle;
	};

	/** Consumes one key, to check that a preprocessor taking an event is reported with its name. */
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
			if (InKeyEvent.GetKey() != Key)
			{
				return false;
			}
			if (OnConsume)
			{
				OnConsume();
			}
			return true;
		}

		virtual const TCHAR* GetDebugName() const override
		{
			return TEXT("SlateInputRoutedTestProcessor");
		}

		/** Runs in the callback, before the preprocessor consumes the key. */
		TFunction<void()> OnConsume;

	private:
		FKey Key;
	};

	/** Counts the key ups of one key and the left mouse ups, and lets them through, unless bConsumeMouseUps is set. */
	class FCountKeyUpProcessor : public IInputProcessor
	{
	public:
		explicit FCountKeyUpProcessor(FKey InKey)
			: Key(InKey)
		{
		}

		virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override
		{
		}

		virtual bool HandleKeyUpEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override
		{
			KeyUps += InKeyEvent.GetKey() == Key ? 1 : 0;
			return false;
		}

		virtual bool HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
		{
			const bool bLeftMouseUp = MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton;
			MouseUps += bLeftMouseUp ? 1 : 0;
			return bLeftMouseUp && bConsumeMouseUps;
		}

		virtual const TCHAR* GetDebugName() const override
		{
			return TEXT("SlateInputRoutedCountProcessor");
		}

		int32 KeyUps = 0;
		int32 MouseUps = 0;

		/** Whether a left mouse up stops at this preprocessor. */
		bool bConsumeMouseUps = false;

	private:
		FKey Key;
	};

	/**
	 * On a key up of Key, sends a mouse up and consumes it, so the mouse up is input a preprocessor sent while handling input.
	 * The mouse up runs its preprocessors before Slate raises its processing counter, unlike the key up.
	 * Consumes the key up too, unless bConsumeKey is false, and lets the mouse up through when bConsumeNestedInput is false.
	 */
	class FNestedInputProcessor : public IInputProcessor
	{
	public:
		explicit FNestedInputProcessor(FKey InKey)
			: Key(InKey)
		{
		}

		virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override
		{
		}

		virtual bool HandleKeyUpEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override
		{
			if (InKeyEvent.GetKey() != Key)
			{
				return false;
			}
			if (BeforeNestedInput)
			{
				BeforeNestedInput();
			}
			const FVector2D CursorPosition = SlateApp.GetCursorPos();
			const FPointerEvent MouseUp(SlateApp.GetUserIndexForMouse(), FSlateApplicationBase::CursorPointerIndex, CursorPosition, CursorPosition,
				TSet<FKey>(), EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
			bSendingMouseUp = true;
			SlateApp.ProcessMouseButtonUpEvent(MouseUp);
			bSendingMouseUp = false;
			return bConsumeKey;
		}

		virtual bool HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
		{
			if (!bSendingMouseUp)
			{
				return false;
			}
			if (DuringNestedInput)
			{
				DuringNestedInput();
			}
			return bConsumeNestedInput;
		}

		virtual const TCHAR* GetDebugName() const override
		{
			return TEXT("SlateInputRoutedNestedProcessor");
		}

		/** Runs on the key up, before the mouse up is sent. */
		TFunction<void()> BeforeNestedInput;

		/** Runs while this preprocessor handles the mouse up it sent. */
		TFunction<void()> DuringNestedInput;

		/** Whether the key up stops at this preprocessor. */
		bool bConsumeKey = true;

		/** Whether the mouse up it sent stops at this preprocessor. */
		bool bConsumeNestedInput = true;

	private:
		FKey Key;
		bool bSendingMouseUp = false;
	};

	/**
	 * Sends a key up from its first mouse leave, or its first mouse enter with SendOnEnter.
	 * Slate delivers both without a routing pass, the leave while the pointer moves and the enter on a touch start.
	 */
	class SNotificationSendsKeyImage : public SImage
	{
	public:
		SLATE_BEGIN_ARGS(SNotificationSendsKeyImage)
			: _SendOnEnter(false)
		{
		}
			SLATE_ARGUMENT(bool, SendOnEnter)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			SImage::Construct(SImage::FArguments());
			bSendOnEnter = InArgs._SendOnEnter;
		}

		virtual void OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
		{
			SImage::OnMouseEnter(MyGeometry, MouseEvent);
			if (bSendOnEnter)
			{
				SendKeyOnce();
			}
		}

		virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override
		{
			SImage::OnMouseLeave(MouseEvent);
			if (!bSendOnEnter)
			{
				SendKeyOnce();
			}
		}

		bool bKeySent = false;

	private:
		void SendKeyOnce()
		{
			if (!bKeySent)
			{
				bKeySent = true;
				FSlateApplication& SlateApplication = FSlateApplication::Get();
				SlateApplication.ProcessKeyUpEvent(FKeyEvent(EKeys::J, FModifierKeysState(), SlateApplication.GetUserIndexForKeyboard(), /*bInIsRepeat*/ false, 0, 0));
			}
		}

		bool bSendOnEnter = false;
	};

	/** A shown window holding an image inside a button, destroyed with the scope. */
	struct FTestWindowScope
	{
		explicit FTestWindowScope(TSharedPtr<SImage> InImage = nullptr)
		{
			Image = InImage.IsValid() ? InImage : TSharedPtr<SImage>(SNew(SImage));
			Button = SNew(SButton)
				[
					Image.ToSharedRef()
				];
			Window = SNew(SWindow)
				.Title(FText::FromString(TEXT("Slate Input Routed Delegate Test")))
				.ClientSize(FVector2D(200.0, 100.0))
				.SupportsMaximize(false)
				.SupportsMinimize(false)
				[
					Button.ToSharedRef()
				];
			FSlateApplication::Get().AddWindow(Window.ToSharedRef());
			Window->BringToFront();
			FSlateApplication::Get().Tick();
		}

		~FTestWindowScope()
		{
			FSlateApplication::Get().DestroyWindowImmediately(Window.ToSharedRef());
		}

		TSharedPtr<SWindow> Window;
		TSharedPtr<SButton> Button;
		TSharedPtr<SImage> Image;
	};

	/** True, after noting the skip, when nothing initialized Slate, eg: a program or a commandlet running automation. */
	bool SkipWithoutSlate(FAutomationTestBase& Test)
	{
		if (FSlateApplication::IsInitialized())
		{
			return false;
		}
		Test.AddInfo(TEXT("Skipped: needs an initialized FSlateApplication."));
		return true;
	}

	FKeyEvent MakeKeyEvent(FKey Key)
	{
		return FKeyEvent(Key, FModifierKeysState(), FSlateApplication::Get().GetUserIndexForKeyboard(), /*bInIsRepeat*/ false, 0, 0);
	}

	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext
		| EAutomationTestFlags::ProgramContext | EAutomationTestFlags::LowPriority | EAutomationTestFlags::EngineFilter;
}

namespace UE::Slate::Test
{
	using namespace UE::Slate::Test::InputRoutedDelegate;

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlateInputRoutedPointerTest, "Slate.Input.RoutedDelegate.PointerHandledByAncestor", TestFlags)

	bool FSlateInputRoutedPointerTest::RunTest(const FString& Parameters)
	{
		if (SkipWithoutSlate(*this))
		{
			return true;
		}
		// Without rendering Slate skips painting (Slate.SkipWidgetDrawingInHeadlessMode), so there is no hit-test grid for the press to find the image.
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: needs Slate painting, which -nullrhi turns off."));
			return true;
		}

		FSlateApplication& SlateApplication = FSlateApplication::Get();
		FTestWindowScope Scope;

		FWidgetPath PathToImage;
		if (!TestTrue(TEXT("The image is in a visible window"), SlateApplication.FindPathToWidget(Scope.Image.ToSharedRef(), PathToImage)))
		{
			return false;
		}

		const FVector2D Center = FVector2D(PathToImage.Widgets.Last().Geometry.GetAbsolutePositionAtCoordinates(FVector2f(0.5f, 0.5f)));
		const FVector2D Dragged = Center + FVector2D(2.0, 0.0);
		const uint32 MouseUser = SlateApplication.GetUserIndexForMouse();
		const FPointerEvent Hover(MouseUser, FSlateApplicationBase::CursorPointerIndex, Center, Center,
			TSet<FKey>(), EKeys::Invalid, 0.0f, FModifierKeysState());
		const FPointerEvent Press(MouseUser, FSlateApplicationBase::CursorPointerIndex, Center, Center,
			TSet<FKey>({ EKeys::LeftMouseButton }), EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
		const FPointerEvent CapturedMove(MouseUser, FSlateApplicationBase::CursorPointerIndex, Dragged, Center,
			TSet<FKey>({ EKeys::LeftMouseButton }), EKeys::Invalid, 0.0f, FModifierKeysState());
		const FPointerEvent Release(MouseUser, FSlateApplicationBase::CursorPointerIndex, Dragged, Dragged,
			TSet<FKey>(), EKeys::LeftMouseButton, 0.0f, FModifierKeysState());

		FScopedRouteRecorder Recorder;
		SlateApplication.ProcessMouseMoveEvent(Hover);
		SlateApplication.ProcessMouseButtonDownEvent(Scope.Window->GetNativeWindow(), Press);
		// The button captures the mouse on the press, so this move goes to it as the captor.
		SlateApplication.ProcessMouseMoveEvent(CapturedMove);
		// Releases the capture.
		SlateApplication.ProcessMouseButtonUpEvent(Release);

		const FRecordedRoute* Enter = Recorder.Routes.FindByPredicate([&Scope](const FRecordedRoute& Route)
		{
			return Route.Event == ESlateDebuggingInputEvent::MouseEnter && Route.Target == Scope.Image;
		});
		if (TestNotNull(TEXT("The mouse enter pass is reported"), Enter))
		{
			TestFalse(TEXT("A mouse enter pass cannot be handled"), Enter->bCanBeHandled);
		}

		const FRecordedRoute* CaptorMove = Recorder.Routes.FindByPredicate([&Scope](const FRecordedRoute& Route)
		{
			// The release also goes to the captor, so leave it out.
			return Route.RoutingPolicy == FName(TEXT("ToLeafmost")) && Route.Target == Scope.Button
				&& Route.Event != ESlateDebuggingInputEvent::MouseButtonUp;
		});
		if (TestNotNull(TEXT("The move to the captor is reported"), CaptorMove))
		{
			TestTrue(TEXT("The move to the captor is a mouse move"), CaptorMove->Event == ESlateDebuggingInputEvent::MouseMove);
			TestTrue(TEXT("A mouse move can be handled"), CaptorMove->bCanBeHandled);
		}

		const TArray<FRecordedRoute> Routes = Recorder.RoutesTo(Scope.Image.ToSharedRef());
		const FRecordedRoute* Tunnel = Routes.FindByPredicate([](const FRecordedRoute& Route) { return Route.Event == ESlateDebuggingInputEvent::PreviewMouseButtonDown; });
		const FRecordedRoute* Bubble = Routes.FindByPredicate([](const FRecordedRoute& Route) { return Route.Event == ESlateDebuggingInputEvent::MouseButtonDown; });
		if (!TestNotNull(TEXT("The preview pass is reported"), Tunnel) || !TestNotNull(TEXT("The bubble pass is reported"), Bubble))
		{
			return false;
		}

		TestFalse(TEXT("Nothing handles the preview pass"), Tunnel->bHandled);
		TestEqual(TEXT("The preview pass tunnels"), Tunnel->RoutingPolicy, FName(TEXT("Tunnel")));
		TestTrue(TEXT("The button handles the press"), Bubble->bHandled);
		TestEqual(TEXT("The press bubbles"), Bubble->RoutingPolicy, FName(TEXT("Bubble")));
		TestTrue(TEXT("The handler is the button around the image"), Bubble->Handler == Scope.Button);
		// Slate raises its processing counter twice for a press, which the reported depth must not show.
		TestEqual(TEXT("A press sent from outside Slate is depth 1"), Bubble->InputDepth, 1);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlateInputRoutedKeyTest, "Slate.Input.RoutedDelegate.KeyHandledAndUnhandled", TestFlags)

	bool FSlateInputRoutedKeyTest::RunTest(const FString& Parameters)
	{
		if (SkipWithoutSlate(*this))
		{
			return true;
		}
		FSlateApplication& SlateApplication = FSlateApplication::Get();
		FTestWindowScope Scope;
		if (!TestTrue(TEXT("The button takes keyboard focus"), SlateApplication.SetKeyboardFocus(Scope.Button, EFocusCause::SetDirectly)))
		{
			return false;
		}

		{
			FScopedRouteRecorder Recorder;
			SlateApplication.ProcessKeyDownEvent(MakeKeyEvent(EKeys::J));
			SlateApplication.ProcessKeyUpEvent(MakeKeyEvent(EKeys::J));

			const TArray<FRecordedRoute> Routes = Recorder.RoutesTo(Scope.Button.ToSharedRef());
			const FRecordedRoute* KeyDown = Routes.FindByPredicate([](const FRecordedRoute& Route) { return Route.Event == ESlateDebuggingInputEvent::KeyDown; });
			if (TestNotNull(TEXT("An unhandled key down is reported"), KeyDown))
			{
				TestFalse(TEXT("Nothing handles J"), KeyDown->bHandled);
				TestFalse(TEXT("An unhandled pass has no handler"), KeyDown->Handler.IsValid());
			}
		}

		// The button handles Enter through the Accept navigation action, which a custom navigation config can remap.
		if (SlateApplication.GetNavigationActionFromKey(MakeKeyEvent(EKeys::Enter)) != EUINavigationAction::Accept)
		{
			AddInfo(TEXT("Skipped the handled key: Enter is not Accept in this navigation config."));
			return true;
		}

		{
			FScopedRouteRecorder Recorder;
			SlateApplication.ProcessKeyDownEvent(MakeKeyEvent(EKeys::Enter));
			// Releases the pressed state the button took on Enter.
			SlateApplication.ProcessKeyUpEvent(MakeKeyEvent(EKeys::Enter));

			const TArray<FRecordedRoute> Routes = Recorder.RoutesTo(Scope.Button.ToSharedRef());
			const FRecordedRoute* KeyDown = Routes.FindByPredicate([](const FRecordedRoute& Route) { return Route.Event == ESlateDebuggingInputEvent::KeyDown; });
			if (TestNotNull(TEXT("A handled key down is reported"), KeyDown))
			{
				TestTrue(TEXT("The focused button handles Enter"), KeyDown->bHandled && KeyDown->Handler == Scope.Button);
			}
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlateInputRoutedPreprocessorTest, "Slate.Input.RoutedDelegate.PreprocessorConsumes", TestFlags)

	bool FSlateInputRoutedPreprocessorTest::RunTest(const FString& Parameters)
	{
		if (SkipWithoutSlate(*this))
		{
			return true;
		}
		FSlateApplication& SlateApplication = FSlateApplication::Get();
		const TSharedRef<FConsumeKeyProcessor> Processor = MakeShared<FConsumeKeyProcessor>(EKeys::K);
		// PreEngine runs before the Engine, Editor and Game preprocessors, so none of them takes K first.
		if (!TestTrue(TEXT("The test preprocessor registers ahead of the engine, editor and game ones"),
			SlateApplication.RegisterInputPreProcessor(Processor, FInputPreprocessorRegistrationKey{ EInputPreProcessorType::PreEngine, 0 })))
		{
			return false;
		}

		FScopedRouteRecorder Recorder;
		const bool bHandled = SlateApplication.ProcessKeyDownEvent(MakeKeyEvent(EKeys::K));
		SlateApplication.UnregisterInputPreProcessor(Processor);

		const FRecordedRoute* Consumed = Recorder.Routes.FindByPredicate([](const FRecordedRoute& Route)
		{
			return Route.PreprocessorName == FName(TEXT("SlateInputRoutedTestProcessor"));
		});
		TestTrue(TEXT("The key counts as handled"), bHandled);
		if (TestNotNull(TEXT("The consuming preprocessor is reported"), Consumed))
		{
			TestTrue(TEXT("A preprocessor consume is handled"), Consumed->bHandled);
			TestTrue(TEXT("The event kind is the key down"), Consumed->Event == ESlateDebuggingInputEvent::KeyDown);
			TestFalse(TEXT("No widget handled it"), Consumed->Handler.IsValid());
			TestEqual(TEXT("A key sent from outside Slate is depth 1"), Consumed->InputDepth, 1);
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlateInputRoutedNestedDepthTest, "Slate.Input.RoutedDelegate.NestedPreprocessorInputDepth", TestFlags)

	bool FSlateInputRoutedNestedDepthTest::RunTest(const FString& Parameters)
	{
		if (SkipWithoutSlate(*this))
		{
			return true;
		}
		FSlateApplication& SlateApplication = FSlateApplication::Get();
		const TSharedRef<FNestedInputProcessor> Processor = MakeShared<FNestedInputProcessor>(EKeys::K);
		if (!TestTrue(TEXT("The test preprocessor registers ahead of the engine, editor and game ones"),
			SlateApplication.RegisterInputPreProcessor(Processor, FInputPreprocessorRegistrationKey{ EInputPreProcessorType::PreEngine, 0 })))
		{
			return false;
		}

		FScopedRouteRecorder Recorder;
		SlateApplication.ProcessKeyUpEvent(MakeKeyEvent(EKeys::K));
		SlateApplication.UnregisterInputPreProcessor(Processor);

		auto FindConsumed = [&Recorder](ESlateDebuggingInputEvent Event)
		{
			return Recorder.Routes.FindByPredicate([Event](const FRecordedRoute& Route)
			{
				return Route.PreprocessorName == FName(TEXT("SlateInputRoutedNestedProcessor")) && Route.Event == Event;
			});
		};
		const FRecordedRoute* KeyUp = FindConsumed(ESlateDebuggingInputEvent::KeyUp);
		const FRecordedRoute* MouseUp = FindConsumed(ESlateDebuggingInputEvent::MouseButtonUp);
		if (!TestNotNull(TEXT("The consumed key up is reported"), KeyUp) || !TestNotNull(TEXT("The nested mouse up is reported"), MouseUp))
		{
			return false;
		}

		TestEqual(TEXT("The key up sent from outside Slate is depth 1"), KeyUp->InputDepth, 1);
		TestEqual(TEXT("The mouse up the preprocessor sent while handling the key up is depth 2"), MouseUp->InputDepth, 2);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlateInputRoutedRemovedPreprocessorTest, "Slate.Input.RoutedDelegate.PreprocessorRemovedWhileConsuming", TestFlags)

	bool FSlateInputRoutedRemovedPreprocessorTest::RunTest(const FString& Parameters)
	{
		if (SkipWithoutSlate(*this))
		{
			return true;
		}
		FSlateApplication& SlateApplication = FSlateApplication::Get();
		const TSharedRef<FNestedInputProcessor> Processor = MakeShared<FNestedInputProcessor>(EKeys::K);
		// Takes the first place in the preprocessor list once the nested one is removed.
		const TSharedRef<FConsumeKeyProcessor> NextProcessor = MakeShared<FConsumeKeyProcessor>(EKeys::Invalid);
		if (!TestTrue(TEXT("The nested preprocessor registers first"),
				SlateApplication.RegisterInputPreProcessor(Processor, FInputPreprocessorRegistrationKey{ EInputPreProcessorType::PreEngine, 0 }))
			|| !TestTrue(TEXT("The other preprocessor registers after it"),
				SlateApplication.RegisterInputPreProcessor(NextProcessor, FInputPreprocessorRegistrationKey{ EInputPreProcessorType::PreEngine, 1 })))
		{
			SlateApplication.UnregisterInputPreProcessor(Processor);
			return false;
		}

		// The preprocessor unregisters itself and sends nested input from its callback, then consumes the key up.
		Processor->BeforeNestedInput = [&SlateApplication, &Processor]()
		{
			SlateApplication.UnregisterInputPreProcessor(Processor);
		};

		FScopedRouteRecorder Recorder;
		SlateApplication.ProcessKeyUpEvent(MakeKeyEvent(EKeys::K));
		SlateApplication.UnregisterInputPreProcessor(NextProcessor);

		const FRecordedRoute* KeyUp = Recorder.Routes.FindByPredicate([](const FRecordedRoute& Route)
		{
			return Route.Event == ESlateDebuggingInputEvent::KeyUp && !Route.PreprocessorName.IsNone();
		});
		if (TestNotNull(TEXT("The consumed key up is reported"), KeyUp))
		{
			TestEqual(TEXT("The key up names the preprocessor that consumed it, not the one that took its place in the list"),
				KeyUp->PreprocessorName, FName(TEXT("SlateInputRoutedNestedProcessor")));
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlateInputRoutedLeaveDepthTest, "Slate.Input.RoutedDelegate.InputSentFromMouseLeaveDepth", TestFlags)

	bool FSlateInputRoutedLeaveDepthTest::RunTest(const FString& Parameters)
	{
		if (SkipWithoutSlate(*this))
		{
			return true;
		}
		// Without rendering there is no hit-test grid for the hover to find the image, so it never gets a mouse leave.
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: needs Slate painting, which -nullrhi turns off."));
			return true;
		}

		FSlateApplication& SlateApplication = FSlateApplication::Get();
		const TSharedRef<SNotificationSendsKeyImage> LeaveImage = SNew(SNotificationSendsKeyImage);
		FTestWindowScope Scope(LeaveImage);

		FWidgetPath PathToImage;
		if (!TestTrue(TEXT("The image is in a visible window"), SlateApplication.FindPathToWidget(LeaveImage, PathToImage)))
		{
			return false;
		}

		const FVector2D Center = FVector2D(PathToImage.Widgets.Last().Geometry.GetAbsolutePositionAtCoordinates(FVector2f(0.5f, 0.5f)));
		const FVector2D Outside = FVector2D(Scope.Window->GetPositionInScreen()) - FVector2D(50.0, 50.0);
		const uint32 MouseUser = SlateApplication.GetUserIndexForMouse();
		const FPointerEvent Hover(MouseUser, FSlateApplicationBase::CursorPointerIndex, Center, Center,
			TSet<FKey>(), EKeys::Invalid, 0.0f, FModifierKeysState());
		const FPointerEvent Leave(MouseUser, FSlateApplicationBase::CursorPointerIndex, Outside, Center,
			TSet<FKey>(), EKeys::Invalid, 0.0f, FModifierKeysState());

		SlateApplication.ProcessMouseMoveEvent(Hover);
		FScopedRouteRecorder Recorder;
		SlateApplication.ProcessMouseMoveEvent(Leave);

		if (!TestTrue(TEXT("The image got its mouse leave"), LeaveImage->bKeySent))
		{
			return false;
		}
		const FRecordedRoute* KeyUp = Recorder.Routes.FindByPredicate([](const FRecordedRoute& Route)
		{
			return Route.Event == ESlateDebuggingInputEvent::KeyUp && Route.PreprocessorName.IsNone();
		});
		if (TestNotNull(TEXT("The key up sent from the mouse leave is reported"), KeyUp))
		{
			TestEqual(TEXT("A key up a widget sent from its mouse leave is depth 2"), KeyUp->InputDepth, 2);
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlateInputRoutedNestedRemovalTest, "Slate.Input.RoutedDelegate.PreprocessorUnregisteredDuringNestedInput", TestFlags)

	bool FSlateInputRoutedNestedRemovalTest::RunTest(const FString& Parameters)
	{
		if (SkipWithoutSlate(*this))
		{
			return true;
		}
		FSlateApplication& SlateApplication = FSlateApplication::Get();
		const TSharedRef<FNestedInputProcessor> Processor = MakeShared<FNestedInputProcessor>(EKeys::K);
		Processor->bConsumeKey = false;
		Processor->bConsumeNestedInput = false;
		// One counting preprocessor runs before the nested one, so the nested mouse up reaches it first,
		// and one after, for the rest of the key up and of the nested mouse up.
		const TSharedRef<FCountKeyUpProcessor> CountBefore = MakeShared<FCountKeyUpProcessor>(EKeys::K);
		const TSharedRef<FCountKeyUpProcessor> CountAfter = MakeShared<FCountKeyUpProcessor>(EKeys::K);
		// Stops the nested mouse up before it reaches the widgets.
		const TSharedRef<FCountKeyUpProcessor> MouseUpSink = MakeShared<FCountKeyUpProcessor>(EKeys::K);
		MouseUpSink->bConsumeMouseUps = true;
		auto UnregisterAll = [&SlateApplication, &Processor, &CountBefore, &CountAfter, &MouseUpSink]()
		{
			SlateApplication.UnregisterInputPreProcessor(CountBefore);
			SlateApplication.UnregisterInputPreProcessor(Processor);
			SlateApplication.UnregisterInputPreProcessor(CountAfter);
			SlateApplication.UnregisterInputPreProcessor(MouseUpSink);
		};
		if (!TestTrue(TEXT("The first counting preprocessor registers"),
				SlateApplication.RegisterInputPreProcessor(CountBefore, FInputPreprocessorRegistrationKey{ EInputPreProcessorType::PreEngine, 0 }))
			|| !TestTrue(TEXT("The nested preprocessor registers after it"),
				SlateApplication.RegisterInputPreProcessor(Processor, FInputPreprocessorRegistrationKey{ EInputPreProcessorType::PreEngine, 1 }))
			|| !TestTrue(TEXT("The second counting preprocessor registers after the nested one"),
				SlateApplication.RegisterInputPreProcessor(CountAfter, FInputPreprocessorRegistrationKey{ EInputPreProcessorType::PreEngine, 2 }))
			|| !TestTrue(TEXT("The mouse up sink registers last"),
				SlateApplication.RegisterInputPreProcessor(MouseUpSink, FInputPreprocessorRegistrationKey{ EInputPreProcessorType::PreEngine, 3 })))
		{
			UnregisterAll();
			return false;
		}

		SlateApplication.ProcessKeyUpEvent(MakeKeyEvent(EKeys::K));
		if (!TestEqual(TEXT("The first counting preprocessor gets the key up"), CountBefore->KeyUps, 1)
			|| !TestEqual(TEXT("The first counting preprocessor gets the nested mouse up"), CountBefore->MouseUps, 1)
			|| !TestEqual(TEXT("The second counting preprocessor gets the key up past the nested one"), CountAfter->KeyUps, 1)
			|| !TestEqual(TEXT("The second counting preprocessor gets the nested mouse up"), CountAfter->MouseUps, 1))
		{
			UnregisterAll();
			return false;
		}

		// An owner can release what its preprocessor points to once it unregisters it, so no loop may call it again:
		// not the nested mouse up's loop, which starts with the removals pending, nor the rest of the key up's loop, which the nested loop applied them under.
		Processor->BeforeNestedInput = [&SlateApplication, &CountBefore, &CountAfter]()
		{
			SlateApplication.UnregisterInputPreProcessor(CountBefore);
			SlateApplication.UnregisterInputPreProcessor(CountAfter);
		};
		// A key up sent while the mouse up is handled runs a deeper loop, which applies the removals and empties their list
		// before the mouse up's loop reaches the second counting preprocessor.
		Processor->DuringNestedInput = [&SlateApplication]()
		{
			SlateApplication.ProcessKeyUpEvent(MakeKeyEvent(EKeys::J));
		};

		SlateApplication.ProcessKeyUpEvent(MakeKeyEvent(EKeys::K));
		UnregisterAll();
		// The first one got this key up before the nested preprocessor unregistered it.
		TestEqual(TEXT("A preprocessor unregistered before nested input does not get that input"), CountBefore->MouseUps, 1);
		TestEqual(TEXT("A preprocessor unregistered from nested input does not get the rest of the outer loop"), CountAfter->KeyUps, 1);
		TestEqual(TEXT("A preprocessor whose pending removal a deeper loop applied does not get the rest of the nested loop"), CountAfter->MouseUps, 1);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlateInputRoutedLateListenerTest, "Slate.Input.RoutedDelegate.ListenerBoundWhilePreprocessorConsumes", TestFlags)

	bool FSlateInputRoutedLateListenerTest::RunTest(const FString& Parameters)
	{
		if (SkipWithoutSlate(*this))
		{
			return true;
		}
		FSlateApplication& SlateApplication = FSlateApplication::Get();
		const TSharedRef<FConsumeKeyProcessor> Processor = MakeShared<FConsumeKeyProcessor>(EKeys::K);
		TOptional<FScopedRouteRecorder> Recorder;
		Processor->OnConsume = [&Recorder]()
		{
			Recorder.Emplace();
		};
		if (!TestTrue(TEXT("The test preprocessor registers ahead of the engine, editor and game ones"),
			SlateApplication.RegisterInputPreProcessor(Processor, FInputPreprocessorRegistrationKey{ EInputPreProcessorType::PreEngine, 0 })))
		{
			return false;
		}

		SlateApplication.ProcessKeyDownEvent(MakeKeyEvent(EKeys::K));
		SlateApplication.UnregisterInputPreProcessor(Processor);

		if (!TestTrue(TEXT("The preprocessor bound the listener"), Recorder.IsSet()))
		{
			return false;
		}
		const FRecordedRoute* Consumed = Recorder->Routes.FindByPredicate([](const FRecordedRoute& Route)
		{
			return Route.PreprocessorName == FName(TEXT("SlateInputRoutedTestProcessor"));
		});
		TestNotNull(TEXT("A listener bound in the consuming callback gets the report"), Consumed);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlateInputRoutedTouchEnterDepthTest, "Slate.Input.RoutedDelegate.InputSentFromTouchMouseEnterDepth", TestFlags)

	bool FSlateInputRoutedTouchEnterDepthTest::RunTest(const FString& Parameters)
	{
		if (SkipWithoutSlate(*this))
		{
			return true;
		}
		// Without rendering there is no hit-test grid for the touch to find the image.
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: needs Slate painting, which -nullrhi turns off."));
			return true;
		}

		FSlateApplication& SlateApplication = FSlateApplication::Get();
		if (SlateApplication.IsFakingTouchEvents())
		{
			AddInfo(TEXT("Skipped: Slate sends no mouse enter on a touch start while it fakes touch events."));
			return true;
		}

		const TSharedRef<SNotificationSendsKeyImage> EnterImage = SNew(SNotificationSendsKeyImage).SendOnEnter(true);
		FTestWindowScope Scope(EnterImage);

		FWidgetPath PathToImage;
		if (!TestTrue(TEXT("The image is in a visible window"), SlateApplication.FindPathToWidget(EnterImage, PathToImage)))
		{
			return false;
		}

		const FVector2D Center = FVector2D(PathToImage.Widgets.Last().Geometry.GetAbsolutePositionAtCoordinates(FVector2f(0.5f, 0.5f)));
		const uint32 TouchUser = SlateApplication.GetUserIndexForMouse();
		const FPointerEvent TouchStart(TouchUser, ETouchIndex::Touch1, Center, Center, 1.0f, /*bPressLeftMouseButton*/ true);
		const FPointerEvent TouchEnd(TouchUser, ETouchIndex::Touch1, Center, Center, 0.0f, /*bPressLeftMouseButton*/ false);

		FScopedRouteRecorder Recorder;
		SlateApplication.ProcessTouchStartedEvent(Scope.Window->GetNativeWindow(), TouchStart);
		SlateApplication.ProcessTouchEndedEvent(TouchEnd);

		if (!TestTrue(TEXT("The image got its mouse enter"), EnterImage->bKeySent))
		{
			return false;
		}
		const FRecordedRoute* KeyUp = Recorder.Routes.FindByPredicate([](const FRecordedRoute& Route)
		{
			return Route.Event == ESlateDebuggingInputEvent::KeyUp && Route.PreprocessorName.IsNone();
		});
		if (TestNotNull(TEXT("The key up sent from the mouse enter is reported"), KeyUp))
		{
			TestEqual(TEXT("A key up a widget sent from its touch mouse enter is depth 2"), KeyUp->InputDepth, 2);
		}
		return true;
	}
}

#endif // WITH_AUTOMATION_WORKER && PLATFORM_DESKTOP
