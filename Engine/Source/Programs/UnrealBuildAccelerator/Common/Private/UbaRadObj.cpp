// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaRadObj.h"
#include "UbaLogger.h"
#include "UbaWorkManager.h"
#include <oodle2.h>

namespace uba
{
	namespace
	{
		constexpr u32 RadObjVersion = 1;
		constexpr u32 RadObjSegmentSize = 512 * 1024;
		constexpr u32 RadObjSegmentRaw = 0x00000001;
		constexpr u32 RadObjFlagTypeIndex = 0x00000001;
		constexpr u32 RadObjFlagUdtHashIndex = 0x00000004;
		constexpr u32 RadObjFlagBaseRelocIndex = 0x00000008;
		constexpr u32 RadObjFlagPortableRawMap = 0x00000010;
		constexpr u32 RadObjFlagPackedTypeSidecar = 0x00000040;
		constexpr u32 RadObjFlagPackedTypeOffsetsV2 = 0x00000080;
		constexpr u32 RadObjFlagDebugSIndex = 0x00002000;
		constexpr u32 RadObjFlagDebugSSummary = 0x00004000;
		constexpr u32 RadObjTypeIndexCountMask = 0xffff0000;
		constexpr u32 RadObjTypeIndexCountShift = 16;
		constexpr u32 RadObjPackedTypeGroupSize = 512;
		constexpr u32 RadObjMaxCompressionWorkers = 8; // Bounds per-action scratch and use of the shared WorkManager.
		constexpr u32 RadObjDebugSSummaryHasLocals = 0x1;

		struct RadObjHeader
		{
			u64 magic;
			u32 version;
			u32 headerSize;
			u64 rawSize;
			u32 segmentSize;
			u32 segmentCount;
			u64 directoryOffset;
			u64 dataOffset;
			u32 compressor;
			u32 flags;
			u64 reserved;
		};

		struct RadObjSegment
		{
			u64 fileOffset;
			u32 storedSize;
			u32 rawSize;
			u32 flags;
			u32 reserved;
		};

		struct RadObjTypeIndex
		{
			u64 rawSectionOffset;
			u32 rawSectionSize;
			u32 leafCount;
			u64 offsetsFileOffset;
			u64 sizesFileOffset;
			u64 kindsFileOffset;
		};

		struct RadObjUdtHashIndex
		{
			u64 hashesFileOffset;
			u32 hashCount;
			u32 reserved;
		};

		struct RadObjBaseRelocIndex
		{
			u64 entriesFileOffset;
			u32 entryCount;
			u32 reserved;
		};

		struct RadObjBaseRelocEntry
		{
			u32 sectionIndex;
			u32 applyOffset;
			u32 symbolIndex;
			u8 addressSize;
			u8 reserved[3];
		};

		struct RadObjDebugSIndex
		{
			u64 entriesFileOffset;
			u32 entryCount;
			u32 reserved;
		};

		struct RadObjDebugSEntry
		{
			u32 rawSectionOffset;
			u32 rawPayloadOffset;
			u32 rawPayloadSize;
			u32 kind;
		};

		struct RadObjDebugSSummary
		{
			u32 moduleSymbolSize;
			u32 gsiCandidateCount;
			u32 procRefCount;
			u32 flags;
		};

		static_assert(sizeof(RadObjHeader) == 64);
		static_assert(sizeof(RadObjSegment) == 24);
		static_assert(sizeof(RadObjTypeIndex) == 40);
		static_assert(sizeof(RadObjUdtHashIndex) == 16);
		static_assert(sizeof(RadObjBaseRelocIndex) == 16);
		static_assert(sizeof(RadObjBaseRelocEntry) == 16);
		static_assert(sizeof(RadObjDebugSIndex) == 16);
		static_assert(sizeof(RadObjDebugSEntry) == 16);
		static_assert(sizeof(RadObjDebugSSummary) == 16);

		#pragma pack(push, 1)
		struct CoffFileHeader
		{
			u16 machine;
			u16 sectionCount;
			u32 timeStamp;
			u32 symbolTableOffset;
			u32 symbolCount;
			u16 optionalHeaderSize;
			u16 flags;
		};

		struct CoffBigHeader
		{
			u16 signature1;
			u16 signature2;
			u16 version;
			u16 machine;
			u32 timeStamp;
			u8 classId[16];
			u8 unused[16];
			u32 sectionCount;
			u32 symbolTableOffset;
			u32 symbolCount;
		};

		struct CoffSectionHeader
		{
			u8 name[8];
			u32 virtualSize;
			u32 virtualOffset;
			u32 rawSize;
			u32 rawOffset;
			u32 relocationsOffset;
			u32 lineNumbersOffset;
			u16 relocationCount;
			u16 lineNumberCount;
			u32 flags;
		};

		struct CoffRelocation
		{
			u32 applyOffset;
			u32 symbolIndex;
			u16 type;
		};
		#pragma pack(pop)

		static_assert(sizeof(CoffFileHeader) == 20);
		static_assert(sizeof(CoffBigHeader) == 56);
		static_assert(sizeof(CoffSectionHeader) == 40);
		static_assert(sizeof(CoffRelocation) == 10);

		template <typename Type>
		Type Read(const void* data)
		{
			Type value;
			memcpy(&value, data, sizeof(value));
			return value;
		}

		template <typename Type>
		void Write(void* data, const Type& value)
		{
			memcpy(data, &value, sizeof(value));
		}

		bool CheckedAdd(u64 a, u64 b, u64& out)
		{
			if (b > std::numeric_limits<u64>::max() - a)
				return false;
			out = a + b;
			return true;
		}

		bool CheckedMul(u64 a, u64 b, u64& out)
		{
			if (a && b > std::numeric_limits<u64>::max() / a)
				return false;
			out = a * b;
			return true;
		}

		bool CheckedAlign(u64 value, u64 alignment, u64& out)
		{
			u64 sum;
			if (!CheckedAdd(value, alignment - 1, sum))
				return false;
			out = sum & ~(alignment - 1);
			return true;
		}

		bool AdvanceLayout(u64& cursor, u64 size)
		{
			return CheckedAdd(cursor, size, cursor) && CheckedAlign(cursor, 8, cursor);
		}

		bool RangeIsValid(u64 offset, u64 size, u64 totalSize)
		{
			return offset <= totalSize && size <= totalSize - offset;
		}

		struct CoffView
		{
			const CoffSectionHeader* sections = nullptr;
			u64 sectionsOffset = 0;
			u32 sectionCount = 0;
			u16 machine = 0;
		};

