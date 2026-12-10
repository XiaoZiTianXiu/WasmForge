// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "VisualLogger/VisualLoggerTraceDevice.h"

#if UE_DEBUG_RECORDING_ENABLED

#include "HAL/IConsoleManager.h"
#include "ObjectTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Serialization/MemoryWriter.h"
#include "Trace/Trace.inl"
#include "VisualLogger/VisualLoggerCustomVersion.h"
#include "UObject/UE5MainStreamObjectVersion.h"

UE_TRACE_MINIMAL_CHANNEL_DEFINE(VisualLoggerChannel, "Visual Logger entries (owner object, timing, serialized log data) recorded into the trace stream. Allows reviewing visual log data in Unreal Insights instead of a standalone .vlog file.");

UE_TRACE_MINIMAL_EVENT_BEGIN(VisualLogger, VisualLogEntryHeader)
	UE_TRACE_MINIMAL_EVENT_FIELD(uint32, ID)
	UE_TRACE_MINIMAL_EVENT_FIELD(uint64, Cycle)
	UE_TRACE_MINIMAL_EVENT_FIELD(double, RecordingTime)
	UE_TRACE_MINIMAL_EVENT_FIELD(uint64, OwnerID)
	UE_TRACE_MINIMAL_EVENT_FIELD(uint32, Size)
UE_TRACE_MINIMAL_EVENT_END()

UE_TRACE_MINIMAL_EVENT_BEGIN(VisualLogger, VisualLogEntryChunk)
	UE_TRACE_MINIMAL_EVENT_FIELD(uint32, ID)
	UE_TRACE_MINIMAL_EVENT_FIELD(uint16, ChunkNum)
	UE_TRACE_MINIMAL_EVENT_FIELD(uint16, Size)
	UE_TRACE_MINIMAL_EVENT_FIELD(uint8[], Data)
UE_TRACE_MINIMAL_EVENT_END()

// Single-event payload for entries that fit within one trace event.
// Avoids the Header + Chunk split (and the analyzer-side chunk reassembly + memcpy) for the common case.
UE_TRACE_MINIMAL_EVENT_BEGIN(VisualLogger, VisualLogEntrySmall)
	UE_TRACE_MINIMAL_EVENT_FIELD(uint64, Cycle)
	UE_TRACE_MINIMAL_EVENT_FIELD(double, RecordingTime)
	UE_TRACE_MINIMAL_EVENT_FIELD(uint64, OwnerID)
	UE_TRACE_MINIMAL_EVENT_FIELD(uint8[], Data)
UE_TRACE_MINIMAL_EVENT_END()

namespace UE::VisualLogger::Private
{
	// Threshold below which a serialized entry is emitted as a single VisualLogEntrySmall event instead of Header+Chunk.
	// Kept a bit below the 64 KB trace-event uint8[] ceiling to leave headroom for trace-event framing.
	static constexpr uint32 GSmallEntryThreshold = 60u * 1024u;

	// Per-thread scratch buffer reused across FVisualLoggerTraceDevice::Serialize calls.
	// The previous stack-local FBufferArchive incurred a fresh heap allocation (and grow) on every call;
	// keeping the storage alive and resetting between uses amortizes that away.
	static TArray<uint8>& GetSerializeScratchBuffer()
	{
		thread_local TArray<uint8> Buffer;
		return Buffer;
	}
}

FVisualLoggerTraceDevice& FVisualLoggerTraceDevice::Get()
{
	static FVisualLoggerTraceDevice GDevice;
	return GDevice;
}

FVisualLoggerTraceDevice::FVisualLoggerTraceDevice()
{

}

void FVisualLoggerTraceDevice::Cleanup(bool bReleaseMemory)
{

}

void FVisualLoggerTraceDevice::StartRecordingToFile(double TimeStamp)
{
#if UE_TRACE_MINIMAL_ENABLED
	UE::Trace::ToggleChannel(TEXT("VisualLogger"), true);
#endif
}

void FVisualLoggerTraceDevice::StopRecordingToFile(double TimeStamp)
{
#if UE_TRACE_MINIMAL_ENABLED
	UE::Trace::ToggleChannel(TEXT("VisualLogger"), false);
#endif
}

void FVisualLoggerTraceDevice::DiscardRecordingToFile()
{
}

