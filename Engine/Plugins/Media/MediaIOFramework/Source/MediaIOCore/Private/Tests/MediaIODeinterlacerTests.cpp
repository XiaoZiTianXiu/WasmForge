// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopedCVar.h"
#include "MediaIOCoreEncodeTime.h"
#include "MediaIOCoreDeinterlacer.h"

namespace UE::MediaIOTests
{
	constexpr uint8 FIRST_LINE_VALUE = 5;
	constexpr uint8 SECOND_LINE_VALUE = 10;

	TArray<uint8> CreateBuffer()
	{
		TArray<uint8> Buffer;
		Buffer.Reserve(1080 * 1920);

		for (uint32 YIndex = 0; YIndex < 1080; YIndex++)
		{
			for (uint32 XIndex = 0; XIndex < 1920; XIndex++)
			{
				uint8 Value = FIRST_LINE_VALUE;
				if ((YIndex % 2) != 0)
				{
					Value = SECOND_LINE_VALUE;
				}

				for (uint32 RGBAIndex = 0; RGBAIndex < 4; RGBAIndex++)
				{
					Buffer.Add(Value);
				}
			}
		}

		return Buffer;
	}

	constexpr uint32 TestWidth = 1920;
	constexpr uint32 TestHeight = 1080;
	constexpr uint32 TestStride = TestWidth * 4;

	// FVideoFrame holds FrameRate and Timecode by const-ref, so these must outlive any
	// FVideoFrame instance returned from MakeFrameInfo.
	static const FFrameRate TestFrameRate(30, 1);
	static const TOptional<FTimecode> TestTimecode;

	UE::MediaIOCore::FVideoFrame MakeFrameInfo(const TArray<uint8>& Buffer)
	{
		return UE::MediaIOCore::FVideoFrame
		{
			Buffer.GetData(),
			(uint32)Buffer.Num(),
			TestStride,
			TestWidth,
			TestHeight,
			EMediaTextureSampleFormat::CharBGRA,
			FTimespan::FromSeconds(0),
			TestFrameRate,
			TestTimecode,
			nullptr
		};
	}

	// ---------------------------------------------------------------------------------------------
	// Shared helpers for the small hand-built frames used by the tests below. The 1920x1080 buffer
	// above is uniform per line, which is enough to check which field a line came from but not which
	// row it landed on, nor how a fabricated row was computed.
	// ---------------------------------------------------------------------------------------------

	/** Selects the bob deinterlacer's fill mode: duplicate the field line, or interpolate it. */
	static const TCHAR* BobInterpolateCVarName = TEXT("MediaIO.Deinterlacer.BobInterpolate");

	/** Offsets the second bob sample in time, and is also what gates its timecode advance. */
	static const TCHAR* StaggerFramesCVarName = TEXT("MediaIO.Deinterlacer.StaggerFrames");

	/**
	 * FScopedCVar ensures on an unregistered name, so tests check this first and fail with a named message
	 * instead of tripping the ensure.
	 */
	bool CheckCVarRegistered(FAutomationTestBase& Test, const TCHAR* Name)
	{
		return Test.TestNotNull(FString::Printf(TEXT("%s cvar is registered"), Name), IConsoleManager::Get().FindConsoleVariable(Name));
	}

	/**
	 * Reference (a + b + 1) >> 1 for one byte. The correct result for a byte-aligned format, and the wrong
	 * one for packed 10-bit, where TestPacked10BitAveraging uses it as the value to assert against.
	 */
	uint8 AverageByte(uint8 A, uint8 B)
	{
		return static_cast<uint8>((static_cast<uint32>(A) + static_cast<uint32>(B) + 1) >> 1);
	}

	/** Rows RowValue can tell apart before the uint8 wraps: RowValue(16) is back to RowValue(0). */
	static constexpr uint32 MaxDistinctRows = 16;

	/**
	 * Distinct byte value for each source row, for Y < MaxDistinctRows. Deliberately non-linear: on a
	 * linear ramp the average of rows Y and Y+2 equals row Y+1, so a test could not tell a fabricated row
	 * from a real captured one.
	 */
	uint8 RowValue(uint32 Y)
	{
		return static_cast<uint8>(10 + Y * Y * 3);
	}

	/** Single-plane frame where every byte of row Y is RowValue(Y). */
	TArray<uint8> CreateRowRampBuffer(uint32 InHeight, uint32 InStride)
	{
		// Past MaxDistinctRows the quadratic wraps and the row-layout assertions would pass vacuously.
		// Ensure, not check, so an authoring mistake fails the test instead of killing the runner.
		if (!ensureMsgf(InHeight <= MaxDistinctRows, TEXT("RowValue only yields distinct values for the first %u rows"), MaxDistinctRows))
		{
			return TArray<uint8>();
		}

		TArray<uint8> Buffer;
		Buffer.SetNumUninitialized(static_cast<int32>(InHeight * InStride));
		for (uint32 Y = 0; Y < InHeight; ++Y)
		{
			FMemory::Memset(Buffer.GetData() + Y * InStride, RowValue(Y), InStride);
		}
		return Buffer;
	}

