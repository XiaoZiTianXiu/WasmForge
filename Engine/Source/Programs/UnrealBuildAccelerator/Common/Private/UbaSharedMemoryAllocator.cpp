// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaSharedMemoryAllocator.h"
#include "UbaBinaryReaderWriter.h"
#include "UbaFile.h"
#include "UbaFileMapping.h"
#include "UbaHash.h"
#include "UbaTrace.h"

#if PLATFORM_WINDOWS
#include <windows.h>
#else
#define ZeroMemory(mem, size) memset(mem, 0, size)
#define DiscardVirtualMemory(...)
#define PAGE_WRITECOPY PROT_NONE
#endif

#define UBA_DEBUG_HINTS (UBA_DEBUG || UBA_TRACK_SHARED_MEMORY_ALLOCATIONS)

namespace uba
{
	////////////////////////////////////////////////////////////////////////////////////////////////////

	u8 g_emptyMemory;

	SharedMemoryBuffer::~SharedMemoryBuffer()
	{
		Reset();
	}

	SharedMemoryBuffer::SharedMemoryBuffer(SharedMemoryBuffer&& other) noexcept
	: slices(std::move(other.slices))
	, size(other.size)
	, m_allocator(other.m_allocator)
	, m_handle(other.m_handle)
	, m_mappedMemory(other.m_mappedMemory)
	, m_mappedSize(other.m_mappedSize)
	{
		other.size = 0;
		other.m_allocator = nullptr;
		other.m_handle = {};
		other.m_mappedMemory = nullptr;
		other.m_mappedSize = 0;
	}

	SharedMemoryBuffer& SharedMemoryBuffer::operator=(SharedMemoryBuffer&& other) noexcept
	{
		if (this == &other)
			return *this;
		Reset();
		slices = std::move(other.slices);
		size = other.size;
		m_allocator = other.m_allocator;
		m_handle = other.m_handle;
		m_mappedMemory = other.m_mappedMemory;
		m_mappedSize = other.m_mappedSize;
		other.size = 0;
		other.m_allocator = nullptr;
		other.m_handle = {};
		other.m_mappedMemory = nullptr;
		other.m_mappedSize = 0;
		return *this;
	}

	void SharedMemoryBuffer::Reset()
	{
		slices.clear();
		size = 0;
		if (!m_allocator)
			return;
		SharedMemoryAllocator* allocator = m_allocator;
		SharedMemoryHandle handle = m_handle;
		u8* mappedMemory = m_mappedMemory;
		u64 mappedSize = m_mappedSize;
		m_allocator = nullptr;
		m_handle = {};
		m_mappedMemory = nullptr;
		m_mappedSize = 0;
		if (mappedMemory)
			allocator->UnmapExternalMapping(handle, mappedMemory, mappedSize);
		if (allocator->IsExternalMapping(handle)) // Also when there is no mapped memory (zero sized buffer)
			allocator->CloseHandle(allocator->m_logger, handle, TC("SharedMemoryBuffer"));
		else
			allocator->ReleaseHandle(handle);
	}

	const u8* SharedMemoryBuffer::GetMemory(u64 offset, u64 memorySize) const
	{
		if (offset + memorySize < offset || offset + memorySize > size)
			return nullptr;

		for (const Slice& slice : slices)
		{
			if (offset >= slice.size)
			{
				offset -= slice.size;
				continue;
			}
			if (memorySize <= slice.size - offset)
				return slice.data + offset;
			return nullptr;
		}
		return memorySize ? nullptr : &g_emptyMemory;
	}

	bool SharedMemoryBuffer::ReadMemory(void* destination, u64 offset, u64 memorySize) const
	{
		if (offset + memorySize < offset || offset + memorySize > size)
			return false;

		u8* writePosition = (u8*)destination;
		u64 left = memorySize;
		for (const Slice& slice : slices)
		{
			if (offset >= slice.size)
			{
				offset -= slice.size;
				continue;
			}

			u64 toCopy = Min(left, slice.size - offset);
			memcpy(writePosition, slice.data + offset, toCopy);
			writePosition += toCopy;
			left -= toCopy;
			offset = 0;
			if (!left)
				return true;
		}
		return !left;
	}

	struct SharedMemoryAllocator::Slice
	{
		u64 offset;
		u64 size;
	};

	struct SharedMemoryAllocator::InternalHandle
	{
		using Slices = Vector<Slice>;
		Slices slices;
		Atomic<u32> refCount = 1;

		#if UBA_DEBUG_HINTS
		TString hint;
		const tchar* GetHint() { return hint.c_str(); }
		#else
		const tchar* GetHint() { return TC("EnableDebugHints"); }
		#endif

		#if UBA_TRACK_SHARED_MEMORY_ALLOCATIONS
		Atomic<u64> committed = 0;
		InternalHandle* next;
		InternalHandle* prev;
		#endif
	};


	#define UBA_REF_COUNT(f) UBA_ASSERTF(h.refCount, TC( #f " accessing released shared memory handle (%s)"), h.GetHint());

	////////////////////////////////////////////////////////////////////////////////////////////////////

