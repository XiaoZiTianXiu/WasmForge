// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaEnvironment.h"
#include "UbaFileMappingHandle.h"
#include "UbaLogger.h"
#include "UbaString.h"
#include "UbaVector.h"

#define UBA_USE_TRACE_CHANNEL_FILE !PLATFORM_WINDOWS

namespace uba
{
	////////////////////////////////////////////////////////////////////////////////////////////////////

	class TraceChannel
	{
	public:
		TraceChannel(Logger& logger);
		~TraceChannel();

		bool Init(const tchar* channelName = TC("Default"));
		void Deinit();
		bool Write(const tchar* traceName, const tchar* ifMatching = nullptr);
		bool Read(StringBufferBase& outTraceName);
		bool ReadAll(Vector<TString>& outTraceNames); // All live traces on the channel, newest first. Prunes entries whose owning process has exited.

		bool IsInitialized();

		// Register that the current process is actively listening on this channel.
		// The registration is held for the lifetime of the TraceChannel and is
		// automatically released by the OS if the process exits.
		bool StartListening();

		// True if some process has called StartListening on this channel and is still alive.
		bool IsListenerActive();

		Logger& m_logger;

		#if UBA_USE_TRACE_CHANNEL_FILE
		TString m_channelFile;
		TString m_listenerFile;
		const TString& GetChannelFile() const { return m_channelFile; }
		struct timespec m_lastModified;
		#else
		// Shared memory layout: SlotCount name slots (slot 0 == newest), then header, then
		// per-slot meta used to prune entries whose owning process died.
		static constexpr u32 SlotCount = 16;
		static constexpr u32 SlotTchars = 256;

		struct ChannelHeader { u32 magic; u32 version; u32 slotCount; u32 reserved; };
		struct ChannelEntryMeta { u64 pid; u64 createTime; u64 nameHash; };

		static constexpr u32 SlotsBytes = SlotCount * SlotTchars * sizeof(tchar);
		static constexpr u32 MemSize = SlotsBytes + sizeof(ChannelHeader) + SlotCount * sizeof(ChannelEntryMeta);

		tchar* GetSlot(u32 index) { return (tchar*)m_mem + index * SlotTchars; }
		ChannelHeader& GetHeader() { return *(ChannelHeader*)((u8*)m_mem + SlotsBytes); }
		ChannelEntryMeta* GetMetas() { return (ChannelEntryMeta*)((u8*)m_mem + SlotsBytes + sizeof(ChannelHeader)); }
		u32 PruneAndCompact();

		bool ReadLegacy(StringBufferBase& outTraceName);

		TString m_channelName;
		MutexHandle m_mutex = InvalidMutexHandle;
		MutexHandle m_listenerMutex = InvalidMutexHandle;
		FileMappingHandle m_memHandle;
		void* m_mem = nullptr;
		#endif
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////

}
