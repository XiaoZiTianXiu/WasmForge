// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaTest.h"
#include "UbaTestObjectFile.h"
#include "UbaApplicationRules.h"
#include "UbaFileAccessor.h"
#include "UbaObjectFile.h"
#include "UbaRadObj.h"
#include "UbaWorkManager.h"
#include <oodle2.h>

namespace uba
{
	UBA_DEFINE_TEST_GROUP(RadObj, 8);

	namespace
	{
		struct TestRadObjHeader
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

		struct TestRadObjSegment
		{
			u64 fileOffset;
			u32 storedSize;
			u32 rawSize;
			u32 flags;
			u32 reserved;
		};

		struct TestTypeIndex
		{
			u64 rawSectionOffset;
			u32 rawSectionSize;
			u32 leafCount;
			u64 offsetsFileOffset;
			u64 sizesFileOffset;
			u64 kindsFileOffset;
		};

		struct TestUdtIndex { u64 hashesFileOffset; u32 hashCount; u32 reserved; };
		struct TestIndex { u64 entriesFileOffset; u32 entryCount; u32 reserved; };
		struct TestBaseRelocation { u32 sectionIndex; u32 applyOffset; u32 symbolIndex; u8 addressSize; u8 reserved[3]; };
		struct TestDebugSEntry { u32 rawSectionOffset; u32 rawPayloadOffset; u32 rawPayloadSize; u32 kind; };
		struct TestDebugSSummary { u32 moduleSymbolSize; u32 gsiCandidateCount; u32 procRefCount; u32 flags; };

		static_assert(sizeof(TestRadObjHeader) == 64);
		static_assert(sizeof(TestRadObjSegment) == 24);
		static_assert(sizeof(TestTypeIndex) == 40);

		Vector<u8> MakeTestObj()
		{
			Vector<u8> data;
			data.resize(1200 * 1024);
			u32 random = 0x12345678;
			// Compressible/raw/compressible segments exercise both storage modes and
			// the 64 KiB alignment of a raw run after compressed data.
			for (u64 index = 512 * 1024; index != 1024 * 1024; ++index)
			{
				random ^= random << 13;
				random ^= random >> 17;
				random ^= random << 5;
				data[index] = u8(random);
			}

			TestCoffHeader header;
			header.sectionCount = 3;
			WriteTest(data, 0, header);
			TestCoffSection sections[3] = {};
			memcpy(sections[0].name, ".text", 5);
			sections[0].rawOffset = 140;
			sections[0].rawSize = 16;
			sections[0].relocationsOffset = 156;
			sections[0].relocationCount = 2;
			memcpy(sections[1].name, ".debug$T", 8);
			sections[1].rawOffset = 176;
			sections[1].rawSize = 14;
			memcpy(sections[2].name, ".debug$S", 8);
			sections[2].rawOffset = 190;
			sections[2].rawSize = 16;
			memcpy(data.data() + sizeof(header), sections, sizeof(sections));

			TestCoffRelocation relocations[2] = { { 4, 7, 1 }, { 8, 9, 4 } };
			memcpy(data.data() + 156, relocations, sizeof(relocations));

			const u8 typeData[14] = {
				4, 0, 0, 0,             // CodeView signature
				2, 0, 0x01, 0x10,       // LF record: size=2, kind=0x1001
				4, 0, 0x02, 0x10, 7, 8  // LF record: size=4, kind=0x1002
			};
			memcpy(data.data() + 176, typeData, sizeof(typeData));

			const u8 debugSData[16] = {
				4, 0, 0, 0,             // CodeView signature
				0xf1, 0, 0, 0,          // symbols subsection
				4, 0, 0, 0,             // payload size
				2, 0, 0x07, 0x11        // S_GDATA32 record header
			};
			memcpy(data.data() + 190, debugSData, sizeof(debugSData));
			return data;
		}

		Vector<u8> MakeNormalTypeSidecarObj()
		{
			Vector<u8> data;
			data.resize(64 * 1024);
			TestCoffHeader header;
			header.sectionCount = 1;
			WriteTest(data, 0, header);
			TestCoffSection section;
			memcpy(section.name, ".debug$T", 8);
			section.rawOffset = 64;
			u64 cursor = section.rawOffset;
			u32 signature = 4;
			WriteTest(data, cursor, signature);
			cursor += sizeof(signature);
			for (u16 kind = 0x1000; kind <= 0x1100; ++kind)
			{
				u16 leafSize = 2;
				WriteTest(data, cursor, leafSize);
				WriteTest(data, cursor + 2, kind);
				cursor += 4;
			}

			// A complete LF_UNION with unique name "UDT" exercises the hash sidecar.
			u16 leafSize = 20;
			u16 leafKind = 0x1507;
			WriteTest(data, cursor, leafSize);
			WriteTest(data, cursor + 2, leafKind);
			u8 payload[18] = {};
			payload[2] = 0x00;
			payload[3] = 0x02; // CV_PROP_HAS_UNIQUE_NAME
			payload[12] = 'A';
			payload[14] = 'U';
			payload[15] = 'D';
			payload[16] = 'T';
			memcpy(data.data() + cursor + 4, payload, sizeof(payload));
			cursor += u64(leafSize) + 2;
			section.rawSize = u32(cursor - section.rawOffset);
			WriteTest(data, sizeof(header), section);
			return data;
		}
	}