void FVisualLoggerTraceDevice::SetFileName(const FString& InFileName)
{
}

void FVisualLoggerTraceDevice::Serialize(const UObject* InLogOwner, const FName& InOwnerName, const FName& InOwnerDisplayName, const FName& InOwnerClassName, const FVisualLogEntry& InLogEntry)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VLogPerf_SerializeEntry);

#if OBJECT_TRACE_ENABLED
	if (UE_TRACE_MINIMAL_CHANNELEXPR_IS_ENABLED(VisualLoggerChannel))
	{
		TRACE_OBJECT(InLogOwner);

		TArray<uint8>& ScratchBuffer = UE::VisualLogger::Private::GetSerializeScratchBuffer();
		ScratchBuffer.Reset();

		FMemoryWriter Archive(ScratchBuffer, /*bIsPersistent*/ true);
		Archive.UsingCustomVersion(EVisualLoggerVersion::GUID);
		Archive.UsingCustomVersion(FUE5MainStreamObjectVersion::GUID);
		Archive.SetCustomVersion(FUE5MainStreamObjectVersion::GUID, FUE5MainStreamObjectVersion::LatestVersion, "UE5MainStreamObjectVersion");

		Archive << const_cast<FVisualLogEntry&>(InLogEntry);

		const uint32 DataSize = static_cast<uint32>(ScratchBuffer.Num());
		const uint64 Cycle = FPlatformTime::Cycles64();
		const double RecordingTime = FObjectTrace::GetWorldElapsedTime(InLogOwner->GetWorld());
		const uint64 OwnerID = FObjectTrace::GetObjectId(InLogOwner);

		if (DataSize <= UE::VisualLogger::Private::GSmallEntryThreshold)
		{
			// Common case: emit the whole payload in a single event. No entry-ID needed; analyzer does not need to reassemble.
			UE_TRACE_MINIMAL_LOG(VisualLogger, VisualLogEntrySmall, VisualLoggerChannel)
				<< VisualLogEntrySmall.Cycle(Cycle)
				<< VisualLogEntrySmall.RecordingTime(RecordingTime)
				<< VisualLogEntrySmall.OwnerID(OwnerID)
				<< VisualLogEntrySmall.Data(ScratchBuffer.GetData(), DataSize);
		}
		else
		{
			static std::atomic<uint32> EntryID = 0;
			const uint32 ID = AutoRTFM::Open([&] { return EntryID.fetch_add(1); });

			constexpr uint32 MaxChunkSize = TNumericLimits<uint16>::Max();
			const uint16 ChunkNum = static_cast<uint16>((DataSize + MaxChunkSize - 1) / MaxChunkSize);

			UE_TRACE_MINIMAL_LOG(VisualLogger, VisualLogEntryHeader, VisualLoggerChannel)
				<< VisualLogEntryHeader.ID(ID)
				<< VisualLogEntryHeader.Cycle(Cycle)
				<< VisualLogEntryHeader.RecordingTime(RecordingTime)
				<< VisualLogEntryHeader.OwnerID(OwnerID)
				<< VisualLogEntryHeader.Size(DataSize);

			uint32 RemainingSize = DataSize;
			for (uint32 Index = 0; Index < ChunkNum; ++Index)
			{
				const uint16 Size = static_cast<uint16>(FMath::Min(RemainingSize, MaxChunkSize));
				uint8* ChunkData = ScratchBuffer.GetData() + MaxChunkSize * Index;

				UE_TRACE_MINIMAL_LOG(VisualLogger, VisualLogEntryChunk, VisualLoggerChannel)
					<< VisualLogEntryChunk.ID(ID)
					<< VisualLogEntryChunk.ChunkNum(Index)
					<< VisualLogEntryChunk.Size(Size)
					<< VisualLogEntryChunk.Data(ChunkData, Size);

				RemainingSize -= Size;
			}

			check(RemainingSize == 0);
		}
	}
#endif
}

bool FVisualLoggerTraceDevice::HasFlags(int32 InFlags) const
{
	return !!(InFlags & (EVisualLoggerDeviceFlags::CanSaveToFile | EVisualLoggerDeviceFlags::StoreLogsLocally));
}

#endif // UE_DEBUG_RECORDING_ENABLED
