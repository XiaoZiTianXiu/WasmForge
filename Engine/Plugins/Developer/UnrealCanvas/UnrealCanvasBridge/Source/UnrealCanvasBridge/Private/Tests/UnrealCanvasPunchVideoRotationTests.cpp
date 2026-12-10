// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "HolePunch/UnrealCanvasPunchVideoRotation.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

namespace UE::UnrealCanvasBridge::Tests::VideoRotation
{
	void PutBE32(TArray<uint8>& Out, const uint32 Value)
	{
		Out.Add(static_cast<uint8>(Value >> 24));
		Out.Add(static_cast<uint8>(Value >> 16));
		Out.Add(static_cast<uint8>(Value >> 8));
		Out.Add(static_cast<uint8>(Value));
	}

	/** A box of Type around Payload, with a 64-bit size when bLargeSize. */
	TArray<uint8> Box(const char (&Type)[5], const TArray<uint8>& Payload, const bool bLargeSize = false)
	{
		TArray<uint8> Out;
		const uint64 Size = Payload.Num() + (bLargeSize ? 16 : 8);
		PutBE32(Out, bLargeSize ? 1u : static_cast<uint32>(Size));
		Out.Append(reinterpret_cast<const uint8*>(Type), 4);
		if (bLargeSize)
		{
			PutBE32(Out, static_cast<uint32>(Size >> 32));
			PutBE32(Out, static_cast<uint32>(Size));
		}
		Out.Append(Payload);
		return Out;
	}

	/** A tkhd of the given version with the matrix's a, b, c, d (as 16.16) set. */
	TArray<uint8> Tkhd(const uint8 Version, const int32 A, const int32 B, const int32 C, const int32 D)
	{
		TArray<uint8> Payload;
		Payload.Add(Version);
		Payload.AddZeroed(3 + (Version == 1 ? 32 : 20) + 16);
		const int32 Matrix[9] = {A << 16, B << 16, 0, C << 16, D << 16, 0, 0, 0, 1 << 30};
		for (const int32 Value : Matrix)
		{
			PutBE32(Payload, static_cast<uint32>(Value));
		}
		Payload.AddZeroed(8);
		return Box("tkhd", Payload);
	}

	TArray<uint8> Trak(const char (&Handler)[5], const TArray<uint8>& TkhdBox)
	{
		TArray<uint8> Hdlr;
		Hdlr.AddZeroed(8);
		Hdlr.Append(reinterpret_cast<const uint8*>(Handler), 4);
		Hdlr.AddZeroed(12);
		TArray<uint8> Payload = TkhdBox;
		Payload.Append(Box("mdia", Box("hdlr", Hdlr)));
		return Box("trak", Payload);
	}

	/** An MP4 with an audio track before a video track whose tkhd has the given matrix. */
	TArray<uint8> File(const uint8 Version, const int32 A, const int32 B, const int32 C, const int32 D, const bool bLargeMoov = false)
	{
		TArray<uint8> Ftyp;
		Ftyp.Append(reinterpret_cast<const uint8*>("isom"), 4);
		PutBE32(Ftyp, 0);
		TArray<uint8> Moov = Trak("soun", Tkhd(0, 1, 0, 0, 1));
		Moov.Append(Trak("vide", Tkhd(Version, A, B, C, D)));
		TArray<uint8> Out = Box("ftyp", Ftyp);
		Out.Append(Box("mdat", TArray<uint8>({1, 2, 3, 4})));
		Out.Append(Box("moov", Moov, bLargeMoov));
		return Out;
	}

	int32 DegreesOf(const TArray<uint8>& Bytes, const TCHAR* Extension = TEXT("mp4"))
	{
		const FString Path = FPaths::Combine(FPaths::ProjectIntermediateDir(), TEXT("UnrealCanvasRotationTest"),
			FGuid::NewGuid().ToString() + TEXT(".") + Extension);
		if (!FFileHelper::SaveArrayToFile(Bytes, *Path))
		{
			// No angle a case expects, so a failed write fails the test.
			return -1;
		}
		const int32 Degrees = UnrealCanvasPunchVideoRotation::ReadDegreesCCW(Path);
		IFileManager::Get().Delete(*Path);
		return Degrees;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchVideoRotationReadsTkhd,
	"UnrealCanvas.HolePunch.VideoRotation.ReadsTkhd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchVideoRotationReadsTkhd::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::VideoRotation;

	// ffmpeg -display_rotation 90 writes a=0, b=-1, c=1, d=0; a phone's portrait clip a=0, b=1, c=-1, d=0 (ffprobe -90).
	TestEqual(TEXT("upright"), DegreesOf(File(0, 1, 0, 0, 1)), 0);
	TestEqual(TEXT("90 counterclockwise"), DegreesOf(File(0, 0, -1, 1, 0)), 90);
	TestEqual(TEXT("phone portrait"), DegreesOf(File(0, 0, 1, -1, 0)), 270);
	TestEqual(TEXT("upside down"), DegreesOf(File(0, -1, 0, 0, -1)), 180);
	TestEqual(TEXT("tkhd version 1"), DegreesOf(File(1, 0, -1, 1, 0)), 90);
	TestEqual(TEXT("64-bit moov size"), DegreesOf(File(0, 0, -1, 1, 0, /*bLargeMoov*/ true)), 90);
	TestEqual(TEXT("mirrored is not a rotation"), DegreesOf(File(0, -1, 0, 0, 1)), 0);
	TestEqual(TEXT("not ISO BMFF by extension"), DegreesOf(File(0, 0, -1, 1, 0), TEXT("mkv")), 0);

	TArray<uint8> Truncated = File(0, 0, -1, 1, 0);
	Truncated.SetNum(Truncated.Num() - 20);
	TestEqual(TEXT("truncated"), DegreesOf(Truncated), 0);

	TArray<uint8> Garbage;
	Garbage.Init(0xFF, 64);
	TestEqual(TEXT("not a box"), DegreesOf(Garbage), 0);
	return true;
}

#endif