		bool ParseCoff(Logger& logger, CoffView& out, const u8* data, u64 size, const tchar* hint)
		{
			if (size < sizeof(CoffFileHeader))
				return logger.Error(TC("Can't create RAD OBJ from truncated COFF file %s"), hint);

			const CoffBigHeader* big = reinterpret_cast<const CoffBigHeader*>(data);
			if (size >= sizeof(CoffBigHeader) && big->signature1 == 0 && big->signature2 == 0xffff && big->version >= 2)
			{
				static constexpr u8 BigObjClassId[16] = { 0xc7, 0xa1, 0xba, 0xd1, 0xee, 0xba, 0xa9, 0x4b, 0xaf, 0x20, 0xfa, 0xf6, 0x6a, 0xa4, 0xdc, 0xb8 };
				if (memcmp(big->classId, BigObjClassId, sizeof(BigObjClassId)) != 0)
					return logger.Error(TC("Can't create RAD OBJ from invalid BigObj file %s"), hint);
				out.sectionsOffset = sizeof(CoffBigHeader);
				out.sectionCount = big->sectionCount;
				out.machine = big->machine;
			}
			else
			{
				const CoffFileHeader* header = reinterpret_cast<const CoffFileHeader*>(data);
				out.sectionsOffset = sizeof(CoffFileHeader) + header->optionalHeaderSize;
				out.sectionCount = header->sectionCount;
				out.machine = header->machine;
			}

			u64 sectionsSize;
			if (!CheckedMul(out.sectionCount, sizeof(CoffSectionHeader), sectionsSize) || !RangeIsValid(out.sectionsOffset, sectionsSize, size))
				return logger.Error(TC("Can't create RAD OBJ from malformed COFF section table in %s"), hint);
			out.sections = reinterpret_cast<const CoffSectionHeader*>(data + out.sectionsOffset);
			return true;
		}

		bool IsTypeSection(const u8 name[8])
		{
			static constexpr u8 DebugT[8] = {'.','d','e','b','u','g','$','T'};
			static constexpr u8 DebugP[8] = {'.','d','e','b','u','g','$','P'};
			return memcmp(name, DebugT, 8) == 0 || memcmp(name, DebugP, 8) == 0;
		}

		u64 NumericSize(const u8* data, const u8* end)
		{
			if (end - data < 2)
				return 0;
			u16 kind = Read<u16>(data);
			if (kind < 0x8000)
				return 2;
			u32 payloadSize = 0;
			switch (kind)
			{
			case 0x8000: payloadSize = 1; break;
			case 0x8001: case 0x8002: case 0x801c: payloadSize = 2; break;
			case 0x8003: case 0x8004: case 0x8005: payloadSize = 4; break;
			case 0x8006: case 0x8009: case 0x800a: case 0x800c: payloadSize = 8; break;
			case 0x8007: payloadSize = 10; break;
			case 0x8008: case 0x800d: case 0x8017: case 0x8018: payloadSize = 16; break;
			case 0x800b: payloadSize = 6; break;
			case 0x800e: payloadSize = 20; break;
			case 0x800f: payloadSize = 32; break;
			default: return 0;
			}
			return u64(end - data) >= u64(payloadSize) + 2 ? u64(payloadSize) + 2 : 0;
		}

		u64 CompleteUdtHash(u16 kind, const u8* data, u64 size)
		{
			const u8* end = data + size;
			u32 properties = 0;
			u64 cursor = 0;
			if (kind == 0x1504 || kind == 0x1505 || kind == 0x1519)
			{
				if (size < 16) return 0;
				properties = Read<u16>(data + 2);
				cursor = 16;
			}
			else if (kind == 0x1506)
			{
				if (size < 8) return 0;
				properties = Read<u16>(data + 2);
				cursor = 8;
			}
			else if (kind == 0x1507)
			{
				if (size < 12) return 0;
				properties = Read<u16>(data + 2);
				cursor = 12;
			}
			else if (kind == 0x1608 || kind == 0x1609)
			{
				if (size < 20) return 0;
				properties = Read<u32>(data);
				cursor = 20;
			}
			else
				return 0;

			if ((properties & 0x0200) == 0 || (properties & 0x0080) != 0)
				return 0;
			if (kind != 0x1507)
			{
				u64 numericSize = NumericSize(data + cursor, end);
				if (!numericSize)
					return 0;
				cursor += numericSize;
			}

			const u8* nameEnd = cursor < size ? static_cast<const u8*>(memchr(data + cursor, 0, size_t(size - cursor))) : nullptr;
			if (!nameEnd)
				return 0;
			const u8* uniqueName = nameEnd + 1;
			const u8* uniqueNameEnd = uniqueName < end ? static_cast<const u8*>(memchr(uniqueName, 0, size_t(end - uniqueName))) : nullptr;
			if (!uniqueNameEnd || uniqueNameEnd == uniqueName)
				return 0;

			u64 hash = 5381;
			for (const u8* it = uniqueName; it != uniqueNameEnd; ++it)
				hash = ((hash << 5) + hash) ^ *it;
			return hash | 1;
		}

		bool IsGlobalSymbol(u16 kind)
		{
			return kind == 0x1107 || kind == 0x0102 || kind == 0x0202 || kind == 0x1008 ||
				kind == 0x110d || kind == 0x020e || kind == 0x100f || kind == 0x1113;
		}

		bool IsTypedef(u16 kind)
		{
			return kind == 0x0004 || kind == 0x1003 || kind == 0x1108;
		}

		bool IsScope(u16 kind)
		{
			return kind == 0x1110 || kind == 0x110f || kind == 0x1103 || kind == 0x1102 ||
				kind == 0x114d || kind == 0x115d || kind == 0x1104 || kind == 0x1132 ||
				kind == 0x1147 || kind == 0x1146;
		}

		bool IsEnd(u16 kind)
		{
			return kind == 0x0006 || kind == 0x114f || kind == 0x114e;
		}

		bool SummarizeSymbols(const u8* data, u64 size, u64& moduleScopeDepth, RadObjDebugSSummary& out)
		{
			u64 candidateDepth = 0;
			bool candidateActive = true;
			for (u64 cursor = 0; cursor + 4 <= size; )
			{
				u16 recordSize = Read<u16>(data + cursor);
				u16 kind = Read<u16>(data + cursor + 2);
				u64 rawRecordSize = u64(recordSize) + 2;
				if (recordSize < 2 || rawRecordSize > size - cursor)
					break;

				if (candidateActive && (IsGlobalSymbol(kind) || (candidateDepth == 0 && IsTypedef(kind))))
				{
					if (out.gsiCandidateCount == std::numeric_limits<u32>::max())
						return false;
					++out.gsiCandidateCount;
				}
				if (kind == 0x1110 || kind == 0x110f || kind == 0x1147 || kind == 0x1146)
				{
					if (out.procRefCount == std::numeric_limits<u32>::max())
						return false;
					++out.procRefCount;
				}
				if (kind == 0x113e || kind == 0x1111 || kind == 0x110c || kind == 0x110d ||
					kind == 0x1112 || kind == 0x1113 || kind == 0x1153 || kind == 0x1107)
					out.flags |= RadObjDebugSSummaryHasLocals;

				if (candidateActive)
				{
					if (IsScope(kind))
						++candidateDepth;
					else if (IsEnd(kind))
					{
						if (candidateDepth)
							--candidateDepth;
						else
							candidateActive = false;
					}
				}

				bool isModule = kind != 0x0007 && !IsGlobalSymbol(kind) && !(IsTypedef(kind) && moduleScopeDepth == 0) && kind != 0x1176;
				if (isModule)
				{
					if (IsScope(kind))
						++moduleScopeDepth;
					else if (IsEnd(kind) && moduleScopeDepth)
						--moduleScopeDepth;
					u64 alignedSize = (rawRecordSize + 3) & ~u64(3);
					if (alignedSize > std::numeric_limits<u32>::max() - out.moduleSymbolSize)
						return false;
					out.moduleSymbolSize += u32(alignedSize);
				}
				cursor += rawRecordSize;
			}
			return true;
		}
	}