	bool SharedMemoryAllocator::Init(u64 capacity, u64 commitStepSize, const tchar* tempFile, bool tempFileSparse)
	{
		m_commitStepSize = Min(commitStepSize, capacity);
		m_capacity = AlignUp(capacity, PageSize);

		auto tempFileGuard = MakeGuard([&](){ CloseFile(tempFile, m_tempFile); });

		#if PLATFORM_WINDOWS
		if (tempFile && *tempFile)
		{
			m_tempFile = CreateFileW(tempFile, GENERIC_READ|GENERIC_WRITE, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE);
			if (m_tempFile == InvalidFileHandle)
				return m_logger.Error(TC("Failed to create file %s (%s)"), tempFile, LastErrorToText().data);
			if (tempFileSparse)
				if (!MakeSparse(m_logger, tempFile, m_tempFile, m_capacity))
					return false;
			m_fileMapping = m_fileMappingBackend.CreateFromFile(m_logger, m_tempFile, PAGE_READWRITE, m_capacity, TC("SharedMemoryAllocator"));
		}
		else
		#endif
		{
			m_fileMapping = m_fileMappingBackend.Create(m_logger, PAGE_READWRITE|SEC_RESERVE, m_capacity, nullptr, TC("SharedMemoryAllocator"));
		}
		if (!m_fileMapping.IsValid())
			return m_logger.Error(TC("Failed to create file mapping for SharedMemoryAllocator"));

		m_memory = m_fileMappingBackend.Map(m_logger, m_fileMapping, FILE_MAP_READ|FILE_MAP_WRITE, 0, m_capacity, false);
		UBA_ASSERTF(m_memory, TC("MapViewOfFile failed trying to map %llu bytes (%s)"), m_capacity, LastErrorToText().data);

		if (!m_memory)
		{
			m_fileMappingBackend.Close(m_logger, m_fileMapping, TC("SharedMemoryAllocator"));
			return false;
		}

		tempFileGuard.Cancel();
		return true;
	}

	void SharedMemoryAllocator::Deinit(bool keepFileMapping)
	{
		if (m_memory)
			m_fileMappingBackend.Unmap(m_logger, m_memory, m_capacity, TC("SharedMemoryAllocator"), false);
		m_memory = nullptr;

		if (m_fileMapping.IsValid() && !keepFileMapping)
			m_fileMappingBackend.Close(m_logger, m_fileMapping, TC("SharedMemoryAllocator"));
		m_fileMapping = {};

		if (m_tempFile != InvalidFileHandle && !keepFileMapping)
			CloseFile(TC(""), m_tempFile);
		m_tempFile = InvalidFileHandle;
	}

	void SharedMemoryAllocator::Reserve(u64 size)
	{
		FreeNoLock(AllocateNoLock(size, InvalidValue, true, TC("<Reserve>")));
	}

	SharedMemoryAllocator::operator SharedMemoryAllocatorHandle() const
	{
		return m_fileMapping;
	}

	u64 SharedMemoryAllocator::GetCapacity()
	{
		return m_capacity;
	}

	u64 SharedMemoryAllocator::GetUsed()
	{
		return m_used;
	}

	SharedMemoryHandle SharedMemoryAllocator::CreateHandle(Logger& logger, const tchar* hint, bool priority)
	{
		++m_handleCount;
		auto h = new InternalHandle();

		#if UBA_DEBUG_HINTS
		h->hint = hint;
		#endif

		#if UBA_TRACK_SHARED_MEMORY_ALLOCATIONS
		{
			SCOPED_FUTEX(m_handleLock, l);
			if (m_firstHandle)
				m_firstHandle->prev = h;
			h->next = m_firstHandle;
			m_firstHandle = h;
		}
		#endif

		if (priority)
		{
			u32 index = m_priorityHandleCounter++;
			if (index < sizeof_array(m_priorityHandles))
			{
				m_priorityHandles[index] = h;
				return { index + 1 };
			}
		}

		return { u64(h) };
	}

	SharedMemoryHandle SharedMemoryAllocator::DuplicateHandle(SharedMemoryHandle handle, const tchar* hint)
	{
		if (!handle.internalHandle)
			return {};
		if (IsExternalMapping(handle))
		{
			SCOPED_FUTEX(m_externalMappingsLock, lock);
			auto findIt = m_externalMappings.find(handle.internalHandle);
			if (findIt == m_externalMappings.end())
				return {};
			++findIt->second.refCount;
			return handle;
		}
		auto& h = GetHandle(handle);
		UBA_REF_COUNT(DuplicateHandle);
		++h.refCount;
		return handle;
	}

	void SharedMemoryAllocator::ClearHandle(SharedMemoryHandle handle)
	{
		if (!handle.internalHandle)
			return;
		auto& h = GetHandle(handle);
		UBA_REF_COUNT(ClearHandle);
		ClearHandle(h);
	}

	void SharedMemoryAllocator::CloseHandle(Logger& logger, SharedMemoryHandle handle, const tchar* hint)
	{
		if (!handle.internalHandle)
			return;
		if (IsExternalMapping(handle))
		{
			// Virtual file mappings are registered without ownership and keep being owned by the caller
			SCOPED_FUTEX(m_externalMappingsLock, lock);
			auto findIt = m_externalMappings.find(handle.internalHandle);
			if (findIt == m_externalMappings.end() || --findIt->second.refCount)
				return;
			bool owned = findIt->second.owned;
			FileMappingHandle file = findIt->second.file;
			m_externalMappings.erase(findIt);
			lock.Leave();
			if (owned)
				FileMapping_Close(m_logger, file, hint); // External mappings are always created with the native file mapping functions, not the backend
			return;
		}
		ReleaseHandle(handle);
	}

