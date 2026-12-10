// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaIOCoreDeinterlacer.h"

#include "Async/ParallelFor.h"
#include "ColorManagement/ColorManagementDefines.h"
#include "HAL/IConsoleManager.h"

// SSE2 is guaranteed present under the x86 SSE4.2 baseline, so no runtime feature check is needed.
// Scoped to this file only; #undef'd at the bottom so it cannot leak across a unity build blob.
#define MEDIAIO_DEINTERLACER_SSE (PLATFORM_CPU_X86_FAMILY && PLATFORM_ENABLE_VECTORINTRINSICS && PLATFORM_ALWAYS_HAS_SSE4_2)

#if MEDIAIO_DEINTERLACER_SSE
	#include <emmintrin.h> // _mm_avg_epu8, _mm_srli_epi32
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(MediaIOCoreDeinterlacer)

namespace UE::MediaIOCore
{
	static TAutoConsoleVariable<bool> CVarDeinterlacerStaggerFrames(
		TEXT("MediaIO.Deinterlacer.StaggerFrames"),
		true,
		TEXT("When true, the second field sample produced by the bob deinterlacer is timestamped one field period after the first so both samples render. When false, both samples share the source frame time (legacy behavior; only one is rendered)."),
		ECVF_Default);

	static TAutoConsoleVariable<bool> CVarDeinterlacerBobInterpolate(
		TEXT("MediaIO.Deinterlacer.BobInterpolate"),
		true,
		TEXT("When true (default), the bob deinterlacer reconstructs each field's fabricated in-between line by averaging its two neighboring same-field lines instead of duplicating the field line. Reduces the interline twitter seen on static horizontal detail when the full-height samples are viewed progressively (monitoring / in-engine compositing), at some extra CPU cost. The real captured field lines are unchanged, so interlaced output re-interlaces identically. When false, the field line is duplicated (legacy behavior)."),
		ECVF_Default);

	namespace DeinterlacerInternal
	{
		/**
		 * True when SampleFormat packs three 10-bit components into each 32-bit little-endian word at bit
		 * offsets 0, 10 and 20. Averaging these per byte is wrong because a byte straddles two components,
		 * so carries leak across component boundaries; AverageScanlines averages each lane independently.
		 *
		 * All are reachable from an interlaced capture: AJA maps PF_10BIT_YCBCR to YUVv210 and PF_10BIT_RGB
		 * to CharBGR10A2, or to RGB10_LE for RGB 4:4:4 (see AjaMediaPlayer.cpp), Blackmagic maps its 10-bit YUV to YUVv210.
		 */
		static constexpr bool IsPacked10BitFormat(EMediaTextureSampleFormat SampleFormat)
		{
			return SampleFormat == EMediaTextureSampleFormat::YUVv210
				|| SampleFormat == EMediaTextureSampleFormat::CharBGR10A2
				|| SampleFormat == EMediaTextureSampleFormat::RGB10_LE;
		}

		/**
		 * True when every component of SampleFormat is exactly one byte in a flat array of rows, which is
		 * what makes a per-byte average exact. Deliberately an allowlist rather than "everything that is not
		 * packed 10-bit": half-float, 16-bit, planar (NV12/NV21/P010) and block compressed formats all need
		 * different handling, and averaging their bytes would corrupt pixels.
		 */
		static constexpr bool IsByteAlignedFormat(EMediaTextureSampleFormat SampleFormat)
		{
			switch (SampleFormat)
			{
			case EMediaTextureSampleFormat::CharAYUV:
			case EMediaTextureSampleFormat::CharBGRA:
			case EMediaTextureSampleFormat::CharRGBA:
			case EMediaTextureSampleFormat::CharBMP:
			case EMediaTextureSampleFormat::CharUYVY:
			case EMediaTextureSampleFormat::CharYUY2:
			case EMediaTextureSampleFormat::Char2VUY:
			case EMediaTextureSampleFormat::CharYVYU:
				return true;
			default:
				return false;
			}
		}

		/**
		 * True when AverageScanlines can average SampleFormat without corrupting pixels. Callers must check
		 * this and fall back to duplicating a real captured line when it is false. Returning false for
		 * unrecognized formats keeps that safe as the enum grows.
		 */
		static constexpr bool CanAverageScanlines(EMediaTextureSampleFormat SampleFormat)
		{
			return IsPacked10BitFormat(SampleFormat) || IsByteAlignedFormat(SampleFormat);
		}

