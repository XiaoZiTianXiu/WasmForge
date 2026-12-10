// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/List.h"
#include "HAL/CriticalSection.h"
#include "Templates/Tuple.h"
#include "HAL/Runnable.h"
#include "Containers/Map.h"
#include "IO/IoDispatcher.h"
#include "IoDispatcherFileBackendTypes.h"
#include "ProfilingDebugging/CountersTrace.h"

class FGenericFileIoStoreEventQueue
{
public:
	FGenericFileIoStoreEventQueue();
	~FGenericFileIoStoreEventQueue();
	void ServiceNotify();
	void ServiceWait();

private:
	FEvent* ServiceEvent = nullptr;
};

class FGenericFileIoStoreImpl : public IPlatformFileIoStore
{
public:
	FGenericFileIoStoreImpl();
	~FGenericFileIoStoreImpl();
	void Initialize(const FInitializePlatformFileIoStoreParams& Params) override
	{
		WakeUpDispatcherThreadDelegate = Params.WakeUpDispatcherThreadDelegate;
		BufferAllocator = Params.BufferAllocator;
		BlockCache = Params.BlockCache;
		Stats = Params.Stats;
	}
	bool OpenContainer(const TCHAR* ContainerFilePath, uint64& ContainerFileHandle, uint64& ContainerFileSize) override;
	void CloseContainer(uint64 ContainerFileHandle) override;
	bool CreateCustomRequests(FFileIoStoreResolvedRequest& ResolvedRequest, FFileIoStoreReadRequestList& OutRequests) override
	{
		return false;
	}
	bool StartRequests(FFileIoStoreRequestQueue& RequestQueue) override;
	void GetCompletedRequests(FFileIoStoreReadRequestList& OutRequests) override;

	virtual void ServiceNotify() override
	{
		EventQueue.ServiceNotify();
	}
	virtual void ServiceWait() override
	{
		EventQueue.ServiceWait();
	}
protected:
	/**
	 * Lets a derived implementation read NextRequest its own way (with the requests it pops from RequestQueue). Returns true when it
	 * took NextRequest: it then completes NextRequest and every request it popped. AcquiredBuffer is NextRequest's buffer. False
	 * (the default): StartRequests reads NextRequest from its file.
	 */
	virtual bool StartCustomReads(FFileIoStoreRequestQueue& RequestQueue, FFileIoStoreReadRequest* NextRequest)
	{
		return false;
	}
	/** Reads Request (its Buffer set) from its container file, retrying a failed seek or read, and stores it in the block cache. The caller reports its start to Stats */
	void ReadFromFile(FFileIoStoreReadRequest* Request);

	const FWakeUpIoDispatcherThreadDelegate* WakeUpDispatcherThreadDelegate = nullptr;
	FGenericFileIoStoreEventQueue EventQueue;
	FFileIoStoreBufferAllocator* BufferAllocator = nullptr;
	FFileIoStoreBlockCache* BlockCache = nullptr;
	FFileIoStoreStats* Stats = nullptr;
	FFileIoStoreBuffer* AcquiredBuffer = nullptr;

	FCriticalSection CompletedRequestsCritical;
	FFileIoStoreReadRequestList CompletedRequests;
#if COUNTERSTRACE_ENABLED
	uint64 PreviousFileHandle = 0;
#endif
};

