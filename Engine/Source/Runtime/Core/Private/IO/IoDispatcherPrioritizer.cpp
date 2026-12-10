// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IO/IoDispatcherPrioritizer.h"

#include "IO/IoChunkMetadataSink.h"
#include "IO/IoDispatcher.h"            // for LogIoDispatcher
#include "IO/IoStoreChunkMetadata.h"    // public free-function declarations
#include "Logging/LogMacros.h"

#include <atomic>

namespace UE::IoStore::Private
{
	// IIoChunkMetadataSink remains a global — the producer-side public API
	// (AddChunkMetadata / RemoveChunkMetadata / GetChunkMetadata in
	// IoStoreChunkMetadata.h) is naturally global, so the sink it forwards to
	// is too. The prioritizer used to live next to it but is now per-backend
	// (see FHttpIoDispatcher::SetPrioritizer / GetPrioritizer in
	// OnDemandCore/Public/IO/HttpIoDispatcher.h).
	static std::atomic<IIoChunkMetadataSink*> GMetadataSink{ nullptr };

	// Set by RequestPriorityUpdate, consumed by whichever backend honors
	// a prioritizer. Kept global because it's a signal, not an instance pointer
	// — multiple backends can drain the same flag if they each have their own
	// prioritizer wired up.
	static std::atomic<bool> GUpdatePriorityRequested{ false };
}

//
// IIoDispatcherPrioritizer
//

void IIoDispatcherPrioritizer::RequestPriorityUpdate()
{
	UE::IoStore::Private::GUpdatePriorityRequested.store(true, std::memory_order_release);
}

bool IIoDispatcherPrioritizer::ConsumePriorityUpdateRequest()
{
	return UE::IoStore::Private::GUpdatePriorityRequested.exchange(false, std::memory_order_acq_rel);
}

//
// IIoChunkMetadataSink
//

IIoChunkMetadataSink* IIoChunkMetadataSink::Get()
{
	return UE::IoStore::Private::GMetadataSink.load(std::memory_order_acquire);
}

void IIoChunkMetadataSink::Set(IIoChunkMetadataSink* InSink)
{
	if (InSink != nullptr)
	{
		IIoChunkMetadataSink* Expected = nullptr;
		if (!UE::IoStore::Private::GMetadataSink.compare_exchange_strong(
			Expected, InSink,
			std::memory_order_release, std::memory_order_acquire))
		{
			UE_LOG(LogIoDispatcher, Warning,
				TEXT("IIoChunkMetadataSink::Set() called but an instance is already registered. Keeping the existing instance."));
		}
	}
	else
	{
		UE::IoStore::Private::GMetadataSink.store(nullptr, std::memory_order_release);
	}
}

//
// Public free functions — forward to the registered metadata sink.
//

namespace UE::IoStore
{
	void AddChunkMetadata(const FIoChunkId& ChunkId, TConstArrayView<FChunkMetadataEntry> Metadata)
	{
		if (IIoChunkMetadataSink* Sink = IIoChunkMetadataSink::Get())
		{
			Sink->AddChunkMetadata(ChunkId, Metadata);
		}
	}

	void RemoveChunkMetadata(const FIoChunkId& ChunkId)
	{
		if (IIoChunkMetadataSink* Sink = IIoChunkMetadataSink::Get())
		{
			Sink->RemoveChunkMetadata(ChunkId);
		}
	}

	bool GetChunkMetadata(const FIoChunkId& ChunkId, TMap<FName, FChunkMetadataValue>& OutValues)
	{
		if (IIoChunkMetadataSink* Sink = IIoChunkMetadataSink::Get())
		{
			return Sink->GetChunkMetadata(ChunkId, OutValues);
		}
		return false;
	}
}