	void SharedMemoryAllocator::ExtendMemory(BinaryWriter& out, SharedMemoryHandle handle, u64 size, const tchar* hint, bool zeroMemory)
	{
		UBA_ASSERT(handle.internalHandle);
		auto& h = GetHandle(handle);
		UBA_REF_COUNT(ExtendMemory);

		auto& slices = h.slices;

		u32 sliceCount = u32(slices.size());
		u64 lastSliceSize = sliceCount ? slices.back().size : 0;
		ExtendHandle(h, size, hint, zeroMemory);
		u32 newCount = u32(slices.size());
		bool extendedLastSlice = sliceCount && slices[sliceCount - 1].size != lastSliceSize;

		out.WriteU32(newCount - sliceCount + u32(extendedLastSlice));
		if (extendedLastSlice)
		{
			const Slice& slice = slices[sliceCount - 1];
			out.Write7BitEncoded(slice.offset + lastSliceSize);
			out.Write7BitEncoded(slice.size - lastSliceSize);
		}
		for (u32 i = sliceCount, e = newCount; i != e; ++i)
		{
			out.Write7BitEncoded(slices[i].offset);
			out.Write7BitEncoded(slices[i].size);
		}
	}

	void SharedMemoryAllocator::ExtendMemory(SharedMemoryHandle handle, u64 size, const tchar* hint, bool zeroMemory)
	{
		UBA_ASSERTF(m_fileMapping.IsValid(), TC("Allocator handle not initialized"));
		UBA_ASSERT(handle.internalHandle);
		auto& h = GetHandle(handle);
		UBA_REF_COUNT(ExtendMemory);
		ExtendHandle(h, size, hint, zeroMemory);
	}

	void SharedMemoryAllocator::ExtendMemory(SharedMemoryView& view, SharedMemoryHandle handle, u64 size, const tchar* hint, bool zeroMemory)
	{
		UBA_ASSERT(handle.internalHandle);
		auto& h = GetHandle(handle);
		UBA_REF_COUNT(ExtendMemory);

		auto& slices = h.slices;
		u32 sliceCount = u32(slices.size());
		u64 lastSliceSize = sliceCount ? slices.back().size : 0;
		ExtendHandle(h, size, hint, zeroMemory);

		if (sliceCount && slices[sliceCount - 1].size != lastSliceSize)
		{
			const Slice& slice = slices[sliceCount - 1];
			view.ExtendMemory(*this, slice.offset + lastSliceSize, slice.size - lastSliceSize, SharedMemoryMapType_ReadWrite, hint);
		}
		for (u32 i=sliceCount, e= u32(slices.size()); i!=e; ++i)
			view.ExtendMemory(*this, slices[i].offset, slices[i].size, SharedMemoryMapType_ReadWrite, hint);
	}

	void SharedMemoryAllocator::TrimMemory(SharedMemoryHandle handle, u64 usedSize)
	{
		UBA_ASSERT(handle.internalHandle);
		if (IsExternalMapping(handle)) // Is already exactly the size of its content
			return;
		auto& h = GetHandle(handle);
		UBA_REF_COUNT(TrimMemory);
		UBA_ASSERT(h.refCount == 1);

		usedSize = AlignUp(usedSize, PageSize);

		#if UBA_TRACK_SHARED_MEMORY_ALLOCATIONS
		h.committed = usedSize;
		#endif

		auto& slices = h.slices;
		for (u32 i = 0, e = u32(slices.size()); i != e; ++i)
		{
			u64 sliceSize = slices[i].size;
			if (usedSize <= sliceSize)
			{
				SCOPED_FUTEX(m_lock, lock);
				if (u64 left = sliceSize - usedSize)
				{
					u64 offset = slices[i].offset + usedSize;
					FreeNoLock({ offset, left });
					slices[i].size = usedSize;
				}
				for (u32 j = ++i; j != e; ++j)
					FreeNoLock(slices[j]);
				slices.resize(i);
				return;
			}

			usedSize -= sliceSize;
		}
	}

	u8* SharedMemoryAllocator::ReserveMemory(SharedMemoryHandle handle, u64 size)
	{
		UBA_ASSERT(AlignUp(size, PageSize) == size);
		UBA_ASSERT(handle.internalHandle);
		auto& h = GetHandle(handle);
		UBA_REF_COUNT(ReserveMemory);

		UBA_ASSERT(h.slices.empty());

		auto& slice = h.slices.emplace_back();
		SCOPED_FUTEX(m_lock, lock);
		slice.offset = m_reserved;
		m_reserved += size;
		slice.size = size;
		lock.Leave();

		return m_memory + slice.offset;
	}