	bool IsRadObj(const void* data, u64 size)
	{
		return size >= sizeof(u64) && Read<u64>(data) == RadObjMagic;
	}

	bool DecodeRadObj(Logger& logger, const void* data, u64 size, u8*& outData, u64& outSize, const tchar* hint)
	{
		outData = nullptr;
		outSize = 0;
		if (!data || size < sizeof(RadObjHeader))
			return logger.Error(TC("RAD OBJ header is truncated in %s"), hint);

		const u8* input = static_cast<const u8*>(data);
		RadObjHeader header = Read<RadObjHeader>(input);
		if (header.magic != RadObjMagic || header.version != RadObjVersion || header.headerSize != sizeof(RadObjHeader))
			return logger.Error(TC("Unsupported RAD OBJ header in %s"), hint);
		if (!header.rawSize || header.rawSize > std::numeric_limits<size_t>::max())
			return logger.Error(TC("Invalid RAD OBJ raw size %llu in %s"), header.rawSize, hint);
		if (header.segmentSize < 64 * 1024 || (header.segmentSize & (header.segmentSize - 1)) != 0)
			return logger.Error(TC("Invalid RAD OBJ segment size %u in %s"), header.segmentSize, hint);
		if (header.compressor != u32(OodleLZ_Compressor_Kraken))
			return logger.Error(TC("Unsupported RAD OBJ compressor %u in %s"), header.compressor, hint);

		u64 expectedSegmentCount = header.rawSize / header.segmentSize + (header.rawSize % header.segmentSize != 0);
		if (expectedSegmentCount > std::numeric_limits<u32>::max() || header.segmentCount != expectedSegmentCount)
			return logger.Error(TC("Invalid RAD OBJ segment count %u in %s"), header.segmentCount, hint);

		constexpr u32 knownFlags = RadObjFlagTypeIndex | RadObjFlagUdtHashIndex | RadObjFlagBaseRelocIndex |
			RadObjFlagPortableRawMap | RadObjFlagPackedTypeSidecar | RadObjFlagPackedTypeOffsetsV2 |
			RadObjFlagDebugSIndex | RadObjFlagDebugSSummary | RadObjTypeIndexCountMask;
		if ((header.flags & RadObjFlagPortableRawMap) == 0 || (header.flags & ~knownFlags) != 0)
			return logger.Error(TC("Unsupported RAD OBJ flags 0x%08x in %s"), header.flags, hint);

		u32 typeCount = (header.flags & RadObjTypeIndexCountMask) >> RadObjTypeIndexCountShift;
		bool hasTypeIndex = (header.flags & RadObjFlagTypeIndex) != 0;
		bool hasPackedTypes = (header.flags & RadObjFlagPackedTypeSidecar) != 0;
		bool hasPackedOffsetsV2 = (header.flags & RadObjFlagPackedTypeOffsetsV2) != 0;
		if (hasTypeIndex != (typeCount != 0) ||
			((header.flags & RadObjFlagUdtHashIndex) != 0 && !hasTypeIndex) ||
			hasPackedTypes != hasPackedOffsetsV2 || (hasPackedTypes && !hasTypeIndex) ||
			((header.flags & RadObjFlagDebugSSummary) != 0 && (header.flags & RadObjFlagDebugSIndex) == 0))
			return logger.Error(TC("Invalid RAD OBJ flag combination 0x%08x in %s"), header.flags, hint);

		u64 directorySize;
		if (!CheckedMul(header.segmentCount, sizeof(RadObjSegment), directorySize) ||
			!RangeIsValid(header.directoryOffset, directorySize, size))
			return logger.Error(TC("RAD OBJ segment directory is out of bounds in %s"), hint);

		for (u32 segmentIndex = 0; segmentIndex != header.segmentCount; ++segmentIndex)
		{
			u64 directoryOffset = header.directoryOffset + u64(segmentIndex) * sizeof(RadObjSegment);
			RadObjSegment segment = Read<RadObjSegment>(input + directoryOffset);
			u64 rawOffset = u64(segmentIndex) * header.segmentSize;
			u32 expectedRawSize = u32(Min<u64>(header.segmentSize, header.rawSize - rawOffset));
			if (!segment.storedSize || segment.rawSize != expectedRawSize ||
				(segment.flags & ~RadObjSegmentRaw) != 0 || segment.reserved != 0 ||
				!RangeIsValid(segment.fileOffset, segment.storedSize, size) ||
				((segment.flags & RadObjSegmentRaw) != 0 && segment.storedSize != segment.rawSize))
				return logger.Error(TC("Invalid RAD OBJ segment %u in %s"), segmentIndex, hint);
		}

		u8* decoded = static_cast<u8*>(malloc(size_t(header.rawSize)));
		if (!decoded)
			return logger.Error(TC("Failed to allocate %llu bytes while decoding RAD OBJ %s"), header.rawSize, hint);
		auto decodedGuard = MakeGuard([decoded]() { free(decoded); });

		OO_SINTa decoderMemSize = 0;
		void* decoderMem = nullptr;
		auto decoderMemGuard = MakeGuard([&decoderMem]() { free(decoderMem); });

		for (u32 segmentIndex = 0; segmentIndex != header.segmentCount; ++segmentIndex)
		{
			u64 directoryOffset = header.directoryOffset + u64(segmentIndex) * sizeof(RadObjSegment);
			RadObjSegment segment = Read<RadObjSegment>(input + directoryOffset);
			u64 rawOffset = u64(segmentIndex) * header.segmentSize;
			if ((segment.flags & RadObjSegmentRaw) != 0)
			{
				memcpy(decoded + rawOffset, input + segment.fileOffset, segment.rawSize);
				continue;
			}

			if (!decoderMem)
			{
				decoderMemSize = OodleLZDecoder_MemorySizeNeeded(OodleLZ_Compressor_Kraken);
				if (decoderMemSize <= 0)
					return logger.Error(TC("Failed to size RAD OBJ decoder memory in %s"), hint);
				decoderMem = malloc(decoderMemSize);
				if (!decoderMem)
					return logger.Error(TC("Failed to allocate %llu bytes for RAD OBJ decoder memory in %s"), u64(decoderMemSize), hint);
			}

			OO_SINTa decodedSize = OodleLZ_Decompress(input + segment.fileOffset, segment.storedSize,
				decoded + rawOffset, segment.rawSize,
				OodleLZ_FuzzSafe_Yes, OodleLZ_CheckCRC_No, OodleLZ_Verbosity_None,
				nullptr, 0, nullptr, nullptr, decoderMem, decoderMemSize, OodleLZ_Decode_Unthreaded);
			if (decodedSize != segment.rawSize)
				return logger.Error(TC("Failed to decode RAD OBJ segment %u in %s (fileOffset %llu, stored %u, raw %u, flags 0x%08x, decoded %lld)"),
					segmentIndex, hint, segment.fileOffset, segment.storedSize, segment.rawSize, segment.flags, s64(decodedSize));
		}

		outData = decoded;
		outSize = header.rawSize;
		decodedGuard.Cancel();
		return true;
	}