	/** True when every byte of output row OutY equals Expected, so a partial-row fill cannot pass. */
	bool RowIsUniform(const uint8* InBuffer, uint32 OutY, uint32 InStride, uint8 Expected)
	{
		const uint8* Row = InBuffer + OutY * InStride;
		for (uint32 X = 0; X < InStride; ++X)
		{
			if (Row[X] != Expected)
			{
				return false;
			}
		}
		return true;
	}

	/** Packs three 10-bit lanes into one little-endian word, the layout v210, CharBGR10A2 and RGB10_LE share. */
	uint32 MakeLaneWord(uint32 Lane0, uint32 Lane1, uint32 Lane2)
	{
		return (Lane0 & 0x3FF) | ((Lane1 & 0x3FF) << 10) | ((Lane2 & 0x3FF) << 20);
	}

	uint32 GetLane(uint32 Word, uint32 LaneIndex)
	{
		return (Word >> (LaneIndex * 10)) & 0x3FF;
	}

	uint32 ReadWord(const uint8* Bytes, uint32 ByteOffset)
	{
		uint32 Word = 0;
		FMemory::Memcpy(&Word, Bytes + ByteOffset, sizeof(Word));
		return Word;
	}

	void WriteWord(uint8* Bytes, uint32 ByteOffset, uint32 Word)
	{
		FMemory::Memcpy(Bytes + ByteOffset, &Word, sizeof(Word));
	}

	/** Every deinterlacer under test just needs a blank sample to fill. */
	UE::MediaIOCore::FDeinterlacer::FOnAcquireSample_AnyThread MakeAcquireSampleDelegate()
	{
		return UE::MediaIOCore::FDeinterlacer::FOnAcquireSample_AnyThread::CreateLambda([]()
			{
				return MakeShared<FMediaIOCoreTextureSampleBase>();
			});
	}

	/**
	 * FVideoFrame over an arbitrary buffer. BufferSize is taken from the buffer, not derived from InStride
	 * and InHeight, so the caller is responsible for passing one that holds the geometry it declares.
	 * Note FVideoFrame stores Timecode by const reference, so InTimecode must outlive the returned frame.
	 */
	UE::MediaIOCore::FVideoFrame MakeFrameInfo(const TArray<uint8>& Buffer, uint32 InWidth, uint32 InHeight, uint32 InStride, EMediaTextureSampleFormat InSampleFormat, const TOptional<FTimecode>& InTimecode, TOptional<FTimecode> InTimecodeF2 = TOptional<FTimecode>())
	{
		return UE::MediaIOCore::FVideoFrame
		{
			Buffer.GetData(),
			(uint32)Buffer.Num(),
			InStride,
			InWidth,
			InHeight,
			InSampleFormat,
			FTimespan::FromSeconds(0),
			TestFrameRate,
			InTimecode,
			nullptr,
			MoveTemp(InTimecodeF2)
		};
	}

	void TestBobDeinterlace(FAutomationTestBase& Test)
	{
		if (!CheckCVarRegistered(Test, StaggerFramesCVarName) || !CheckCVarRegistered(Test, BobInterpolateCVarName))
		{
			return;
		}

		// Pin both cvars: the Time assertion needs staggering, and the row assertions read a fabricated
		// row - the row the two fill modes disagree about (identical here only because rows are uniform).
		const FScopedCVar<bool> StaggerOn(StaggerFramesCVarName, true);
		const FScopedCVar<bool> InterpolateOn(BobInterpolateCVarName, true);

		TArray<uint8> Buffer = CreateBuffer();
		UE::MediaIOCore::FVideoFrame FrameInfo = MakeFrameInfo(Buffer);

		UE::MediaIOCore::FBobDeinterlacer Deinterlacer(UE::MediaIOCore::FDeinterlacer::FOnAcquireSample_AnyThread::CreateLambda([](){ return MakeShared<FMediaIOCoreTextureSampleBase>(); }), EMediaIOInterlaceFieldOrder::TopFieldFirst);
		TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> DeinterlacedSamples = Deinterlacer.Deinterlace(FrameInfo);

		// TestEqual records a failure without aborting, so guard before indexing.
		if (!Test.TestEqual(TEXT("Samples were created"), DeinterlacedSamples.Num(), 2))
		{
			return;
		}

		Test.TestEqual(TEXT("First sample is full height"), DeinterlacedSamples[0]->GetDim().Y, (int32)TestHeight);
		Test.TestEqual(TEXT("Second sample is full height"), DeinterlacedSamples[1]->GetDim().Y, (int32)TestHeight);

		uint8* Buffer1 = (uint8*)DeinterlacedSamples[0]->GetBuffer();
		uint8* Buffer2 = (uint8*)DeinterlacedSamples[1]->GetBuffer();

		Test.TestEqual(TEXT("First sample first line is correct"), *Buffer1, FIRST_LINE_VALUE);
		Test.TestEqual(TEXT("First sample Second line is correct"), *(Buffer1 + TestStride), FIRST_LINE_VALUE);

		Test.TestEqual(TEXT("Second sample first line is correct"), *Buffer2, SECOND_LINE_VALUE);
		Test.TestEqual(TEXT("Second sample Second line is correct"), *(Buffer2 + TestStride), SECOND_LINE_VALUE);

		// Bob must offset Odd sample's Time by one field period so the renderer sees non-overlapping intervals.
		Test.TestTrue(TEXT("Odd sample Time is offset from Even"), DeinterlacedSamples[1]->GetTime().Time > DeinterlacedSamples[0]->GetTime().Time);
	}

