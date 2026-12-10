// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "Templates/Function.h"
#include "Templates/PimplPtr.h"

namespace UE::ModelContextProtocol
{
	class FModalDialogPumpAccessor;
}

/**
 * Services the MCP server while a modal dialog or slow task stalls the core ticker: Slate modals from the modal-loop tick, native dialogs
 * from a platform timer between FCoreDelegates::PreModal and PostModal, and slow tasks from their progress updates.
 * FPlatformMisc::MessageBoxExt does not broadcast PreModal, so it is not covered.
 */
class FModelContextProtocolModalDialogPump
{
	friend class UE::ModelContextProtocol::FModalDialogPumpAccessor;

public:

	/** Must be called on the game thread. */
	MODELCONTEXTPROTOCOLEDITOR_API explicit FModelContextProtocolModalDialogPump(TFunction<void(float)> InServiceServer);
	MODELCONTEXTPROTOCOLEDITOR_API ~FModelContextProtocolModalDialogPump();

	FModelContextProtocolModalDialogPump(const FModelContextProtocolModalDialogPump&) = delete;
	FModelContextProtocolModalDialogPump& operator=(const FModelContextProtocolModalDialogPump&) = delete;

	MODELCONTEXTPROTOCOLEDITOR_API bool IsNativeDialogTimerActive() const;

	/** Called by the platform timer. */
	UE_INTERNAL MODELCONTEXTPROTOCOLEDITOR_API void OnNativeDialogTimer();

private:

	/** The platform timer, defined in the .cpp so that platform headers stay out of this file. */
	struct FNativeDialogTimer;

	UE_INTERNAL MODELCONTEXTPROTOCOLEDITOR_API void HandleSlateModalLoopTick(float DeltaTime);
	void HandleSlowTaskProgress();
	UE_INTERNAL MODELCONTEXTPROTOCOLEDITOR_API void HandlePreModal();
	UE_INTERNAL MODELCONTEXTPROTOCOLEDITOR_API void HandlePostModal();

	void StartNativeDialogTimer();
	void StopNativeDialogTimer();

	/** Calls ServiceServer unless already inside it. */
	void Service(float DeltaTime);

	TFunction<void(float)> ServiceServer;

	FDelegateHandle SlateModalLoopTickHandle;
	FDelegateHandle SlowTaskProgressHandle;
	FDelegateHandle PreModalHandle;
	FDelegateHandle PostModalHandle;

	/** PreModal/PostModal pairs can nest. */
	int32 NativeModalDepth = 0;

	/** Used to compute DeltaTime for the native dialog timer. */
	double LastNativeDialogServiceTime = 0.0;

	/** Used to compute and throttle DeltaTime for slow-task progress. */
	double LastSlowTaskServiceTime = 0.0;

	/** Blocks re-entry from a route handler that pumps events. */
	bool bIsServicing = false;

	TPimplPtr<FNativeDialogTimer> NativeDialogTimer;
};