	UBA_TEST_IF(RadObj, PortableContainer, IsWindows)
	{
		(void)subCtx;
		Vector<u8> original = MakeTestObj();
		RadObjWriter writer(logger);
		CHECK_TRUE(writer.Prepare(original.data(), original.size(), TC("synthetic.obj")));
		Vector<u8> output;
		output.resize(size_t(writer.GetRequiredCapacity()));
		memcpy(output.data(), original.data(), original.size());
		u64 outputSize = 0;
		CHECK_TRUE(writer.WriteInPlace(output.data(), output.size(), outputSize, TC("synthetic.obj")));
		CHECK_TRUE(outputSize <= output.size());
		CHECK_TRUE(IsRadObj(output.data(), outputSize));

		TestRadObjHeader header = ReadTest<TestRadObjHeader>(output.data());
		CHECK_TRUE(header.magic == RadObjMagic);
		CHECK_TRUE(header.version == 1);
		CHECK_TRUE(header.headerSize == 64);
		CHECK_TRUE(header.rawSize == original.size());
		CHECK_TRUE(header.segmentSize == 512 * 1024);
		CHECK_TRUE(header.segmentCount == 3);
		CHECK_TRUE((header.flags & 0x10) != 0); // PORTABLE_RAW_MAP
		CHECK_TRUE((header.flags & 0x40) != 0); // PACKED_TYPE_SIDECAR
		CHECK_TRUE((header.flags >> 16) == 1);

		Vector<u8> reconstructed;
		reconstructed.resize(original.size());
		for (u32 index = 0; index != header.segmentCount; ++index)
		{
			TestRadObjSegment segment = ReadTest<TestRadObjSegment>(output.data() + header.directoryOffset + u64(index) * sizeof(TestRadObjSegment));
			CHECK_TRUE(segment.storedSize != 0);
			CHECK_TRUE(segment.fileOffset <= outputSize && segment.storedSize <= outputSize - segment.fileOffset);
			u64 rawOffset = u64(index) * header.segmentSize;
			if ((segment.flags & 1) != 0)
			{
				CHECK_TRUE(segment.fileOffset % (64 * 1024) == 0);
				CHECK_TRUE(segment.storedSize == segment.rawSize);
				memcpy(reconstructed.data() + rawOffset, output.data() + segment.fileOffset, segment.rawSize);
			}
			else
			{
				OO_SINTa decoded = OodleLZ_Decompress(output.data() + segment.fileOffset, segment.storedSize,
					reconstructed.data() + rawOffset, segment.rawSize,
					OodleLZ_FuzzSafe_Yes, OodleLZ_CheckCRC_No, OodleLZ_Verbosity_None,
					nullptr, 0, nullptr, nullptr, nullptr, 0, OodleLZ_Decode_Unthreaded);
				CHECK_TRUE(decoded == segment.rawSize);
			}
		}
		CHECK_TRUE(memcmp(reconstructed.data(), original.data(), original.size()) == 0);

		ObjectFile* objectFile = ObjectFile::Parse(logger, ObjectFileParseMode_All, output.data(), outputSize, TC("synthetic.obj"));
		CHECK_TRUE(objectFile != nullptr);
		CHECK_TRUE(objectFile->GetDataSize() == original.size());
		CHECK_TRUE(memcmp(objectFile->GetData(), original.data(), original.size()) == 0);
		delete objectFile;

		u64 sidecar = header.reserved;
		TestTypeIndex typeIndex = ReadTest<TestTypeIndex>(output.data() + sidecar);
		CHECK_TRUE(typeIndex.rawSectionOffset == 180);
		CHECK_TRUE(typeIndex.rawSectionSize == 10);
		CHECK_TRUE(typeIndex.leafCount == 2);
		sidecar += sizeof(typeIndex);
		TestUdtIndex udtIndex = ReadTest<TestUdtIndex>(output.data() + sidecar);
		CHECK_TRUE(udtIndex.hashCount == 0);
		sidecar += sizeof(udtIndex);
		TestIndex baseIndex = ReadTest<TestIndex>(output.data() + sidecar);
		CHECK_TRUE(baseIndex.entryCount == 1);
		TestBaseRelocation baseRelocation = ReadTest<TestBaseRelocation>(output.data() + baseIndex.entriesFileOffset);
		CHECK_TRUE(baseRelocation.sectionIndex == 0 && baseRelocation.applyOffset == 4 && baseRelocation.symbolIndex == 7 && baseRelocation.addressSize == 8);
		sidecar += sizeof(baseIndex);
		TestIndex debugSIndex = ReadTest<TestIndex>(output.data() + sidecar);
		CHECK_TRUE(debugSIndex.entryCount == 1);
		TestDebugSEntry debugSEntry = ReadTest<TestDebugSEntry>(output.data() + debugSIndex.entriesFileOffset);
		CHECK_TRUE(debugSEntry.rawSectionOffset == 190 && debugSEntry.rawPayloadOffset == 202 && debugSEntry.rawPayloadSize == 4 && debugSEntry.kind == 0xf1);
		u64 summaryOffset = (debugSIndex.entriesFileOffset + sizeof(TestDebugSEntry) + 7) & ~u64(7);
		TestDebugSSummary summary = ReadTest<TestDebugSSummary>(output.data() + summaryOffset);
		CHECK_TRUE(summary.moduleSymbolSize == 0 && summary.gsiCandidateCount == 1 && summary.procRefCount == 0 && summary.flags == 1);

		Vector<u8> firstOutput(output.begin(), output.begin() + outputSize);
		WorkManagerImpl workManager(4, TC("UbaTestRadObj"));
		RadObjWriter parallelWriter(logger);
		CHECK_TRUE(parallelWriter.Prepare(original.data(), original.size(), TC("synthetic_parallel.obj")));
		Vector<u8> parallelOutput;
		parallelOutput.resize(size_t(parallelWriter.GetRequiredCapacity()));
		memcpy(parallelOutput.data(), original.data(), original.size());
		u64 parallelSize = 0;
		CHECK_TRUE(parallelWriter.WriteInPlace(parallelOutput.data(), parallelOutput.size(), parallelSize, TC("synthetic_parallel.obj"), &workManager));
		CHECK_TRUE(parallelSize == outputSize && memcmp(parallelOutput.data(), firstOutput.data(), outputSize) == 0);

		RadObjWriter secondWriter(logger);
		CHECK_TRUE(secondWriter.Prepare(output.data(), outputSize, TC("synthetic.obj")));
		u64 secondSize = 0;
		CHECK_TRUE(secondWriter.WriteInPlace(output.data(), output.size(), secondSize, TC("synthetic.obj")));
		CHECK_TRUE(secondSize == outputSize && memcmp(output.data(), firstOutput.data(), outputSize) == 0);

		StringBuffer<> rawPath;
		rawPath.Append(testRootDir).Append(TCV("synthetic.obj"));
		FileAccessor rawFile(logger, rawPath.data);
		CHECK_TRUE(rawFile.CreateWrite());
		CHECK_TRUE(rawFile.Write(original.data(), original.size()));
		CHECK_TRUE(rawFile.Close());
		StringBuffer<> radObjPath;
		radObjPath.Append(testRootDir).Append(TCV("synthetic.obj"));
		FileAccessor radObjFile(logger, radObjPath.data);
		CHECK_TRUE(radObjFile.CreateWrite());
		CHECK_TRUE(radObjFile.Write(output.data(), outputSize));
		CHECK_TRUE(radObjFile.Close());
		return true;
	}