	void TestBlendDeinterlace(FAutomationTestBase& Test)
	{
		TArray<uint8> Buffer = CreateBuffer();
		UE::MediaIOCore::FVideoFrame FrameInfo = MakeFrameInfo(Buffer);

		UE::MediaIOCore::FBlendDeinterlacer Deinterlacer(UE::MediaIOCore::FDeinterlacer::FOnAcquireSample_AnyThread::CreateLambda([]() { return MakeShared<FMediaIOCoreTextureSampleBase>(); }), EMediaIOInterlaceFieldOrder::TopFieldFirst);
		TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> DeinterlacedSamples = Deinterlacer.Deinterlace(FrameInfo);

		// TestEqual records a failure without aborting, so guard before indexing.
		if (!Test.TestEqual(TEXT("One Sample was created"), DeinterlacedSamples.Num(), 1))
		{
			return;
		}

		Test.TestEqual(TEXT("Sample is full height"), DeinterlacedSamples[0]->GetDim().Y, (int32)TestHeight);

		uint8* OutBuffer = (uint8*)DeinterlacedSamples[0]->GetBuffer();
		const uint8 Averaged = (uint8)FMath::DivideAndRoundUp(FIRST_LINE_VALUE + SECOND_LINE_VALUE, 2);

		Test.TestEqual(TEXT("Y=0 is averaged across fields"), *OutBuffer, Averaged);
		Test.TestEqual(TEXT("Y=1 mirrors Y=0 (line-doubled blend)"), *(OutBuffer + TestStride), Averaged);
	}

	void TestDiscardDeinterlace(FAutomationTestBase& Test)
	{
		TArray<uint8> Buffer = CreateBuffer();
		UE::MediaIOCore::FVideoFrame FrameInfo = MakeFrameInfo(Buffer);

		UE::MediaIOCore::FDiscardDeinterlacer Deinterlacer(UE::MediaIOCore::FDeinterlacer::FOnAcquireSample_AnyThread::CreateLambda([]() { return MakeShared<FMediaIOCoreTextureSampleBase>(); }), EMediaIOInterlaceFieldOrder::TopFieldFirst);
		TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> DeinterlacedSamples = Deinterlacer.Deinterlace(FrameInfo);

		// Guard before indexing, for the same reason as the other single-sample tests here.
		if (!Test.TestEqual(TEXT("One sample was created"), DeinterlacedSamples.Num(), 1))
		{
			return;
		}

		Test.TestEqual(TEXT("Sample is full height"), DeinterlacedSamples[0]->GetDim().Y, (int32)TestHeight);

		uint8* Buffer1 = (uint8*)DeinterlacedSamples[0]->GetBuffer();
		Test.TestEqual(TEXT("First sample first line is correct"), *Buffer1, FIRST_LINE_VALUE);
		Test.TestEqual(TEXT("First sample Second line is correct"), *(Buffer1 + TestStride), FIRST_LINE_VALUE);
	}

	void TestDiscardDeinterlaceBottomFieldOrder(FAutomationTestBase& Test)
	{
		TArray<uint8> Buffer = CreateBuffer();
		UE::MediaIOCore::FVideoFrame FrameInfo = MakeFrameInfo(Buffer);

		UE::MediaIOCore::FDiscardDeinterlacer Deinterlacer(UE::MediaIOCore::FDeinterlacer::FOnAcquireSample_AnyThread::CreateLambda([]() { return MakeShared<FMediaIOCoreTextureSampleBase>(); }), EMediaIOInterlaceFieldOrder::BottomFieldFirst);
		TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> DeinterlacedSamples = Deinterlacer.Deinterlace(FrameInfo);

		// Guard before indexing, for the same reason as the other single-sample tests here.
		if (!Test.TestEqual(TEXT("One sample was created"), DeinterlacedSamples.Num(), 1))
		{
			return;
		}

		Test.TestEqual(TEXT("Sample is full height"), DeinterlacedSamples[0]->GetDim().Y, (int32)TestHeight);

		uint8* Buffer1 = (uint8*)DeinterlacedSamples[0]->GetBuffer();
		Test.TestEqual(TEXT("First sample first line is correct"), *Buffer1, SECOND_LINE_VALUE);
		Test.TestEqual(TEXT("First sample Second line is correct"), *(Buffer1 + TestStride), SECOND_LINE_VALUE);
	}

