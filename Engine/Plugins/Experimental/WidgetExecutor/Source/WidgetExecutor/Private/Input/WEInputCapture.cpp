// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Input/WEInputCapture.h"
#include "Debugging/SlateDebugging.h"
#include "Framework/Application/SlateApplication.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"
#include "UObject/Class.h"
#include "WECommon.h"
#include "WETypes.h"
#include "WHRefCache.h"
#include "Widgets/SWidget.h"

namespace UE::WidgetExecutor::Private
{
	/** The log FScopedInputCapture writes to. Game thread only, like the actions that set it. */
	static FInputCaptureLog* GCurrentInputCaptureLog = nullptr;

	/** Most responses only need the first passes, and a long drag would otherwise list a pass per frame. */
	constexpr int32 MaxReportedRoutes = 32;

	/** Passes one action keeps, eg: a character event per typed character. Enough to tell what handled the action. */
	constexpr int32 MaxCapturedRoutes = 1024;

	/** Refs minted for routing targets, so they read apart from Widget Finder's query refs. */
	static const FLazyName RoutedWidgetRefPrefix("e");

	static bool CountsForAction(EInputStep Step, EInputStep PrimaryStep)
	{
		return Step != EInputStep::Move || PrimaryStep == EInputStep::Move;
	}

	FWidgetExecutorInputRecipient MakeWidgetRecipient(const TWeakPtr<SWidget>& WeakWidget)
	{
		FWidgetExecutorInputRecipient Recipient;
		if (const TSharedPtr<SWidget> Widget = WeakWidget.Pin())
		{
			Recipient.Type = EWidgetExecutorInputRecipientType::Widget;
			Recipient.Value = UE::WidgetHelper::FWidgetRefCache::Get().GetOrAssignRef(Widget.ToSharedRef(), RoutedWidgetRefPrefix).ToString();
			Recipient.Description = DescribeWidget(*Widget);
		}
		return Recipient;
	}

	static FWidgetExecutorInputRecipient MakeHandlerRecipient(const FCapturedRoute& Route)
	{
		if (!Route.bHandled)
		{
			return FWidgetExecutorInputRecipient();
		}

		if (!Route.PreprocessorName.IsNone())
		{
			FWidgetExecutorInputRecipient Recipient;
			Recipient.Type = EWidgetExecutorInputRecipientType::Preprocessor;
			Recipient.Value = Route.PreprocessorName.ToString();
			Recipient.Description = FString::Printf(TEXT("input preprocessor %s, which consumed the event before any widget saw it"),
				*Recipient.Value);
			return Recipient;
		}
		return MakeWidgetRecipient(Route.Handler);
	}

	static FWidgetExecutorInputRecipient MakeApplicationRecipient()
	{
		FWidgetExecutorInputRecipient Recipient;
		Recipient.Type = EWidgetExecutorInputRecipientType::Application;
		Recipient.Description = TEXT("Slate itself, without routing the event to a widget (eg: Escape cancelling a drag-drop)");
		return Recipient;
	}

	void FInputCaptureLog::Fill(FWidgetExecutorInputResponse& Response, EInputStep PrimaryStep) const
	{
		if (Response.WasRefused() && !Response.ErrorMessage.IsEmpty())
		{
			return;
		}

		const FCapturedRoute* LastHandled = nullptr;
		const FCapturedRoute* FirstPrimary = nullptr;
		for (const FCapturedRoute& Route : Routes)
		{
			if (!CountsForAction(Route.Step, PrimaryStep))
			{
				continue;
			}
			if (FirstPrimary == nullptr && Route.Step == PrimaryStep && Route.PreprocessorName.IsNone())
			{
				FirstPrimary = &Route;
			}
			if (Route.bHandled)
			{
				LastHandled = &Route;
			}
		}

		Response.Routes.Reset();
		Response.bRoutesTruncated = bDroppedRoutes;
		for (const FCapturedRoute& Route : Routes)
		{
			const bool bListed = Route.bHandled || (Route.Step != EInputStep::Move && Route.bCanBeHandled);
			if (!bListed)
			{
				continue;
			}
			if (Response.Routes.Num() == MaxReportedRoutes)
			{
				Response.bRoutesTruncated = true;
				break;
			}

			FWidgetExecutorInputRoute& Reported = Response.Routes.AddDefaulted_GetRef();
			Reported.Event = StaticEnum<ESlateDebuggingInputEvent>()->GetNameStringByValue(static_cast<int64>(Route.Event));
			Reported.Target = MakeWidgetRecipient(Route.Target);
			Reported.Handler = MakeHandlerRecipient(Route);
		}

		Response.Target = FirstPrimary ? MakeWidgetRecipient(FirstPrimary->Target) : FWidgetExecutorInputRecipient();
		if (LastHandled)
		{
			Response.Result = EWidgetExecutorInputResult::Handled;
			Response.Handler = MakeHandlerRecipient(*LastHandled);
		}
		else if (HandledSteps.ContainsByPredicate([PrimaryStep](EInputStep Step) { return CountsForAction(Step, PrimaryStep); }))
		{
			Response.Result = EWidgetExecutorInputResult::Handled;
			Response.Handler = MakeApplicationRecipient();
		}
		else
		{
			Response.Result = EWidgetExecutorInputResult::Unhandled;
			Response.Handler = FWidgetExecutorInputRecipient();
			// Widgets react to hover and to a key's release without consuming the event, so that is no failure to explain.
			const bool bUnhandledIsNormal = PrimaryStep == EInputStep::Move || PrimaryStep == EInputStep::KeyUp;
			if (Response.ErrorMessage.IsEmpty() && !bUnhandledIsNormal)
			{
				Response.ErrorMessage = FText::AsCultureInvariant(Response.Target.Type == EWidgetExecutorInputRecipientType::Widget
					? FString::Printf(TEXT("nothing handled the input; it went to %s (%s) and its ancestors"), *Response.Target.Description,
						*Response.Target.Value)
					: FString(TEXT("nothing handled the input, and Slate routed it to no widget")));
			}
		}
	}

