// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaStringCompression.h"

#if UBA_USE_CUSTOM_STRING_COMPRESSION
#include "UbaBinaryReaderWriter.h"

namespace uba
{
	static void* AllocStringScratch(u32 size)
	{
		#if PLATFORM_WINDOWS
		return VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
		#else
		void* memory = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		return memory == MAP_FAILED ? nullptr : memory;
		#endif
	}

	static void FreeStringScratch(void* memory, u32 size)
	{
		#if PLATFORM_WINDOWS
		VirtualFree(memory, 0, MEM_RELEASE);
		#else
		munmap(memory, size);
		#endif
	}

	static u32 CompressStringLz(const u8* source, u32 sourceSize, u8* dest, u32 capacity)
	{
		u32 table[4096] = {}; // Position + 1; one recent match per hash, 16 KiB scratch.
		u32 pos = 0, literal = 0, written = 0, lastDistance = 0;
		auto flushLiterals = [&]()
		{
			while (literal < pos)
			{
				u32 count = Min(pos - literal, 128u);
				if (capacity - written < count + 1)
					return false;
				dest[written++] = u8(count - 1);
				memcpy(dest + written, source + literal, count);
				written += count;
				literal += count;
			}
			return true;
		};
		while (sourceSize - pos >= 4)
		{
			u32 value = u32(source[pos]) | u32(source[pos + 1]) << 8 | u32(source[pos + 2]) << 16 | u32(source[pos + 3]) << 24;
			u32 hash = (value * 2654435761u) >> 20;
			u32 previous = table[hash];
			table[hash] = pos + 1;
			u32 match = previous - 1;
			if (!previous || pos - match > 32767 || memcmp(source + match, source + pos, 4))
			{
				++pos;
				continue;
			}
			u32 actualDistance = pos - match;
			u32 distance = actualDistance == lastDistance ? 0 : actualDistance;
			if (!flushLiterals() || capacity - written < (distance < 128 ? 2u : 3u))
				return 0;
			u32 count = 4;
			while (count < 130 && count < sourceSize - pos && source[match + count] == source[pos + count])
				++count;
			dest[written++] = u8(0x80 | (count - 3));
			dest[written++] = u8(distance < 128 ? distance : (distance & 127) | 128);
			if (distance >= 128)
				dest[written++] = u8(distance >> 7);
			lastDistance = actualDistance;
			pos += count;
			literal = pos;
		}
		pos = sourceSize;
		return flushLiterals() ? written : 0;
	}

	#if !UBA_STUB_BUILD
	static bool DecompressStringLz(const u8* source, u32 sourceSize, u8* dest, u32 destSize)
	{
		u32 read = 0, written = 0, lastDistance = 0;
		while (read < sourceSize)
		{
			u8 token = source[read++];
			u32 count = (token & 0x7f) + (token & 0x80 ? 3 : 1);
			if (count > destSize - written)
				return false;
			if (token & 0x80)
			{
				if (read == sourceSize)
					return false;
				u32 distance = source[read++];
				if (distance & 128)
				{
					if (read == sourceSize)
						return false;
					distance = (distance & 127) | u32(source[read++]) << 7;
				}
				distance = distance ? distance : lastDistance;
				lastDistance = distance;
				if (!distance || distance > written)
					return false;
				for (u32 i = 0; i < count; ++i)
					dest[written + i] = dest[written + i - distance];
			}
			else
			{
				if (count > sourceSize - read)
					return false;
				memcpy(dest + written, source + read, count);
				read += count;
			}
			written += count;
		}
		return written == destSize;
	}

	#endif

	static u32 GetStringLzBound(u32 size) { return size + (size + 127) / 128; }

	u32 CompressString(const u8* source, u32 sourceSize, u8* dest, u32 capacity)
	{
		if (!sourceSize || sourceSize > MaxSimpleStringBytes || capacity <= 4)
			return 0;
		// The second pass compresses repeated patterns in the first pass's tokens.
		// Keep the intermediate stream off the stub's stack and release it on return.
		u32 bound = GetStringLzBound(sourceSize);
		u8* intermediate = (u8*)AllocStringScratch(bound);
		if (!intermediate)
			return 0;
		auto guard = MakeGuard([&] { FreeStringScratch(intermediate, bound); });
		u32 intermediateSize = CompressStringLz(source, sourceSize, intermediate, bound);
		if (!intermediateSize)
			return 0;
		u32 written = CompressStringLz(intermediate, intermediateSize, dest + 4, Min(capacity - 4, intermediateSize - 1));
		if (written)
		{
			memcpy(dest, &intermediateSize, 4);
			return written + 4;
		}
		if (intermediateSize > capacity - 4)
			return 0;
		memset(dest, 0, 4); // Zero means the first LZ stream is stored directly.
		memcpy(dest + 4, intermediate, intermediateSize);
		return intermediateSize + 4;
	}

	#if !UBA_STUB_BUILD
	bool DecompressString(const u8* source, u32 sourceSize, u8* dest, u32 destSize)
	{
		if (!sourceSize)
			return !destSize;
		if (sourceSize < 4 || !destSize || destSize > MaxSimpleStringBytes)
			return false;
		u32 intermediateSize;
		memcpy(&intermediateSize, source, 4);
		if (!intermediateSize)
			return DecompressStringLz(source + 4, sourceSize - 4, dest, destSize);
		if (intermediateSize > GetStringLzBound(destSize))
			return false;
		u8* intermediate = (u8*)AllocStringScratch(intermediateSize);
		if (!intermediate)
			return false;
		auto guard = MakeGuard([&] { FreeStringScratch(intermediate, intermediateSize); });
		return DecompressStringLz(source + 4, sourceSize - 4, intermediate, intermediateSize) &&
			DecompressStringLz(intermediate, intermediateSize, dest, destSize);
	}
	#endif

	bool BinaryWriter::TryWriteLongString(const StringView& str, u32 maxBytes)
	{
		maxBytes = u32(Min(u64(maxBytes), GetCapacityLeft()));
		if (1 + GetStringWriteSize(str.data, str.count) <= maxBytes)
		{
			WriteByte(0);
			WriteString(str);
			return true;
		}
		// Reserve marker, character count and compressed byte count. Keep the writer
		// position unchanged on failure so the caller can reject the request before Flush.
		if (maxBytes <= 9 || str.count > MaxSimpleStringBytes / sizeof(tchar))
			return false;
		u32 written = CompressString((const u8*)str.data, str.count * sizeof(tchar), m_pos + 9, maxBytes - 9);
		if (!written)
			return false;
		WriteByte(SimpleStringCompressionFlag | sizeof(tchar));
		WriteU32(str.count);
		WriteU32(written);
		m_pos += written;
		return true;
	}
}
#endif