	void SharedMemoryAllocator::CommitMemory(SharedMemoryHandle handle, u64 offset, u64 size)
	{
		UBA_ASSERT(AlignUp(offset, PageSize) == offset);
		UBA_ASSERT(AlignUp(size, PageSize) == size);
		UBA_ASSERT(handle.internalHandle);
		auto& h = GetHandle(handle);
		UBA_REF_COUNT(CommitMemory);

		UBA_ASSERT(h.slices.size() == 1);
		auto& slice = h.slices.back();
		if (m_tempFile == InvalidFileHandle)
			m_fileMappingBackend.Commit2(m_logger, m_fileMapping, slice.offset + offset, m_memory + slice.offset + offset, size, false);

		SCOPED_FUTEX(m_lock, lock);
		m_committed += size;
		m_used += size;

		#if UBA_TRACK_SHARED_MEMORY_ALLOCATIONS
		h.committed += size;
		#endif
	}

	void SharedMemoryAllocator::DecommitMemory(SharedMemoryHandle handle, u64 offset, u64 size)
	{
		if (!handle.internalHandle)
			return;
		if (!size)
			return;
		UBA_ASSERT(AlignUp(offset, PageSize) == offset);
		UBA_ASSERT(AlignUp(size, PageSize) == size);
		UBA_ASSERT(handle.internalHandle);
		auto& h = GetHandle(handle);
		UBA_REF_COUNT(DecommitMemory);
		UBA_ASSERT(h.slices.size() == 1);
		auto& slice = h.slices.back();

		#if UBA_TRACK_SHARED_MEMORY_ALLOCATIONS
		h.committed -= size;
		#endif

		// Unfortunately windows has no way of decommitting memory from anonymous file mappings.
		SCOPED_FUTEX(m_lock, lock);
		FreeNoLock({ slice.offset + offset, size });
	}

	void SharedMemoryAllocator::UnreserveMemory(SharedMemoryHandle handle)
	{
		if (!handle.internalHandle)
			return;
		UBA_ASSERT(handle.internalHandle);
		auto& h = GetHandle(handle);
		UBA_REF_COUNT(UnreserveMemory);
		h.slices.clear();
	}

	u64 SharedMemoryAllocator::GetCommitted(SharedMemoryHandle handle)
	{
		auto& h = GetHandle(handle);
		UBA_REF_COUNT(GetCommitted);
		u64 committed = 0;
		for (auto& slice : h.slices)
			committed += slice.size;
		return committed;
	}

	u64 SharedMemoryAllocator::GetRefCount(SharedMemoryHandle handle)
	{
		if (IsExternalMapping(handle))
		{
			SCOPED_FUTEX(m_externalMappingsLock, lock);
			auto findIt = m_externalMappings.find(handle.internalHandle);
			return findIt != m_externalMappings.end() ? findIt->second.refCount : 0;
		}
		auto& h = GetHandle(handle);
		UBA_REF_COUNT(GetRefCount);
		return h.refCount;
	}

	FileMappingBackend& SharedMemoryAllocator::GetFileMappingBackend()
	{
		return m_fileMappingBackend;
	}

	void SharedMemoryAllocator::WriteViewSlices(BinaryWriter& out, SharedMemoryHandle handle, u64 offset, u64 size)
	{
		auto& h = GetHandle(handle);
		UBA_REF_COUNT(WriteViewSlices);
		auto& totCount = *(u32*)out.AllocWrite(4);
		u32 count = 0;
		for (auto& slice : h.slices)
		{
			u64 sliceOffset = slice.offset;
			u64 sliceSize = slice.size;
			if (offset >= sliceSize)
			{
				offset -= sliceSize;
				continue;
			}
			else if (offset)
			{
				sliceOffset += offset;
				sliceSize -= offset;
				offset = 0;
			}

			++count;

			out.Write7BitEncoded(sliceOffset);

			if (size <= sliceSize)
			{
				out.Write7BitEncoded(AlignUp(size, PageSize));
				break;
			}

			out.Write7BitEncoded(sliceSize);
			size -= sliceSize;
		}

		totCount = count;
	}

	bool SharedMemoryAllocator::GetMemoryBuffer(SharedMemoryBuffer& out, SharedMemoryHandle handle, u64 offset, u64 size)
	{
		out.Reset();
		if (!handle.internalHandle)
			return false;

		if (IsExternalMapping(handle))
		{
			if (size == ~0ull)
				return false;

			FileMappingHandle file;
			{
				SCOPED_FUTEX(m_externalMappingsLock, lock);
				auto findIt = m_externalMappings.find(handle.internalHandle);
				if (findIt == m_externalMappings.end() || !findIt->second.owned) // Virtual file mappings keep using MapView
					return false;
				file = findIt->second.file;
				++findIt->second.refCount;
			}

			out.m_allocator = this;
			out.m_handle = handle;
			if (!size)
			{
				out.size = 0;
				return true;
			}
			u8* memory = FileMapping_Map(m_logger, file, FILE_MAP_READ, offset, size, false);
			if (!memory)
			{
				out.Reset();
				return false;
			}
			out.m_mappedMemory = memory;
			out.m_mappedSize = size;
			out.slices.push_back({ memory, size });
			out.size = size;
			return true;
		}

		if (!DuplicateHandle(handle, TC("SharedMemoryBuffer")).IsValid())
			return false;

		auto& h = GetHandle(handle);
		out.m_allocator = this;
		out.m_handle = handle;
		auto fail = [&out]() { out.Reset(); return false; };

		u64 totalSize = 0;
		for (const Slice& slice : h.slices)
			totalSize += slice.size;
		if (offset > totalSize)
			return fail();
		if (size == ~0ull)
			size = totalSize - offset;
		if (size > totalSize - offset)
			return fail();

		u64 left = size;
		for (const Slice& slice : h.slices)
		{
			if (offset >= slice.size)
			{
				offset -= slice.size;
				continue;
			}

			const u8* data = m_memory + slice.offset + offset;
			u64 sliceSize = Min(left, slice.size - offset);
			if (!out.slices.empty() && out.slices.back().data + out.slices.back().size == data)
				out.slices.back().size += sliceSize;
			else if (sliceSize)
				out.slices.push_back({ data, sliceSize });
			out.size += sliceSize;
			left -= sliceSize;
			offset = 0;
			if (!left)
				break;
		}
		if (left)
			return fail();
		return true;
	}