	struct RadObjWriter::Impl
	{
		struct TypePlan
		{
			RadObjTypeIndex index = {};
			RadObjUdtHashIndex udtIndex = {};
			u64 packedOffsetsSize = 0;
		};

		explicit Impl(Logger& inLogger) : logger(inLogger) {}

		Logger& logger;
		RadObjHeader header = {};
		CoffView coff;
		Vector<TypePlan> types;
		RadObjBaseRelocIndex baseRelocIndex = {};
		RadObjDebugSIndex debugSIndex = {};
		u64 rawSize = 0;
		u64 sourceShift = 0;
		u64 requiredCapacity = 0;
		bool baseRelocsSupported = false;
		bool debugSSupported = false;
		bool packedTypes = true;
		bool alreadyCompressed = false;
		bool prepared = false;

		bool ScanType(TypePlan& plan, const u8* data, u64 size, const CoffSectionHeader& section, const tchar* hint)
		{
			if (section.rawSize < 4)
				return true;
			if (!RangeIsValid(section.rawOffset, section.rawSize, size))
				return logger.Error(TC("Invalid CodeView type section in %s"), hint);

			plan.index.rawSectionOffset = u64(section.rawOffset) + 4;
			plan.index.rawSectionSize = section.rawSize - 4;
			const u8* leaves = data + section.rawOffset + 4;
			u64 leavesSize = section.rawSize - 4;
			u64 seenKinds[1024] = {};
			u32 distinctKinds = 0;
			u64 groupBase = 0;
			u64 groupLast = 0;
			u32 groupCount = 0;
			u64 deltaBytes = 0;

			for (u64 cursor = 0; cursor + 4 <= leavesSize; )
			{
				u16 leafSize = Read<u16>(leaves + cursor);
				u16 kind = Read<u16>(leaves + cursor + 2);
				u64 stride = u64(leafSize) + 2;
				if (leafSize < 2 || stride > leavesSize - cursor || cursor > std::numeric_limits<u32>::max())
					break;
				if (plan.index.leafCount == std::numeric_limits<u32>::max())
					return logger.Error(TC("Too many CodeView type records in %s"), hint);

				u64 bit = u64(1) << (kind & 63);
				u64& word = seenKinds[kind >> 6];
				if ((word & bit) == 0)
				{
					word |= bit;
					++distinctKinds;
				}

				if ((plan.index.leafCount % RadObjPackedTypeGroupSize) == 0)
					groupBase = cursor;
				groupLast = cursor;
				++groupCount;
				++plan.index.leafCount;
				if (groupCount == RadObjPackedTypeGroupSize)
				{
					u64 delta = groupLast - groupBase;
					if (delta > 0xffffff)
						return logger.Error(TC("CodeView type offset exceeds packed RAD OBJ range in %s"), hint);
					deltaBytes += u64(groupCount) * (delta <= 0xffff ? 2 : 3);
					groupCount = 0;
				}

				if (CompleteUdtHash(kind, leaves + cursor + 4, u64(leafSize) - 2))
					++plan.udtIndex.hashCount;
				cursor += stride;
			}

			if (groupCount)
			{
				u64 delta = groupLast - groupBase;
				if (delta > 0xffffff)
					return logger.Error(TC("CodeView type offset exceeds packed RAD OBJ range in %s"), hint);
				deltaBytes += u64(groupCount) * (delta <= 0xffff ? 2 : 3);
			}
			if (distinctKinds > 256)
				packedTypes = false;

			u64 packedGroupCount = (u64(plan.index.leafCount) + RadObjPackedTypeGroupSize - 1) / RadObjPackedTypeGroupSize;
			u64 directorySize;
			if (!CheckedMul(packedGroupCount, 8, directorySize) || !CheckedAlign(directorySize, 8, directorySize) || !CheckedAdd(directorySize, deltaBytes, plan.packedOffsetsSize))
				return logger.Error(TC("RAD OBJ type sidecar overflow in %s"), hint);
			return true;
		}

		bool CountBaseRelocations(const u8* data, u64 size, const tchar* hint)
		{
			if (coff.machine != 0x8664)
				return true;
			baseRelocsSupported = true;
			for (u32 sectionIndex = 0; sectionIndex != coff.sectionCount; ++sectionIndex)
			{
				const CoffSectionHeader& section = coff.sections[sectionIndex];
				u64 relocationOffset = section.relocationsOffset;
				u64 relocationCount = section.relocationCount;
				if ((section.flags & 0x01000000) != 0 && section.relocationCount == 0xffff)
				{
					if (!RangeIsValid(relocationOffset, sizeof(CoffRelocation), size))
						return logger.Error(TC("Invalid COFF relocation overflow record in %s"), hint);
					u32 count = Read<CoffRelocation>(data + relocationOffset).applyOffset;
					if (!count)
						return logger.Error(TC("Invalid zero COFF relocation overflow count in %s"), hint);
					relocationCount = count - 1;
					relocationOffset += sizeof(CoffRelocation);
				}
				u64 relocationBytes;
				if (!CheckedMul(relocationCount, sizeof(CoffRelocation), relocationBytes) || !RangeIsValid(relocationOffset, relocationBytes, size))
					return logger.Error(TC("Invalid COFF relocation table in %s"), hint);
				for (u64 index = 0; index != relocationCount; ++index)
				{
					u16 type = Read<CoffRelocation>(data + relocationOffset + index * sizeof(CoffRelocation)).type;
					if (type == 1 || type == 2)
					{
						if (baseRelocIndex.entryCount == std::numeric_limits<u32>::max())
							return logger.Error(TC("Too many COFF base relocations in %s"), hint);
						++baseRelocIndex.entryCount;
					}
				}
			}
			return true;
		}

