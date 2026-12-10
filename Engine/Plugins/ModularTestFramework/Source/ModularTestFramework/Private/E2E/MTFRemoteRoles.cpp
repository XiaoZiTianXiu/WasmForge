// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFRemoteRoles.h"

#include "E2E/MTFOpTransport.h"
#include "E2E/MTFWireSession.h"
#include "E2E/MTFWorkerLaunchStrategy.h"

namespace
{
	TFuture<FMTFOpReplyResult> DispatchOverWire(FMTFWireSession* WireSession, const FMessageAddress& WorkerAddress, uint64 OpHash, bool bServerSide, TArray<uint8> ArgBytes)
	{
		if (WireSession == nullptr)
		{
			FMTFOpReplyResult Result;
			Result.bSucceeded = false;
			Result.ErrorText = TEXT("WireSession not bound");
			return MakeFulfilledPromise<FMTFOpReplyResult>(MoveTemp(Result)).GetFuture();
		}

		return WireSession->DispatchOpByHash(WorkerAddress, OpHash, bServerSide, MoveTemp(ArgBytes));
	}
}

bool UMTFServerRole_Remote::IsReady() const
{
	// IsRoleSettled alone reports ready while bConfigured is still false post-spawn or mid-ServerTravel. Gate on Configured + Settled to match the client IsConnected shape.
	return WireSession != nullptr
		&& WireSession->IsRoleConfigured(UE::MTF::E2E::NAME_Server)
		&& WireSession->IsRoleSettled(UE::MTF::E2E::NAME_Server);
}

void UMTFServerRole_Remote::SetWireContext(FMTFWireSession* InWireSession, const FMessageAddress& InWorkerAddress)
{
	WireSession = InWireSession;
	WorkerAddress = InWorkerAddress;
}

void UMTFServerRole_Remote::ConfigureHandlerInstance(UMTFServerOpHandler* Handler)
{
	if (Handler != nullptr && WireSession != nullptr)
	{
		Handler->ConfigureAsProxy(MakePimpl<FMTFOpTransport>(WireSession, WorkerAddress));
	}
}

void UMTFServerRole_Remote::OnBackendShutdown()
{
	// Handler transports hold the same raw FMTFWireSession* about to be freed; drop them all.
	DropAllHandlers();
	WireSession = nullptr;
	WorkerAddress = FMessageAddress();
}

TFuture<FMTFOpReplyResult> UMTFServerRole_Remote::DispatchOpHashedOverWireAsync(uint64 OpHash, bool bServerSide, TArray<uint8> ArgBytes)
{
	return DispatchOverWire(WireSession, WorkerAddress, OpHash, bServerSide, MoveTemp(ArgBytes));
}

bool UMTFServerRole_Remote::IsProxyMode() const
{
	return WireSession != nullptr;
}

bool UMTFServerRole_Remote::IsWorkerLive(double SilentCap) const
{
	if (WireSession == nullptr)
	{
		return false;
	}

	const double SecondsSinceSignal = WireSession->SecondsSinceLastLivenessSignal(UE::MTF::E2E::NAME_Server);
	if (SecondsSinceSignal >= TNumericLimits<double>::Max())
	{
		return true;
	}

	return SecondsSinceSignal <= SilentCap;
}

bool UMTFClientRole_Remote::IsConnected() const
{
	if (WireSession == nullptr)
	{
		return false;
	}

	const FName ClientRoleTag = UE::MTF::E2E::ClientRoleName(GetIndex());

	// Wait for game-net (USOCK_Open) before tests run; bus handshake alone races replication tests.
	return WireSession->IsWorkerGameNetConnected(ClientRoleTag) && WireSession->IsRoleSettled(ClientRoleTag);
}

void UMTFClientRole_Remote::SetWireContext(FMTFWireSession* InWireSession, const FMessageAddress& InWorkerAddress)
{
	WireSession = InWireSession;
	WorkerAddress = InWorkerAddress;
}

void UMTFClientRole_Remote::ConfigureHandlerInstance(UMTFClientOpHandler* Handler)
{
	if (Handler != nullptr && WireSession != nullptr)
	{
		Handler->ConfigureAsProxy(MakePimpl<FMTFOpTransport>(WireSession, WorkerAddress));
	}
}

void UMTFClientRole_Remote::OnBackendShutdown()
{
	DropAllHandlers();
	WireSession = nullptr;
	WorkerAddress = FMessageAddress();
}

TFuture<FMTFOpReplyResult> UMTFClientRole_Remote::DispatchOpHashedOverWireAsync(uint64 OpHash, bool bServerSide, TArray<uint8> ArgBytes)
{
	return DispatchOverWire(WireSession, WorkerAddress, OpHash, bServerSide, MoveTemp(ArgBytes));
}

bool UMTFClientRole_Remote::IsProxyMode() const
{
	return WireSession != nullptr;
}

bool UMTFClientRole_Remote::IsWorkerLive(double SilentCap) const
{
	if (WireSession == nullptr)
	{
		return false;
	}

	const double SecondsSinceSignal = WireSession->SecondsSinceLastLivenessSignal(UE::MTF::E2E::ClientRoleName(GetIndex()));
	if (SecondsSinceSignal >= TNumericLimits<double>::Max())
	{
		return true;
	}

	return SecondsSinceSignal <= SilentCap;
}