		/**
		 * Average two source scanlines into Dst, producing one scanline (NumBytes bytes). SampleFormat
		 * determines how the input is interpreted.
		 *
		 * This function may be used only when CanAverageScanlines(SampleFormat) is true. Uses check rather
		 * than checkSlow so invalid dispatch is detected in every configuration where regular checks are
		 * enabled; the failure mode is silent pixel corruption.
		 *
		 * Supported 8-bit-per-component formats use the unsigned rounded-up average
		 *
		 *     ceil((a + b) / 2) == (a + b + 1) >> 1
		 *
		 * independently for each byte.
		 *
		 * Packed 10-bit components are averaged with the per-lane identity
		 *
		 *     ceil((a + b) / 2) == (a | b) - ((a ^ b) >> 1)
		 *
		 * whose right-hand side can be evaluated on a packed 32-bit word without adding the packed values
		 * (SIMD within a register). A word-wide logical right shift would move bits 10, 20, and 30 into
		 * bits 9, 19, and 29 respectively, crossing component boundaries, so LaneMask clears those
		 * destination bits after the shift. Bit 30 is cleared as well, so bits 30..31 are not averaged:
		 * the result carries (a | b) there, which reproduces the input for v210 (always zero) and for
		 * CharBGR10A2 alpha whenever both lines agree, as a capture card's constant alpha does. Averaging
		 * a 2-bit A2 lane instead would keep destination bit 30 enabled in the shifted term.
		 *
		 * After masking, the shifted term is lane-local. For every lane,
		 *
		 *     (a | b) >= ((a ^ b) >> 1),
		 *
		 * so the packed subtraction cannot borrow across a lane boundary.
		 *
		 * The SSE2 and scalar implementations use the same rounded-average rule and must produce
		 * bit-identical output, including any scalar tail.
		 */
		static void AverageScanlines(uint8* RESTRICT Dst, const uint8* RESTRICT LineA, const uint8* RESTRICT LineB, uint32 NumBytes, EMediaTextureSampleFormat SampleFormat)
		{
			check(CanAverageScanlines(SampleFormat));

			if (IsPacked10BitFormat(SampleFormat))
			{
				// Keeps bits [0..8], [10..18], [20..28]; see the function comment for the derivation.
				constexpr uint32 LaneMask = 0x1FF | (0x1FF << 10) | (0x1FF << 20); // 0x1FF7FDFF

				uint32 ByteX = 0;
#if MEDIAIO_DEINTERLACER_SSE
				// _mm_srli_epi32 shifts each 32-bit word independently, so nothing leaks across word
				// boundaries; the lane-boundary leak within a word is removed by the mask.
				const __m128i VMask = _mm_set1_epi32(static_cast<int>(LaneMask));
				for (; ByteX + 16 <= NumBytes; ByteX += 16)
				{
					const __m128i A = _mm_loadu_si128(reinterpret_cast<const __m128i*>(LineA + ByteX));
					const __m128i B = _mm_loadu_si128(reinterpret_cast<const __m128i*>(LineB + ByteX));
					const __m128i Or = _mm_or_si128(A, B);
					const __m128i Sh = _mm_and_si128(_mm_srli_epi32(_mm_xor_si128(A, B), 1), VMask);
					_mm_storeu_si128(reinterpret_cast<__m128i*>(Dst + ByteX), _mm_sub_epi32(Or, Sh));
				}
#endif
				// Whole-word remainder on x86, and the whole row everywhere else.
				for (; ByteX + 4 <= NumBytes; ByteX += 4)
				{
					uint32 A;
					uint32 B;
					FMemory::Memcpy(&A, LineA + ByteX, sizeof(A));
					FMemory::Memcpy(&B, LineB + ByteX, sizeof(B));
					const uint32 Averaged = (A | B) - (((A ^ B) >> 1) & LaneMask);
					FMemory::Memcpy(Dst + ByteX, &Averaged, sizeof(Averaged));
				}

				// Both packed 10-bit formats have whole 32-bit words per row, so there is normally no tail.
				// Copy any sub-word remainder through rather than averaging it per byte, which would corrupt
				// whichever components it holds.
				if (ByteX < NumBytes)
				{
					FMemory::Memcpy(Dst + ByteX, LineA + ByteX, NumBytes - ByteX);
				}
				return;
			}

			// Byte-aligned formats: PAVGB computes the same (a + b + 1) >> 1 as the scalar remainder loop.
			uint32 X = 0;
#if MEDIAIO_DEINTERLACER_SSE
			for (; X + 16 <= NumBytes; X += 16)
			{
				const __m128i A = _mm_loadu_si128(reinterpret_cast<const __m128i*>(LineA + X));
				const __m128i B = _mm_loadu_si128(reinterpret_cast<const __m128i*>(LineB + X));
				_mm_storeu_si128(reinterpret_cast<__m128i*>(Dst + X), _mm_avg_epu8(A, B));
			}
#endif
			for (; X < NumBytes; ++X)
			{
				Dst[X] = static_cast<uint8>(FMath::DivideAndRoundUp(LineA[X] + LineB[X], 2));
			}
		}

