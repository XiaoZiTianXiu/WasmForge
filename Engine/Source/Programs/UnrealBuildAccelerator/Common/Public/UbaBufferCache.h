// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaBinaryReaderWriter.h"

#define UBA_CHECK_BUFFER_SLOTS 0

namespace uba
{
	////////////////////////////////////////////////////////////////////////////////////////////////////

	struct BufferCache
	{
		inline u8* Pop();
		inline void Push(u8* slot);

		inline BufferCache(u32 bufferSize);
		inline ~BufferCache();

		#if UBA_FIND_MEM_LEAK
		struct MemoryLeakStats
		{
			u64 allocatedSlots = 0;
			u64 idleSlots = 0;
			u64 inUseSlots = 0;
			u64 peakInUseSlots = 0;
			u64 allocatedBytes = 0;
			u64 pointerCapacityBytes = 0;
		};
		inline void GetMemoryLeakStats(MemoryLeakStats& out);
		#endif

		u32 m_bufferSize;
		Futex m_slotsLock;
		Vector<u8*> m_slots;
		#if UBA_FIND_MEM_LEAK
		u64 m_memoryLeakAllocatedSlots = 0; // buffers are retained until BufferCache destruction
		u64 m_memoryLeakPeakInUseSlots = 0;
		#endif
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////

	struct BinaryWriterUsingCache : BinaryWriter
	{
		BinaryWriterUsingCache(BufferCache& cache) : BinaryWriter(cache.Pop(), 0, cache.m_bufferSize), m_cache(cache) {}
		~BinaryWriterUsingCache() { m_cache.Push(m_begin); }
		BufferCache& m_cache;
	};

	struct BinaryReaderUsingCache : BinaryReader
	{
		BinaryReaderUsingCache(BufferCache& cache) : BinaryReader(cache.Pop(), 0, cache.m_bufferSize), m_cache(cache) {}
		~BinaryReaderUsingCache() { m_cache.Push(const_cast<u8*>(m_begin)); }
		BufferCache& m_cache;
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////

	u8* BufferCache::Pop()
	{
		SCOPED_FUTEX(m_slotsLock, lock);
		if (!m_slots.empty())
		{
			auto back = m_slots.back();
			m_slots.pop_back();
			#if UBA_FIND_MEM_LEAK
			m_memoryLeakPeakInUseSlots = Max(m_memoryLeakPeakInUseSlots, m_memoryLeakAllocatedSlots - m_slots.size());
			#endif
			return back;
		}
		#if UBA_FIND_MEM_LEAK
		++m_memoryLeakAllocatedSlots;
		m_memoryLeakPeakInUseSlots = Max(m_memoryLeakPeakInUseSlots, m_memoryLeakAllocatedSlots);
		#endif
		#if UBA_CHECK_BUFFER_SLOTS
		u8* res = (u8*)malloc(m_bufferSize + 12);
		res += 8;
		*(u32*)(res - 4) = 0xdeadbeef;
		*(u32*)(res + m_bufferSize) = 0xdeadbeef;
		return res;
		#else
		return (u8*)malloc(m_bufferSize);
		#endif
	}

	void BufferCache::Push(u8* slot)
	{
		if (!slot)
			return;

		#if UBA_CHECK_BUFFER_SLOTS
		UBA_ASSERT(*(u32*)(slot - 4) == 0xdeadbeef);
		UBA_ASSERT(*(u32*)(slot + m_bufferSize) == 0xdeadbeef);
		#endif

		SCOPED_FUTEX(m_slotsLock, lock);
		m_slots.push_back(slot);
	}

	#if UBA_FIND_MEM_LEAK
	void BufferCache::GetMemoryLeakStats(MemoryLeakStats& out)
	{
		SCOPED_FUTEX(m_slotsLock, lock);
		out.allocatedSlots = m_memoryLeakAllocatedSlots;
		out.idleSlots = m_slots.size();
		out.inUseSlots = out.allocatedSlots - out.idleSlots;
		out.peakInUseSlots = m_memoryLeakPeakInUseSlots;
		out.allocatedBytes = out.allocatedSlots * m_bufferSize;
		out.pointerCapacityBytes = m_slots.capacity() * sizeof(u8*);
	}
	#endif

	BufferCache::BufferCache(u32 bufferSize) : m_bufferSize(bufferSize)
	{
	}

	BufferCache::~BufferCache()
	{
		#if UBA_CHECK_BUFFER_SLOTS
		for (u8* slot : m_slots)
			free(slot-8);
		#else
		for (u8* slot : m_slots)
			free(slot);
		#endif
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
