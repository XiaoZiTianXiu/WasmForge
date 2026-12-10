// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Templates/Function.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#if WITH_DEV_AUTOMATION_TESTS

class UKimodoSettings;
struct FAnimGenOfflineInferenceInput;
struct FAnimGenOfflineWorkerControlResult;
struct FAnimGenOfflineWorkerStatus;

namespace UE::Kimodo::Scripting
{
	/** What a test puts in place of the editor state the Kimodo tools act on. A member that is left unset keeps the real thing. */
	struct FTestOverrides
	{
		// The settings object the tools read and change in place of the user settings, and the config file they save it to.
		TWeakObjectPtr<UKimodoSettings> Settings;
		FString SettingsConfigFilename;

		// Called in place of the shutdown of the inference workers of the editor, which also cancels every generation.
		TFunction<void()> ShutdownWorkers;

		// Fills the statuses of the inference workers in place of reading the real workers.
		TFunction<void(TArray<FAnimGenOfflineWorkerStatus>&)> GatherWorkerStatuses;

		// How long the cache clear waits for a worker that is still exiting, in place of its real wait. Negative keeps the real wait.
		double WorkerExitWaitSeconds = -1.0;

		// Runs a request that generates nothing in place of the Kimodo worker: the input, the wait in seconds and whether a worker may start.
		TFunction<bool(const FAnimGenOfflineInferenceInput&, double, bool, FAnimGenOfflineWorkerControlResult&, FString&)> RunWorkerControlRequest;
	};

	/** Puts test overrides in place while it is alive, so a test never stops the workers or changes the settings of the editor it runs in. */
	class FScopedTestOverrides final
	{
	public:
		explicit FScopedTestOverrides(const FTestOverrides& InOverrides);
		~FScopedTestOverrides();

		FScopedTestOverrides(const FScopedTestOverrides&) = delete;
		FScopedTestOverrides& operator=(const FScopedTestOverrides&) = delete;

	private:
		const FTestOverrides* PreviousOverrides = nullptr;
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
