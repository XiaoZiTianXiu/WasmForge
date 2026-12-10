// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringView.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Internationalization/Text.h"
#include "Math/Vector2D.h"
#include "Misc/App.h"
#include "Misc/AssertionMacros.h"
#include "Misc/AutomationTest.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "WESubsystem.h"
#include "WHRefCache.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"

namespace UE::WidgetExecutorTests
{
	/** Editor only: the tests open real windows and drive the editor's Slate application. */
	inline constexpr EAutomationTestFlags WidgetExecutorTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	/** The subsystem every test acts through, as C++ callers, Python and agents do. */
	inline UWidgetExecutorSubsystem& Executor()
	{
		UWidgetExecutorSubsystem* Subsystem = UWidgetExecutorSubsystem::Get();
		check(Subsystem);
		return *Subsystem;
	}

	/** Mints a ref the way Widget Finder does, through the shared cache. */
	inline FName RefOf(const TSharedPtr<SWidget>& Widget)
	{
		return UE::WidgetHelper::FWidgetRefCache::Get().GetOrAssignRef(Widget.ToSharedRef(), "t");
	}

	/** The live widget a response names, or null when it names none. */
	inline TSharedPtr<SWidget> ResolveTarget(const FWidgetExecutorInputRecipient& Target)
	{
		return Target.Type == EWidgetExecutorInputRecipientType::Widget
			? UE::WidgetHelper::FWidgetRefCache::Get().ResolveRef(FStringView(Target.Value))
			: nullptr;
	}

	/** Ticks Slate until Result is set, for the calls that spread their input over frames. Gives up after a few ticks. */
	template <typename ResponseType>
	void TickUntilResolved(const TSharedRef<TOptional<ResponseType>>& Result)
	{
		constexpr int32 MaxTicks = 8;
		for (int32 Tick = 0; Tick < MaxTicks && !Result->IsSet(); ++Tick)
		{
			FSlateApplication::Get().Tick();
		}
	}

	/** Starts PressKey, storing its response in Result once it resolves. Returns the id for CancelPressKey. */
	inline int32 StartPressKey(const FWidgetExecutorPressKeyRequest& Request, const TSharedRef<TOptional<FWidgetExecutorInputResponse>>& Result)
	{
		return Executor().StartPressKey(Request,
			UWidgetExecutorSubsystem::FOnInputResolved::CreateLambda([Result](const FWidgetExecutorInputResponse& Response)
			{
				*Result = Response;
			}));
	}

	/** Runs PressKey to its end and returns its response. The press and the release go out on separate frames. */
	inline FWidgetExecutorInputResponse PressKeyNow(const FWidgetExecutorPressKeyRequest& Request)
	{
		const TSharedRef<TOptional<FWidgetExecutorInputResponse>> Result = MakeShared<TOptional<FWidgetExecutorInputResponse>>();
		StartPressKey(Request, Result);
		TickUntilResolved(Result);

		FWidgetExecutorInputResponse Unresolved;
		Unresolved.Result = EWidgetExecutorInputResult::Refused;
		Unresolved.ErrorMessage = FText::AsCultureInvariant(TEXT("PressKey did not resolve within the ticks allowed"));
		return Result->Get(Unresolved);
	}

	/** Starts Click, storing its response in Result once it resolves. Returns the id for CancelClick. */
	inline int32 StartClick(const FWidgetExecutorClickRequest& Request, const TSharedRef<TOptional<FWidgetExecutorPointerResponse>>& Result)
	{
		return Executor().StartClick(Request,
			UWidgetExecutorSubsystem::FOnPointerResolved::CreateLambda([Result](const FWidgetExecutorPointerResponse& Response)
			{
				*Result = Response;
			}));
	}

	/** Runs Click to its end and returns its response. The press and the release go out on separate frames. */
	inline FWidgetExecutorPointerResponse ClickNow(const FWidgetExecutorClickRequest& Request)
	{
		const TSharedRef<TOptional<FWidgetExecutorPointerResponse>> Result = MakeShared<TOptional<FWidgetExecutorPointerResponse>>();
		StartClick(Request, Result);
		TickUntilResolved(Result);

		FWidgetExecutorPointerResponse Unresolved;
		Unresolved.Result = EWidgetExecutorInputResult::Refused;
		Unresolved.ErrorMessage = FText::AsCultureInvariant(TEXT("Click did not resolve within the ticks allowed"));
		return Result->Get(Unresolved);
	}

	/** Starts Drag, storing its response in Result once it resolves. Returns the id for CancelDrag. */
	inline int32 StartDrag(const FWidgetExecutorDragRequest& Request, const TSharedRef<TOptional<FWidgetExecutorPointerResponse>>& Result)
	{
		return Executor().StartDrag(Request,
			UWidgetExecutorSubsystem::FOnPointerResolved::CreateLambda([Result](const FWidgetExecutorPointerResponse& Response)
			{
				*Result = Response;
			}));
	}

	/** Opens the window a test class acts in, in front, with Content laid out so its widgets have geometry. */
	inline TSharedRef<SWindow> OpenTestWindow(const TCHAR* Title, const FVector2D& ClientSize, const TSharedRef<SWidget>& Content)
	{
		const FVector2D ScreenPosition(100.0, 100.0);
		const TSharedRef<SWindow> Window = SNew(SWindow)
			.Title(FText::FromString(Title))
			.ScreenPosition(ScreenPosition)
			.ClientSize(ClientSize)
			.SupportsMaximize(false)
			.SupportsMinimize(false)
			.FocusWhenFirstShown(true)
			[
				Content
			];

		FSlateApplication::Get().AddWindow(Window);
		Window->MoveWindowTo(ScreenPosition);
		Window->BringToFront();
		FSlateApplication::Get().Tick();
		return Window;
	}

	/** A Slate user index nothing uses, for the refusals that name a missing user. */
	inline int32 FindUnusedSlateUserIndex()
	{
		int32 UserIndex = 7;
		while (FSlateApplication::Get().GetUser(UserIndex).IsValid())
		{
			++UserIndex;
		}
		return UserIndex;
	}

	/**
	 * True, after saying why, when Slate cannot paint (eg: -nullrhi). Pointer input is hit-tested against painted widgets
	 * and screenshots read painted pixels, so tests that need them return early instead of failing.
	 */
	inline bool SkipWithoutPainting(FAutomationTestBase& TestRunner)
	{
		if (!FApp::CanEverRender())
		{
			TestRunner.AddInfo(TEXT("Skipped: needs Slate painting, which -nullrhi turns off."));
			return true;
		}
		return false;
	}
}
