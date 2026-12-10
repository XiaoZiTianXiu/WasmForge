// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ModelContextProtocol.h"
#include "ModelContextProtocolCapabilities.h"

#include "HttpResultCallback.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"

#include "ModelContextProtocolSession.generated.h"

class FInternetAddr;
class FJsonValue;
struct FHttpConnectionLiveness;
struct IModelContextProtocolTool;
struct FModelContextProtocolToolRequestId;

MODELCONTEXTPROTOCOL_API uint32 GetTypeHash(const FModelContextProtocolToolRequestId& InRequestId);

UENUM()
enum struct EModelContextProtocolSessionStatus
{
	/** Server and client are handshaking */
	Initializing,
	
	/** Server and client are both initialized */
	Initialized,
};

USTRUCT()
struct FModelContextProtocolClientInfo
{
	GENERATED_BODY()

	UPROPERTY()
	FString Name;

	UPROPERTY()
	FString Title;

	UPROPERTY()
	FString Version;
};

USTRUCT()
struct FModelContextProtocolServerInfo
{
	GENERATED_BODY()

	UPROPERTY()
	FString Name;

	UPROPERTY()
	FString Title;

	UPROPERTY()
	FString Version;
};

USTRUCT()
struct FModelContextProtocolPingResult
{
	GENERATED_BODY()
};

USTRUCT()
struct FModelContextProtocolInitializeParams
{
	GENERATED_BODY()

	UPROPERTY()
	FString ProtocolVersion = UE::ModelContextProtocol::ProtocolVersion;

	UPROPERTY()
	FModelContextProtocolClientCapabilities Capabilities;

	UPROPERTY()
	FModelContextProtocolClientInfo ClientInfo;
};

USTRUCT()
struct FModelContextProtocolInitializeResult
{
	GENERATED_BODY()

	UPROPERTY()
	FString ProtocolVersion = UE::ModelContextProtocol::ProtocolVersion;

	UPROPERTY()
	FModelContextProtocolServerCapabilities Capabilities;

	UPROPERTY()
	FModelContextProtocolServerInfo ServerInfo;

	UPROPERTY()
	TOptional<FString> Instructions;
};

struct FModelContextProtocolToolRequestId
{
	FModelContextProtocolToolRequestId() = default;
	MODELCONTEXTPROTOCOL_API explicit FModelContextProtocolToolRequestId(const TSharedPtr<FJsonValue>& InRequestId, const FString& InSessionId = FString(), uint64 InInvocationSerial = 0);
	MODELCONTEXTPROTOCOL_API explicit FModelContextProtocolToolRequestId(const TSharedPtr<FJsonValue>& InRequestId, const FGuid& InInvocationId);

	FString SessionId;
	uint64 InvocationSerial = 0;
	FGuid InvocationId;

	const TSharedPtr<FJsonValue>& GetRequestId() const { return RequestId; }
	MODELCONTEXTPROTOCOL_API bool IsValid() const;

	MODELCONTEXTPROTOCOL_API bool operator==(const FModelContextProtocolToolRequestId& RHS) const;

	bool operator!=(const FModelContextProtocolToolRequestId& RHS) const
	{
		return !operator==(RHS);
	}

private:
	void InitializeRequestId();

	TSharedPtr<FJsonValue> RequestId;
	FString RequestIdKey;
	uint32 RequestIdHash = 0;
	uint8 RequestIdType = 0;
	bool bRequestIdValid = false;

	friend MODELCONTEXTPROTOCOL_API uint32 GetTypeHash(const FModelContextProtocolToolRequestId& InRequestId);
};

struct FModelContextProtocolToolContext
{
	FModelContextProtocolToolContext() = default;

	TSharedPtr<IModelContextProtocolTool> Tool;
	TSharedPtr<FJsonValue> ProgressToken;

	/** Cancellation's fallback write channel: it writes through `EventStreamWrite` when that is set, otherwise
	 * through this, never both, or it double-writes the same parked HTTP request. */
	FHttpResultCallback OnComplete;

	/** Set for every streamed call, where it writes into the response's body queue instead of calling `OnComplete`
	 * again. Carries the progress frames and, since `CancelActiveRequest` discriminates on `IsSet()`, the cancellation
	 * frame. Tests bind both fields to one callback to count writes across the pair, or leave this unset to exercise
	 * the unary branch. */
	FHttpResultCallback EventStreamWrite;

	/** Distinguishes this invocation from an earlier one that used the same id, so `HandleToolResult` cannot
	 * answer a reissued call with a cancelled invocation's late result. */
	uint64 InvocationSerial = 0;

	/** Copied because the request is recycled; expiry means connection teardown, while unset contexts have no connection to monitor. */
	TOptional<TWeakPtr<const FHttpConnectionLiveness>> ConnectionLiveness;

	double LastProgressSeconds = 0.0;
	int32 LastProgressValue = 0;
};

struct FModelContextProtocolRequestState
{
	TMap<FModelContextProtocolToolRequestId, FModelContextProtocolToolContext> ActiveRequests;

	/** Pre-incremented for each session tool call, so `InvocationSerial` 0 is never issued to one. */
	uint64 NextInvocationSerial = 0;

	/** Invocation serials prevent an older unreserved completion from releasing a newer reservation for the same client id. */
	TMap<FModelContextProtocolToolRequestId, uint64> CancelledRequestsPendingCompletion;
};

struct FModelContextProtocolSession : TSharedFromThis<FModelContextProtocolSession>
{
	explicit FModelContextProtocolSession(UE::ModelContextProtocol::EProtocolVersion InProtocolVersion) : NegotiatedProtocolVersion(InProtocolVersion) {}

	FString ID;
	EModelContextProtocolSessionStatus Status = EModelContextProtocolSessionStatus::Initializing;
	const UE::ModelContextProtocol::EProtocolVersion NegotiatedProtocolVersion;
	TSharedPtr<FInternetAddr> ClientAddress;
	FModelContextProtocolClientCapabilities ClientCapabilities;

	FModelContextProtocolRequestState RequestState;
};