		bool CountDebugS(const u8* data, u64 size, const tchar* hint)
		{
			static constexpr u8 DebugSName[8] = {'.','d','e','b','u','g','$','S'};
			debugSSupported = true;
			for (u32 sectionIndex = 0; sectionIndex != coff.sectionCount; ++sectionIndex)
			{
				const CoffSectionHeader& section = coff.sections[sectionIndex];
				if (memcmp(section.name, DebugSName, 8) != 0)
					continue;
				if (!RangeIsValid(section.rawOffset, section.rawSize, size))
					return logger.Error(TC("Invalid .debug$S section in %s"), hint);
				if (section.rawSize < 4)
					continue;
				u64 base = u64(section.rawOffset) + 4;
				u64 sectionSize = section.rawSize - 4;
				for (u64 cursor = 0; cursor + 8 <= sectionSize; )
				{
					u32 kind = Read<u32>(data + base + cursor);
					u32 payloadSize = Read<u32>(data + base + cursor + 4);
					u64 payloadRelative = cursor + 8;
					u64 payloadOffset;
					if (!CheckedAdd(base, payloadRelative, payloadOffset))
						return logger.Error(TC(".debug$S payload offset overflow in %s"), hint);
					u64 clampedSize = Min<u64>(payloadSize, sectionSize - payloadRelative);
					if ((kind & 0x80000000) == 0)
					{
						if (payloadOffset > std::numeric_limits<u32>::max() || clampedSize > std::numeric_limits<u32>::max())
							return logger.Error(TC(".debug$S payload exceeds RAD OBJ index range in %s"), hint);
						if (debugSIndex.entryCount == std::numeric_limits<u32>::max())
							return logger.Error(TC("Too many .debug$S subsections in %s"), hint);
						++debugSIndex.entryCount;
					}
					u64 next;
					if (!CheckedAdd(payloadRelative, payloadSize, next) || !CheckedAlign(next, 4, next) || next <= payloadRelative)
						break;
					cursor = next;
				}
			}
			return true;
		}

		bool BuildLayout(const tchar* hint)
		{
			header.magic = RadObjMagic;
			header.version = RadObjVersion;
			header.headerSize = sizeof(header);
			header.rawSize = rawSize;
			header.segmentSize = RadObjSegmentSize;
			u64 roundedRawSize;
			if (!CheckedAdd(rawSize, RadObjSegmentSize - 1, roundedRawSize))
				return logger.Error(TC("RAD OBJ size overflow in %s"), hint);
			u64 segmentCount = roundedRawSize / RadObjSegmentSize;
			if (segmentCount > std::numeric_limits<u32>::max())
				return logger.Error(TC("Too many RAD OBJ segments in %s"), hint);
			header.segmentCount = u32(segmentCount);
			header.compressor = u32(OodleLZ_Compressor_Kraken);
			header.flags = RadObjFlagPortableRawMap;

			u64 cursor = sizeof(header);
			header.directoryOffset = cursor;
			u64 directorySize;
			if (!CheckedMul(segmentCount, sizeof(RadObjSegment), directorySize) || !AdvanceLayout(cursor, directorySize))
				return logger.Error(TC("RAD OBJ segment directory overflow in %s"), hint);

			if (!types.empty())
			{
				header.flags |= RadObjFlagTypeIndex | RadObjFlagUdtHashIndex | (u32(types.size()) << RadObjTypeIndexCountShift);
				if (packedTypes)
					header.flags |= RadObjFlagPackedTypeSidecar | RadObjFlagPackedTypeOffsetsV2;
			}
			if (baseRelocsSupported)
				header.flags |= RadObjFlagBaseRelocIndex;
			if (debugSSupported)
				header.flags |= RadObjFlagDebugSIndex | RadObjFlagDebugSSummary;

			if (!types.empty() || baseRelocsSupported || debugSSupported)
			{
				header.reserved = cursor;
				u64 directoryBytes = 0;
				u64 typeDirectoryBytes;
				if (!CheckedMul(types.size(), sizeof(RadObjTypeIndex) + sizeof(RadObjUdtHashIndex), typeDirectoryBytes) ||
					!CheckedAdd(directoryBytes, typeDirectoryBytes, directoryBytes) ||
					(baseRelocsSupported && !CheckedAdd(directoryBytes, sizeof(RadObjBaseRelocIndex), directoryBytes)) ||
					(debugSSupported && !CheckedAdd(directoryBytes, sizeof(RadObjDebugSIndex), directoryBytes)) ||
					!AdvanceLayout(cursor, directoryBytes))
					return logger.Error(TC("RAD OBJ sidecar directory overflow in %s"), hint);

				for (TypePlan& type : types)
				{
					u64 offsetsSize;
					u64 sizesSize;
					u64 kindsSize;
					if (packedTypes)
					{
						offsetsSize = type.packedOffsetsSize;
						sizesSize = 256 * sizeof(u16);
						kindsSize = type.index.leafCount;
					}
					else if (!CheckedMul(type.index.leafCount, sizeof(u32), offsetsSize) ||
						!CheckedMul(type.index.leafCount, sizeof(u16), sizesSize) ||
						!CheckedMul(type.index.leafCount, sizeof(u16), kindsSize))
						return logger.Error(TC("RAD OBJ type array overflow in %s"), hint);

					type.index.offsetsFileOffset = cursor;
					if (!AdvanceLayout(cursor, offsetsSize)) return logger.Error(TC("RAD OBJ layout overflow in %s"), hint);
					type.index.sizesFileOffset = cursor;
					if (!AdvanceLayout(cursor, sizesSize)) return logger.Error(TC("RAD OBJ layout overflow in %s"), hint);
					type.index.kindsFileOffset = cursor;
					if (!AdvanceLayout(cursor, kindsSize)) return logger.Error(TC("RAD OBJ layout overflow in %s"), hint);
					u64 hashesSize;
					if (!CheckedMul(type.udtIndex.hashCount, sizeof(u64), hashesSize)) return logger.Error(TC("RAD OBJ UDT hash overflow in %s"), hint);
					type.udtIndex.hashesFileOffset = hashesSize ? cursor : 0;
					if (!AdvanceLayout(cursor, hashesSize)) return logger.Error(TC("RAD OBJ layout overflow in %s"), hint);
				}

				if (baseRelocsSupported)
				{
					u64 entriesSize;
					if (!CheckedMul(baseRelocIndex.entryCount, sizeof(RadObjBaseRelocEntry), entriesSize)) return logger.Error(TC("RAD OBJ base relocation overflow in %s"), hint);
					baseRelocIndex.entriesFileOffset = entriesSize ? cursor : 0;
					if (!AdvanceLayout(cursor, entriesSize)) return logger.Error(TC("RAD OBJ layout overflow in %s"), hint);
				}

				if (debugSSupported)
				{
					u64 entriesSize;
					u64 summariesSize;
					if (!CheckedMul(debugSIndex.entryCount, sizeof(RadObjDebugSEntry), entriesSize) ||
						!CheckedMul(debugSIndex.entryCount, sizeof(RadObjDebugSSummary), summariesSize))
						return logger.Error(TC("RAD OBJ .debug$S overflow in %s"), hint);
					debugSIndex.entriesFileOffset = entriesSize ? cursor : 0;
					if (!AdvanceLayout(cursor, entriesSize) || !AdvanceLayout(cursor, summariesSize))
						return logger.Error(TC("RAD OBJ layout overflow in %s"), hint);
				}
			}

			header.dataOffset = cursor;
			if (!CheckedAlign(header.dataOffset, 64 * 1024, sourceShift) ||
				!CheckedAdd(rawSize, sourceShift, requiredCapacity) ||
				!CheckedAdd(requiredCapacity, 64 * 1024 - 1, requiredCapacity))
				return logger.Error(TC("RAD OBJ in-place capacity overflow in %s"), hint);
			return true;
		}