	/**
	 * With BobInterpolate on, each field's real captured line must stay on the output row the duplicating
	 * path put it on, and the fabricated in-between row must be the mean of the two adjacent same-field
	 * lines. One row per sample has a single same-field neighbour and falls back to a copy: the bottom for
	 * sample 1, the top for sample 2.
	 */
	void TestBobInterpolateRowLayout(FAutomationTestBase& Test, EMediaIOInterlaceFieldOrder FieldOrder)
	{
		if (!CheckCVarRegistered(Test, BobInterpolateCVarName))
		{
			return;
		}

		const FScopedCVar<bool> InterpolateOn(BobInterpolateCVarName, true);

		constexpr uint32 Height = 8;
		constexpr uint32 Stride = 64; // multiple of 16, so the SSE bulk loop covers the whole row
		constexpr uint32 Width = Stride / 4;

		const TArray<uint8> Buffer = CreateRowRampBuffer(Height, Stride);
		const TOptional<FTimecode> NoTimecode;
		UE::MediaIOCore::FVideoFrame FrameInfo = MakeFrameInfo(Buffer, Width, Height, Stride, EMediaTextureSampleFormat::CharBGRA, NoTimecode);

		UE::MediaIOCore::FBobDeinterlacer Deinterlacer(MakeAcquireSampleDelegate(), FieldOrder);
		const TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> Samples = Deinterlacer.Deinterlace(FrameInfo);

		if (!Test.TestEqual(TEXT("Two samples were created"), Samples.Num(), 2))
		{
			return;
		}

		const uint8* const Field1 = (const uint8*)Samples[0]->GetBuffer();
		const uint8* const Field2 = (const uint8*)Samples[1]->GetBuffer();

		const uint32 Field1Parity = (FieldOrder == EMediaIOInterlaceFieldOrder::TopFieldFirst) ? 0u : 1u;
		const uint32 Field2Parity = 1u - Field1Parity;

		for (uint32 Pair = 0; Pair < Height / 2; ++Pair)
		{
			// Sample 1 carries its real line on the even output row and the fabricated one on the odd row.
			const uint32 Src1 = Field1Parity + 2 * Pair;
			const uint8 Fabricated1 = (Src1 + 2 < Height) ? AverageByte(RowValue(Src1), RowValue(Src1 + 2)) : RowValue(Src1);

			Test.TestTrue(FString::Printf(TEXT("Field1 row %u is source row %u"), 2 * Pair, Src1),
				RowIsUniform(Field1, 2 * Pair, Stride, RowValue(Src1)));
			Test.TestTrue(FString::Printf(TEXT("Field1 row %u is interpolated"), 2 * Pair + 1),
				RowIsUniform(Field1, 2 * Pair + 1, Stride, Fabricated1));

			// Sample 2 is the mirror: real line on the odd output row, fabricated one on the even row.
			const uint32 Src2 = Field2Parity + 2 * Pair;
			const uint8 Fabricated2 = (Src2 >= 2) ? AverageByte(RowValue(Src2 - 2), RowValue(Src2)) : RowValue(Src2);

			Test.TestTrue(FString::Printf(TEXT("Field2 row %u is source row %u"), 2 * Pair + 1, Src2),
				RowIsUniform(Field2, 2 * Pair + 1, Stride, RowValue(Src2)));
			Test.TestTrue(FString::Printf(TEXT("Field2 row %u is interpolated"), 2 * Pair),
				RowIsUniform(Field2, 2 * Pair, Stride, Fabricated2));
		}
	}

	/**
	 * The safety claim behind BobInterpolate: an interlaced output re-interlaces by taking the even rows
	 * from the first field sample and the odd rows from the second (see OutputChannel.cpp), so those rows
	 * must be byte-identical between the two fill modes. Only the discarded rows may differ, and they must
	 * actually differ, otherwise this test would also pass against a no-op implementation.
	 */
	void TestBobReinterlaceIdentity(FAutomationTestBase& Test, EMediaIOInterlaceFieldOrder FieldOrder)
	{
		constexpr uint32 Height = 8;
		constexpr uint32 Stride = 64;
		constexpr uint32 Width = Stride / 4;

		const TArray<uint8> Buffer = CreateRowRampBuffer(Height, Stride);
		const TOptional<FTimecode> NoTimecode;

		TArray<uint8> Duplicated[2];
		TArray<uint8> Interpolated[2];

		if (!CheckCVarRegistered(Test, BobInterpolateCVarName))
		{
			return;
		}

		for (int32 Mode = 0; Mode < 2; ++Mode)
		{
			const bool bInterpolate = (Mode == 1);
			const FScopedCVar<bool> ScopedMode(BobInterpolateCVarName, bInterpolate);

			UE::MediaIOCore::FVideoFrame FrameInfo = MakeFrameInfo(Buffer, Width, Height, Stride, EMediaTextureSampleFormat::CharBGRA, NoTimecode);
			UE::MediaIOCore::FBobDeinterlacer Deinterlacer(MakeAcquireSampleDelegate(), FieldOrder);
			const TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> Samples = Deinterlacer.Deinterlace(FrameInfo);

			if (!Test.TestEqual(TEXT("Two samples were created"), Samples.Num(), 2))
			{
				return;
			}

			TArray<uint8>* Target = bInterpolate ? Interpolated : Duplicated;
			for (int32 Index = 0; Index < 2; ++Index)
			{
				Target[Index].Append((const uint8*)Samples[Index]->GetBuffer(), static_cast<int32>(Height * Stride));
			}
		}

		for (uint32 Y = 0; Y < Height; Y += 2)
		{
			Test.TestTrue(FString::Printf(TEXT("Field1 even row %u is unchanged by interpolation"), Y),
				FMemory::Memcmp(Duplicated[0].GetData() + Y * Stride, Interpolated[0].GetData() + Y * Stride, Stride) == 0);
		}

		for (uint32 Y = 1; Y < Height; Y += 2)
		{
			Test.TestTrue(FString::Printf(TEXT("Field2 odd row %u is unchanged by interpolation"), Y),
				FMemory::Memcmp(Duplicated[1].GetData() + Y * Stride, Interpolated[1].GetData() + Y * Stride, Stride) == 0);
		}

		Test.TestTrue(TEXT("Field1 fabricated row 1 does differ between the two modes"),
			FMemory::Memcmp(Duplicated[0].GetData() + Stride, Interpolated[0].GetData() + Stride, Stride) != 0);
		Test.TestTrue(TEXT("Field2 fabricated row 2 does differ between the two modes"),
			FMemory::Memcmp(Duplicated[1].GetData() + 2 * Stride, Interpolated[1].GetData() + 2 * Stride, Stride) != 0);
	}

