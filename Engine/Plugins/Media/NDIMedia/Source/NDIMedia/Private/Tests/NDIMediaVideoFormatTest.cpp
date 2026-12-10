// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/IConsoleManager.h"
#include "MediaIOCoreDeinterlacer.h"
#include "MediaIOCoreEncodeTime.h"
#include "MediaIOCorePlayerBase.h"
#include "MediaIOCoreSamples.h"
#include "MediaPlayerFacade.h"
#include "Tests/NDIMediaTestPlayback.h"

/**
 * Plays every video frame format the NDI player accepts through a UMediaPlayer and a UMediaTexture, with and without
 * Just-In-Time Rendering, as progressive frames with and without Burn Frame Timecode, and as interlaced fields or
 * interleaved frames with each deinterlacer, and reads the texture back.
 */
namespace UE::NDIMedia::VideoFormat::Tests
{
	/** Size of a frame, or of a field, which the player shows at twice the height. */
	constexpr int32 Width = 512;
	constexpr int32 Height = 128;

	/** Field rows that show the bars, the others being black, so the output shows where the field's rows went. */
	constexpr int32 FieldBarRows = 64;

	/** Output row the bars of a field are checked on: field row 32. */
	constexpr int32 FieldBarCheckY = 64;

	/** Column of the white bar, where field rows are checked. */
	constexpr int32 FieldCheckX = 32;

	/** Eight vertical bars, each made of 2-pixel pairs so 4:2:2 chroma never mixes two bars. */
	constexpr int32 BarWidth = 64;

	/** The burned timecode covers this area from the top left corner: 11 characters of 8x11 pixels, drawn 4 times larger. */
	constexpr int32 TimecodeWidth = 352;
	constexpr int32 TimecodeHeight = 44;

	/** Row the bars are checked on, below the timecode. */
	constexpr int32 BarCheckY = 96;

	/** Per channel. Covers 8-bit code rounding, and the sRGB decode some readbacks apply near 1. */
	constexpr float Tolerance = 0.05f;

	/** Alpha of the formats that carry one. */
	constexpr float SourceAlpha = 0.5f;

	/** Value of the unused byte of BGRX and RGBX. Not 0xFF, so the color is checked with an X the runtime might send. */
	constexpr uint8 PaddingByte = 0x40;

	/** 01:02:03:04 at 30 fps, as computed by hand in NDITimecodeTest.cpp. */
	constexpr int64 SourceNDITimecode = 37231333332;
	constexpr uint32 SourceTimecode[4] = { 1, 2, 3, 4 };

	constexpr float TimeoutSeconds = 10.0f;

	/** ScanSwitch: deliveries of each kind in turn, half a second, and a time delay shorter than the samples the player keeps. */
	constexpr int32 ScanSwitchDeliveries = 15;
	constexpr double ScanSwitchTimeDelay = 0.2;

	/** ScanSwitch: the output froze when it shows the same gray this many ticks and this long, about half the time delay. */
	constexpr int32 FrozenTicks = 6;
	constexpr double FrozenSeconds = 0.1;

	/**
	 * BothFieldsShown: alternations watched, and the share of the frames delivered meanwhile that must show both fields.
	 * Not all of them, as the engine does not tick exactly at the field rate. Only checked when the engine ticked at
	 * least BothFieldsMinTicksPerFrame times per frame: slower, as on a busy machine, it cannot show every field.
	 */
	constexpr int32 BothFieldsAlternations = 16;
	constexpr double BothFieldsMinShare = 0.7;
	constexpr double BothFieldsMinTicksPerFrame = 1.8;

	/** 100% bars, so the expected values are the same before and after an sRGB transfer function. */
	const FLinearColor Bars[] =
	{
		FLinearColor(1.0f, 1.0f, 1.0f),
		FLinearColor(1.0f, 1.0f, 0.0f),
		FLinearColor(0.0f, 1.0f, 1.0f),
		FLinearColor(0.0f, 1.0f, 0.0f),
		FLinearColor(1.0f, 0.0f, 1.0f),
		FLinearColor(1.0f, 0.0f, 0.0f),
		FLinearColor(0.0f, 0.0f, 1.0f),
		FLinearColor(0.0f, 0.0f, 0.0f),
	};
	const TCHAR* const BarNames[] = { TEXT("white"), TEXT("yellow"), TEXT("cyan"), TEXT("green"), TEXT("magenta"), TEXT("red"), TEXT("blue"), TEXT("black") };
	static_assert(UE_ARRAY_COUNT(Bars) * BarWidth == Width && UE_ARRAY_COUNT(BarNames) == UE_ARRAY_COUNT(Bars));

	enum class EAlpha
	{
		/** The format has no alpha, so the output is opaque. */
		None,
		/** The format carries alpha. */
		Straight,
		/** The format has an unused byte (X) where alpha would be, so the output alpha is undefined. */
		Unused,
	};

	struct FFormat
	{
		const TCHAR* Name;
		NDIlib_FourCC_video_type_e FourCC;
		EAlpha Alpha;
	};

	/** How the fake source sends the bars, and how the player shows them. */
	enum class EScan
	{
		Progressive,
		/** Fields that both show the bars, shown by Bob. */
		Bob,
		/** Only field 0 shows the bars, and Discard keeps field 0 (top field first). */
		DiscardTopFieldFirst,
		/** Only field 1 shows the bars, and Discard keeps field 1 (bottom field first). */
		DiscardBottomFieldFirst,
		/** Field 0 shows the bars and field 1 is black, blended. */
		Blend,
		/** Field 0 shows the bars and field 1 is black, woven back into a frame with no deinterlacer. */
		Weave,
	};

