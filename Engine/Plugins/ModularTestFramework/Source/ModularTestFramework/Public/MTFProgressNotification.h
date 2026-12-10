// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "Internationalization/Text.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"

namespace UE::MTF
{

namespace Private
{
	class FMTFProgressNotification;
}

/**
 * Handle to the single "Modular Tests" progress toast shared by every stage of an MTF operation (resolve, mount,
 * wait for dispatch, run, unmount). The first scope acquired while no toast is active owns it; scopes acquired
 * while it is active join it and only update its text, so nested stages never open a toast of their own. A toast
 * that is canceling takes no joiners, so Acquire then opens a new one.
 * Headless (no Slate, or a commandlet) the scope still tracks cancellation but draws nothing.
 * Game thread only.
 */
class FMTFProgressScope
{
public:
	FMTFProgressScope() = default;

	/** An owner released without Complete closes the toast as failed. */
	MODULARTESTFRAMEWORK_API ~FMTFProgressScope();

	FMTFProgressScope(const FMTFProgressScope&) = delete;
	FMTFProgressScope& operator=(const FMTFProgressScope&) = delete;

	MODULARTESTFRAMEWORK_API FMTFProgressScope(FMTFProgressScope&& Other);
	MODULARTESTFRAMEWORK_API FMTFProgressScope& operator=(FMTFProgressScope&& Other);

	/** Joins the active toast, or opens a new one owned by the returned scope. */
	[[nodiscard]] static MODULARTESTFRAMEWORK_API FMTFProgressScope Acquire(const FText& ProgressText);

	/** Always opens a new toast owned by the returned scope. An active toast stays with its owner but takes no further joiners. */
	[[nodiscard]] static MODULARTESTFRAMEWORK_API FMTFProgressScope AcquireNew(const FText& ProgressText);

	/** True while a toast is open and not yet completed, including while it is canceling (when Acquire opens a new one instead of joining). */
	static MODULARTESTFRAMEWORK_API bool IsNotificationActive();

	bool IsValid() const
	{
		return Notification.IsValid();
	}

	bool IsOwner() const
	{
		return bOwner;
	}

	/** Throttled and de-duplicated. Text still inside the throttle window is dropped if the toast completes or starts canceling first. */
	MODULARTESTFRAMEWORK_API void SetProgressText(const FText& ProgressText);

	/** The owner closes the toast; a joined scope only reports the text, leaving the close to the owner. */
	MODULARTESTFRAMEWORK_API void Complete(const FText& ProgressText, bool bSuccess);

	/** Latched by the Cancel button, RequestCancel or MarkCanceled, for the lifetime of the toast. After MarkCanceled no handlers ran. */
	MODULARTESTFRAMEWORK_API bool IsCancelRequested() const;

	/** Latches the request and runs the cancel handlers synchronously, on the caller's stack. */
	MODULARTESTFRAMEWORK_API void RequestCancel();

	/** Latches the cancel without running the handlers, for a cancel that is already being carried out elsewhere,
	 *  so the toast reports it as canceled rather than stopped. Applies to the whole shared toast, from any scope. */
	MODULARTESTFRAMEWORK_API void MarkCanceled();

	/**
	 * Runs Handler once when cancel is requested; removed when this scope is released. The Cancel button only shows
	 * while at least one handler is registered, so an operation that cannot be safely aborted simply registers none.
	 * The toast's Cancel button runs handlers from end-of-frame, outside any FTSTicker tick; RequestCancel runs them on its caller's stack.
	 * Refused once the toast is canceling or complete, since that cancel has already run its handlers.
	 */
	MODULARTESTFRAMEWORK_API void SetCancelHandler(TFunction<void()> Handler);

	/** Releases this scope; see the destructor. */
	MODULARTESTFRAMEWORK_API void Reset();

private:
	TSharedPtr<Private::FMTFProgressNotification> Notification;
	FDelegateHandle CancelHandlerHandle;
	bool bOwner = false;
};

/**
 * For its lifetime, hides any active toast from Acquire and keeps new ones headless, so a test running inside a live
 * run can exercise ownership and cancellation without joining (or canceling) that run's toast.
 */
class FMTFProgressNotificationTestScope
{
public:
	MODULARTESTFRAMEWORK_API FMTFProgressNotificationTestScope();
	MODULARTESTFRAMEWORK_API ~FMTFProgressNotificationTestScope();

	FMTFProgressNotificationTestScope(const FMTFProgressNotificationTestScope&) = delete;
	FMTFProgressNotificationTestScope& operator=(const FMTFProgressNotificationTestScope&) = delete;

private:
	TWeakPtr<Private::FMTFProgressNotification> HiddenNotification;
	bool bPreviousForceHeadless = false;
};

} // namespace UE::MTF
