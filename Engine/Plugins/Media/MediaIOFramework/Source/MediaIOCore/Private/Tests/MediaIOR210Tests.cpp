// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaIOCoreEncodeTime.h"
#include "Misc/AutomationTest.h"

// Exercise the production CPU timecode encoder. GPU r210 and RGB10_LE conversion shaders require
// separate render/readback coverage; these tests do not validate shader packing or decoding.
namespace UE::MediaIOTests
{
	class FR210TimeEncoder : public FMediaIOCoreEncodeTime
	{
	public:
		FR210TimeEncoder(void* InBuffer, uint32 InPitch, uint32 InWidth, uint32 InHeight)
			: FMediaIOCoreEncodeTime(EMediaIOCoreEncodePixelFormat::R210, InBuffer, InPitch, InWidth, InHeight)
		{
		}

		using FMediaIOCoreEncodeTime::SetPixel;
	};

	class FRGB10LETimeEncoder : public FMediaIOCoreEncodeTime
	{
	public:
		FRGB10LETimeEncoder(void* InBuffer, uint32 InPitch, uint32 InWidth, uint32 InHeight)
			: FMediaIOCoreEncodeTime(EMediaIOCoreEncodePixelFormat::RGB10_LE, InBuffer, InPitch, InWidth, InHeight)
		{
		}

		using FMediaIOCoreEncodeTime::SetPixel;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaIOR210EncoderTest, "Plugins.MediaIO.R210.TimecodeEncoder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMediaIOR210EncoderTest::RunTest(const FString& Parameters)
{
	constexpr uint32 Sentinel = 0xDEADBEEF;
	// Two pixels per row with two words of padding and guards before/after the image.
	uint32 Buffer[] = { Sentinel, Sentinel, Sentinel, Sentinel, Sentinel, Sentinel, Sentinel, Sentinel, Sentinel, Sentinel };
	UE::MediaIOTests::FR210TimeEncoder Encoder(Buffer + 1, 4 * sizeof(uint32), 2, 2);
	Encoder.SetPixel(0, 0, false);
	Encoder.SetPixel(1, 0, true);
	Encoder.SetPixel(0, 1, true);
	Encoder.SetPixel(1, 1, false);

	// Known wire bytes: black = 04 01 00 40, white = 3C 0F 03 C0.
	// Compare bytes directly instead of duplicating the production packing algorithm.
	const uint8 Black[] = { 0x04, 0x01, 0x00, 0x40 };
	const uint8 White[] = { 0x3C, 0x0F, 0x03, 0xC0 };
	TestTrue(TEXT("Legal black wire bytes"), FMemory::Memcmp(Buffer + 1, Black, sizeof(Black)) == 0);
	TestTrue(TEXT("Legal white wire bytes"), FMemory::Memcmp(Buffer + 2, White, sizeof(White)) == 0);
	TestTrue(TEXT("Second-row white respects pitch"), FMemory::Memcmp(Buffer + 5, White, sizeof(White)) == 0);
	TestTrue(TEXT("Second-row black respects pitch"), FMemory::Memcmp(Buffer + 6, Black, sizeof(Black)) == 0);

	Encoder.SetPixel(2, 0, true);
	Encoder.SetPixel(0, 2, true);
	for (const int32 Index : { 0, 3, 4, 7, 8, 9 })
	{
		TestEqual(FString::Printf(TEXT("Guard/padding word %d remains untouched"), Index), Buffer[Index], Sentinel);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaIORGB10LEEncoderTest, "Plugins.MediaIO.RGB10LE.TimecodeEncoder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMediaIORGB10LEEncoderTest::RunTest(const FString& Parameters)
{
	constexpr uint32 Sentinel = 0xDEADBEEF;
	uint32 Buffer[] = { Sentinel, Sentinel, Sentinel, Sentinel, Sentinel, Sentinel, Sentinel, Sentinel, Sentinel, Sentinel };
	UE::MediaIOTests::FRGB10LETimeEncoder Encoder(Buffer + 1, 4 * sizeof(uint32), 2, 2);
	Encoder.SetPixel(0, 0, false);
	Encoder.SetPixel(1, 0, true);
	Encoder.SetPixel(0, 1, true);
	Encoder.SetPixel(1, 1, false);

	// Known bytes in memory: black = 40 00 01 C4, white = AC B3 CE FA (64 and 940 in each component, alpha bits set).
	const uint8 Black[] = { 0x40, 0x00, 0x01, 0xC4 };
	const uint8 White[] = { 0xAC, 0xB3, 0xCE, 0xFA };
	TestTrue(TEXT("Legal black bytes"), FMemory::Memcmp(Buffer + 1, Black, sizeof(Black)) == 0);
	TestTrue(TEXT("Legal white bytes"), FMemory::Memcmp(Buffer + 2, White, sizeof(White)) == 0);
	TestTrue(TEXT("Second-row white respects pitch"), FMemory::Memcmp(Buffer + 5, White, sizeof(White)) == 0);
	TestTrue(TEXT("Second-row black respects pitch"), FMemory::Memcmp(Buffer + 6, Black, sizeof(Black)) == 0);
	for (const int32 Index : { 0, 3, 4, 7, 8, 9 })
	{
		TestEqual(FString::Printf(TEXT("Guard/padding word %d remains untouched"), Index), Buffer[Index], Sentinel);
	}
	return true;
}

namespace UE::MediaIOTests
{
	class FRGB10LEFullTimeEncoder : public FMediaIOCoreEncodeTime
	{
	public:
		FRGB10LEFullTimeEncoder(void* InBuffer, uint32 InPitch, uint32 InWidth, uint32 InHeight)
			: FMediaIOCoreEncodeTime(EMediaIOCoreEncodePixelFormat::RGB10_LE_FULL, InBuffer, InPitch, InWidth, InHeight)
		{
		}

		using FMediaIOCoreEncodeTime::SetPixel;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaIORGB10LEFullEncoderTest, "Plugins.MediaIO.RGB10LE.TimecodeEncoderFullRange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMediaIORGB10LEFullEncoderTest::RunTest(const FString& Parameters)
{
	uint32 Buffer[2] = {};
	UE::MediaIOTests::FRGB10LEFullTimeEncoder Encoder(Buffer, 2 * sizeof(uint32), 2, 1);
	Encoder.SetPixel(0, 0, false);
	Encoder.SetPixel(1, 0, true);

	// Known bytes in memory: black = 04 10 40 C0, white = FB EF BF FF (4 and 1019 in each component, alpha bits set).
	const uint8 Black[] = { 0x04, 0x10, 0x40, 0xC0 };
	const uint8 White[] = { 0xFB, 0xEF, 0xBF, 0xFF };
	TestTrue(TEXT("Full-range black bytes"), FMemory::Memcmp(Buffer, Black, sizeof(Black)) == 0);
	TestTrue(TEXT("Full-range white bytes"), FMemory::Memcmp(Buffer + 1, White, sizeof(White)) == 0);
	return true;
}