	UBA_TEST_IF(RadObj, NormalTypeSidecar, IsWindows)
	{
		(void)subCtx;
		Vector<u8> original = MakeNormalTypeSidecarObj();
		RadObjWriter writer(logger);
		CHECK_TRUE(writer.Prepare(original.data(), original.size(), TC("normal_types.obj")));
		Vector<u8> output;
		output.resize(size_t(writer.GetRequiredCapacity()));
		memcpy(output.data(), original.data(), original.size());
		u64 outputSize = 0;
		CHECK_TRUE(writer.WriteInPlace(output.data(), output.size(), outputSize, TC("normal_types.obj")));
		TestRadObjHeader header = ReadTest<TestRadObjHeader>(output.data());
		CHECK_TRUE((header.flags & 0x1) != 0 && (header.flags & 0x4) != 0);
		CHECK_TRUE((header.flags & 0xc0) == 0);
		TestTypeIndex typeIndex = ReadTest<TestTypeIndex>(output.data() + header.reserved);
		CHECK_TRUE(typeIndex.leafCount == 258);
		TestUdtIndex udtIndex = ReadTest<TestUdtIndex>(output.data() + header.reserved + sizeof(typeIndex));
		CHECK_TRUE(udtIndex.hashCount == 1 && udtIndex.hashesFileOffset != 0);
		u64 expectedHash = 5381;
		for (u8 byte : { u8('U'), u8('D'), u8('T') })
			expectedHash = ((expectedHash << 5) + expectedHash) ^ byte;
		expectedHash |= 1;
		CHECK_TRUE(ReadTest<u64>(output.data() + udtIndex.hashesFileOffset) == expectedHash);

		StringBuffer<> rawPath;
		rawPath.Append(testRootDir).Append(TCV("normal_types.obj"));
		FileAccessor rawFile(logger, rawPath.data);
		CHECK_TRUE(rawFile.CreateWrite() && rawFile.Write(original.data(), original.size()) && rawFile.Close());
		StringBuffer<> outputPath;
		outputPath.Append(testRootDir).Append(TCV("normal_types.obj"));
		FileAccessor outputFile(logger, outputPath.data);
		CHECK_TRUE(outputFile.CreateWrite() && outputFile.Write(output.data(), outputSize) && outputFile.Close());
		return true;
	}
}
