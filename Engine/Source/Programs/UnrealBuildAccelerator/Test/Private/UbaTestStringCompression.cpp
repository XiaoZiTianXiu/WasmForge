// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaTest.h"
#include "UbaDefinitions.h"

#if UBA_USE_CUSTOM_STRING_COMPRESSION
#include "UbaBinaryReaderWriter.h"
#include "UbaStringCompression.h"

UBA_DEFINE_TEST_GROUP(StringCompression, 180)

namespace uba
{
	UBA_TEST(StringCompression, RoundTrip)
	{
		u32 random = 17;
		for (u32 size : {0u, 1u, 3u, 4u, 127u, 128u, 129u, 130u, 257u, 32767u, 32768u, 65535u, 65536u, 300000u})
			for (u32 kind = 0; kind != 3; ++kind)
			{
				Vector<u8> source(size), encoded(size + size / 128 + 16), decoded(size);
				for (u32 i = 0; i != size; ++i)
				{
					random ^= random << 13; random ^= random >> 17; random ^= random << 5;
					source[i] = kind == 0 ? u8(random) : kind == 1 ? u8(i % 251) : u8('x');
				}
				u32 count = CompressString(source.data(), size, encoded.data(), u32(encoded.size()));
				CHECK_TRUE(!size || count);
				CHECK_TRUE(DecompressString(encoded.data(), count, decoded.data(), size));
				CHECK_TRUE(source == decoded);
			}
		return true;
	}

	UBA_TEST(StringCompression, TokenBounds)
	{
		const u8 golden[] = {0, 0, 0, 0, 2, 'a', 'b', 'c', 0x83, 3}; // Stored LZ: abc + six overlapping match bytes.
		u8 decoded[10] = {};
		CHECK_TRUE(DecompressString(golden, sizeof(golden), decoded, 9));
		CHECK_TRUE(!memcmp(decoded, "abcabcabc", 9));
		for (u32 size = 0; size != sizeof(golden); ++size)
			CHECK_TRUE(!DecompressString(golden, size, decoded, 9));
		CHECK_TRUE(!DecompressString(golden, sizeof(golden), decoded, 8));
		CHECK_TRUE(!DecompressString(golden, sizeof(golden), decoded, 10));
		const u8 zeroDistance[] = {0, 0, 0, 0, 0, 'x', 0x80, 0}; // No previous match to reuse.
		const u8 beforeStart[] = {0, 0, 0, 0, 0x80, 1};
		CHECK_TRUE(!DecompressString(zeroDistance, sizeof(zeroDistance), decoded, 4));
		CHECK_TRUE(!DecompressString(beforeStart, sizeof(beforeStart), decoded, 3));
		return true;
	}

	UBA_TEST(StringCompression, MatchDistances)
	{
		for (u32 distance : {1u, 127u, 128u, 32767u})
		{
			Vector<u8> encoded(4u, u8(0)), decoded(distance + 8), expected(distance + 8);
			for (u32 pos = 0; pos < distance;)
			{
				u32 count = Min(distance - pos, 128u);
				encoded.push_back(u8(count - 1));
				for (u32 i = 0; i != count; ++i, ++pos)
					encoded.push_back(expected[pos] = u8(pos % 251));
			}
			encoded.push_back(0x81); // Four bytes from the explicit distance.
			encoded.push_back(u8(distance < 128 ? distance : (distance & 127) | 128));
			if (distance >= 128)
				encoded.push_back(u8(distance >> 7));
			u32 firstMatchSize = u32(encoded.size());
			encoded.push_back(0x81);
			encoded.push_back(0); // Four more bytes using the previous distance.
			for (u32 i = distance; i != distance + 8; ++i)
				expected[i] = expected[i - distance];
			CHECK_TRUE(DecompressString(encoded.data(), u32(encoded.size()), decoded.data(), u32(decoded.size())));
			CHECK_TRUE(decoded == expected);
			CHECK_TRUE(!DecompressString(encoded.data(), firstMatchSize - 1, decoded.data(), distance + 4));
			CHECK_TRUE(!DecompressString(encoded.data(), u32(encoded.size()) - 1, decoded.data(), u32(decoded.size())));
			CHECK_TRUE(!DecompressString(encoded.data(), u32(encoded.size()), decoded.data(), distance + 7));
		}
		return true;
	}