	/**
	 * v210, CharBGR10A2 and RGB10_LE all pack three 10-bit components per 32-bit word, so a byte straddles two
	 * components and a per-byte average leaks carries across component boundaries. Each lane must be
	 * averaged independently instead. The lane values below differ in single bits, including ones adjacent to
	 * a lane boundary, which is where a per-byte average goes wrong.
	 *
	 * Scope: covers the three 10-bit lanes only. Bits 30-31 stay zero in the fixture; the implementation
	 * passes them through as (a | b) (unused in v210, constant alpha assumed for CharBGR10A2 and RGB10_LE).
	 *
	 * Blend averages source row 0 with row 1, so a two-row frame exercises the averaging directly.
	 */
	void TestPacked10BitAveraging(FAutomationTestBase& Test, EMediaTextureSampleFormat SampleFormat, uint32 InStride, uint32 InWidth, const TCHAR* CaseName)
	{
		constexpr uint32 Height = 2;
		const uint32 WordsPerRow = InStride / 4;

		TArray<uint8> Buffer;
		Buffer.SetNumZeroed(static_cast<int32>(Height * InStride));
		for (uint32 Word = 0; Word < WordsPerRow; ++Word)
		{
			WriteWord(Buffer.GetData(), Word * 4, MakeLaneWord(0x3FF, 0x080, 0x100 + Word));
			WriteWord(Buffer.GetData() + InStride, Word * 4, MakeLaneWord(0x3FE, 0x081, 0x101 + Word));
		}

		const TOptional<FTimecode> NoTimecode;
		UE::MediaIOCore::FVideoFrame FrameInfo = MakeFrameInfo(Buffer, InWidth, Height, InStride, SampleFormat, NoTimecode);

		UE::MediaIOCore::FBlendDeinterlacer Deinterlacer(MakeAcquireSampleDelegate(), EMediaIOInterlaceFieldOrder::TopFieldFirst);
		const TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> Samples = Deinterlacer.Deinterlace(FrameInfo);

		if (!Test.TestEqual(FString::Printf(TEXT("%s: one sample was created"), CaseName), Samples.Num(), 1))
		{
			return;
		}

		const uint8* const Output = (const uint8*)Samples[0]->GetBuffer();

		bool bAllLanesCorrect = true;
		bool bDiffersFromPerByteAverage = false;
		for (uint32 Word = 0; Word < WordsPerRow; ++Word)
		{
			const uint32 A = ReadWord(Buffer.GetData(), Word * 4);
			const uint32 B = ReadWord(Buffer.GetData() + InStride, Word * 4);
			const uint32 Actual = ReadWord(Output, Word * 4);

			for (uint32 Lane = 0; Lane < 3; ++Lane)
			{
				const uint32 Expected = (GetLane(A, Lane) + GetLane(B, Lane) + 1) >> 1;
				bAllLanesCorrect &= (GetLane(Actual, Lane) == Expected);
			}

			// The wrong answer this format needs protecting from.
			uint32 PerByteAverage = 0;
			for (uint32 Byte = 0; Byte < 4; ++Byte)
			{
				const uint32 ByteAverage = AverageByte(static_cast<uint8>(A >> (Byte * 8)), static_cast<uint8>(B >> (Byte * 8)));
				PerByteAverage |= ByteAverage << (Byte * 8);
			}
			bDiffersFromPerByteAverage |= (PerByteAverage != Actual);
		}

		Test.TestTrue(FString::Printf(TEXT("%s: every 10-bit lane is averaged independently"), CaseName), bAllLanesCorrect);
		Test.TestTrue(FString::Printf(TEXT("%s: result is not a per-byte average"), CaseName), bDiffersFromPerByteAverage);

		// Blend emits the averaged row twice to fill the full output height.
		Test.TestTrue(FString::Printf(TEXT("%s: second output row mirrors the first"), CaseName),
			FMemory::Memcmp(Output, Output + InStride, InStride) == 0);
	}

