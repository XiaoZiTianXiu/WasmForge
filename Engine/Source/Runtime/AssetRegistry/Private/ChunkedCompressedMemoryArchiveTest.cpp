// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChunkedCompressedMemoryArchive.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AssetRegistry::ChunkedArchiveTest
{
	static TArray<uint8> MakePseudoRandomBytes(int32 Seed, int64 Num)
	{
		const int32 NumI32 = IntCastChecked<int32>(Num);
		TArray<uint8> Out;
		Out.SetNumUninitialized(NumI32);
		FRandomStream Stream(Seed);
		for (int32 i = 0; i < NumI32; ++i)
		{
			Out[i] = static_cast<uint8>(Stream.GetUnsignedInt() & 0xFFu);
		}
		return Out;
	}

	static bool DrainToBuffer(FChunkedCompressedMemoryArchive& Ar, TArray<uint8>& Out, int64 SrcOffset, int64 NumBytes)
	{
		Out.Reset();
		FMemoryWriter Writer(Out);
		Ar.CopyToArchive(Writer, SrcOffset, NumBytes);
		return Out.Num() == NumBytes;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChunkedCompressedMemoryArchiveRoundTripTest,
	"System.AssetRegistry.ChunkedCompressedMemoryArchive.RoundTrip",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::SmokeFilter)

bool FChunkedCompressedMemoryArchiveRoundTripTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetRegistry::ChunkedArchiveTest;

	struct FCase { int64 ChunkSize; int64 NumBytes; };
	const FCase Cases[] = {
		{ 4 * 1024,  0          },   // empty
		{ 4 * 1024,  100        },   // one partial chunk
		{ 4 * 1024,  4 * 1024   },   // exactly one chunk
		{ 4 * 1024,  4 * 1024 + 1 }, // boundary +1
		{ 4 * 1024,  32 * 1024  },   // many chunks, exact
		{ 4 * 1024,  32 * 1024 + 7 },// many chunks, partial last
		{ 64 * 1024, 1 * 1024 * 1024 },
		{ 256 * 1024, 1 * 1024 * 1024 + 5000 },
		{ 1 * 1024 * 1024, 5 * 1024 * 1024 + 13 },
	};

	for (const FCase& C : Cases)
	{
		const TArray<uint8> Expected = MakePseudoRandomBytes(0xDEAD ^ static_cast<int32>(C.NumBytes), C.NumBytes);
		FChunkedCompressedMemoryArchive Ar(C.ChunkSize);
		if (Expected.Num() > 0)
		{
			Ar.Serialize(const_cast<uint8*>(Expected.GetData()), Expected.Num());
		}
		TestEqual(TEXT("Tell == bytes written"), Ar.Tell(), static_cast<int64>(Expected.Num()));
		TestEqual(TEXT("TotalSize == bytes written"), Ar.TotalSize(), static_cast<int64>(Expected.Num()));

		TArray<uint8> Drained;
		const bool bDrained = DrainToBuffer(Ar, Drained, 0, Expected.Num());
		TestTrue(FString::Printf(TEXT("Drain succeeded (chunk=%lld, num=%lld)"), C.ChunkSize, C.NumBytes), bDrained);
		TestTrue(FString::Printf(TEXT("Drained bytes match (chunk=%lld, num=%lld)"), C.ChunkSize, C.NumBytes), Drained == Expected);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChunkedCompressedMemoryArchiveSeekPatchTest,
	"System.AssetRegistry.ChunkedCompressedMemoryArchive.SeekPatch",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::SmokeFilter)

bool FChunkedCompressedMemoryArchiveSeekPatchTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetRegistry::ChunkedArchiveTest;

	// Mimic the AssetRegistryState patching pattern: write a placeholder int64,
	// write a body across multiple chunks, seek back to overwrite the placeholder,
	// seek to end, verify on drain.
	const int64 ChunkSize = 4 * 1024;
	const int64 BodyBytes = ChunkSize * 5 + 123;

	FChunkedCompressedMemoryArchive Ar(ChunkSize);

	const int64 PlaceholderOffset = Ar.Tell();
	int64 Placeholder = 0;
	Ar << Placeholder;

	const int64 BodyStart = Ar.Tell();
	TArray<uint8> Body = MakePseudoRandomBytes(0xC0FFEE, BodyBytes);
	Ar.Serialize(Body.GetData(), Body.Num());

	const int64 BodyEnd = Ar.Tell();
	const int64 BodyLen = BodyEnd - BodyStart;
	TestEqual(TEXT("Body length"), BodyLen, BodyBytes);

	// Seek back across many chunks to patch.
	Ar.Seek(PlaceholderOffset);
	int64 Patched = 0x0123456789ABCDEFLL;
	Ar << Patched;
	TestEqual(TEXT("Position after patch matches body start"), Ar.Tell(), BodyStart);
	Ar.Seek(BodyEnd);
	TestEqual(TEXT("Position after seek-to-end"), Ar.Tell(), BodyEnd);

	// Drain and verify.
	TArray<uint8> Drained;
	const bool bDrained = DrainToBuffer(Ar, Drained, 0, Ar.TotalSize());
	TestTrue(TEXT("Drain after patch"), bDrained);

	// First 8 bytes should be the patched int64; following BodyBytes should equal Body.
	int64 RecoveredPatched = 0;
	{
		FMemoryReader Reader(Drained);
		Reader << RecoveredPatched;
		TestEqual(TEXT("Patched value survived seek-back overwrite"), RecoveredPatched, Patched);
	}
	const bool bBodyMatches = (Drained.Num() == sizeof(int64) + Body.Num()) &&
		FMemory::Memcmp(Drained.GetData() + sizeof(int64), Body.GetData(), Body.Num()) == 0;
	TestTrue(TEXT("Body bytes after patched header are unchanged"), bBodyMatches);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChunkedCompressedMemoryArchiveCopyRangeTest,
	"System.AssetRegistry.ChunkedCompressedMemoryArchive.CopyRange",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::SmokeFilter)

