// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "E2E/MTFRoles.h"
#include "IMessageContext.h"

#include "MTFRemoteRoles.generated.h"

class FMTFWireSession;

// MultiProcess roles. ConfigureHandlerInstance flips handlers into proxy mode so MTF_*_OP_N
// stubs marshal over the bus instead of calling _Impl locally.
UCLASS(MinimalAPI)
class UMTFServerRole_Remote : public UMTFServerRole
{
	GENERATED_BODY()

public:
	virtual bool IsReady() const override;

	MODULARTESTFRAMEWORK_API void SetWireContext(FMTFWireSession* InWireSession, const FMessageAddress& InWorkerAddress);

protected:
	virtual void OnBackendShutdown() override;
	virtual void ConfigureHandlerInstance(UMTFServerOpHandler* Handler) override;
	virtual TFuture<FMTFOpReplyResult> DispatchOpHashedOverWireAsync(uint64 OpHash, bool bServerSide, TArray<uint8> ArgBytes) override;
	virtual bool IsProxyMode() const override;
	virtual bool IsWorkerLive(double SilentCap) const override;

private:
	// Non-UPROPERTY: FMTFWireSession is module-private, FMessageAddress isn't a USTRUCT. Backend owns wire session and outlives this role.
	FMTFWireSession* WireSession = nullptr;
	FMessageAddress WorkerAddress;
};

UCLASS(MinimalAPI)
class UMTFClientRole_Remote : public UMTFClientRole
{
	GENERATED_BODY()

public:
	virtual bool IsConnected() const override;

	MODULARTESTFRAMEWORK_API void SetWireContext(FMTFWireSession* InWireSession, const FMessageAddress& InWorkerAddress);

protected:
	virtual void OnBackendShutdown() override;
	virtual void ConfigureHandlerInstance(UMTFClientOpHandler* Handler) override;
	virtual TFuture<FMTFOpReplyResult> DispatchOpHashedOverWireAsync(uint64 OpHash, bool bServerSide, TArray<uint8> ArgBytes) override;
	virtual bool IsProxyMode() const override;
	virtual bool IsWorkerLive(double SilentCap) const override;

private:
	FMTFWireSession* WireSession = nullptr;
	FMessageAddress WorkerAddress;
};