		bool Prepare(const u8* data, u64 size, const tchar* hint)
		{
			prepared = false;
			header = {};
			coff = {};
			types.clear();
			baseRelocIndex = {};
			debugSIndex = {};
			sourceShift = 0;
			requiredCapacity = 0;
			baseRelocsSupported = false;
			debugSSupported = false;
			packedTypes = true;
			alreadyCompressed = IsRadObj(data, size);
			rawSize = size;
			if (alreadyCompressed)
			{
				requiredCapacity = size;
				prepared = true;
				return true;
			}
			if (!size)
				return logger.Error(TC("Can't create an empty RAD OBJ (%s)"), hint);
			if (!ParseCoff(logger, coff, data, size, hint))
				return false;

			for (u32 sectionIndex = 0; sectionIndex != coff.sectionCount; ++sectionIndex)
			{
				const CoffSectionHeader& section = coff.sections[sectionIndex];
				if (!IsTypeSection(section.name) || section.rawSize < 4)
					continue;
				if (types.size() == 0xffff)
					return logger.Error(TC("Too many CodeView type sections in %s"), hint);
				TypePlan& type = types.emplace_back();
				if (!ScanType(type, data, size, section, hint))
					return false;
			}

			if (!CountBaseRelocations(data, size, hint) || !CountDebugS(data, size, hint) || !BuildLayout(hint))
				return false;
			prepared = true;
			return true;
		}

		void WriteSidecarDirectories(u8* output)
		{
			if (!header.reserved)
				return;
			u64 cursor = header.reserved;
			for (const TypePlan& type : types)
			{
				Write(output + cursor, type.index);
				cursor += sizeof(type.index);
			}
			for (const TypePlan& type : types)
			{
				Write(output + cursor, type.udtIndex);
				cursor += sizeof(type.udtIndex);
			}
			if (baseRelocsSupported)
			{
				Write(output + cursor, baseRelocIndex);
				cursor += sizeof(baseRelocIndex);
			}
			if (debugSSupported)
				Write(output + cursor, debugSIndex);
		}

		bool WriteTypes(u8* output, const u8* source, const tchar* hint)
		{
			Vector<u16> kindToCode;
			if (packedTypes && !types.empty())
				kindToCode.resize(65536);

			for (TypePlan& type : types)
			{
				const u8* leaves = source + type.index.rawSectionOffset;
				u64 hashCursor = type.udtIndex.hashesFileOffset;

				if (packedTypes)
				{
					memset(kindToCode.data(), 0xff, kindToCode.size() * sizeof(u16));
					u16 dictionary[256] = {};
					u16 dictionaryCount = 0;
					u64 groupCount = (u64(type.index.leafCount) + RadObjPackedTypeGroupSize - 1) / RadObjPackedTypeGroupSize;
					u64 groupDirectorySize = groupCount * 8;
					u64 deltaBase = type.index.offsetsFileOffset + ((groupDirectorySize + 7) & ~u64(7));
					u64 deltaCursor = 0;
					u64 cursor = 0;
					u32 leafIndex = 0;
					u32 offsets[RadObjPackedTypeGroupSize];

					for (u64 groupIndex = 0; groupIndex != groupCount; ++groupIndex)
					{
						u32 count = 0;
						while (count != RadObjPackedTypeGroupSize && leafIndex != type.index.leafCount)
						{
							u16 leafSize = Read<u16>(leaves + cursor);
							u16 kind = Read<u16>(leaves + cursor + 2);
							offsets[count++] = u32(cursor);
							u16 code = kindToCode[kind];
							if (code == 0xffff)
							{
								if (dictionaryCount == 256)
									return logger.Error(TC("RAD OBJ packed kind overflow while writing %s"), hint);
								code = dictionaryCount++;
								kindToCode[kind] = code;
								dictionary[code] = kind;
							}
							output[type.index.kindsFileOffset + leafIndex] = u8(code);
							u64 hash = CompleteUdtHash(kind, leaves + cursor + 4, u64(leafSize) - 2);
							if (hash)
							{
								Write(output + hashCursor, hash);
								hashCursor += sizeof(hash);
							}
							cursor += u64(leafSize) + 2;
							++leafIndex;
						}

						if (!count)
							break;
						u32 base = offsets[0];
						u32 lastDelta = offsets[count - 1] - base;
						u32 width = lastDelta <= 0xffff ? 2 : 3;
						if (deltaCursor > std::numeric_limits<u32>::max())
							return logger.Error(TC("RAD OBJ packed delta offset overflow in %s"), hint);
						Write(output + type.index.offsetsFileOffset + groupIndex * 8, base);
						u32 descriptor = u32(deltaCursor) | (width == 3 ? 1u : 0u);
						Write(output + type.index.offsetsFileOffset + groupIndex * 8 + 4, descriptor);
						for (u32 index = 0; index != count; ++index)
						{
							u32 delta = offsets[index] - base;
							u8* destination = output + deltaBase + deltaCursor;
							destination[0] = u8(delta);
							destination[1] = u8(delta >> 8);
							if (width == 3)
								destination[2] = u8(delta >> 16);
							deltaCursor += width;
						}
					}
					memcpy(output + type.index.sizesFileOffset, dictionary, sizeof(dictionary));
				}
				else
				{
					u64 cursor = 0;
					for (u32 leafIndex = 0; leafIndex != type.index.leafCount; ++leafIndex)
					{
						u16 leafSize = Read<u16>(leaves + cursor);
						u16 kind = Read<u16>(leaves + cursor + 2);
						u32 offset = u32(cursor);
						Write(output + type.index.offsetsFileOffset + u64(leafIndex) * sizeof(offset), offset);
						Write(output + type.index.sizesFileOffset + u64(leafIndex) * sizeof(leafSize), leafSize);
						Write(output + type.index.kindsFileOffset + u64(leafIndex) * sizeof(kind), kind);
						u64 hash = CompleteUdtHash(kind, leaves + cursor + 4, u64(leafSize) - 2);
						if (hash)
						{
							Write(output + hashCursor, hash);
							hashCursor += sizeof(hash);
						}
						cursor += u64(leafSize) + 2;
					}
				}
			}
			return true;
		}

