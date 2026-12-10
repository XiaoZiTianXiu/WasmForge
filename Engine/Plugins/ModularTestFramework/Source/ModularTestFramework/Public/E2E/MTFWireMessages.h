// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NameTypes.h"

#include "E2E/MTFWireReply.h"

#include "MTFWireMessages.generated.h"

// HandlerClass uses full path name (/Script/Module.Class); short names miss UClass lookup.
USTRUCT()
struct FMTFHandshakeEntry
{
	GENERATED_BODY()

	UPROPERTY()
	FName HandlerClass;

	UPROPERTY()
	FName FunctionName;

	UPROPERTY()
	uint32 Checksum = 0;
};

USTRUCT()
struct FMTFHandshakeRequest
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionGuid;

	UPROPERTY()
	TArray<FMTFHandshakeEntry> Expected;
};

USTRUCT()
struct FMTFHandshakeResponse
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionGuid;

	UPROPERTY()
	bool bAccepted = false;

	UPROPERTY()
	TArray<FName> MissingOrDrifted;
};

USTRUCT()
struct FMTFOpDispatch
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionGuid;

	UPROPERTY()
	int32 CorrelationId = 0;

	UPROPERTY()
	FName HandlerClass;

	UPROPERTY()
	FName FunctionName;

	UPROPERTY()
	TArray<uint8> MarshalledArgs;
};

// Hash-keyed dispatch for inline-lambda ops; reply uses the shared FMTFOpReply.
// Hash transmitted as int64 (FInt64Property is reflected; uint64 zeroes through MessageBus).
USTRUCT()
struct FMTFOpDispatchByHash
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionGuid;

	UPROPERTY()
	int32 CorrelationId = 0;

	UPROPERTY()
	int64 OpHash = 0;

	// True = look up GetServerOpRegistry; false = GetClientOpRegistry. Set by the dispatching role.
	UPROPERTY()
	bool bServerSide = false;

	UPROPERTY()
	TArray<uint8> MarshalledArgs;
};

USTRUCT()
struct FMTFOpReply
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionGuid;

	UPROPERTY()
	int32 CorrelationId = 0;

	UPROPERTY()
	bool bSucceeded = false;

	UPROPERTY()
	FString ErrorText;

	UPROPERTY()
	TArray<uint8> MarshalledReturn;

	UPROPERTY()
	TArray<FMTFRemoteFailure> Failures;
};

USTRUCT()
struct FMTFShutdownRequest
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionGuid;
};

// Workers publish for controller discovery.
USTRUCT()
struct FMTFWorkerAdvertisement
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionGuid;

	UPROPERTY()
	FName RoleTag;

	UPROPERTY()
	FString ListenAddress;

	// Server worker only: false while the project's server gate holds clients out; the controller then drops any listen address it cached for this role.
	UPROPERTY()
	bool bAcceptingClients = true;

	UPROPERTY()
	bool bGameNetConnected = false;

	UPROPERTY()
	FString LastConnectError;

	// False until configure-driven travel completes; controller gates handshake on this.
	UPROPERTY()
	bool bConfigured = false;

	// Worker reports false until IsSettled clears; controller gates role-ready on this so deferred worker init drains before tests dispatch.
	UPROPERTY()
	bool bSettled = false;

	// Worker still has test companions queued for retry.
	UPROPERTY()
	bool bCompanionsPending = false;

	// Server worker only: session hosted a client then hit zero connections since the last travel. Pool reads this to decide whether a re-Configure must travel (emptied sessions carry the host's armed empty-server restart timers).
	UPROPERTY()
	bool bSessionEmptiedSinceTravel = false;

	// Server worker only: short map name + GameMode path of the live world, so the pool can predict whether a pending Configure will travel.
	UPROPERTY()
	FString CurrentMapName;

	UPROPERTY()
	FString CurrentGameModePath;

	// Server worker only: required map absent from this worker's cook, so the controller skips the suite instead of letting the worker Browse a missing map.
	UPROPERTY()
	bool bContentUnavailable = false;

	UPROPERTY()
	FString MissingContent;
};

USTRUCT()
struct FMTFWorkerLivenessPing
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionGuid;

	UPROPERTY()
	FName RoleTag;
};