		/**
		 * Number of bytes one full-height output buffer needs, or 0 if the frame's geometry is unusable.
		 * Computed in 64-bit and bounds-checked against the source's BufferSize, which is only guaranteed to
		 * be at least Stride * Height, not equal to it: AJA sizes its capture buffer with GetVideoWriteSize,
		 * which includes VANC lines and rounds up to a 4096-byte page, so it runs past the raster.
		 */
		static int32 GetRequiredBufferSize(const FVideoFrame& InVideoFrame)
		{
			const uint64 Required = static_cast<uint64>(InVideoFrame.Stride) * InVideoFrame.Height;
			if (Required == 0 || Required > InVideoFrame.BufferSize || Required > static_cast<uint64>(MAX_int32))
			{
				return 0;
			}
			return static_cast<int32>(Required);
		}
	}

	TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> FDeinterlacer::Deinterlace(const FVideoFrame& InVideoFrame) const
 	{
		TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> Samples;

		const TSharedPtr<FMediaIOCoreTextureSampleBase> TextureSample = AcquireSampleDelegate.Execute();

		if (TextureSample && TextureSample->Initialize(InVideoFrame.VideoBuffer
			, InVideoFrame.BufferSize
			, InVideoFrame.Stride
			, InVideoFrame.Width
			, InVideoFrame.Height
			, InVideoFrame.SampleFormat
			, InVideoFrame.Time
			, InVideoFrame.FrameRate
			, InVideoFrame.Timecode
			, InVideoFrame.SourceColorSettings))
		{
			Samples.Add(TextureSample.ToSharedRef());
		}

		return Samples;
 	}

	TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> FBobDeinterlacer::Deinterlace(const FVideoFrame& InVideoFrame) const
	{
		TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> Samples;

		// Both fill paths read Stride * Height from the source; a short frame yields no sample, not an over-read.
		const int32 RequiredBufferSize = DeinterlacerInternal::GetRequiredBufferSize(InVideoFrame);
		if (RequiredBufferSize == 0)
		{
			return Samples;
		}

		const TSharedPtr<FMediaIOCoreTextureSampleBase> TextureSampleEven = AcquireSampleDelegate.Execute();
		const TSharedPtr<FMediaIOCoreTextureSampleBase> TextureSampleOdd = AcquireSampleDelegate.Execute();

		if (TextureSampleEven && TextureSampleOdd)
		{
			TArray<uint8> EvenBuffer;
			TArray<uint8> OddBuffer;

			// Falls back to duplication when the pixel packing is not one this file can average: a wrong
			// average is visibly broken, a duplicated line is only softer.
			const bool bInterpolate = CVarDeinterlacerBobInterpolate.GetValueOnAnyThread()
				&& DeinterlacerInternal::CanAverageScanlines(InVideoFrame.SampleFormat);

			if (bInterpolate)
			{
				// Keep each field's real captured line on the same output row as the duplicating path and
				// only change the fabricated in-between line, which is where that path's static-detail
				// twitter comes from. Re-interlacing on output therefore stays byte-identical: sample #1's
				// real lines land on even output rows and sample #2's on odd rows in both field orders, which
				// is exactly the split an interlaced output reads back (see OutputChannel.cpp). Only the
				// fabricated lines differ, and those are the ones discarded.
				const uint8* const Base = reinterpret_cast<const uint8*>(InVideoFrame.VideoBuffer);
				const uint32 Stride = InVideoFrame.Stride;
				const uint32 Height = InVideoFrame.Height;

				// Sized to the raster, not BufferSize, which can run past it and would leave an uninitialized
				// tail in a buffer about to be moved into a texture sample.
				EvenBuffer.SetNumUninitialized(RequiredBufferSize);
				OddBuffer.SetNumUninitialized(RequiredBufferSize);
				uint8* const EvenDst = EvenBuffer.GetData();
				uint8* const OddDst = OddBuffer.GetData();

				const uint32 Field1Parity = (InterlaceFieldOrder == EMediaIOInterlaceFieldOrder::TopFieldFirst) ? 0 : 1;
				const uint32 Field2Parity = 1 - Field1Parity;

				const EMediaTextureSampleFormat SampleFormat = InVideoFrame.SampleFormat;
				auto AverageLines = [Stride, SampleFormat](uint8* RESTRICT Dst, const uint8* RESTRICT LineA, const uint8* RESTRICT LineB)
				{
					DeinterlacerInternal::AverageScanlines(Dst, LineA, LineB, Stride, SampleFormat);
				};

				// Each iteration writes distinct, non-overlapping output rows in both buffers, so the parallel
				// dispatch has no cross-iteration race.
				auto ProcessPair = [&](int32 PairIndex)
				{
					const uint32 P = static_cast<uint32>(PairIndex);

					// Sample #1 -> field 1: real captured line on the even output row, interpolated on the odd.
					{
						const uint32 SrcY = Field1Parity + 2 * P;
						const uint8* const SrcLine = Base + SrcY * Stride;
						FMemory::Memcpy(EvenDst + (2 * P) * Stride, SrcLine, Stride);
						uint8* const InterpDst = EvenDst + (2 * P + 1) * Stride;
						if (SrcY + 2 < Height)
						{
							AverageLines(InterpDst, SrcLine, Base + (SrcY + 2) * Stride);
						}
						else
						{
							FMemory::Memcpy(InterpDst, SrcLine, Stride); // bottom edge: no line below to average
						}
					}

					// Sample #2 -> field 2: the mirror, real line on the odd output row.
					{
						const uint32 SrcY = Field2Parity + 2 * P;
						const uint8* const SrcLine = Base + SrcY * Stride;
						uint8* const InterpDst = OddDst + (2 * P) * Stride;
						if (SrcY >= 2)
						{
							AverageLines(InterpDst, Base + (SrcY - 2) * Stride, SrcLine);
						}
						else
						{
							FMemory::Memcpy(InterpDst, SrcLine, Stride); // top edge: no line above to average
						}
						FMemory::Memcpy(OddDst + (2 * P + 1) * Stride, SrcLine, Stride);
					}
				};

				const int32 PairCount = static_cast<int32>(Height / 2);
				ParallelFor(PairCount, ProcessPair);

				// Interlaced sources always have even height, so this is defensive: the loop writes
				// 2*(Height/2) rows into SetNumUninitialized buffers, so an odd Height would ship the final
				// row as uninitialized memory.
				if (Height & 1u)
				{
					const uint32 LastRow = Height - 1;
					const uint8* const SrcLine = Base + LastRow * Stride;
					FMemory::Memcpy(EvenDst + LastRow * Stride, SrcLine, Stride);
					FMemory::Memcpy(OddDst + LastRow * Stride, SrcLine, Stride);
				}
			}
			else
			{
				// Line-double each field. Written by output row into pre-sized buffers: appending two rows
				// per field line under- or overshoots at odd Height, while Initialize declares full Height.
				const uint8* const Base = reinterpret_cast<const uint8*>(InVideoFrame.VideoBuffer);
				const uint32 Stride = InVideoFrame.Stride;
				const uint32 Height = InVideoFrame.Height;

				EvenBuffer.SetNumUninitialized(RequiredBufferSize);
				OddBuffer.SetNumUninitialized(RequiredBufferSize);

				const uint32 Field1Parity = (InterlaceFieldOrder == EMediaIOInterlaceFieldOrder::TopFieldFirst) ? 0 : 1;
				const uint32 Field2Parity = 1 - Field1Parity;

				for (uint32 OutY = 0; OutY < Height; ++OutY)
				{
					// Both output rows of a pair come from that pair's single source line, clamped so an
					// odd Height reuses the last real line instead of running off the raster.
					const uint32 Pair = OutY / 2;
					const uint32 Src1 = FMath::Min(Field1Parity + 2 * Pair, Height - 1);
					const uint32 Src2 = FMath::Min(Field2Parity + 2 * Pair, Height - 1);
					FMemory::Memcpy(EvenBuffer.GetData() + OutY * Stride, Base + Src1 * Stride, Stride);
					FMemory::Memcpy(OddBuffer.GetData() + OutY * Stride, Base + Src2 * Stride, Stride);
				}
			}

			// The two samples are the moments each field was captured, so they must be timestamped one
			// FrameRate period apart; sharing an interval leaves the renderer showing only one of them. AJA
			// passes the field rate as FrameRate for interlaced sources (see AjaDeviceProvider.cpp), so
			// AsInterval() is one field period.
			const FTimespan FieldDuration = CVarDeinterlacerStaggerFrames.GetValueOnAnyThread()
				? FTimespan(ETimespan::TicksPerSecond * InVideoFrame.FrameRate.AsInterval())
				: FTimespan::Zero();

			if (TextureSampleEven->Initialize(
				  MoveTemp(EvenBuffer)
				, InVideoFrame.Stride
				, InVideoFrame.Width
				, InVideoFrame.Height
				, InVideoFrame.SampleFormat
				, InVideoFrame.Time
				, InVideoFrame.FrameRate
				, InVideoFrame.Timecode
				, InVideoFrame.SourceColorSettings))
			{
				Samples.Add(TextureSampleEven.ToSharedRef());
			}

			// Each field sample needs its own timecode or timecode-keyed consumers never see the second.
			// Prefer the source's own TimecodeF2 (keeps it consistent with the ancillary stream); otherwise
			// derive it, one tick at FrameRate, the field rate for an interlaced source. Gated on
			// FieldDuration like the time offset.
			TOptional<FTimecode> SecondFieldTimecode = InVideoFrame.Timecode;
			if (FieldDuration.GetTicks() > 0)
			{
				if (InVideoFrame.TimecodeF2.IsSet())
				{
					SecondFieldTimecode = InVideoFrame.TimecodeF2;
				}
				else if (SecondFieldTimecode.IsSet())
				{
					const FFrameNumber NextField = SecondFieldTimecode->ToFrameNumber(InVideoFrame.FrameRate) + 1;
					SecondFieldTimecode = FTimecode::FromFrameNumber(NextField, InVideoFrame.FrameRate, SecondFieldTimecode->bDropFrameFormat);
				}
			}

			// Don't create second sample if first one fails in order to avoid introducing field flipping.
			if (Samples.Num() && TextureSampleOdd->Initialize(
				  MoveTemp(OddBuffer)
				, InVideoFrame.Stride
				, InVideoFrame.Width
				, InVideoFrame.Height
				, InVideoFrame.SampleFormat
				, InVideoFrame.Time + FieldDuration
				, InVideoFrame.FrameRate
				, SecondFieldTimecode
				, InVideoFrame.SourceColorSettings))
			{
				Samples.Add(TextureSampleOdd.ToSharedRef());
			}
		}

		return Samples;
	}

	TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> FBlendDeinterlacer::Deinterlace(const FVideoFrame& InVideoFrame) const
	{
		TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> Samples;

		const int32 RequiredBufferSize = DeinterlacerInternal::GetRequiredBufferSize(InVideoFrame);
		if (RequiredBufferSize == 0)
		{
			return Samples;
		}

		if (const TSharedPtr<FMediaIOCoreTextureSampleBase> TextureSample = AcquireSampleDelegate.Execute())
		{
			// Sized to BufferSize, not the raster: planar formats carry chroma past Stride * Height and the
			// sample declares the full format. Zeroed so bytes past the raster are defined.
			TArray<uint8> OutputBuffer;
			OutputBuffer.AddZeroed(InVideoFrame.BufferSize);

			const uint8* Source = static_cast<const uint8*>(InVideoFrame.VideoBuffer);
			const uint32 Stride = InVideoFrame.Stride;
			const uint32 Height = InVideoFrame.Height;
			// Rows of the temporally-first field, which is not the same thing as the spatially-top field:
			// under BottomFieldFirst the first field is the odd rows.
			const uint32 FirstFieldParity = (InterlaceFieldOrder == EMediaIOInterlaceFieldOrder::TopFieldFirst) ? 0 : 1;

			// Average each first-field line with its adjacent other-field line and emit the averaged row
			// twice, which is "line-double both fields then per-pixel average" in one pass. Falls back to
			// duplicating the first field's line for packings this file cannot average, which is soft rather
			// than corrupt.
			const EMediaTextureSampleFormat SampleFormat = InVideoFrame.SampleFormat;
			const bool bCanAverage = DeinterlacerInternal::CanAverageScanlines(SampleFormat);
			ParallelFor(Height / 2, [&](int32 PairIndex)
			{
				const uint32 FirstY = static_cast<uint32>(PairIndex) * 2 + FirstFieldParity;
				const uint32 OtherY = FirstY ^ 1;

				const uint8* TopLine = Source + (FirstY * Stride);
				const uint8* BotLine = Source + (OtherY * Stride);

				const uint32 OutY0 = static_cast<uint32>(PairIndex) * 2;
				uint8* DestA = OutputBuffer.GetData() + (OutY0 * Stride);
				uint8* DestB = OutputBuffer.GetData() + ((OutY0 + 1) * Stride);

				if (bCanAverage)
				{
					DeinterlacerInternal::AverageScanlines(DestA, TopLine, BotLine, Stride, SampleFormat);
				}
				else
				{
					FMemory::Memcpy(DestA, TopLine, Stride);
				}
				FMemory::Memcpy(DestB, DestA, Stride);
			});

			// The pair loop covers 2 * (Height / 2) rows, so at odd Height the last row would stay zeroed
			// and ship as a black line. Fill it from the last source line.
			if (Height & 1u)
			{
				FMemory::Memcpy(OutputBuffer.GetData() + (Height - 1) * Stride, Source + (Height - 1) * Stride, Stride);
			}

			if (TextureSample->Initialize(
				  MoveTemp(OutputBuffer)
				, InVideoFrame.Stride
				, InVideoFrame.Width
				, InVideoFrame.Height
				, InVideoFrame.SampleFormat
				, InVideoFrame.Time
				, InVideoFrame.FrameRate
				, InVideoFrame.Timecode
				, InVideoFrame.SourceColorSettings))
			{
				Samples.Add(TextureSample.ToSharedRef());
			}
		}

		return Samples;
	}

	TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> FDiscardDeinterlacer::Deinterlace(const FVideoFrame& InVideoFrame) const
	{
		TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> Samples;

		// Reads the same Stride * Height span as the other deinterlacers, so it needs the same guard.
		const int32 RequiredBufferSize = DeinterlacerInternal::GetRequiredBufferSize(InVideoFrame);
		if (RequiredBufferSize == 0)
		{
			return Samples;
		}

		if (const TSharedPtr<FMediaIOCoreTextureSampleBase> TextureSample = AcquireSampleDelegate.Execute())
		{
			// Written by output row into a pre-sized buffer, for the same reasons as bob's line-doubling path.
			const uint8* const Base = reinterpret_cast<const uint8*>(InVideoFrame.VideoBuffer);
			const uint32 Stride = InVideoFrame.Stride;
			const uint32 Height = InVideoFrame.Height;
			const uint32 KeptParity = (InterlaceFieldOrder == EMediaIOInterlaceFieldOrder::TopFieldFirst) ? 0 : 1;

			TArray<uint8> Buffer;
			Buffer.SetNumUninitialized(RequiredBufferSize);

			for (uint32 OutY = 0; OutY < Height; ++OutY)
			{
				const uint32 SrcY = FMath::Min(KeptParity + 2 * (OutY / 2), Height - 1);
				FMemory::Memcpy(Buffer.GetData() + OutY * Stride, Base + SrcY * Stride, Stride);
			}

			if (TextureSample->Initialize(
				  MoveTemp(Buffer)
				, InVideoFrame.Stride
				, InVideoFrame.Width
				, InVideoFrame.Height
				, InVideoFrame.SampleFormat
				, InVideoFrame.Time
				, InVideoFrame.FrameRate
				, InVideoFrame.Timecode
				, InVideoFrame.SourceColorSettings))
			{
				Samples.Add(TextureSample.ToSharedRef());
			}
		}

		return Samples;
	}
}

#undef MEDIAIO_DEINTERLACER_SSE