	enum class ECheck
	{
		/** The output shows the source as the scan should. */
		Picture,
		/** The fields are three field periods apart, as when the runtime drops the fields between them: Blend must not
		    combine them, so no frame appears. */
		NoFrameFromDistantFields,
		/** Both fields of each interleaved frame keep being shown in turn with the engine ticking at the field rate,
		    including with Latest evaluation (JITR), which shows the newest sample. Field 0 shows the bars, field 1 is black. */
		BothFieldsShown,
		/** The source keeps changing between progressive frames and fields, each frame a different gray, shown with a time
		    delay, so the frame rendered is not always of the same kind as the newest one. The output must keep changing. */
		EveryFrameDrawn,
		/** The source is PQ encoded, so its white decodes far above 1: the output must keep it, not clip it. */
		HdrNotClipped,
		/** Interleaved frames arrive as fast as the player asks for them, faster than the source's frame rate, as when they
		    queued up: the samples must keep the order of their times, newest first, which the samples are picked by. With
		    bScanSwitch, the source keeps changing between progressive and interleaved frames, so the order must also hold
		    across the changes. */
		SampleTimesInOrder,
	};

	struct FScan
	{
		const TCHAR* Name;
		EScan Scan;
		bool bBurnIn;
		/** The fields come woven into interleaved frames, as the runtime delivers them for some color formats. */
		bool bInterleaved;
		/** What else the case checks. */
		ECheck Check = ECheck::Picture;
		/** The source keeps changing between progressive frames and fields, or interleaved frames with bInterleaved. */
		bool bScanSwitch = false;
		/** The receiver also captures at the end of each render thread frame, as a timecode provider sharing it does. */
		bool bSharedReceiver = false;
	};

	const FScan Scans[] =
	{
		{ TEXT("NoBurnIn"), EScan::Progressive, false, false },
		// Only drawn into progressive frames.
		{ TEXT("BurnIn"), EScan::Progressive, true, false },
		{ TEXT("Bob"), EScan::Bob, false, false },
		{ TEXT("DiscardTFF"), EScan::DiscardTopFieldFirst, false, false },
		{ TEXT("DiscardBFF"), EScan::DiscardBottomFieldFirst, false, false },
		{ TEXT("Blend"), EScan::Blend, false, false },
		{ TEXT("Weave"), EScan::Weave, false, false },
		{ TEXT("InterleavedBob"), EScan::Bob, false, true },
		{ TEXT("InterleavedDiscardTFF"), EScan::DiscardTopFieldFirst, false, true },
		{ TEXT("InterleavedDiscardBFF"), EScan::DiscardBottomFieldFirst, false, true },
		{ TEXT("InterleavedBlend"), EScan::Blend, false, true },
		{ TEXT("InterleavedWeave"), EScan::Weave, false, true },
		{ TEXT("BlendDistantFields"), EScan::Blend, false, false, ECheck::NoFrameFromDistantFields },
		{ TEXT("InterleavedBobLatest"), EScan::Bob, false, true, ECheck::BothFieldsShown },
		{ TEXT("InterleavedBobLatestSharedReceiver"), EScan::Bob, false, true, ECheck::BothFieldsShown, false, true },
		{ TEXT("ScanSwitch"), EScan::Bob, false, false, ECheck::EveryFrameDrawn },
		{ TEXT("HdrProgressive"), EScan::Progressive, false, false, ECheck::HdrNotClipped },
		{ TEXT("HdrBob"), EScan::Bob, false, false, ECheck::HdrNotClipped },
		{ TEXT("InterleavedBobBurst"), EScan::Bob, false, true, ECheck::SampleTimesInOrder },
		{ TEXT("InterleavedScanSwitchBurst"), EScan::Bob, false, true, ECheck::SampleTimesInOrder, true },
	};

	/** Every FourCC FNDIMediaTextureSample::Initialize accepts. */
	const FFormat Formats[] =
	{
		{ TEXT("UYVY"), NDIlib_FourCC_video_type_UYVY, EAlpha::None },
		{ TEXT("UYVA"), NDIlib_FourCC_video_type_UYVA, EAlpha::Straight },
		{ TEXT("BGRA"), NDIlib_FourCC_video_type_BGRA, EAlpha::Straight },
		{ TEXT("BGRX"), NDIlib_FourCC_video_type_BGRX, EAlpha::Unused },
		{ TEXT("RGBA"), NDIlib_FourCC_video_type_RGBA, EAlpha::Straight },
		{ TEXT("RGBX"), NDIlib_FourCC_video_type_RGBX, EAlpha::Unused },
		{ TEXT("P216"), NDIlib_FourCC_video_type_P216, EAlpha::None },
		{ TEXT("PA16"), NDIlib_FourCC_video_type_PA16, EAlpha::Straight },
	};

	const FLinearColor& GetBar(int32 InX)
	{
		return Bars[InX / BarWidth];
	}

	/** The bars on rows above InBarRows, black below. */
	const FLinearColor& GetColor(int32 InX, int32 InY, int32 InBarRows)
	{
		return InY < InBarRows ? GetBar(InX) : FLinearColor::Black;
	}

	/** Rec. 709 Y'PbPr, with Y' in [0, 1] and Pb, Pr in [-0.5, 0.5]. */
	FVector3f ToYPbPr(const FLinearColor& InColor)
	{
		const float Y = 0.2126f * InColor.R + 0.7152f * InColor.G + 0.0722f * InColor.B;
		return FVector3f(Y, (InColor.B - Y) / 1.8556f, (InColor.R - Y) / 1.5748f);
	}

	/** Narrow-range 8-bit codes: luma 16-235, chroma 16-240. */
	uint8 ToLuma8(float InY) { return static_cast<uint8>(FMath::RoundToInt(16.0f + 219.0f * InY)); }
	uint8 ToChroma8(float InC) { return static_cast<uint8>(FMath::RoundToInt(128.0f + 224.0f * InC)); }