		bool WriteBaseRelocations(u8* output, const u8* source)
		{
			if (!baseRelocIndex.entriesFileOffset)
				return true;
			u64 destination = baseRelocIndex.entriesFileOffset;
			for (u32 sectionIndex = 0; sectionIndex != coff.sectionCount; ++sectionIndex)
			{
				const CoffSectionHeader& section = coff.sections[sectionIndex];
				u64 relocationOffset = section.relocationsOffset;
				u64 relocationCount = section.relocationCount;
				if ((section.flags & 0x01000000) != 0 && section.relocationCount == 0xffff)
				{
					relocationCount = Read<CoffRelocation>(source + relocationOffset).applyOffset - 1;
					relocationOffset += sizeof(CoffRelocation);
				}
				for (u64 index = 0; index != relocationCount; ++index)
				{
					CoffRelocation relocation = Read<CoffRelocation>(source + relocationOffset + index * sizeof(CoffRelocation));
					u8 addressSize = relocation.type == 1 ? 8 : relocation.type == 2 ? 4 : 0;
					if (!addressSize)
						continue;
					RadObjBaseRelocEntry entry = {};
					entry.sectionIndex = sectionIndex;
					entry.applyOffset = relocation.applyOffset;
					entry.symbolIndex = relocation.symbolIndex;
					entry.addressSize = addressSize;
					Write(output + destination, entry);
					destination += sizeof(entry);
				}
			}
			return true;
		}

		bool WriteDebugS(u8* output, const u8* source, const tchar* hint)
		{
			if (!debugSIndex.entriesFileOffset)
				return true;
			static constexpr u8 DebugSName[8] = {'.','d','e','b','u','g','$','S'};
			u64 entriesCursor = debugSIndex.entriesFileOffset;
			u64 entriesSize = u64(debugSIndex.entryCount) * sizeof(RadObjDebugSEntry);
			u64 summariesCursor = (entriesCursor + entriesSize + 7) & ~u64(7);
			u64 moduleScopeDepth = 0;
			for (u32 sectionIndex = 0; sectionIndex != coff.sectionCount; ++sectionIndex)
			{
				const CoffSectionHeader& section = coff.sections[sectionIndex];
				if (memcmp(section.name, DebugSName, 8) != 0 || section.rawSize < 4)
					continue;
				u64 base = u64(section.rawOffset) + 4;
				u64 sectionSize = section.rawSize - 4;
				for (u64 cursor = 0; cursor + 8 <= sectionSize; )
				{
					u32 kind = Read<u32>(source + base + cursor);
					u32 payloadSize = Read<u32>(source + base + cursor + 4);
					u64 payloadRelative = cursor + 8;
					u64 clampedSize = Min<u64>(payloadSize, sectionSize - payloadRelative);
					u64 payloadOffset = base + payloadRelative;
					if ((kind & 0x80000000) == 0)
					{
						RadObjDebugSEntry entry = {};
						entry.rawSectionOffset = section.rawOffset;
						entry.rawPayloadOffset = u32(payloadOffset);
						entry.rawPayloadSize = u32(clampedSize);
						entry.kind = kind;
						Write(output + entriesCursor, entry);
						entriesCursor += sizeof(entry);
						RadObjDebugSSummary summary = {};
						if (kind == 0xf1 && !SummarizeSymbols(source + payloadOffset, clampedSize, moduleScopeDepth, summary))
							return logger.Error(TC(".debug$S summary exceeds RAD OBJ index range in %s"), hint);
						Write(output + summariesCursor, summary);
						summariesCursor += sizeof(summary);
					}
					u64 next;
					if (!CheckedAdd(payloadRelative, payloadSize, next) || !CheckedAlign(next, 4, next) || next <= payloadRelative)
						break;
					cursor = next;
				}
			}
			return true;
		}

		bool FinishSegment(u8* output, u64 capacity, const u8* source, Vector<RadObjSegment>& directory,
			u32 segmentIndex, const u8* compressed, OO_SINTa compressedSize, u8* verify,
			u64& payloadCursor, bool& inRawRun, const tchar* hint)
		{
			u64 rawOffset = u64(segmentIndex) * RadObjSegmentSize;
			u32 rawSegmentSize = u32(Min<u64>(RadObjSegmentSize, rawSize - rawOffset));
			const u8* raw = source + rawOffset;
			RadObjSegment& segment = directory[segmentIndex];
			segment.rawSize = rawSegmentSize;

			if (compressedSize <= 0 || compressedSize >= rawSegmentSize)
			{
				if (!inRawRun)
				{
					u64 alignedCursor;
					if (!CheckedAlign(payloadCursor, 64 * 1024, alignedCursor))
						return logger.Error(TC("RAD OBJ raw segment alignment overflow in %s"), hint);
					if (alignedCursor > payloadCursor)
						memset(output + payloadCursor, 0, size_t(alignedCursor - payloadCursor));
					payloadCursor = alignedCursor;
				}
				segment.fileOffset = payloadCursor;
				segment.storedSize = rawSegmentSize;
				segment.flags = RadObjSegmentRaw;
				u64 mappedSize = rawSegmentSize;
				if (segmentIndex + 1 == header.segmentCount && !CheckedAlign(mappedSize, 64 * 1024, mappedSize))
					return logger.Error(TC("RAD OBJ final raw segment overflow in %s"), hint);
				else if (segmentIndex + 1 != header.segmentCount)
					mappedSize = RadObjSegmentSize;
				u64 payloadEnd;
				if (!CheckedAdd(payloadCursor, mappedSize, payloadEnd) || payloadEnd > capacity)
					return logger.Error(TC("RAD OBJ output exceeds in-place capacity for %s"), hint);
				memmove(output + payloadCursor, raw, rawSegmentSize);
				if (mappedSize > rawSegmentSize)
					memset(output + payloadCursor + rawSegmentSize, 0, size_t(mappedSize - rawSegmentSize));
				payloadCursor = payloadEnd;
				inRawRun = true;
				return true;
			}

			OO_SINTa verifiedSize = OodleLZ_Decompress(compressed, compressedSize, verify, rawSegmentSize,
				OodleLZ_FuzzSafe_Yes, OodleLZ_CheckCRC_No, OodleLZ_Verbosity_None,
				nullptr, 0, nullptr, nullptr, nullptr, 0, OodleLZ_Decode_Unthreaded);
			if (verifiedSize != rawSegmentSize || memcmp(raw, verify, rawSegmentSize) != 0)
				return logger.Error(TC("RAD OBJ Oodle verification failed in segment %u of %s"), segmentIndex, hint);
			u64 alignedCursor;
			if (!CheckedAlign(payloadCursor, 8, alignedCursor))
				return logger.Error(TC("RAD OBJ compressed segment alignment overflow in %s"), hint);
			if (alignedCursor > payloadCursor)
				memset(output + payloadCursor, 0, size_t(alignedCursor - payloadCursor));
			payloadCursor = alignedCursor;
			segment.fileOffset = payloadCursor;
			segment.storedSize = u32(compressedSize);
			u64 payloadEnd;
			if (!CheckedAdd(payloadCursor, u64(compressedSize), payloadEnd) || payloadEnd > capacity)
				return logger.Error(TC("RAD OBJ output exceeds in-place capacity for %s"), hint);
			memcpy(output + payloadCursor, compressed, size_t(compressedSize));
			payloadCursor = payloadEnd;
			inRawRun = false;
			return true;
		}