	/**
	 * A stride that is not a multiple of 16 leaves a tail the SSE loop cannot cover, so the scalar loop
	 * has to finish the row and must agree with the SIMD bulk byte for byte. Real captures are always 16
	 * byte aligned, which is exactly why this path would otherwise never run on x86.
	 */
	void TestByteAlignedScalarTail(FAutomationTestBase& Test)
	{
		constexpr uint32 Height = 2;
		constexpr uint32 Stride = 52; // 48 bytes of SIMD plus a 4 byte scalar tail
		constexpr uint32 Width = Stride / 4;

		TArray<uint8> Buffer;
		Buffer.SetNumUninitialized(static_cast<int32>(Height * Stride));
		uint8* const Rows = Buffer.GetData();
		for (uint32 X = 0; X < Stride; ++X)
		{
			Rows[X] = static_cast<uint8>(X * 5);
			Rows[Stride + X] = static_cast<uint8>(255 - X * 3);
		}

		const TOptional<FTimecode> NoTimecode;
		UE::MediaIOCore::FVideoFrame FrameInfo = MakeFrameInfo(Buffer, Width, Height, Stride, EMediaTextureSampleFormat::CharBGRA, NoTimecode);

		UE::MediaIOCore::FBlendDeinterlacer Deinterlacer(MakeAcquireSampleDelegate(), EMediaIOInterlaceFieldOrder::TopFieldFirst);
		const TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> Samples = Deinterlacer.Deinterlace(FrameInfo);

		if (!Test.TestEqual(TEXT("One sample was created"), Samples.Num(), 1))
		{
			return;
		}

		const uint8* const Output = (const uint8*)Samples[0]->GetBuffer();

		bool bAllBytesCorrect = true;
		for (uint32 X = 0; X < Stride; ++X)
		{
			bAllBytesCorrect &= (Output[X] == AverageByte(Rows[X], Rows[Stride + X]));
		}

		Test.TestTrue(TEXT("Every byte is averaged, including the sub-16-byte tail"), bAllBytesCorrect);
	}

	/**
	 * Formats whose components are not single bytes and are not the packed 10-bit layout cannot be
	 * averaged by either path, so the bob deinterlacer has to ignore the cvar and duplicate. Duplication
	 * is observable as identical rows within each output pair.
	 */
	void TestBobInterpolateUnsupportedFormatFallsBack(FAutomationTestBase& Test)
	{
		if (!CheckCVarRegistered(Test, BobInterpolateCVarName))
		{
			return;
		}

		const FScopedCVar<bool> InterpolateOn(BobInterpolateCVarName, true);

		constexpr uint32 Height = 8;
		constexpr uint32 Stride = 64;
		constexpr uint32 Width = Stride / 8; // FloatRGBA is four 16-bit components per pixel

		const TArray<uint8> Buffer = CreateRowRampBuffer(Height, Stride);
		const TOptional<FTimecode> NoTimecode;
		UE::MediaIOCore::FVideoFrame FrameInfo = MakeFrameInfo(Buffer, Width, Height, Stride, EMediaTextureSampleFormat::FloatRGBA, NoTimecode);

		UE::MediaIOCore::FBobDeinterlacer Deinterlacer(MakeAcquireSampleDelegate(), EMediaIOInterlaceFieldOrder::TopFieldFirst);
		const TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> Samples = Deinterlacer.Deinterlace(FrameInfo);

		if (!Test.TestEqual(TEXT("Two samples were created"), Samples.Num(), 2))
		{
			return;
		}

		for (int32 Index = 0; Index < 2; ++Index)
		{
			const uint8* const Field = (const uint8*)Samples[Index]->GetBuffer();
			bool bAllPairsDuplicated = true;
			for (uint32 Pair = 0; Pair < Height / 2; ++Pair)
			{
				bAllPairsDuplicated &= (FMemory::Memcmp(Field + (2 * Pair) * Stride, Field + (2 * Pair + 1) * Stride, Stride) == 0);
			}

			Test.TestTrue(FString::Printf(TEXT("Sample %d line-doubled instead of averaging an unsupported format"), Index), bAllPairsDuplicated);
		}
	}