	/** Narrow-range 10-bit codes in the high bits of 16-bit samples, as NDI P216 and PA16. */
	uint16 ToLuma16(float InY) { return static_cast<uint16>(FMath::RoundToInt(64.0f + 876.0f * InY) << 6); }
	uint16 ToChroma16(float InC) { return static_cast<uint16>(FMath::RoundToInt(512.0f + 896.0f * InC) << 6); }

	uint8 ToByte(float InValue) { return static_cast<uint8>(FMath::RoundToInt(255.0f * InValue)); }

	/** Builds a picture of InColor(X, Y), InHeight rows high, in the given format, laid out as the NDI runtime delivers it. */
	TArray<uint8> BuildFrame(const FFormat& InFormat, int32 InHeight, TFunctionRef<const FLinearColor&(int32, int32)> InColor, int32& OutStride)
	{
		TArray<uint8> Frame;

		switch (InFormat.FourCC)
		{
		case NDIlib_FourCC_video_type_BGRA:
		case NDIlib_FourCC_video_type_BGRX:
		case NDIlib_FourCC_video_type_RGBA:
		case NDIlib_FourCC_video_type_RGBX:
		{
			const bool bBgr = InFormat.FourCC == NDIlib_FourCC_video_type_BGRA || InFormat.FourCC == NDIlib_FourCC_video_type_BGRX;
			const uint8 Alpha = InFormat.Alpha == EAlpha::Straight ? ToByte(SourceAlpha) : PaddingByte;
			OutStride = Width * 4;
			Frame.SetNumUninitialized(OutStride * InHeight);
			for (int32 Y = 0; Y < InHeight; ++Y)
			{
				for (int32 X = 0; X < Width; ++X)
				{
					const FLinearColor& Color = InColor(X, Y);
					uint8* Pixel = Frame.GetData() + Y * OutStride + X * 4;
					Pixel[0] = ToByte(bBgr ? Color.B : Color.R);
					Pixel[1] = ToByte(Color.G);
					Pixel[2] = ToByte(bBgr ? Color.R : Color.B);
					Pixel[3] = Alpha;
				}
			}
			break;
		}

		case NDIlib_FourCC_video_type_UYVY:
		case NDIlib_FourCC_video_type_UYVA:
		{
			// A UYVY plane, followed for UYVA by an 8-bit alpha plane with a pitch of the width.
			OutStride = Width * 2;
			const bool bAlphaPlane = InFormat.FourCC == NDIlib_FourCC_video_type_UYVA;
			Frame.SetNumUninitialized(OutStride * InHeight + (bAlphaPlane ? Width * InHeight : 0));
			for (int32 Y = 0; Y < InHeight; ++Y)
			{
				for (int32 X = 0; X < Width; X += 2)
				{
					const FVector3f YPbPr = ToYPbPr(InColor(X, Y));
					uint8* Pair = Frame.GetData() + Y * OutStride + X * 2;
					Pair[0] = ToChroma8(YPbPr.Y);
					Pair[1] = ToLuma8(YPbPr.X);
					Pair[2] = ToChroma8(YPbPr.Z);
					Pair[3] = ToLuma8(YPbPr.X);
				}
			}
			if (bAlphaPlane)
			{
				FMemory::Memset(Frame.GetData() + OutStride * InHeight, ToByte(SourceAlpha), Width * InHeight);
			}
			break;
		}

		case NDIlib_FourCC_video_type_P216:
		case NDIlib_FourCC_video_type_PA16:
		{
			// A Y plane, an interleaved CbCr plane and, for PA16, a 16-bit alpha plane, all with the same pitch.
			OutStride = Width * sizeof(uint16);
			const bool bAlphaPlane = InFormat.FourCC == NDIlib_FourCC_video_type_PA16;
			const int32 NumPlanes = bAlphaPlane ? 3 : 2;
			Frame.SetNumUninitialized(OutStride * InHeight * NumPlanes);
			uint16* const Luma = reinterpret_cast<uint16*>(Frame.GetData());
			uint16* const Chroma = Luma + Width * InHeight;
			for (int32 Y = 0; Y < InHeight; ++Y)
			{
				for (int32 X = 0; X < Width; X += 2)
				{
					const FVector3f YPbPr = ToYPbPr(InColor(X, Y));
					Luma[Y * Width + X] = ToLuma16(YPbPr.X);
					Luma[Y * Width + X + 1] = ToLuma16(YPbPr.X);
					Chroma[Y * Width + X] = ToChroma16(YPbPr.Y);
					Chroma[Y * Width + X + 1] = ToChroma16(YPbPr.Z);
				}
			}
			if (bAlphaPlane)
			{
				uint16* const Alpha = Chroma + Width * InHeight;
				for (int32 Index = 0; Index < Width * InHeight; ++Index)
				{
					Alpha[Index] = static_cast<uint16>(FMath::RoundToInt(65535.0f * SourceAlpha));
				}
			}
			break;
		}

		default:
			checkNoEntry();
			break;
		}

		return Frame;
	}

	bool IsNear(const FLinearColor& InActual, const FLinearColor& InExpected, bool bInCheckAlpha)
	{
		// Clamped, so codes outside the nominal range, such as the UYVY burn-in's black at code 0, count as black.
		auto Near = [](float InValue, float InExpectedValue)
		{
			return FMath::Abs(FMath::Clamp(InValue, 0.0f, 1.0f) - InExpectedValue) <= Tolerance;
		};
		return Near(InActual.R, InExpected.R) && Near(InActual.G, InExpected.G) && Near(InActual.B, InExpected.B)
			&& (!bInCheckAlpha || Near(InActual.A, InExpected.A));
	}

