// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GenericPlatformIoDispatcher.h"

/**
 * The web platform's file IoStore: the generic implementation (its file reads, request queue and completion), plus HTTP range
 * reads of the containers the page's manifest names (see WasmPlatformIoDispatcher.cpp), plugged in at StartCustomReads. Its reads
 * run synchronously, as the generic implementation's do, so it also serves a run without threads (PLATFORM_FILE_IOSTORE_WITHOUT_THREADS).
 */
class FWasmFileIoStoreImpl final : public FGenericFileIoStoreImpl
{
public:
	bool OpenContainer(const TCHAR* ContainerFilePath, uint64& ContainerFileHandle, uint64& ContainerFileSize) override;
	void CloseContainer(uint64 ContainerFileHandle) override;

protected:
	/** Container reads as concurrent HTTP range fetches; false (the generic file read) for a container read from its file */
	bool StartCustomReads(FFileIoStoreRequestQueue& RequestQueue, FFileIoStoreReadRequest* NextRequest) override;

private:
	FCriticalSection RangeUrlsCritical;
	TMap<uint64, FString> RangeUrls;    // container file handle -> its absolute URL, for the handles read by range fetches
};
