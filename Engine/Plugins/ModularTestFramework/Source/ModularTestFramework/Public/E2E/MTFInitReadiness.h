// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::MTF::E2E
{
	// Value-shaped snapshot of one baseline role's init state so the readiness rule is unit-testable without a pool or a wire session. Defaults read as unknown-hostile: unconfigured and still recycling.
	struct FMTFRoleInitReadinessInputs
	{
		bool bWireReportsConfigured = false;
		bool bClaimedSlotRecycling = true;
	};

	// True when init may act on this role's wire-published state. A configured flag that arrived while the claimed slot was still recycling describes the previous suite's configuration, so a recycling slot is never ready however it reports.
	// Companion mounting is deliberately NOT gated here: a resolver's preconditions can depend on work that init itself drives, so a role held back for them would never be satisfied.
	MODULARTESTFRAMEWORK_API bool IsRoleReadyForInit(const FMTFRoleInitReadinessInputs& Inputs);

	enum class EMTFClientConnectRetry : uint8
	{
		Wait,
		Redispatch,
		Fail
	};

	// Value-shaped snapshot of one client's initial-connect state. Defaults read as nothing-dispatched-yet, which waits.
	struct FMTFClientConnectRetryInputs
	{
		bool bFrameworkDrivesConnect = false;
		bool bConnectDispatched = false;
		bool bClientEverConnected = false;
		// False until a dispatch stamps its time; an unstamped clock cannot be compared against the retry interval.
		bool bHasRecordedAttempt = false;
		double SecondsSinceLastAttempt = 0.0;
		double RetryIntervalSeconds = 0.0;
		bool bServerSettled = false;
		bool bHasServerListenAddress = false;
		int32 RetriesUsed = 0;
		int32 MaxRetries = 0;
		// Suppression bounds test budgets, not connect maintenance: an exhausted retry count keeps redispatching instead of failing out under -MTF.NoTimeouts.
		bool bTimeoutsSuppressed = false;
	};

	// Decides whether a client that has not reported its first connection gets another ConnectToServer. Fail means exhaustion against a settled, addressable server, which is a dead client rather than a slow one.
	MODULARTESTFRAMEWORK_API EMTFClientConnectRetry DecideClientConnectRetry(const FMTFClientConnectRetryInputs& Inputs);
}