	/**
	 * Each bob sample needs its own timecode; leaving both on the frame's timecode hides the second field
	 * from timecode-keyed consumers. A source that supplies FVideoFrame::TimecodeF2 has that value used
	 * verbatim, and one that does not gets it derived by advancing one frame at FrameRate (which is the
	 * field rate for an interlaced source).
	 *
	 * ExpectedSecondField is the same either way here, which is the point: the derivation has to agree
	 * with what the capture layers already compute for their field-2 ancillary sample.
	 */
	void TestBobSecondFieldTimecode(FAutomationTestBase& Test, bool bSupplyTimecodeF2)
	{
		if (!CheckCVarRegistered(Test, StaggerFramesCVarName))
		{
			return;
		}

		const FScopedCVar<bool> StaggerOn(StaggerFramesCVarName, true);

		constexpr uint32 Height = 4;
		constexpr uint32 Stride = 64;
		constexpr uint32 Width = Stride / 4;

		const TArray<uint8> Buffer = CreateRowRampBuffer(Height, Stride);

		const FTimecode ExpectedSecondField(1, 2, 3, 11, false);

		// FVideoFrame stores Timecode by const reference, so this has to outlive FrameInfo. TimecodeF2 is
		// stored by value, so it does not.
		const TOptional<FTimecode> SourceTimecode(FTimecode(1, 2, 3, 10, false));
		UE::MediaIOCore::FVideoFrame FrameInfo = MakeFrameInfo(Buffer, Width, Height, Stride, EMediaTextureSampleFormat::CharBGRA, SourceTimecode,
			bSupplyTimecodeF2 ? TOptional<FTimecode>(ExpectedSecondField) : TOptional<FTimecode>());

		UE::MediaIOCore::FBobDeinterlacer Deinterlacer(MakeAcquireSampleDelegate(), EMediaIOInterlaceFieldOrder::TopFieldFirst);
		const TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> Samples = Deinterlacer.Deinterlace(FrameInfo);

		if (!Test.TestEqual(TEXT("Two samples were created"), Samples.Num(), 2))
		{
			return;
		}

		const TOptional<FTimecode> FirstFieldTimecode = Samples[0]->GetTimecode();
		const TOptional<FTimecode> SecondFieldTimecode = Samples[1]->GetTimecode();

		if (!Test.TestTrue(TEXT("Both fields have a timecode"), FirstFieldTimecode.IsSet() && SecondFieldTimecode.IsSet()))
		{
			return;
		}

		Test.TestTrue(FString::Printf(TEXT("First field keeps the source timecode (got %s)"), *FirstFieldTimecode->ToString()),
			FirstFieldTimecode.GetValue() == SourceTimecode.GetValue());
		Test.TestTrue(FString::Printf(TEXT("Second field is one field on (expected %s, got %s)"), *ExpectedSecondField.ToString(), *SecondFieldTimecode->ToString()),
			SecondFieldTimecode.GetValue() == ExpectedSecondField);
	}

	/**
	 * Turning off StaggerFrames restores the legacy behavior of both samples sharing the frame's timecode,
	 * even when the source supplies a distinct second-field timecode.
	 */
	void TestBobSharedTimecodeWhenNotStaggered(FAutomationTestBase& Test)
	{
		if (!CheckCVarRegistered(Test, StaggerFramesCVarName))
		{
			return;
		}

		const FScopedCVar<bool> StaggerOff(StaggerFramesCVarName, false);

		constexpr uint32 Height = 4;
		constexpr uint32 Stride = 64;
		constexpr uint32 Width = Stride / 4;

		const TArray<uint8> Buffer = CreateRowRampBuffer(Height, Stride);
		const TOptional<FTimecode> SourceTimecode(FTimecode(1, 2, 3, 10, false));
		UE::MediaIOCore::FVideoFrame FrameInfo = MakeFrameInfo(Buffer, Width, Height, Stride, EMediaTextureSampleFormat::CharBGRA, SourceTimecode,
			TOptional<FTimecode>(FTimecode(1, 2, 3, 11, false)));

		UE::MediaIOCore::FBobDeinterlacer Deinterlacer(MakeAcquireSampleDelegate(), EMediaIOInterlaceFieldOrder::TopFieldFirst);
		const TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> Samples = Deinterlacer.Deinterlace(FrameInfo);

		if (!Test.TestEqual(TEXT("Two samples were created"), Samples.Num(), 2))
		{
			return;
		}

		const TOptional<FTimecode> SecondFieldTimecode = Samples[1]->GetTimecode();
		if (!Test.TestTrue(TEXT("Second field has a timecode"), SecondFieldTimecode.IsSet()))
		{
			return;
		}

		Test.TestTrue(FString::Printf(TEXT("Second field shares the frame timecode (got %s)"), *SecondFieldTimecode->ToString()),
			SecondFieldTimecode.GetValue() == SourceTimecode.GetValue());
	}

	/**
	 * A frame carrying fewer than Stride * Height bytes cannot be filled to full height without reading past
	 * the source, so it must produce no sample. Checked for both bob fill modes, because the duplicating one
	 * reads the same span as the interpolating one and used to do so unchecked.
	 */
	void TestShortBufferProducesNoSamples(FAutomationTestBase& Test)
	{
		if (!CheckCVarRegistered(Test, BobInterpolateCVarName))
		{
			return;
		}

		constexpr uint32 Height = 4;
		constexpr uint32 Stride = 64;
		constexpr uint32 Width = Stride / 4;

		// One row short of the raster, so reading Stride * Height would run off the end of Buffer.
		TArray<uint8> Buffer;
		Buffer.SetNumZeroed(static_cast<int32>((Height - 1) * Stride));

		const TOptional<FTimecode> NoTimecode;
		const UE::MediaIOCore::FVideoFrame FrameInfo
		{
			Buffer.GetData(),
			(uint32)Buffer.Num(),
			Stride,
			Width,
			Height,
			EMediaTextureSampleFormat::CharBGRA,
			FTimespan::FromSeconds(0),
			TestFrameRate,
			NoTimecode,
			nullptr
		};

		for (int32 Mode = 0; Mode < 2; ++Mode)
		{
			const bool bInterpolate = (Mode == 1);
			const FScopedCVar<bool> ScopedMode(BobInterpolateCVarName, bInterpolate);

			UE::MediaIOCore::FBobDeinterlacer Bob(MakeAcquireSampleDelegate(), EMediaIOInterlaceFieldOrder::TopFieldFirst);
			Test.TestEqual(FString::Printf(TEXT("Bob produces no sample for a short buffer (BobInterpolate %d)"), bInterpolate ? 1 : 0),
				Bob.Deinterlace(FrameInfo).Num(), 0);
		}

		UE::MediaIOCore::FBlendDeinterlacer Blend(MakeAcquireSampleDelegate(), EMediaIOInterlaceFieldOrder::TopFieldFirst);
		Test.TestEqual(TEXT("Blend produces no sample for a short buffer"), Blend.Deinterlace(FrameInfo).Num(), 0);

		UE::MediaIOCore::FDiscardDeinterlacer Discard(MakeAcquireSampleDelegate(), EMediaIOInterlaceFieldOrder::TopFieldFirst);
		Test.TestEqual(TEXT("Discard produces no sample for a short buffer"), Discard.Deinterlace(FrameInfo).Num(), 0);
	}
}

