// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "FIoStoreScript.h"

class SIoStoreDependencyViewer;
class SWindow;

/**
 * Script execution engine - runs IoStore scripts one step at a time.
 * Tick() is called directly from the main loop (not via FTSTicker, to avoid
 * re-entrancy since FContainerLoadingProgress::TickUI() also ticks FTSTicker).
 * GUI window remains visible during execution.
 */
class FIoStoreScriptRunner
{
public:
	/**
	 * Create and start a script runner
	 * @param InViewer - The viewer widget to control
	 * @param InWindow - The viewer window (for title updates, etc.)
	 * @param InScript - The script to execute
	 */
	FIoStoreScriptRunner(TSharedPtr<SIoStoreDependencyViewer> InViewer,
		TSharedPtr<SWindow> InWindow,
		const FIoStoreScript& InScript);

	~FIoStoreScriptRunner();

	/**
	 * Tick the script runner - call this from the main loop each frame
	 * @param DeltaTime - Time since last frame
	 * @return true if script is still running, false if finished
	 */
	bool Tick(float DeltaTime);

	/**
	 * Request cancellation of script execution
	 */
	void RequestCancel();

	/**
	 * Check if script has finished executing
	 */
	bool IsFinished() const { return bIsFinished; }

	/**
	 * Get the final exit code (0 = success, non-zero = error)
	 */
	int32 GetExitCode() const { return ExitCode; }

private:
	/**
	 * Execute a single step
	 * @param Step - The step to execute
	 * @param OutError - Error message if execution fails
	 * @return true if successful, false on error
	 */
	bool ExecuteStep(const FIoStoreScriptStep& Step, FString& OutError);

	/**
	 * Show an error dialog and exit
	 */
	void ShowErrorAndExit(const FString& ErrorMessage);

	TSharedPtr<SIoStoreDependencyViewer> Viewer;
	TSharedPtr<SWindow> Window;
	FIoStoreScript Script;

	int32 CurrentStep = 0;
	float WaitRemaining = 0.0f;
	bool bWaiting = false;
	bool bWaitingForOperation = false;  // true while waiting on Viewer->IsOperationInProgress()
	bool bIsFinished = false;
	bool bCancelRequested = false;
	int32 ExitCode = 0;

	// Cached paths for zen and oidc executables
	FString ZenExePath;
	FString OidcExePath;
};