	bool SharedMemoryAllocator::WriteMemory(SharedMemoryHandle handle, const void* source, u64 size, u64 offset)
	{
		if (!handle.internalHandle || IsExternalMapping(handle))
			return false;

		auto& h = GetHandle(handle);
		UBA_REF_COUNT(WriteMemory);
		u64 totalSize = 0;
		for (const Slice& slice : h.slices)
			totalSize += slice.size;
		if (offset > totalSize || size > totalSize - offset)
			return false;

		const u8* readPosition = (const u8*)source;
		u64 left = size;
		for (const Slice& slice : h.slices)
		{
			if (offset >= slice.size)
			{
				offset -= slice.size;
				continue;
			}

			u64 toCopy = Min(left, slice.size - offset);
			memcpy(m_memory + slice.offset + offset, readPosition, toCopy);
			readPosition += toCopy;
			left -= toCopy;
			offset = 0;
			if (!left)
				return true;
		}
		return !left;
	}

	bool SharedMemoryAllocator::MapView(SharedMemoryView& view, SharedMemoryHandle handle, const tchar* hint, SharedMemoryMapType mapType, u64 offset, u64 size)
	{
		if (!handle.internalHandle)
			return false;

		if (handle.internalHandle & 0x8000'0000'0000'0000)
		{
			// TODO: Right now we leak this mapping. Not good..
			// .. but only used in very special situations
			FileMappingHandle file;
			GetExternalMapping(file, handle);
			u8* mem = FileMapping_Map(m_logger, file, FILE_MAP_READ, offset, size, false);
			UBA_ASSERT(mem);
			view.ReferenceExternalMemory(mem, size);
			return true;
		}

		auto& h = GetHandle(handle);
		UBA_REF_COUNT(MapView);

		if (size == 0)
			return true;

		u64 totalSize = size;
		if (totalSize == ~0ull)
		{
			totalSize = 0;
			for (auto& slice : h.slices)
				totalSize += slice.size;
		}

		bool initialized = false;

		for (auto& slice : h.slices)
		{
			u64 sliceOffset = slice.offset;
			u64 sliceSize = slice.size;
			if (offset >= sliceSize)
			{
				offset -= sliceSize;
				continue;
			}
			else if (offset)
			{
				sliceOffset += offset;
				sliceSize -= offset;
				offset = 0;
			}

			if (totalSize <= sliceSize)
			{
				if (!initialized)
					view.ReferenceExternalMemory(m_memory + sliceOffset, totalSize);
				else
					view.ExtendMemory(*this, sliceOffset, totalSize, mapType, hint);
				break;
			}

			if (!initialized)
				view.Init(*this, totalSize);
			initialized = true;

			view.ExtendMemory(*this, sliceOffset, sliceSize, mapType, hint);
			totalSize -= sliceSize;
			if (!totalSize)
				break;
		}
		return true;
	}

	u8* SharedMemoryAllocator::MapView(SharedMemoryHandle handle, const tchar* hint, SharedMemoryMapType mapType)
	{
		if (!handle.internalHandle)
			return nullptr;

		auto& h = GetHandle(handle);
		UBA_REF_COUNT(MapView);

		if (h.slices.empty())
			return &g_emptyMemory;

		++h.refCount;

		if (h.slices.size() == 1)
			return m_memory + h.slices.front().offset;

		u64 committed = 0;
		for (auto& slice : h.slices)
			committed += slice.size;

		auto& kernelStats = KernelStats::GetCurrent();

		TimerScope ts(kernelStats.virtualAlloc2);
		u8* memory = (u8*)m_fileMappingBackend.ReservePlaceholder(nullptr, committed);
		ts.Leave();

		u64 pos = 0;
		for (Slice slice : h.slices)
		{
			kernelStats.mapViewOfFile3.bytes += slice.size;
			TimerScope ts2(kernelStats.mapViewOfFile3);

			void* viewA = m_fileMappingBackend.MapPlaceholder(m_fileMapping, (MemoryMapType)mapType, memory, pos, committed, slice.offset, slice.size);
			UBA_ASSERTF(viewA == memory+pos, TC("MapViewOfFile3 failed in MapView 0x%p %llu for % s (%s)"), memory, pos, h.GetHint(), LastErrorToText().data); (void)viewA;
			pos += slice.size;
		}

		return memory;
	}

	void SharedMemoryAllocator::UnmapView(SharedMemoryHandle handle, u8* memory)
	{
		if (!memory || memory == &g_emptyMemory)
			return;

		UBA_ASSERT(handle.internalHandle);
		auto& h = GetHandle(handle);
		UBA_REF_COUNT(UnmapView);

		if (h.slices.size() == 1)
		{
			// UBA_ASSERT(memory >= m_memory && memory < m_memory + m_reserved); // TSAN does not like the m_reserved 
			ReleaseHandle(handle);
			return;
		}

		Vector<u64> subMappings;
		subMappings.reserve(h.slices.size() - 1);
		u64 committed = 0;
		for (Slice slice : h.slices)
		{
			if (committed != 0)
				subMappings.push_back(committed);
			committed += slice.size;
		}
		m_fileMappingBackend.UnmapPlaceholder(memory, committed, committed, subMappings.data(), subMappings.size());

		ReleaseHandle(handle);
	}

	SharedMemoryAllocator::SharedMemoryAllocator(Logger& logger, FileMappingBackend& fileMappingBackend)
	:	m_logger(logger)
	,	m_fileMappingBackend(fileMappingBackend)
	{
	}

	SharedMemoryAllocator::~SharedMemoryAllocator()
	{
		Deinit(false);
	}

	SharedMemoryHandle SharedMemoryAllocator::RegisterExternalMapping(FileMappingHandle file, bool takeOwnership)
	{
		SharedMemoryHandle h;
		h.internalHandle = 0x8000'0000'0000'0000 + file.ToU64();
		SCOPED_FUTEX(m_externalMappingsLock, lock);
		auto insres = m_externalMappings.try_emplace(h.internalHandle, ExternalMapping{ file, 1, takeOwnership });
		if (!insres.second) // Same file mapping registered again (virtual files sharing a source file)
		{
			UBA_ASSERT(!takeOwnership && !insres.first->second.owned);
			++insres.first->second.refCount;
		}
		return h;
	}

	bool SharedMemoryAllocator::IsExternalMapping(SharedMemoryHandle handle)
	{
		return (handle.internalHandle & 0x8000'0000'0000'0000) != 0;
	}

	bool SharedMemoryAllocator::GetExternalMapping(FileMappingHandle& out, SharedMemoryHandle handle)
	{
		if (!IsExternalMapping(handle))
			return false;
		SCOPED_FUTEX(m_externalMappingsLock, lock);
		auto findIt = m_externalMappings.find(handle.internalHandle);
		if (findIt == m_externalMappings.end())
		{
			out = FileMappingHandle::FromU64(handle.internalHandle & ~0x8000'0000'0000'0000);
			return true;
		}
		out = findIt->second.file;
		return true;
	}

	void SharedMemoryAllocator::UnmapExternalMapping(SharedMemoryHandle handle, u8* memory, u64 size)
	{
		UBA_ASSERT((handle.internalHandle & 0x8000'0000'0000'0000) != 0);
		bool res = FileMapping_Unmap(m_logger, memory, size, TC("ExternalMapping"), false);
		UBA_ASSERT(res); (void)res;
	}

	SharedMemoryAllocator::InternalHandle& SharedMemoryAllocator::GetHandle(SharedMemoryHandle h)
	{
		UBA_ASSERT(!(h.internalHandle & 0x8000'0000'0000'0000));
		if (h.internalHandle <= sizeof_array(m_priorityHandles))
			return *m_priorityHandles[h.internalHandle - 1];
		return *(InternalHandle*)h.internalHandle;
	}

	void SharedMemoryAllocator::ReleaseHandle(SharedMemoryHandle handle)
	{
		InternalHandle& h = GetHandle(handle);
		UBA_REF_COUNT(ReleaseHandle);
		if (--h.refCount)
			return;

		#if UBA_TRACK_SHARED_MEMORY_ALLOCATIONS
		{
			SCOPED_FUTEX(m_handleLock, l);
			if (m_firstHandle == &h)
				m_firstHandle = h.next;
			if (h.prev)
				h.prev->next = h.next;
			if (h.next)
				h.next->prev = h.prev;
		}
		#endif

		ClearHandle(h);

		#if !UBA_DEBUG_HINTS
		delete& h;
		#endif
		if (handle.internalHandle <= sizeof_array(m_priorityHandles))
			m_priorityHandles[handle.internalHandle - 1] = 0;
		--m_handleCount;
	}

	void SharedMemoryAllocator::ExtendHandle(InternalHandle& handle, u64 size, const tchar* hint, bool zeroMemory)
	{
		size = AlignUp(size, PageSize);
		u64 left = size;
		// Large writes such as PCH files are consumed in similarly large blocks later. Do not
		// assemble those extensions from unrelated small holes; that turns every compression
		// block into a gather. Small allocations still use the aggressive best-fit fallback.
		constexpr u64 ContiguousAllocationThreshold = 8ull * 1024 * 1024;
		bool allowSmaller = size < ContiguousAllocationThreshold;

		#if UBA_TRACK_SHARED_MEMORY_ALLOCATIONS
		handle.committed += size;
		#endif

		auto& slices = handle.slices;

		u32 sliceCount = u32(slices.size());
		u64 lastSliceSize = sliceCount ? slices.back().size : 0;

		SCOPED_FUTEX(m_lock, lock);
		while (left)
		{
			// Prefer extending the previous backing range. This normally consumes the remainder
			// of the commit from which the previous slice was allocated and keeps a growing file
			// contiguous without reserving any memory exclusively for it.
			u64 preferredOffset = slices.empty() ? InvalidValue : slices.back().offset + slices.back().size;
			Slice slice = AllocateNoLock(left, preferredOffset, allowSmaller, hint);
			// All slices reference the allocator's permanent mapping, so adjacent backing
			// ranges can remain one logical slice regardless of how they were allocated.
			if (slice.offset == preferredOffset)
				slices.back().size += slice.size;
			else
				slices.push_back(slice);
			left -= slice.size;
		}
		lock.Leave();

		if (zeroMemory)
		{
			if (sliceCount && slices[sliceCount - 1].size != lastSliceSize)
			{
				const Slice& slice = slices[sliceCount - 1];
				ZeroMemory(m_memory + slice.offset + lastSliceSize, slice.size - lastSliceSize);
			}
			for (u32 i = sliceCount, e = u32(slices.size()); i != e; ++i)
				ZeroMemory(m_memory + slices[i].offset, slices[i].size);
		}
	}

	void SharedMemoryAllocator::ClearHandle(InternalHandle& handle)
	{
		if (handle.slices.empty())
			return;

		#if UBA_TRACK_SHARED_MEMORY_ALLOCATIONS
		handle.committed = 0;
		#endif

		SCOPED_FUTEX(m_lock, lock);
		for (auto& slice : handle.slices)
			FreeNoLock(slice);
		lock.Leave();
		handle.slices.clear();
	}

	SharedMemoryAllocator::Slice SharedMemoryAllocator::AllocateNoLock(u64 desiredSize, u64 preferredOffset, bool allowSmaller, const tchar* hint)
	{
		if (preferredOffset != InvalidValue)
		{
			auto preferredIt = m_freeMemory.find(preferredOffset);
			if (preferredIt != m_freeMemory.end())
			{
				u64 available = preferredIt->second;
				u64 size = Min(desiredSize, available);
				m_freeMemoryBySize.erase({ available, preferredOffset });
				m_freeMemory.erase(preferredIt);

				if (u64 remaining = available - size)
				{
					u64 remainingOffset = preferredOffset + size;
					m_freeMemory.emplace(remainingOffset, remaining);
					m_freeMemoryBySize.insert({ remaining, remainingOffset });
				}

				m_used += size;
				return { preferredOffset, size };
			}
		}

		// Find best fit.
		// Will return first iterator not less than desiredSize
		auto it = m_freeMemoryBySize.lower_bound({ desiredSize, 0 });
		if (it == m_freeMemoryBySize.end())
		{
			bool isEmpty = m_freeMemory.empty();

			if (!isEmpty)
			{
				--it;
				u64 size = it->size;
				if (allowSmaller && size >= desiredSize / 4) // Quarter the size is ok for small allocations
				{
					u64 offset = it->offset;
					m_freeMemoryBySize.erase(it);
					m_freeMemory.erase(offset);
					m_used += size;
					return { offset, size };
				}
			}

			UBA_ASSERT(m_memory);
			// No block is big enough, create new one
			u64 toCommit = Min(AlignUp(desiredSize, m_commitStepSize), m_capacity);
			UBA_SHIPPING_ASSERTF(m_reserved + toCommit <= m_capacity, TC("Not enough space in capacity for commit (Capacity: %llu, Reserved: %llu Requested: %llu, %s)"), m_capacity, m_reserved, toCommit, hint);
			if (m_tempFile == InvalidFileHandle)
			{
				bool res = m_fileMappingBackend.Commit2(m_logger, m_fileMapping, m_reserved, m_memory + m_reserved, toCommit, false);
				UBA_SHIPPING_ASSERTF(res, TC("VirtualAlloc failed commit %llu bytes at address 0x%llx + %llu %s (%s)"), toCommit, u64(m_memory), m_reserved, hint, LastErrorToText().data);
			}
			u64 offset = m_reserved;
			m_reserved += toCommit;
			m_committed += toCommit;

			// Coalece with last block if it ends at offset
			if (!isEmpty)
			{
				auto lastIt = m_freeMemory.rbegin();
				if (lastIt->first + lastIt->second == offset)
				{
					offset = lastIt->first;
					toCommit += lastIt->second;
					m_freeMemoryBySize.erase({ lastIt->second, lastIt->first });
					m_freeMemory.erase(lastIt->first);
				}
			}

			u64 size = toCommit;
			if (toCommit > desiredSize)
			{
				u64 newOffset = offset + desiredSize;
				u64 newSize = toCommit - desiredSize;
				m_freeMemory.emplace(newOffset, newSize);
				m_freeMemoryBySize.insert({ newSize, newOffset });
				size = desiredSize;
			}
			m_used += size;
			return { offset, size };
		}
		else
		{
			u64 offset = it->offset;
			u64 size = it->size;
			if (size == desiredSize) // Perfect fit
			{
				m_freeMemoryBySize.erase(it);
				m_freeMemory.erase(offset);
				m_used += desiredSize;
				return { offset, desiredSize };
			}
			else // Slot is larger, take first part of it
			{
				m_freeMemory.erase(offset);
				m_freeMemoryBySize.erase(it);

				u64 newOffset = offset + desiredSize;
				u64 newSize = size - desiredSize;

				m_freeMemory.emplace(newOffset, newSize);
				m_freeMemoryBySize.insert({ newSize, newOffset });

				m_used += desiredSize;
				return { offset, desiredSize };
			}
		}
	}

	void SharedMemoryAllocator::FreeNoLock(Slice slice)
	{
		// Returns it to first slice not earlier than offset
		auto it = m_freeMemory.lower_bound(slice.offset);

		UBA_ASSERT(slice.size);

		m_used -= slice.size;

		// Need to measure if this is a good idea
		// DiscardVirtualMemory(m_memory + slice.offset, slice.size);

		if (it == m_freeMemory.end()) // The slice to add is after last
		{
			if (m_freeMemory.empty()) // No slices found at all
			{
				bool res = m_freeMemory.try_emplace(slice.offset, slice.size).second;
				UBA_ASSERT(res);(void)res;
				m_freeMemoryBySize.insert({ slice.size, slice.offset });
				return;
			}
			else // There are slots before, let's check if we can coalece
			{
				--it;
				u64 end = it->first + it->second;
				if (end == slice.offset) // We can combine the previous slot
				{
					m_freeMemoryBySize.erase({ it->second, it->first });
					it->second += slice.size;
					m_freeMemoryBySize.insert({ it->second, it->first });
					return;
				}
				else // This is a new slot
				{
					bool res = m_freeMemory.try_emplace(slice.offset, slice.size).second;
					UBA_ASSERT(res);(void)res;
					m_freeMemoryBySize.insert({ slice.size, slice.offset });
					return;
				}
			}
		}
		else
		{
			bool addedToPrev = false;

			if (it != m_freeMemory.begin()) // There are slots both before and after
			{
				auto prevIt = it; --prevIt;
				u64 end = prevIt->first + prevIt->second;
				if (end == slice.offset) // This slice can be coaleced with previous slice (reuse the already added one
				{
					m_freeMemoryBySize.erase({ prevIt->second, prevIt->first });
					prevIt->second += slice.size;
					it = prevIt;
					addedToPrev = true;
					slice.offset = prevIt->first;
					slice.size = prevIt->second;
				}
			}

			if (!addedToPrev)
			{
				auto res = m_freeMemory.try_emplace(slice.offset, slice.size);
				UBA_ASSERT(res.second);
				it = res.first;
			}

			auto next = it; ++next;
			if (it->first + it->second == next->first) // We can coalece with the one after
			{
				u64 nextSize = next->second;
				m_freeMemoryBySize.erase({ nextSize, next->first });
				it->second += nextSize;
				m_freeMemory.erase(next);
				slice.size = it->second;
			}

			m_freeMemoryBySize.insert({ slice.size, slice.offset });
			return;
		}
	}

	void SharedMemoryAllocator::TraceStats(Trace& trace, u32 startRow)
	{
		trace.StatusUpdate(startRow, 1, TCV("SharedMemory"), LogEntryType_Info);

		StringBuffer<> str;
		str.Appendf(TC("%s/%s (%llu)"), BytesToText(m_used).str, BytesToText(m_committed).str, m_handleCount.load());
		trace.StatusUpdate(startRow, 7, str, LogEntryType_Info);

		#if UBA_TRACK_SHARED_MEMORY_ALLOCATIONS
		SCOPED_FUTEX(m_handleLock, lock);
		Map<SizeAndOffset, const tchar*> handles;
		for (InternalHandle* it = m_firstHandle; it; it = it->next)
			if (u64 committed = it->committed.load())
				handles.emplace(SizeAndOffset{ committed, u64(it) }, it->GetHint());
		Vector<u32> items;
		CasKeyHasher hasher;
		for (auto ri = handles.rbegin(), re = handles.rend(); ri !=re; ++ri)
		{
			const tchar* hint = ri->second;
			if (const tchar* lastSlash = TStrrchr(hint, PathSeparator))
				hint = lastSlash + 1;
			str.Clear().Appendf(TC("%s  %s"), BytesToText(ri->first.size).str, hint);
			u32 stringId = trace.StringAdd(str);
			items.push_back(stringId);
			hasher.Update(&stringId, sizeof(u32));
		}
		lock.Leave();

		CasKey toSend = ToCasKey(hasher, false);
		if (m_lastSent == toSend)
			return;
		m_lastSent = toSend;

		trace.TableUpdate(trace.StringAdd(TCV("Allocs")), 25, 50, items.data(), u32(items.size()));
		#endif
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////

	void GetMappingString(StringBufferBase& out, SharedMemoryHandle handle, u64 offset, bool canBeFreed)
	{
		out.Append(canBeFreed ? FreeableMemoryHandleChar : MemoryHandleChar);
		out.AppendBase62(handle.internalHandle);
		if (offset)
			out.Append('-').AppendBase62(offset);
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
