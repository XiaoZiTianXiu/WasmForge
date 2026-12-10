// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ColorConversion.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

// Prove that CalcBufferSizeArgb is constexpr at compile time.
static_assert(UE::PixelStreaming2::CalcBufferSizeArgb(4, 4) == 64, "CalcBufferSizeArgb must be constexpr");

namespace UE::PixelStreaming2
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2CalcBufferSizeArgb, "System.Plugins.PixelStreaming2.FPS2CalcBufferSizeArgb", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2CalcBufferSizeArgb::RunTest(const FString& Parameters)
	{
		TestEqual(TEXT("1x1 = 4 bytes"), static_cast<int32>(CalcBufferSizeArgb(1, 1)), 4);
		TestEqual(TEXT("2x3 = 24 bytes"), static_cast<int32>(CalcBufferSizeArgb(2, 3)), 24);
		TestEqual(TEXT("0x0 = 0 bytes"), static_cast<int32>(CalcBufferSizeArgb(0, 0)), 0);
		TestEqual(TEXT("1920x1080 = 8294400 bytes"), static_cast<int32>(CalcBufferSizeArgb(1920, 1080)), 1920 * 1080 * 4);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2CopyPlane, "System.Plugins.PixelStreaming2.FPS2CopyPlane", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2CopyPlane::RunTest(const FString& Parameters)
	{
		// 4-wide, 2-tall plane with src stride 5 and dst stride 6 (deliberately mismatched so
		// the "coalesce rows" short-circuit does NOT apply).
		const int Width = 4;
		const int Height = 2;
		const int SrcStride = 5;
		const int DstStride = 6;
		const uint8 Sentinel = 0xCD;

		uint8 Src[SrcStride * Height] = {
			0x01, 0x02, 0x03, 0x04, 0xEE,
			0x05, 0x06, 0x07, 0x08, 0xEE
		};
		uint8 Dst[DstStride * Height];
		FMemory::Memset(Dst, Sentinel, sizeof(Dst));

		CopyPlane(Src, SrcStride, Dst, DstStride, Width, Height);

		for (int y = 0; y < Height; ++y)
		{
			for (int x = 0; x < Width; ++x)
			{
				TestEqual(FString::Printf(TEXT("copied byte [%d,%d]"), x, y), Dst[y * DstStride + x], Src[y * SrcStride + x]);
			}
			for (int x = Width; x < DstStride; ++x)
			{
				TestEqual(FString::Printf(TEXT("dst padding untouched [%d,%d]"), x, y), Dst[y * DstStride + x], Sentinel);
			}
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2CopyI420, "System.Plugins.PixelStreaming2.FPS2CopyI420", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2CopyI420::RunTest(const FString& Parameters)
	{
		const int Width = 4;
		const int Height = 4;
		const int HalfWidth = 2;
		const int HalfHeight = 2;

		uint8 SrcY[Width * Height];
		for (int i = 0; i < Width * Height; ++i) { SrcY[i] = static_cast<uint8>(i); }
		uint8 SrcU[HalfWidth * HalfHeight] = { 100, 101, 102, 103 };
		uint8 SrcV[HalfWidth * HalfHeight] = { 200, 201, 202, 203 };

		uint8 DstY[Width * Height];
		uint8 DstU[HalfWidth * HalfHeight];
		uint8 DstV[HalfWidth * HalfHeight];
		FMemory::Memzero(DstY, sizeof(DstY));
		FMemory::Memzero(DstU, sizeof(DstU));
		FMemory::Memzero(DstV, sizeof(DstV));

		CopyI420(SrcY, Width, SrcU, HalfWidth, SrcV, HalfWidth,
			DstY, Width, DstU, HalfWidth, DstV, HalfWidth, Width, Height);

		TestEqual(TEXT("Y plane copied byte-for-byte"), FMemory::Memcmp(SrcY, DstY, sizeof(SrcY)), 0);
		TestEqual(TEXT("U plane copied byte-for-byte"), FMemory::Memcmp(SrcU, DstU, sizeof(SrcU)), 0);
		TestEqual(TEXT("V plane copied byte-for-byte"), FMemory::Memcmp(SrcV, DstV, sizeof(SrcV)), 0);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2Convert8To16Row, "System.Plugins.PixelStreaming2.FPS2Convert8To16Row", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2Convert8To16Row::RunTest(const FString& Parameters)
	{
		// Reproduce the exact formula from ColorConversion.cpp:
		//   Scale *= 0x0101; DstY[x] = (SrcY[x] * Scale) >> 16;
		const int InputScale = 1024; // 10-bit scale, matches ConvertI420ToI010 usage
		const int EffectiveScale = InputScale * 0x0101;

		const uint8 Src[4] = { 0, 1, 128, 255 };
		uint16 Dst[4] = { 0xBEEF, 0xBEEF, 0xBEEF, 0xBEEF };

		Convert8To16Row(Src, Dst, InputScale, 4);

		for (int i = 0; i < 4; ++i)
		{
			const uint16 Expected = static_cast<uint16>((Src[i] * EffectiveScale) >> 16);
			TestEqual(FString::Printf(TEXT("output[%d]"), i), Dst[i], Expected);
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2Convert8To16Plane, "System.Plugins.PixelStreaming2.FPS2Convert8To16Plane", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2Convert8To16Plane::RunTest(const FString& Parameters)
	{
		// Use strides that don't equal Width so the "coalesce rows" shortcut is NOT taken.
		const int Width = 2;
		const int Height = 2;
		const int SrcStride = 3;
		const int DstStride = 3;
		const int InputScale = 1024;
		const int EffectiveScale = InputScale * 0x0101;

		const uint8 Src[SrcStride * Height] = {
			10, 20, 0xFF,
			30, 40, 0xFF
		};
		uint16 Dst[DstStride * Height];
		FMemory::Memset(Dst, 0xAA, sizeof(Dst));

		Convert8To16Plane(Src, SrcStride, Dst, DstStride, InputScale, Width, Height);

		for (int y = 0; y < Height; ++y)
		{
			for (int x = 0; x < Width; ++x)
			{
				const uint16 Expected = static_cast<uint16>((Src[y * SrcStride + x] * EffectiveScale) >> 16);
				TestEqual(FString::Printf(TEXT("output[%d,%d]"), x, y), Dst[y * DstStride + x], Expected);
			}
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2I420ArgbRoundTrip, "System.Plugins.PixelStreaming2.FPS2I420ArgbRoundTrip", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2I420ArgbRoundTrip::RunTest(const FString& Parameters)
	{
		// Solid mid-grey 4x4 image; YUV conversion is lossy, so allow small tolerance.
		const int Width = 4;
		const int Height = 4;
		const int HalfWidth = 2;
		const int HalfHeight = 2;
		const uint8 Tolerance = 3;
		const uint8 GreyIn = 128;

		uint8 SrcArgb[Width * Height * 4];
		for (int i = 0; i < Width * Height; ++i)
		{
			SrcArgb[i * 4 + 0] = GreyIn; // B
			SrcArgb[i * 4 + 1] = GreyIn; // G
			SrcArgb[i * 4 + 2] = GreyIn; // R
			SrcArgb[i * 4 + 3] = 255;    // A (ignored by conversion)
		}

		uint8 Y[Width * Height];
		uint8 U[HalfWidth * HalfHeight];
		uint8 V[HalfWidth * HalfHeight];

		ConvertArgbToI420(SrcArgb, Width * 4, Y, Width, U, HalfWidth, V, HalfWidth, Width, Height);

		uint8 RoundArgb[Width * Height * 4];
		ConvertI420ToArgb(Y, Width, U, HalfWidth, V, HalfWidth, RoundArgb, Width * 4, Width, Height);

		for (int i = 0; i < Width * Height; ++i)
		{
			const int DiffB = FMath::Abs(static_cast<int>(RoundArgb[i * 4 + 0]) - static_cast<int>(GreyIn));
			const int DiffG = FMath::Abs(static_cast<int>(RoundArgb[i * 4 + 1]) - static_cast<int>(GreyIn));
			const int DiffR = FMath::Abs(static_cast<int>(RoundArgb[i * 4 + 2]) - static_cast<int>(GreyIn));
			TestTrue(FString::Printf(TEXT("B[%d] within tolerance (diff=%d)"), i, DiffB), DiffB <= Tolerance);
			TestTrue(FString::Printf(TEXT("G[%d] within tolerance (diff=%d)"), i, DiffG), DiffG <= Tolerance);
			TestTrue(FString::Printf(TEXT("R[%d] within tolerance (diff=%d)"), i, DiffR), DiffR <= Tolerance);
			TestEqual(FString::Printf(TEXT("A[%d] set to 255"), i), RoundArgb[i * 4 + 3], uint8(255));
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2I420ToI010, "System.Plugins.PixelStreaming2.FPS2I420ToI010", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2I420ToI010::RunTest(const FString& Parameters)
	{
		const int Width = 4;
		const int Height = 4;
		const int HalfWidth = 2;
		const int HalfHeight = 2;
		const int EffectiveScale = 1024 * 0x0101; // ConvertI420ToI010 passes 1024

		uint8 SrcY[Width * Height];
		uint8 SrcU[HalfWidth * HalfHeight] = { 50, 60, 70, 80 };
		uint8 SrcV[HalfWidth * HalfHeight] = { 150, 160, 170, 180 };
		for (int i = 0; i < Width * Height; ++i) { SrcY[i] = static_cast<uint8>(i + 1); }

		uint16 DstY[Width * Height];
		uint16 DstU[HalfWidth * HalfHeight];
		uint16 DstV[HalfWidth * HalfHeight];
		FMemory::Memzero(DstY, sizeof(DstY));
		FMemory::Memzero(DstU, sizeof(DstU));
		FMemory::Memzero(DstV, sizeof(DstV));

		ConvertI420ToI010(SrcY, Width, SrcU, HalfWidth, SrcV, HalfWidth,
			DstY, Width, DstU, HalfWidth, DstV, HalfWidth, Width, Height);

		// Verify Y plane using the same 8->16 formula.
		for (int i = 0; i < Width * Height; ++i)
		{
			const uint16 Expected = static_cast<uint16>((SrcY[i] * EffectiveScale) >> 16);
			TestEqual(FString::Printf(TEXT("Y[%d]"), i), DstY[i], Expected);
		}
		for (int i = 0; i < HalfWidth * HalfHeight; ++i)
		{
			const uint16 ExpectedU = static_cast<uint16>((SrcU[i] * EffectiveScale) >> 16);
			const uint16 ExpectedV = static_cast<uint16>((SrcV[i] * EffectiveScale) >> 16);
			TestEqual(FString::Printf(TEXT("U[%d]"), i), DstU[i], ExpectedU);
			TestEqual(FString::Printf(TEXT("V[%d]"), i), DstV[i], ExpectedV);
		}

		return true;
	}
} // namespace UE::PixelStreaming2

#endif // WITH_DEV_AUTOMATION_TESTS