		bool WriteSegments(u8* output, u64 capacity, const u8* source, u64& outSize, const tchar* hint, WorkManager* workManager)
		{
			Vector<RadObjSegment> directory;
			directory.resize(header.segmentCount);
			OO_SINTa compressedCapacity = OodleLZ_GetCompressedBufferSizeNeeded(OodleLZ_Compressor_Kraken, RadObjSegmentSize);
			if (compressedCapacity <= 0)
				return logger.Error(TC("Oodle failed to size RAD OBJ compression buffer for %s"), hint);
			OodleLZ_CompressOptions options = *OodleLZ_CompressOptions_GetDefault(OodleLZ_Compressor_Kraken, OodleLZ_CompressionLevel_Normal);
			options.spaceSpeedTradeoffBytes = 256;
			OodleLZ_CompressOptions_Validate(&options);

			u64 payloadCursor = header.dataOffset;
			bool inRawRun = false;
			u32 workerCount = 1;
			if (workManager && header.segmentCount > 1)
				workerCount = Max(1u, Min(Min(header.segmentCount, workManager->GetWorkerCount()), RadObjMaxCompressionWorkers));

			if (workerCount == 1)
			{
				Vector<u8> compressed;
				compressed.resize(size_t(compressedCapacity));
				Vector<u8> verify;
				verify.resize(RadObjSegmentSize);
				for (u32 segmentIndex = 0; segmentIndex != header.segmentCount; ++segmentIndex)
				{
					u64 rawOffset = u64(segmentIndex) * RadObjSegmentSize;
					u32 rawSegmentSize = u32(Min<u64>(RadObjSegmentSize, rawSize - rawOffset));
					OO_SINTa compressedSize = OodleLZ_Compress(OodleLZ_Compressor_Kraken, source + rawOffset, rawSegmentSize, compressed.data(),
						OodleLZ_CompressionLevel_Normal, &options, nullptr, nullptr, nullptr, 0);
					if (!FinishSegment(output, capacity, source, directory, segmentIndex, compressed.data(), compressedSize,
						verify.data(), payloadCursor, inRawRun, hint))
						return false;
				}
			}
			else
			{
				struct SegmentEvents
				{
					explicit SegmentEvents(u32 count) : count(count)
					{
						#if PLATFORM_WINDOWS
						events = new EventSlim[count];
						#else
						events = static_cast<EventSlim*>(aligned_alloc(alignof(EventSlim), sizeof(EventSlim) * count));
						for (u32 i = 0; i != count; ++i)
							new (events + i) EventSlim();
						#endif
						for (u32 i = 0; i != count; ++i)
							events[i].Create(EventResetType_Manual);
					}

					~SegmentEvents()
					{
						#if PLATFORM_WINDOWS
						delete[] events;
						#else
						for (u32 i = 0; i != count; ++i)
							events[i].~EventSlim();
						aligned_free(events);
						#endif
					}

					EventSlim* events;
					u32 count;
				};

				u64 scratchStride;
				u64 scratchSize;
				if (!CheckedAlign(u64(compressedCapacity), 64, scratchStride) ||
					!CheckedMul(scratchStride, workerCount, scratchSize) ||
					!CheckedAdd(scratchSize, RadObjSegmentSize, scratchSize) || scratchSize > std::numeric_limits<size_t>::max())
					return logger.Error(TC("RAD OBJ parallel compression scratch overflow in %s"), hint);
				Vector<u8> scratch;
				scratch.resize(size_t(scratchSize));
				u8* verify = scratch.data() + scratchStride * workerCount;
				SegmentEvents segmentEvents(header.segmentCount);
				Atomic<u32> segmentCounter = 0;
				Atomic<bool> success = true;
				IndexContainer workers(workerCount);

				// Compression is independent. Final writes stay ordered because their offsets depend on all preceding sizes.
				workManager->ParallelFor(workerCount - 1, workers, [&](const WorkContext&, auto& worker)
				{
					u8* compressed = scratch.data() + scratchStride * worker.index;
					while (true)
					{
						u32 segmentIndex = segmentCounter++;
						if (segmentIndex >= header.segmentCount)
							return;
						u64 rawOffset = u64(segmentIndex) * RadObjSegmentSize;
						u32 rawSegmentSize = u32(Min<u64>(RadObjSegmentSize, rawSize - rawOffset));
						OO_SINTa compressedSize = OodleLZ_Compress(OodleLZ_Compressor_Kraken, source + rawOffset, rawSegmentSize, compressed,
							OodleLZ_CompressionLevel_Normal, &options, nullptr, nullptr, nullptr, 0);

						if (segmentIndex)
							segmentEvents.events[segmentIndex - 1].IsSet();
						if (success && !FinishSegment(output, capacity, source, directory, segmentIndex, compressed, compressedSize,
							verify, payloadCursor, inRawRun, hint))
							success = false;
						segmentEvents.events[segmentIndex].Set();
					}
				}, TCV("CompressRadObj"));

				if (!success)
					return false;
			}

			memcpy(output + header.directoryOffset, directory.data(), directory.size() * sizeof(RadObjSegment));
			outSize = payloadCursor;
			return true;
		}

		bool WriteInPlace(u8* output, u64 capacity, u64& outSize, const tchar* hint, WorkManager* workManager)
		{
			if (!prepared)
				return logger.Error(TC("RAD OBJ writer was not prepared for %s"), hint);
			if (alreadyCompressed)
			{
				outSize = rawSize;
				return true;
			}
			if (capacity < requiredCapacity)
				return logger.Error(TC("RAD OBJ buffer for %s needs %llu bytes, but only has %llu"), hint, requiredCapacity, capacity);

			memmove(output + sourceShift, output, rawSize);
			const u8* source = output + sourceShift;
			coff.sections = reinterpret_cast<const CoffSectionHeader*>(source + coff.sectionsOffset);
			memset(output, 0, size_t(header.dataOffset));
			Write(output, header);
			WriteSidecarDirectories(output);
			if (!WriteTypes(output, source, hint) || !WriteBaseRelocations(output, source) || !WriteDebugS(output, source, hint))
				return false;
			return WriteSegments(output, capacity, source, outSize, hint, workManager);
		}
	};

	RadObjWriter::RadObjWriter(Logger& logger)
	: m_impl(new Impl(logger))
	{
	}

	RadObjWriter::~RadObjWriter()
	{
		delete m_impl;
	}

	bool RadObjWriter::Prepare(const void* data, u64 size, const tchar* hint)
	{
		return m_impl->Prepare(static_cast<const u8*>(data), size, hint);
	}

	u64 RadObjWriter::GetRequiredCapacity() const
	{
		return m_impl->requiredCapacity;
	}

	bool RadObjWriter::WriteInPlace(void* data, u64 capacity, u64& outSize, const tchar* hint, WorkManager* workManager)
	{
		return m_impl->WriteInPlace(static_cast<u8*>(data), capacity, outSize, hint, workManager);
	}
}
