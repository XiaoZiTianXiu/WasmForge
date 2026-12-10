// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "MTFTimeoutSettings.generated.h"

UCLASS(config = Engine, defaultconfig, meta = (DisplayName = "Modular Test Framework Timeouts", MinimalAPI))
class UMTFTimeoutSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(config, EditAnywhere, Category = "Timeouts")
	double TestTotalSeconds = 600.0;

	UPROPERTY(config, EditAnywhere, Category = "Timeouts")
	double TickUntilDefaultSeconds = 10.0;

	UPROPERTY(config, EditAnywhere, Category = "Timeouts")
	double OpDispatchSeconds = 60.0;

	// Cap on WaitForResolversReady; covers a real interactive login (Valkyrie), not just a fast poll.
	UPROPERTY(config, EditAnywhere, Category = "Timeouts")
	double ResolverReadySeconds = 60.0;

	// Cap on a worker retrying a companion a resolver failed to resolve on the first mount attempt (eg
	// a resolver whose session-scoped state isn't valid until a client joins, which can't happen until
	// this same boot step finishes, so the first attempt is expected to leave it unresolved).
	UPROPERTY(config, EditAnywhere, Category = "Timeouts")
	double CompanionRetrySeconds = 120.0;

	// Backend-init waits do not participate in deadline propagation; pre-test, no budget exists yet.
	UPROPERTY(config, EditAnywhere, Category = "Timeouts|BackendInit")
	double HandshakeSeconds = 30.0;

	// Read by FMTFE2EWarmPool::Tick to drop slots whose process is alive but never advertised on MessageBus
	// (firewall, wrong adapter, CRT crash before bus init). Sized for a heavy cooked dedicated-server cold
	// boot; -MTF.NoTimeouts bypasses via the AreTimeoutsSuppressed gate.
	UPROPERTY(config, EditAnywhere, Category = "Timeouts|BackendInit")
	double WorkerSilentSeconds = 240.0;

	UPROPERTY(config, EditAnywhere, Category = "Timeouts|BackendInit")
	double OverallCeilingSeconds = 450.0;

	// Cap on the InProcess pre-start phases (drain wait + RequestPlaySession -> PostPIEStarted).
	UPROPERTY(config, EditAnywhere, Category = "Timeouts|BackendInit")
	double InProcessStartupSeconds = 60.0;

	// Delay between "all workers resolved" and the first handshake send.
	UPROPERTY(config, EditAnywhere, Category = "Timeouts|BackendInit")
	double BusSettleSeconds = 2.0;

	// Multiplied into every per-stage cap. The off switch is -MTF.NoTimeouts (AreTimeoutsSuppressed); this stays finite.
	UPROPERTY(config, EditAnywhere, Category = "Timeouts")
	double Scale = 1.0;

	// Multiplied into every per-stage cap like Scale, but only while a debugger is attached.
	UPROPERTY(config, EditAnywhere, Category = "Timeouts")
	double DebuggerScale = 3.0;

	// Upper bound on JIP additional-client slots the pool pre-spawns. Demand comes from the resolved suites' declared
	// counts; this caps the concurrent worker-editor footprint on memory-limited agents. Over-cap demand cold-spawns.
	UPROPERTY(config, EditAnywhere, Category = "Pool")
	int32 MaxConcurrentWarmAdditionalClients = 2;

	UMTFTimeoutSettings();

	static MODULARTESTFRAMEWORK_API const UMTFTimeoutSettings* Get();
};