	/** Returns a description of every way the output differs from the source, or nothing if it matches. */
	TArray<FString> CheckOutput(const FFormat& InFormat, EScan InScan, bool bInBurnIn, const TArray<uint32>& InTimecodeReference, const TArray<FLinearColor>& InPixels, const FIntPoint& InSize)
	{
		TArray<FString> Failures;

		// Fields, and frames woven from them, are shown at twice the height of a field.
		const int32 OutputHeight = InScan == EScan::Progressive ? Height : 2 * Height;
		if (InSize != FIntPoint(Width, OutputHeight) || InPixels.Num() != Width * OutputHeight)
		{
			Failures.Add(FString::Printf(TEXT("The output is %dx%d instead of %dx%d."), InSize.X, InSize.Y, Width, OutputHeight));
			return Failures;
		}

		const float ExpectedAlpha = InFormat.Alpha == EAlpha::Straight ? SourceAlpha : 1.0f;
		const bool bCheckAlpha = InFormat.Alpha != EAlpha::Unused;
		const FLinearColor White(1.0f, 1.0f, 1.0f, ExpectedAlpha);
		const FLinearColor Black(0.0f, 0.0f, 0.0f, ExpectedAlpha);

		auto CheckPixel = [&InPixels, &Failures](const FString& InWhat, int32 InX, int32 InY, const FLinearColor& InExpected, bool bInCheckAlpha)
		{
			const FLinearColor& Actual = InPixels[InY * Width + InX];
			if (!IsNear(Actual, InExpected, bInCheckAlpha))
			{
				Failures.Add(FString::Printf(TEXT("%s at (%d, %d) is %s instead of %s%s."), *InWhat, InX, InY, *Actual.ToString(), *InExpected.ToString(),
					bInCheckAlpha ? TEXT("") : TEXT(" (alpha not checked)")));
			}
		};

		const int32 BarY = InScan == EScan::Progressive ? BarCheckY : FieldBarCheckY;

		// Between white and black, as a row interpolated or filtered from both is.
		auto CheckGrey = [&InPixels, &Failures, ExpectedAlpha, bCheckAlpha](const FString& InWhat, int32 InX, int32 InY)
		{
			const FLinearColor& Actual = InPixels[InY * Width + InX];
			const bool bGrey = Actual.R > 0.1f && Actual.R < 0.9f && Actual.G > 0.1f && Actual.G < 0.9f && Actual.B > 0.1f && Actual.B < 0.9f;
			if (!bGrey || (bCheckAlpha && FMath::Abs(Actual.A - ExpectedAlpha) > Tolerance))
			{
				Failures.Add(FString::Printf(TEXT("%s at (%d, %d) is %s instead of grey with alpha %f."), *InWhat, InX, InY, *Actual.ToString(), ExpectedAlpha));
			}
		};

		if (InScan == EScan::Blend)
		{
			// Field 0's bars filtered with field 1's black: the white bar is grey on every row, field 0's and field 1's, and
			// the black bar stays black.
			CheckGrey(TEXT("The white bar on a field 0 row"), FieldCheckX, BarY);
			CheckGrey(TEXT("The white bar on a field 1 row"), FieldCheckX, BarY + 1);
			CheckPixel(TEXT("The black bar"), 7 * BarWidth + BarWidth / 2, BarY, Black, bCheckAlpha);
			return Failures;
		}

		for (int32 Bar = 0; Bar < static_cast<int32>(UE_ARRAY_COUNT(Bars)); ++Bar)
		{
			FLinearColor Expected = Bars[Bar];
			Expected.A = ExpectedAlpha;
			CheckPixel(FString::Printf(TEXT("The %s bar"), BarNames[Bar]), Bar * BarWidth + BarWidth / 2, BarY, Expected, bCheckAlpha);
		}

		// Where each field's rows went. Its last bar row is field row 63 and its first black row field row 64.
		switch (InScan)
		{
		case EScan::DiscardTopFieldFirst:
			// Field 0 is on the even rows: output rows 126 and 128, with row 127 interpolated between them.
			CheckPixel(TEXT("Field 0's last bar row"), FieldCheckX, 2 * FieldBarRows - 2, White, bCheckAlpha);
			CheckGrey(TEXT("The row interpolated between field 0's last bar row and first black row"), FieldCheckX, 2 * FieldBarRows - 1);
			CheckPixel(TEXT("Field 0's first black row"), FieldCheckX, 2 * FieldBarRows, Black, bCheckAlpha);
			break;

		case EScan::DiscardBottomFieldFirst:
			// Field 1 is on the odd rows: output rows 127 and 129, with row 128 interpolated between them. With field 1 on
			// the even rows, row 128 would be black.
			CheckPixel(TEXT("Field 1's last bar row"), FieldCheckX, 2 * FieldBarRows - 1, White, bCheckAlpha);
			CheckGrey(TEXT("The row interpolated between field 1's last bar row and first black row"), FieldCheckX, 2 * FieldBarRows);
			CheckPixel(TEXT("Field 1's first black row"), FieldCheckX, 2 * FieldBarRows + 1, Black, bCheckAlpha);
			break;

		case EScan::Weave:
			// Field 1, black, is on the odd rows.
			CheckPixel(TEXT("Field 1's row"), FieldCheckX, BarY + 1, Black, bCheckAlpha);
			break;

		default:
			break;
		}

		FLinearColor BarUnderTimecode = GetBar(100);
		BarUnderTimecode.A = ExpectedAlpha;

		if (bInBurnIn)
		{
			// The last pair of columns is left out: a chroma filter may mix it with the bar to the right of the timecode.
			constexpr int32 CheckedWidth = TimecodeWidth - 4;
			int32 NumMismatches = 0;
			FString FirstMismatch;
			for (int32 Y = 0; Y < TimecodeHeight; ++Y)
			{
				for (int32 X = 0; X < CheckedWidth; ++X)
				{
					const bool bWhite = InTimecodeReference[Y * Width + X] == FColor::White.ToPackedARGB();
					const FLinearColor Expected = bWhite ? FLinearColor::White : FLinearColor::Black;
					const FLinearColor& Actual = InPixels[Y * Width + X];

					// Alpha is left as the source has it, except for the 8-bit RGB formats, so it is not checked here.
					if (!IsNear(Actual, Expected, false))
					{
						if (NumMismatches++ == 0)
						{
							FirstMismatch = FString::Printf(TEXT("(%d, %d) is %s instead of %s"), X, Y, *Actual.ToString(), *Expected.ToString());
						}
					}
				}
			}

			if (NumMismatches > 0)
			{
				Failures.Add(FString::Printf(TEXT("%d of %d timecode pixels differ from the reference drawn in BGRA. First: %s."), NumMismatches, CheckedWidth * TimecodeHeight, *FirstMismatch));
			}

			FLinearColor BarRightOfTimecode = GetBar(TimecodeWidth + 8);
			BarRightOfTimecode.A = ExpectedAlpha;
			CheckPixel(TEXT("The bar right of the timecode"), TimecodeWidth + 8, TimecodeHeight / 2, BarRightOfTimecode, bCheckAlpha);
			CheckPixel(TEXT("The bar below the timecode"), 100, TimecodeHeight + 4, BarUnderTimecode, bCheckAlpha);
		}
		else
		{
			CheckPixel(TEXT("The bar where the timecode would be"), 100, TimecodeHeight / 2, BarUnderTimecode, bCheckAlpha);
		}

		return Failures;
	}