bool FChunkedCompressedMemoryArchiveCopyRangeTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetRegistry::ChunkedArchiveTest;

	// FAssetRegistryWriter destructor pattern: write A then B, then drain B first then A.
	const int64 ChunkSize = 8 * 1024;
	const int64 ASize = ChunkSize * 3 + 17;
	const int64 BSize = ChunkSize + 5000;

	FChunkedCompressedMemoryArchive Ar(ChunkSize);
	const TArray<uint8> A = MakePseudoRandomBytes(1, ASize);
	const TArray<uint8> B = MakePseudoRandomBytes(2, BSize);

	const int64 AStart = Ar.Tell();
	Ar.Serialize(const_cast<uint8*>(A.GetData()), A.Num());
	const int64 BStart = Ar.Tell();
	Ar.Serialize(const_cast<uint8*>(B.GetData()), B.Num());

	TestEqual(TEXT("A starts at 0"), AStart, int64(0));
	TestEqual(TEXT("B starts at A end"), BStart, ASize);
	TestEqual(TEXT("Total size"), Ar.TotalSize(), ASize + BSize);

	// Drain B first, then A — like the FAssetRegistryWriter destructor.
	TArray<uint8> DrainedB, DrainedA;
	{
		FMemoryWriter WB(DrainedB);
		Ar.CopyToArchive(WB, BStart, BSize);
	}
	{
		FMemoryWriter WA(DrainedA);
		Ar.CopyToArchive(WA, 0, ASize);
	}

	TestTrue(TEXT("B round-trip"), DrainedB == B);
	TestTrue(TEXT("A round-trip"), DrainedA == A);
	// Cursor untouched by CopyToArchive.
	TestEqual(TEXT("Cursor unchanged by CopyToArchive"), Ar.Tell(), ASize + BSize);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChunkedCompressedMemoryArchiveLoadModeReadTest,
	"System.AssetRegistry.ChunkedCompressedMemoryArchive.LoadModeRead",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::SmokeFilter)

bool FChunkedCompressedMemoryArchiveLoadModeReadTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetRegistry::ChunkedArchiveTest;

	const int64 ChunkSize = 4 * 1024;
	const int64 NumBytes = ChunkSize * 3 + 11;

	FChunkedCompressedMemoryArchive Ar(ChunkSize);
	const TArray<uint8> Expected = MakePseudoRandomBytes(0xBEEF, NumBytes);
	Ar.Serialize(const_cast<uint8*>(Expected.GetData()), Expected.Num());

	// Flip into read mode and verify Serialize() returns the same bytes.
	Ar.SetIsSaving(false);
	Ar.SetIsLoading(true);
	Ar.Seek(0);

	TArray<uint8> Read;
	Read.SetNumUninitialized(NumBytes);
	Ar.Serialize(Read.GetData(), Read.Num());
	TestTrue(TEXT("Serialize-read matches written bytes"), Read == Expected);
	TestEqual(TEXT("Cursor advanced to end"), Ar.Tell(), NumBytes);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