	FScopedInputCaptureLog::FScopedInputCaptureLog(FInputCaptureLog& Log)
		: PreviousLog(GCurrentInputCaptureLog)
	{
		check(IsInGameThread());
		GCurrentInputCaptureLog = &Log;
	}

	FScopedInputCaptureLog::~FScopedInputCaptureLog()
	{
		GCurrentInputCaptureLog = PreviousLog;
	}

	/** How many FScopedInactiveAppInput are alive, and Slate's setting before the first. Game thread only. */
	static int32 GInactiveAppInputCount = 0;
	static bool GSavedHandleInputWhenNotActive = false;

	FScopedInactiveAppInput::FScopedInactiveAppInput()
	{
		if (!FSlateApplication::IsInitialized())
		{
			return;
		}

		bCounted = true;
		if (GInactiveAppInputCount++ == 0)
		{
			FSlateApplication& SlateApp = FSlateApplication::Get();
			GSavedHandleInputWhenNotActive = SlateApp.GetHandleDeviceInputWhenApplicationNotActive();
			SlateApp.SetHandleDeviceInputWhenApplicationNotActive(true);
		}
	}

	FScopedInactiveAppInput::~FScopedInactiveAppInput()
	{
		if (bCounted && --GInactiveAppInputCount == 0 && FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().SetHandleDeviceInputWhenApplicationNotActive(GSavedHandleInputWhenNotActive);
		}
	}

	FScopedInputCapture::FScopedInputCapture(EInputStep InStep)
		: Log(GCurrentInputCaptureLog)
		, Step(InStep)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return;
		}

		if (Log == nullptr)
		{
			return;
		}

		Handle = FSlateApplication::Get().OnInputRouted().AddLambda([this](const FSlateInputRoutedArgs& Args)
		{
			FPendingRoute& Added = Pending.AddDefaulted_GetRef();
			Added.Route.Step = Step;
			Added.Route.Event = Args.Event;
			Added.Route.Target = Args.Target;
			Added.Route.Handler = Args.Handler;
			Added.Route.PreprocessorName = Args.PreprocessorName;
			Added.Route.bHandled = Args.bHandled;
			Added.Route.bCanBeHandled = Args.bCanBeHandled;
			Added.InputDepth = Args.InputDepth;
		});
	}

	FScopedInputCapture::~FScopedInputCapture()
	{
		if (!Handle.IsValid())
		{
			return;
		}
		if (FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().OnInputRouted().Remove(Handle);
		}

		// The plugin's own input is the shallowest. Deeper reports are input a widget or a preprocessor sent while handling it.
		int32 OwnDepth = MAX_int32;
		for (const FPendingRoute& Entry : Pending)
		{
			OwnDepth = FMath::Min(OwnDepth, Entry.InputDepth);
		}

		for (FPendingRoute& Entry : Pending)
		{
			if (Entry.InputDepth != OwnDepth)
			{
				continue;
			}
			if (Log->Routes.Num() < MaxCapturedRoutes)
			{
				Log->Routes.Add(MoveTemp(Entry.Route));
			}
			else
			{
				Log->bDroppedRoutes = true;
			}
		}
		if (bProcessHandled)
		{
			Log->HandledSteps.Add(Step);
		}
	}
}
