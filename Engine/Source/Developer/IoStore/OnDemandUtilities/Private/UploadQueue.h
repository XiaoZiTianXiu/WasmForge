// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IO/IoBuffer.h"

#include <Async/Future.h>
#include <Containers/Array.h>
#include <Containers/Queue.h>
#include <Containers/StringView.h>
#include <Containers/UnrealString.h>
#include <String/LexFromString.h>

namespace UE
{
	class FS3Client;
}

namespace UE::IoStore::Tool
{

////////////////////////////////////////////////////////////////////////////////
// s3 upload helper.... 
class FTransferQueue
{
public:

	struct FQueueEntry;
	using CallbackFun = TFunction<bool(FS3Client&, const FString&, const FQueueEntry&)>;

	FTransferQueue(UE::FS3Client& Client, const FString& Bucket, int32 ThreadCount, CallbackFun InCallback = nullptr);
	bool Enqueue(FStringView Key, FIoBuffer Payload);
	bool Enqueue(FStringView Key);
	bool Flush();

	struct FQueueEntry
	{
		FString Key;
		FIoBuffer Payload;
	};

private:
	void ThreadEntry();

	UE::FS3Client& Client;
	TArray<TFuture<void>> Threads;
	FString Bucket;
	FCriticalSection CriticalSection;
	TQueue<FQueueEntry> Queue;
	FEventRef WakeUpEvent;
	FEventRef TransferCompleteEvent;
	std::atomic_int32_t ConcurrentUploads{ 0 };
	std::atomic_int32_t ActiveThreadCount{ 0 };
	std::atomic_int32_t ErrorCount{ 0 };
	std::atomic_bool bCompleteAdding{ false };
	CallbackFun Callback;
};

} // namespace UE::IoStore::Tool