// Controller wakes dormant workers on claim: a worker accepts iff SessionGuid == FApp::GetSessionId() and InstanceRoles names its FApp::GetInstanceId(), then mounts Companions and starts under the assigned role.
USTRUCT()
struct FMTFWorkerBootstrap
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionGuid;

	UPROPERTY()
	TArray<FString> Companions;

	// Per-worker role keyed by FApp::GetInstanceId() so one broadcast wakes a server + N distinct clients; assumes per-process-unique instance ids (external workers must not share an explicit -InstanceId).
	UPROPERTY()
	TMap<FGuid, FName> InstanceRoles;
};

// Controller solicits dormant-worker presence over the doorbell instead of FAutomation FindWorkers, which a heavy worker defers until its asset registry finishes loading. A worker answers iff SessionGuid == FApp::GetSessionId(), reporting its FApp::GetInstanceId() for role assignment.
USTRUCT()
struct FMTFWorkerCensusPing
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionGuid;
};

USTRUCT()
struct FMTFWorkerCensusPong
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionGuid;

	UPROPERTY()
	FGuid InstanceId;

	// NAME_None until this doorbell accepts a bootstrap; the woken role afterwards, so a re-census pins the worker to it instead of positionally reassigning.
	UPROPERTY()
	FName WokenRoleTag;

	// Mirrors the launch-path role derivation: only a dedicated-server process can take the Server role, and it cannot join as a client.
	UPROPERTY()
	bool bDedicatedServer = false;
};

// Controller-side census record accumulated from doorbell pongs and FindWorkers responses; not itself a wire message.
struct FMTFDiscoveredWorker
{
	FGuid InstanceId;
	FName WokenRoleTag;
	bool bDedicatedServer = false;
};

// Sent after the server's listen address is known; client travels via UEngine::SetClientTravel.
USTRUCT()
struct FMTFConnectToServer
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionGuid;

	UPROPERTY()
	FString ServerURL;
};

// OpHash==0 is the reserved "absent" sentinel; MTF_OP's FNV-1a hash collision with 0 is bounded by 2^-64.
USTRUCT()
struct FMTFOpInvocation
{
	GENERATED_BODY()

	UPROPERTY()
	int64 OpHash = 0;

	UPROPERTY()
	bool bServerSide = false;

	UPROPERTY()
	TArray<uint8> MarshalledArgs;

	bool IsSet() const { return OpHash != 0; }
};

// Controller -> worker. Pushed once after the worker boots with -MTF.E2EWorker.WaitForConfig.
USTRUCT()
struct FMTFWorkerConfigure
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionGuid;

	UPROPERTY()
	TArray<FString> CompanionPlugins;

	UPROPERTY()
	FString MapURL;

	UPROPERTY()
	TMap<FString, FString> CVarOverrides;

	// Empty = no preference (resolver default); otherwise "Local" or "Remote" per LexToString(EModularTestResolutionPreference).
	// Pre-spawned workers only learn the controller's live preference here, not via their launch cmdline - see MTFWorkerLaunchStrategy.cpp.
	UPROPERTY()
	FString ResolutionPreference;

	// Pre-map-load setup op. Dispatched in HandleConfigure post-CVar / pre-ServerTravel so PostLoadMapWithWorld-style delegates installed here fire on the test map load.
	UPROPERTY()
	FMTFOpInvocation InitOp;

	// Symmetric cleanup. Stored on the endpoint at Configure; dispatched in HandleReset pre-ResetLevel so the slot returns to the pool without leaking test-installed state.
	UPROPERTY()
	FMTFOpInvocation CleanupOp;

	// Warm reuse: travel to the current map for a fresh GameSession + beacon host; back-to-back travels wedge a heavy GameFeature batch load.
	UPROPERTY()
	bool bRecycleSessionInPlace = false;
};

USTRUCT()
struct FMTFWorkerReset
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionGuid;
};

// Client leaves its game session: client travel back to the boot map when a live connection exists, UNetDriver::Shutdown() fallback otherwise (UDP has no FIN so UNetConnection::Timeout is the only natural close path).
USTRUCT()
struct FMTFDisconnectFromServer
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionGuid;
};