DEFINE_SPEC(FMediaIODeinterlacerTests, "Plugins.MediaIO.Deinterlace", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
void FMediaIODeinterlacerTests::Define()
{
	It("BobDeinterlace", [this]()
		{
			UE::MediaIOTests::TestBobDeinterlace(*this);
		});

	It("BlendDeinterlace", [this]()
		{
			UE::MediaIOTests::TestBlendDeinterlace(*this);
		});

	It("DiscardDeinterlace", [this]()
		{
			UE::MediaIOTests::TestDiscardDeinterlace(*this);
		});

	It("DiscardDeinterlaceBottomFieldOrder", [this]()
		{
			UE::MediaIOTests::TestDiscardDeinterlaceBottomFieldOrder(*this);
		});

	It("BobInterpolateRowLayoutTopFieldFirst", [this]()
		{
			UE::MediaIOTests::TestBobInterpolateRowLayout(*this, EMediaIOInterlaceFieldOrder::TopFieldFirst);
		});

	It("BobInterpolateRowLayoutBottomFieldFirst", [this]()
		{
			UE::MediaIOTests::TestBobInterpolateRowLayout(*this, EMediaIOInterlaceFieldOrder::BottomFieldFirst);
		});

	It("BobInterpolateReinterlaceIdentityTopFieldFirst", [this]()
		{
			UE::MediaIOTests::TestBobReinterlaceIdentity(*this, EMediaIOInterlaceFieldOrder::TopFieldFirst);
		});

	It("BobInterpolateReinterlaceIdentityBottomFieldFirst", [this]()
		{
			UE::MediaIOTests::TestBobReinterlaceIdentity(*this, EMediaIOInterlaceFieldOrder::BottomFieldFirst);
		});

	It("BobInterpolateUnsupportedFormatFallsBack", [this]()
		{
			UE::MediaIOTests::TestBobInterpolateUnsupportedFormatFallsBack(*this);
		});

	It("BobSecondFieldTimecodeFromSource", [this]()
		{
			UE::MediaIOTests::TestBobSecondFieldTimecode(*this, /*bSupplyTimecodeF2*/ true);
		});

	It("BobSecondFieldTimecodeDerived", [this]()
		{
			UE::MediaIOTests::TestBobSecondFieldTimecode(*this, /*bSupplyTimecodeF2*/ false);
		});

	It("BobSharedTimecodeWhenNotStaggered", [this]()
		{
			UE::MediaIOTests::TestBobSharedTimecodeWhenNotStaggered(*this);
		});

	It("ShortBufferProducesNoSamples", [this]()
		{
			UE::MediaIOTests::TestShortBufferProducesNoSamples(*this);
		});

	// 64 bytes is four whole v210 blocks (24 pixels), so the SIMD bulk loop covers the row.
	It("AverageV210Simd", [this]()
		{
			UE::MediaIOTests::TestPacked10BitAveraging(*this, EMediaTextureSampleFormat::YUVv210, 64, 24, TEXT("v210 SIMD"));
		});

	// 20 bytes is not a valid v210 row, but it is the only way to reach the scalar word loop on x86,
	// which is the whole-row path on every non-x86 platform.
	It("AverageV210ScalarTail", [this]()
		{
			UE::MediaIOTests::TestPacked10BitAveraging(*this, EMediaTextureSampleFormat::YUVv210, 20, 6, TEXT("v210 scalar tail"));
		});

	It("AverageBGR10A2", [this]()
		{
			UE::MediaIOTests::TestPacked10BitAveraging(*this, EMediaTextureSampleFormat::CharBGR10A2, 64, 16, TEXT("CharBGR10A2"));
		});

	It("AverageRGB10LE", [this]()
		{
			UE::MediaIOTests::TestPacked10BitAveraging(*this, EMediaTextureSampleFormat::RGB10_LE, 64, 16, TEXT("RGB10_LE"));
		});

	It("AverageByteAlignedScalarTail", [this]()
		{
			UE::MediaIOTests::TestByteAlignedScalarTail(*this);
		});
}
