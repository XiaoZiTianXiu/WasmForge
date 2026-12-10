// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "Misc/Optional.h"
#include "Misc/CoreMiscDefines.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class SWidget;
enum class ESlateDebuggingInputEvent : uint8;
struct FWidgetExecutorInputRecipient;
struct FWidgetExecutorInputResponse;

namespace UE::WidgetExecutor::Private
{
	/** Names a widget in a response, with a ref any tool takes. Type None when the widget is gone. */
	FWidgetExecutorInputRecipient MakeWidgetRecipient(const TWeakPtr<SWidget>& WeakWidget);

	/** Which part of an action sent an event, so the response can name where the action's main event went. */
	enum class EInputStep : uint8
	{
		Move,
		Press,
		Release,
		Wheel,
		Touch,
		Key,
		KeyUp,
		Char,
		Analog,
	};

	/** One pass of an event through Slate, or an input preprocessor consuming it. */
	struct FCapturedRoute
	{
		EInputStep Step = EInputStep::Move;
		ESlateDebuggingInputEvent Event{};
		TWeakPtr<SWidget> Target;
		TWeakPtr<SWidget> Handler;
		FName PreprocessorName;
		bool bHandled = false;
		/** False for notification passes nothing can handle (mouse and drag enter and leave), listed only when something did. */
		bool bCanBeHandled = true;
	};

	/** Everything the input of one action did in Slate, across the frames it spans. Game thread only. */
	class FInputCaptureLog
	{
	public:
		/**
		 * Fills the response from what was captured. Target is where the first event of PrimaryStep went, Handler
		 * what consumed the action's last handled event. Pointer moves only count when PrimaryStep is Move, since a
		 * click's move to its target is not what the caller asked about. Leaves a Refused response untouched.
		 */
		void Fill(FWidgetExecutorInputResponse& Response, EInputStep PrimaryStep) const;

	private:
		friend class FScopedInputCapture;

		TArray<FCapturedRoute> Routes;

		/** True when passes were left out of Routes, which is capped so a long action cannot grow it without bound. */
		bool bDroppedRoutes = false;

		/** Steps whose Process call reported the event handled, for events Slate handles without routing them. */
		TArray<EInputStep> HandledSteps;
	};

	/**
	 * Makes Log the destination of every FScopedInputCapture on the game thread while alive, so an action can collect
	 * what its input did without threading the log through the shared send functions. Nests, restoring the previous
	 * log on destruction.
	 */
	class FScopedInputCaptureLog
	{
	public:
		explicit FScopedInputCaptureLog(FInputCaptureLog& Log);
		~FScopedInputCaptureLog();

		UE_NONCOPYABLE(FScopedInputCaptureLog)

	private:
		FInputCaptureLog* PreviousLog = nullptr;
	};

	/**
	 * Keeps Slate handling device input while the application is not the foreground one, for as long as any instance
	 * is alive, as when an agent drives the editor from a terminal. Slate's own setting is put back with the last one.
	 *
	 * Input preprocessors otherwise ignore the event: CommonInput then leaves CommonUI in its previous input mode
	 * (eg: gamepad), and a CommonUI button may only take focus from a click. Slate also clears the hover of whatever
	 * is under the pointer on its next tick, since it only looks under the cursor of an active application, and a
	 * button that is no longer hovered does not click when its press is released.
	 */
	class FScopedInactiveAppInput
	{
	public:
		FScopedInactiveAppInput();
		~FScopedInactiveAppInput();

		UE_NONCOPYABLE(FScopedInactiveAppInput)

	private:
		/** False when Slate was not running, so there is nothing to put back. */
		bool bCounted = false;
	};

	/**
	 * Wraps one synchronous FSlateApplication::Process*Event call, as every event Widget Executor sends is.
	 *
	 * Records every routing pass Slate reports while alive into the current FScopedInputCaptureLog, if any, so input
	 * from other sources between frames is never recorded. Passes deeper than the shallowest one come from input a
	 * handler sent while handling ours, and are dropped.
	 *
	 * Also counts the event while the application is not the foreground one. See FScopedInactiveAppInput.
	 */
	class FScopedInputCapture
	{
	public:
		explicit FScopedInputCapture(EInputStep InStep);
		~FScopedInputCapture();

		UE_NONCOPYABLE(FScopedInputCapture)

		/** Pass the Process call's return value, which also covers events Slate handles without routing them. */
		void SetProcessResult(bool bHandled)
		{
			bProcessHandled = bHandled;
		}

	private:
		struct FPendingRoute
		{
			FCapturedRoute Route;
			int32 InputDepth = 0;
		};

		FInputCaptureLog* Log = nullptr;
		EInputStep Step;
		bool bProcessHandled = false;
		FScopedInactiveAppInput InactiveAppInput;
		TArray<FPendingRoute> Pending;
		FDelegateHandle Handle;
	};
}