	UBA_TEST(StringCompression, RepeatedPasses)
	{
		TString source;
		for (u32 i = 0; i != 2500; ++i)
		{
			StringBuffer<256> path;
			path.Appendf(TC("out/Debug/soong/.intermediates/frameworks/base/libs/service/module%04u/android_x86_64_static/obj/library/file%04u.o "), i, i);
			source += path.data;
		}
		// The first-stage LZ stream alone exceeds this budget.
		StackBinaryWriter<4096> writer;
		CHECK_TRUE(writer.TryWriteLongString(source, 4096));
		BinaryReader reader(writer.GetData(), 0, writer.GetPosition());
		CHECK_TRUE(reader.ReadLongString() == source && !reader.GetLeft());
		return true;
	}

	UBA_TEST(StringCompression, Framing)
	{
		Vector<u8> source(8192, 'x'), encoded(1024), decoded(source.size());
		u32 count = CompressString(source.data(), u32(source.size()), encoded.data(), u32(encoded.size()));
		CHECK_TRUE(count > 4);
		u32 intermediateSize;
		memcpy(&intermediateSize, encoded.data(), 4);
		CHECK_TRUE(intermediateSize != 0);
		for (u32 size = 0; size < count; ++size)
			CHECK_TRUE(!DecompressString(encoded.data(), size, decoded.data(), u32(decoded.size())));
		CHECK_TRUE(!DecompressString(encoded.data(), count + 1, decoded.data(), u32(decoded.size())));
		memset(encoded.data(), 0xff, 4);
		CHECK_TRUE(!DecompressString(encoded.data(), count, decoded.data(), u32(decoded.size())));
		const u8 small[] = {'a', 'b', 'c', 'd'};
		count = CompressString(small, sizeof(small), encoded.data(), u32(encoded.size()));
		CHECK_TRUE(count == 9 && encoded[0] == 0 && encoded[1] == 0 && encoded[2] == 0 && encoded[3] == 0);
		CHECK_TRUE(DecompressString(encoded.data(), count, decoded.data(), sizeof(small)) && !memcmp(decoded.data(), small, sizeof(small)));
		return true;
	}

	UBA_TEST(StringCompression, WireFormat)
	{
		for (TString source : {TString(), TString(TC("short")), TString(4096, TC('x')), TString(4096, tchar(0xe9))})
		{
			StackBinaryWriter<512> writer;
			CHECK_TRUE(writer.TryWriteLongString(source, 508));
			writer.WriteU32(0x12345678);
			BinaryReader reader(writer.GetData(), 0, writer.GetPosition());
			CHECK_TRUE(reader.ReadLongString() == source);
			CHECK_TRUE(reader.ReadU32() == 0x12345678 && !reader.GetLeft());
		}
		// Preserve both existing encodings, including Oodle for other clients.
		for (u32 threshold : {0u, 10000u})
		{
			TString source(4096, TC('x'));
			StackBinaryWriter<8192> writer;
			writer.WriteLongString(source, threshold);
			BinaryReader reader(writer.GetData(), 0, writer.GetPosition());
			CHECK_TRUE(reader.ReadLongString() == source && !reader.GetLeft());
		}
		return true;
	}

	UBA_TEST(StringCompression, OutputLimit)
	{
		TString source;
		u32 random = 17;
		for (u32 i = 0; i != 4096; ++i)
		{
			random ^= random << 13; random ^= random >> 17; random ^= random << 5;
			source += tchar('!' + random % 90);
		}
		StackBinaryWriter<256> writer;
		memset(writer.GetData(), 0xa5, 256);
		writer.WriteU32(123);
		CHECK_TRUE(!writer.TryWriteLongString(source, 128) && writer.GetPosition() == 4);
		for (u32 i = 132; i != 256; ++i)
			CHECK_TRUE(writer.GetData()[i] == 0xa5);
		CHECK_TRUE(writer.TryWriteLongString(TCV("still usable"), 128));
		BinaryReader reader(writer.GetData(), 0, writer.GetPosition());
		CHECK_TRUE(reader.ReadU32() == 123 && reader.ReadLongString() == TC("still usable"));
		return true;
	}

	UBA_TEST(StringCompression, MalformedWire)
	{
		for (u32 size : {0u, MaxSimpleStringBytes + 1})
		{
			StackBinaryWriter<32> writer;
			writer.WriteByte(SimpleStringCompressionFlag | 1);
			writer.WriteU32(size);
			writer.WriteU32(1);
			writer.WriteByte(0);
			BinaryReader reader(writer.GetData(), 0, writer.GetPosition());
			CHECK_TRUE(reader.ReadLongString().empty());
		}
		const u8 truncated[] = {0x81, 4, 0, 0, 0, 2, 0, 0, 0, 3, 'a'};
		for (u32 size = 1; size <= sizeof(truncated); ++size)
		{
			BinaryReader reader(truncated, 0, size);
			CHECK_TRUE(reader.ReadLongString().empty());
		}
		return true;
	}
}
#endif