	const FFormat* FindFormat(const FString& InName)
	{
		for (const FFormat& Format : Formats)
		{
			if (InName == Format.Name)
			{
				return &Format;
			}
		}
		return nullptr;
	}

	const FScan* FindScan(const FString& InName)
	{
		for (const FScan& Scan : Scans)
		{
			if (InName == Scan.Name)
			{
				return &Scan;
			}
		}
		return nullptr;
	}
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FNDIMediaVideoFormatTest, "System.Plugins.NDIMedia.Player.VideoFormat", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

void FNDIMediaVideoFormatTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	using namespace UE::NDIMedia::VideoFormat::Tests;

	for (const FFormat& Format : Formats)
	{
		for (const TCHAR* Rendering : { TEXT("JITR"), TEXT("NoJITR") })
		{
			for (const FScan& Scan : Scans)
			{
				const FString Name = FString::Printf(TEXT("%s.%s.%s"), Format.Name, Rendering, Scan.Name);
				OutBeautifiedNames.Add(Name);
				OutTestCommands.Add(Name);
			}
		}
	}
}

bool FNDIMediaVideoFormatTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::Tests;
	using namespace UE::NDIMedia::VideoFormat::Tests;

	TArray<FString> Parts;
	Parameters.ParseIntoArray(Parts, TEXT("."));
	const FFormat* Format = Parts.Num() == 3 ? FindFormat(Parts[0]) : nullptr;
	const FScan* Scan = Parts.Num() == 3 ? FindScan(Parts[2]) : nullptr;
	if (!Format || !Scan)
	{
		AddError(FString::Printf(TEXT("Test parameters '%s' do not name a format and a scan."), *Parameters));
		return false;
	}
	const bool bJustInTimeRendering = Parts[1] == TEXT("JITR");
	const bool bBurnIn = Scan->bBurnIn;
	const EScan ScanType = Scan->Scan;

	// The fake source sends 30 frames per second, 60 fields, in 100 ns units.
	constexpr int64 FieldTicks = ETimespan::TicksPerSecond / 60;

	const TSharedRef<FPlayback> Playback = MakeShared<FPlayback>();
	FFakeSource& Source = Playback->Source;
	TArray<TArray<uint8>> Frames;
	if (Scan->Check == ECheck::EveryFrameDrawn || Scan->bScanSwitch)
	{
		// Grays far enough apart to tell after any transfer function: three progressive frames, then three fields (or
		// interleaved frames).
		static const FLinearColor Grays[] =
		{
			FLinearColor(0.3f, 0.3f, 0.3f), FLinearColor(0.4f, 0.4f, 0.4f), FLinearColor(0.5f, 0.5f, 0.5f),
			FLinearColor(0.6f, 0.6f, 0.6f), FLinearColor(0.7f, 0.7f, 0.7f), FLinearColor(0.8f, 0.8f, 0.8f),
		};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Grays); ++Index)
		{
			const FLinearColor& Gray = Grays[Index];
			const bool bField = Index >= 3;
			const int32 FrameHeight = bField && !Scan->bInterleaved ? Height : 2 * Height;
			(bField ? Source.FieldFrames : Frames).Add(BuildFrame(*Format, FrameHeight, [&Gray](int32, int32) -> const FLinearColor& { return Gray; }, Source.Stride));
		}
		Source.ScanSwitchDeliveries = ScanSwitchDeliveries;
		Source.bInterleaved = Scan->bInterleaved;
		if (Scan->Check == ECheck::SampleTimesInOrder)
		{
			// The second field of an interleaved frame is stamped half a field after the frame arrives: at 5 fps, 100 ms,
			// so the frame after it always arrives sooner, including the first progressive frame after a change.
			Source.FrameRate = 5;
		}
		Source.TimecodeStep = 2 * FieldTicks;
	}
	else if (ScanType == EScan::Progressive)
	{
		Frames.Add(BuildFrame(*Format, Height, [](int32 InX, int32 InY) -> const FLinearColor& { return GetColor(InX, InY, Height); }, Source.Stride));
	}
	else
	{
		const int32 Field0BarRows = ScanType != EScan::DiscardBottomFieldFirst ? FieldBarRows : 0;
		const int32 Field1BarRows = (ScanType == EScan::Bob && Scan->Check != ECheck::BothFieldsShown) || ScanType == EScan::DiscardBottomFieldFirst ? FieldBarRows : 0;
		if (Scan->bInterleaved)
		{
			// One frame, field 0 on the even lines and field 1 on the odd lines.
			Frames.Add(BuildFrame(*Format, 2 * Height, [Field0BarRows, Field1BarRows](int32 InX, int32 InY) -> const FLinearColor&
			{
				return GetColor(InX, InY / 2, (InY & 1) ? Field1BarRows : Field0BarRows);
			}, Source.Stride));
			Source.bInterleaved = true;
			Source.TimecodeStep = 2 * FieldTicks;
		}
		else
		{
			// The fake source sends the first frame as field 0 and the second as field 1.
			Frames.Add(BuildFrame(*Format, Height, [Field0BarRows](int32 InX, int32 InY) -> const FLinearColor& { return GetColor(InX, InY, Field0BarRows); }, Source.Stride));
			Frames.Add(BuildFrame(*Format, Height, [Field1BarRows](int32 InX, int32 InY) -> const FLinearColor& { return GetColor(InX, InY, Field1BarRows); }, Source.Stride));
			Source.bFields = true;
			Source.TimecodeStep = Scan->Check == ECheck::NoFrameFromDistantFields ? 3 * FieldTicks : FieldTicks;
		}
	}
	if (Scan->Check == ECheck::SampleTimesInOrder)
	{
		Source.FrameInterval = 0.0;
	}
	if (Scan->Check == ECheck::BothFieldsShown || Scan->Check == ECheck::EveryFrameDrawn)
	{
		// Frames at the frame rate, so each field stays the latest sample for a while.
		Source.FrameInterval = 1.0 / 30.0;
	}
	Source.SetFrames(MoveTemp(Frames));
	Source.FourCC = Format->FourCC;
	Source.Width = Width;
	Source.Height = Scan->bInterleaved && !Scan->bScanSwitch ? 2 * Height : Height;
	Source.NDITimecode = SourceNDITimecode;
	if (Scan->bSharedReceiver)
	{
		Playback->ReceiverCaptureMode = FNDIStreamReceiver::ECaptureMode::OnEndFrameRT;
	}

	const ECheck Check = Scan->Check;
	const EOpenResult OpenResult = OpenFakeSource(*this, *Playback, [bJustInTimeRendering, bBurnIn, ScanType, Check](UNDIMediaSource& InMediaSource)
	{
		// Latest evaluation exists with Just-In-Time Rendering only.
		if (Check == ECheck::BothFieldsShown && bJustInTimeRendering)
		{
			InMediaSource.EvaluationType = EMediaIOSampleEvaluationType::Latest;
		}
		// A time delay keeps samples queued, with and without Just-In-Time Rendering.
		if (Check == ECheck::EveryFrameDrawn || Check == ECheck::SampleTimesInOrder)
		{
			InMediaSource.TimeDelay = ScanSwitchTimeDelay;
		}
		if (Check == ECheck::HdrNotClipped)
		{
			InMediaSource.SourceColorSettings.EncodingOverride = EMediaSourceEncoding::MSE_ST2084;
		}
		InMediaSource.bRenderJIT = bJustInTimeRendering;
		InMediaSource.bEncodeTimecodeInTexel = bBurnIn;

		switch (ScanType)
		{
		case EScan::Bob:
			InMediaSource.Deinterlacer = NewObject<UBobDeinterlacer>(&InMediaSource);
			break;
		case EScan::DiscardTopFieldFirst:
		case EScan::DiscardBottomFieldFirst:
			InMediaSource.Deinterlacer = NewObject<UDiscardDeinterlacer>(&InMediaSource);
			InMediaSource.InterlaceFieldOrder = ScanType == EScan::DiscardTopFieldFirst ? EMediaIOInterlaceFieldOrder::TopFieldFirst : EMediaIOInterlaceFieldOrder::BottomFieldFirst;
			break;
		case EScan::Blend:
			InMediaSource.Deinterlacer = NewObject<UBlendDeinterlacer>(&InMediaSource);
			break;
		case EScan::Weave:
			InMediaSource.Deinterlacer = nullptr;
			break;
		default:
			break;
		}
	});
	if (OpenResult != EOpenResult::Opened)
	{
		return OpenResult == EOpenResult::Skipped;
	}

	// The timecode as FMediaIOCoreEncodeTime draws it in the simplest format, to compare every format against.
	TArray<uint32> TimecodeReference;
	TimecodeReference.Init(0, Width * Height);
	FMediaIOCoreEncodeTime(EMediaIOCoreEncodePixelFormat::CharBGRA, TimecodeReference.GetData(), Width * 4, Width, Height)
		.Render(SourceTimecode[0], SourceTimecode[1], SourceTimecode[2], SourceTimecode[3]);

	if (Check == ECheck::SampleTimesInOrder)
	{
		struct FOrder
		{
			double StartSeconds = 0.0;
			float PreviousMaxFPS = 0.0f;
			int32 Checks = 0;
			FString Failure;
		};
		const TSharedRef<FOrder> Order = MakeShared<FOrder>();
		Order->StartSeconds = FPlatformTime::Seconds();

		// Uncapped, so that the engine ticks faster than the 30 fps source when it receives the frames itself.
		IConsoleVariable* MaxFPS = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"));
		if (MaxFPS)
		{
			Order->PreviousMaxFPS = MaxFPS->GetFloat();
			MaxFPS->Set(0.0f, ECVF_SetByCode);
		}
		ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
			[Playback, Order]()
			{
				const TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> Player = Playback->MediaPlayer->GetPlayerFacade()->GetPlayer();
				if (Player)
				{
					const TArray<TSharedPtr<IMediaTextureSample, ESPMode::ThreadSafe>> Samples = static_cast<const FMediaIOCorePlayerBase*>(Player.Get())->GetSamples().GetVideoSamples();
					for (int32 Index = 1; Index < Samples.Num(); ++Index)
					{
						if (Samples[Index - 1] && Samples[Index] && Samples[Index - 1]->GetTime().Time < Samples[Index]->GetTime().Time)
						{
							Order->Failure = FString::Printf(TEXT("Sample %d is newer than sample %d, which was queued after it (%s < %s)."), Index, Index - 1,
								*Samples[Index - 1]->GetTime().Time.ToString(), *Samples[Index]->GetTime().Time.ToString());
							return true;
						}
					}
					Order->Checks += Samples.Num() > 1 ? 1 : 0;
				}
				return FPlatformTime::Seconds() - Order->StartSeconds > 2.0;
			},
			[](){ return true; },
			TimeoutSeconds));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Order, MaxFPS]()
		{
			if (MaxFPS)
			{
				MaxFPS->Set(Order->PreviousMaxFPS, ECVF_SetByCode);
			}
			if (!Order->Failure.IsEmpty())
			{
				AddError(Order->Failure);
			}
			else if (Order->Checks == 0)
			{
				AddError(TEXT("The player never held two samples to compare."));
			}
			else
			{
				AddInfo(FString::Printf(TEXT("%d ticks checked."), Order->Checks));
			}
			return true;
		}));
		return true;
	}

	if (Check == ECheck::HdrNotClipped)
	{
		// The first pictures too: they come from samples the player has not used before.
		const TSharedRef<int32> Pictures = MakeShared<int32>(0);
		const TSharedRef<int64> LastCountedDelivery = MakeShared<int64>(0);
		Playback->Failures = { FString(TEXT("The media texture has no output.")) };
		ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
			[Playback, Pictures, LastCountedDelivery]()
			{
				TArray<FLinearColor> Pixels;
				FIntPoint Size = FIntPoint::ZeroValue;
				if (ReadBack(Playback->MediaTexture.Get(), Pixels, Size) && Size.X == Width && Size.Y > FieldBarCheckY)
				{
					// Full code values decode to many times the reference white. Black is the texture before any picture.
					const float White = Pixels[FieldBarCheckY * Width + FieldCheckX].R;
					if (White > 0.05f)
					{
						if (White <= 1.5f)
						{
							Playback->Failures = { FString::Printf(TEXT("Picture %d: the white bar reads %.3f, clipped to the SDR range."), *Pictures, White) };
							return true;
						}
						Playback->Failures.Reset();
						// The engine ticks faster than the source: count each delivered picture once.
						const int64 Deliveries = Playback->Source.GetDeliveries();
						if (Deliveries != *LastCountedDelivery)
						{
							*LastCountedDelivery = Deliveries;
							++*Pictures;
						}
					}
				}
				return *Pictures >= 10;
			},
			[Playback, Pictures]()
			{
				if (Playback->Failures.IsEmpty())
				{
					Playback->Failures = { FString::Printf(TEXT("Only %d pictures in time."), *Pictures) };
				}
				return true;
			},
			TimeoutSeconds));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Playback]()
		{
			for (const FString& Failure : Playback->Failures)
			{
				AddError(Failure);
			}
			return true;
		}));
		return true;
	}

	if (Check != ECheck::Picture)
	{
		struct FObserved
		{
			double StartSeconds = 0.0;
			bool bField0 = false;
			bool bField1 = false;
			bool bFrame = false;
			/** Times field 1 was shown after field 0, and the frames delivered between the first time and the last. */
			int32 Alternations = 0;
			int64 FirstAlternationDelivery = 0;
			int64 AlternationDeliveries = 0;
			/** Ticks that showed a picture, and those between the first alternation and the last. */
			int32 Ticks = 0;
			int32 FirstAlternationTick = 0;
			int32 AlternationTicks = 0;
			int32 LastField = INDEX_NONE;
			float PreviousMaxFPS = 0.0f;
			/** The gray shown, since when and for how many ticks, and whether it stayed long enough to be a frozen output. */
			float Gray = 0.0f;
			double GraySince = 0.0;
			int32 GrayTicks = 0;
			bool bFroze = false;
			double LastTickSeconds = 0.0;
			double WatchFromSeconds = 0.0;
		};
		const TSharedRef<FObserved> Observed = MakeShared<FObserved>();
		Observed->StartSeconds = FPlatformTime::Seconds();

		// The engine ticks at the field rate of the 30 fps source, as Bob needs to show every field.
		IConsoleVariable* MaxFPS = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"));
		if ((Check == ECheck::BothFieldsShown || Check == ECheck::EveryFrameDrawn) && MaxFPS)
		{
			Observed->PreviousMaxFPS = MaxFPS->GetFloat();
			MaxFPS->Set(60.0f, ECVF_SetByCode);
		}
		ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
			[Playback, Check, Observed]()
			{
				TArray<FLinearColor> Pixels;
				FIntPoint Size = FIntPoint::ZeroValue;
				const bool bFrame = ReadBack(Playback->MediaTexture.Get(), Pixels, Size) && Size == FIntPoint(Width, 2 * Height);
				Observed->bFrame |= bFrame;
				if (bFrame && Check == ECheck::EveryFrameDrawn)
				{
					const float Gray = Pixels[FieldBarCheckY * Width + FieldCheckX].R;
					const double Now = FPlatformTime::Seconds();
					// The first frame after a long tick is the closest to the time shown until the time delay has passed, as at the
					// start, so the output is watched from the first switch, and not right after a long tick.
					if (Now - Observed->LastTickSeconds > FrozenSeconds)
					{
						Observed->WatchFromSeconds = Now + ScanSwitchTimeDelay;
					}
					Observed->LastTickSeconds = Now;
					const bool bWatching = Playback->Source.GetDeliveries() > ScanSwitchDeliveries && Now >= Observed->WatchFromSeconds;
					if (bWatching && Observed->GrayTicks > 0 && FMath::Abs(Gray - Observed->Gray) < 0.02f)
					{
						++Observed->GrayTicks;
						Observed->bFroze |= Observed->GrayTicks >= FrozenTicks && Now - Observed->GraySince >= FrozenSeconds;
					}
					else
					{
						Observed->Gray = Gray;
						Observed->GraySince = Now;
						Observed->GrayTicks = 1;
					}
				}
				else if (bFrame)
				{
					const float Value = Pixels[FieldBarCheckY * Width + FieldCheckX].R;
					const int32 Field = Value > 0.9f ? 0 : Value < 0.1f ? 1 : INDEX_NONE;
					Observed->bField0 |= Field == 0;
					Observed->bField1 |= Field == 1;
					++Observed->Ticks;
					if (Field == 1 && Observed->LastField == 0)
					{
						const int64 Deliveries = Playback->Source.GetDeliveries();
						if (Observed->Alternations++ == 0)
						{
							Observed->FirstAlternationDelivery = Deliveries;
							Observed->FirstAlternationTick = Observed->Ticks;
						}
						Observed->AlternationDeliveries = Deliveries - Observed->FirstAlternationDelivery;
						Observed->AlternationTicks = Observed->Ticks - Observed->FirstAlternationTick;
					}
					if (Field != INDEX_NONE)
					{
						Observed->LastField = Field;
					}
				}

				if (Check == ECheck::BothFieldsShown)
				{
					return Observed->Alternations >= BothFieldsAlternations;
				}

				// Each kind of frame twice, and the time delay after the last change.
				if (Check == ECheck::EveryFrameDrawn)
				{
					return Observed->bFroze || Playback->Source.GetDeliveries() >= 5 * ScanSwitchDeliveries;
				}

				// No frame may appear: watch for a while.
				return Observed->bFrame || FPlatformTime::Seconds() - Observed->StartSeconds > 2.0;
			},
			[this, Check, Observed]()
			{
				if (Check == ECheck::EveryFrameDrawn)
				{
					AddError(TEXT("The source did not switch between progressive frames and fields in time."));
					return true;
				}
				AddError(FString::Printf(TEXT("The fields did not keep alternating: field 0 %s, field 1 %s, %d alternations."),
					Observed->bField0 ? TEXT("shown") : TEXT("not shown"), Observed->bField1 ? TEXT("shown") : TEXT("not shown"), Observed->Alternations));
				return true;
			},
			TimeoutSeconds));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Check, Observed, MaxFPS]()
		{
			if ((Check == ECheck::BothFieldsShown || Check == ECheck::EveryFrameDrawn) && MaxFPS)
			{
				MaxFPS->Set(Observed->PreviousMaxFPS, ECVF_SetByCode);
			}
			if (Check == ECheck::EveryFrameDrawn && (Observed->bFroze || !Observed->bFrame))
			{
				AddError(Observed->bFroze
					? FString::Printf(TEXT("The output froze for %d ticks while the source switched between progressive frames and fields."), Observed->GrayTicks)
					: FString(TEXT("The media texture has no output.")));
			}
			if (Check == ECheck::NoFrameFromDistantFields && Observed->bFrame)
			{
				AddError(TEXT("Blend combined two fields three field periods apart, which belong to different frames."));
			}
			if (Check == ECheck::BothFieldsShown && Observed->Alternations >= BothFieldsAlternations)
			{
				// Each alternation after the first one completes a frame shown with both fields.
				const int64 Frames = FMath::Max<int64>(Observed->AlternationDeliveries, 1);
				const double Share = static_cast<double>(Observed->Alternations - 1) / Frames;
				const double TicksPerFrame = static_cast<double>(Observed->AlternationTicks) / Frames;
				AddInfo(FString::Printf(TEXT("%d of %lld frames showed both fields, in %d ticks."), Observed->Alternations - 1, Observed->AlternationDeliveries, Observed->AlternationTicks));
				if (TicksPerFrame < BothFieldsMinTicksPerFrame)
				{
					AddInfo(FString::Printf(TEXT("The engine ticked %.1f times per frame, too slowly to show every field: the share is not checked."), TicksPerFrame));
				}
				else if (Share < BothFieldsMinShare)
				{
					AddError(FString::Printf(TEXT("Only %d of %lld frames showed both fields: the first field of the others was never shown."), Observed->Alternations - 1, Observed->AlternationDeliveries));
				}
			}
			return true;
		}));
		return true;
	}

	// Frames take a few engine ticks to reach the texture, so the output is checked until it matches or the time runs out.
	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[Playback, Format, ScanType, bBurnIn, TimecodeReference]()
		{
			TArray<FLinearColor> Pixels;
			FIntPoint Size = FIntPoint::ZeroValue;
			if (!ReadBack(Playback->MediaTexture.Get(), Pixels, Size))
			{
				Playback->Failures = { FString(TEXT("The media texture has no output.")) };
				return false;
			}

			Playback->Failures = CheckOutput(*Format, ScanType, bBurnIn, TimecodeReference, Pixels, Size);
			return Playback->Failures.IsEmpty();
		},
		[this, Playback]()
		{
			for (const FString& Failure : Playback->Failures)
			{
				AddError(Failure);
			}
			return true;
		},
		TimeoutSeconds));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
