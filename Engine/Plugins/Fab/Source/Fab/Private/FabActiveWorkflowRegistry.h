// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"

class IFabWorkflow;

/**
 * Module-scoped owner of every in-flight Fab workflow.
 *
 * Workflows outlive the browser tab that starts them, so owning them from UFabBrowserApi left
 * their completion delegates firing on a collected UObject.
 */
class FFabActiveWorkflowRegistry
{
public:
	/**
	 * Takes ownership of the workflow and binds its completion and cancellation delegates, which
	 * this registry owns exclusively. Call before Execute() so a synchronous finish still
	 * unregisters.
	 *
	 * @return False if a workflow for the same asset id is already in flight, in which case the
	 *         workflow is neither stored nor bound and must not be executed.
	 */
	[[nodiscard]] static bool TryAddWorkflow(const TSharedRef<IFabWorkflow>& InWorkflow);

	/**
	 * Whether a workflow for this asset id is in flight.
	 *
	 * For reporting only. The answer can change before the caller acts on it, so TryAddWorkflow
	 * stays the check that refuses a duplicate.
	 */
	[[nodiscard]] static bool IsInFlight(const FString& AssetId);

	/** Releases and unbinds everything still in flight. Called at module shutdown. */
	static void Shutdown();
};
