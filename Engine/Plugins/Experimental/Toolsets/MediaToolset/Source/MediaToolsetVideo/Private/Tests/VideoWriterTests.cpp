// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && MEDIATOOLSET_WITH_MEDIA_FOUNDATION

#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "MediaToolsetVideo/VideoFileWriter.h"
#include "MediaToolsetVideo/VideoFrameReader.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "VideoBackendSelection.h"

namespace
{
	FString MakeTempVideoPath(const TCHAR* Name)
	{
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp"), TEXT("VideoWriterTests"), FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		IFileManager::Get().MakeDirectory(*Dir, true);
		return FPaths::Combine(Dir, Name);
	}

	/** Top half Top, bottom half Bottom: an orientation flip swaps them. */
	TArray<FColor> MakeSplitFrame(FIntPoint Size, FColor Top, FColor Bottom)
	{
		TArray<FColor> Pixels;
		Pixels.SetNumUninitialized(Size.X * Size.Y);
		for (int32 Y = 0; Y < Size.Y; ++Y)
		{
			const FColor Row = Y < Size.Y / 2 ? Top : Bottom;
			for (int32 X = 0; X < Size.X; ++X)
			{
				Pixels[Y * Size.X + X] = Row;
			}
		}
		return Pixels;
	}

	bool IsNear(FColor A, FColor B, int32 Tolerance = 40)
	{
		return FMath::Abs(A.R - B.R) <= Tolerance && FMath::Abs(A.G - B.G) <= Tolerance && FMath::Abs(A.B - B.B) <= Tolerance;
	}

	/** Reads the frame covering TimeSeconds and returns the pixel at (X, Y), or false. */
	bool ReadPixelAt(FAutomationTestBase& Test, const FString& Path, double TimeSeconds, FIntPoint At, FColor& OutColor, double& OutActualTime)
	{
		TUniquePtr<UE::MediaToolsetVideo::IVideoFrameReader> Reader = UE::MediaToolsetVideo::CreateMediaFoundationVideoFrameReader();
		FString Error;
		if (!Test.TestTrue(TEXT("Reader opens"), Reader && Reader->Open(Path, Error)))
		{
			Test.AddError(Error);
			return false;
		}
		FImage Image;
		if (!Test.TestTrue(TEXT("Frame decodes"), Reader->ReadFrameAt(TimeSeconds, Image, OutActualTime, [] { return false; }, Error)))
		{
			Test.AddError(Error);
			return false;
		}
		OutColor = Image.AsBGRA8()[At.Y * Image.SizeX + At.X];
		return true;
	}

	/** Opens the written file with the reader and returns its info, or false. */
	bool ReadVideoInfo(FAutomationTestBase& Test, const FString& Path, UE::MediaToolsetVideo::FVideoFileInfo& OutInfo)
	{
		TUniquePtr<UE::MediaToolsetVideo::IVideoFrameReader> Reader = UE::MediaToolsetVideo::CreateMediaFoundationVideoFrameReader();
		FString Error;
		if (!Test.TestTrue(TEXT("Reader opens"), Reader && Reader->Open(Path, Error)))
		{
			Test.AddError(Error);
			return false;
		}
		OutInfo = Reader->GetInfo();
		return true;
	}
}

BEGIN_DEFINE_SPEC(FVideoWriterSpec, "AIAssistant.Toolsets.MediaToolset.Writer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	/** Set by each test from MakeTempVideoPath; its directory is deleted after the test. */
	FString Path;

	/** Opens a writer at Path, writes MakeFrame(Index) at each of Times, and finalizes. */
	bool WriteVideo(FIntPoint Size, double FrameRate, TConstArrayView<double> Times, TFunctionRef<TArray<FColor>(int32)> MakeFrame);
END_DEFINE_SPEC(FVideoWriterSpec)

// Defined out of the class body: MSVC flags TIntPoint's defaulted copy as deprecated when it is
// first used inside a spec class.
bool FVideoWriterSpec::WriteVideo(FIntPoint Size, double FrameRate, TConstArrayView<double> Times, TFunctionRef<TArray<FColor>(int32)> MakeFrame)
{
	TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateMediaFoundationVideoFileWriter();
	FString Error;
	if (!TestTrue(TEXT("Writer opens"), Writer && Writer->Open(Path, Size, FrameRate, Error)))
	{
		AddError(Error);
		return false;
	}
	for (int32 Index = 0; Index < Times.Num(); ++Index)
	{
		if (!TestTrue(TEXT("Frame writes"), Writer->WriteFrame(MakeFrame(Index), Times[Index], Error)))
		{
			AddError(Error);
			return false;
		}
	}
	if (!TestTrue(TEXT("Writer finalizes"), Writer->Finalize(Error)))
	{
		AddError(Error);
		return false;
	}
	return true;
}

void FVideoWriterSpec::Define()
{
	AfterEach([this]()
	{
		if (!Path.IsEmpty())
		{
			IFileManager::Get().DeleteDirectory(*FPaths::GetPath(Path), false, true);
			Path.Reset();
		}
	});

	It("RoundTripsOrientationAndChannels", [this]()
	{
		Path = MakeTempVideoPath(TEXT("roundtrip.mp4"));
		const FIntPoint Size(128, 96);
		const double Times[] = { 0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9 };
		const bool bWritten = WriteVideo(Size, 10.0, Times, [Size](int32 Index)
		{
			return Index < 5
				? MakeSplitFrame(Size, FColor(255, 0, 0), FColor::Black)
				: MakeSplitFrame(Size, FColor::Black, FColor(0, 0, 255));
		});
		if (!bWritten)
		{
			return;
		}
		TestTrue(TEXT("The .mp4 exists"), IFileManager::Get().FileExists(*Path));
		TestFalse(TEXT("The .partial is gone"), IFileManager::Get().FileExists(*(Path + TEXT(".partial"))));

		FColor Top;
		FColor Bottom;
		double ActualTime = 0.0;
		if (ReadPixelAt(*this, Path, 0.25, FIntPoint(64, 24), Top, ActualTime)
			&& ReadPixelAt(*this, Path, 0.25, FIntPoint(64, 72), Bottom, ActualTime))
		{
			TestTrue(FString::Printf(TEXT("Top is red at 0.25, got %s"), *Top.ToString()), IsNear(Top, FColor(255, 0, 0)));
			TestTrue(FString::Printf(TEXT("Bottom is black at 0.25, got %s"), *Bottom.ToString()), IsNear(Bottom, FColor::Black));
			TestTrue(FString::Printf(TEXT("Actual time %.4f is within 0.11 of 0.2"), ActualTime), FMath::Abs(ActualTime - 0.2) <= 0.11);
		}
		if (ReadPixelAt(*this, Path, 0.75, FIntPoint(64, 24), Top, ActualTime)
			&& ReadPixelAt(*this, Path, 0.75, FIntPoint(64, 72), Bottom, ActualTime))
		{
			TestTrue(FString::Printf(TEXT("Top is black at 0.75, got %s"), *Top.ToString()), IsNear(Top, FColor::Black));
			TestTrue(FString::Printf(TEXT("Bottom is blue at 0.75, got %s"), *Bottom.ToString()), IsNear(Bottom, FColor(0, 0, 255)));
		}
	});

	It("ReportsMp4ContainerFromPartialPath", [this]()
	{
		Path = MakeTempVideoPath(TEXT("container.mp4"));
		const FIntPoint Size(128, 96);
		const double Times[] = { 0.0, 0.1, 0.2 };
		if (!WriteVideo(Size, 10.0, Times, [Size](int32) { return MakeSplitFrame(Size, FColor(255, 0, 0), FColor::Black); }))
		{
			return;
		}
		UE::MediaToolsetVideo::FVideoFileInfo Info;
		if (ReadVideoInfo(*this, Path, Info))
		{
			// The reader names H.264 by its subtype, as "H.264".
			TestTrue(FString::Printf(TEXT("Codec '%s' is H.264"), *Info.VideoCodec), Info.VideoCodec.Contains(TEXT("H.264")));
			TestTrue(FString::Printf(TEXT("Duration %.4f is in [0.25, 0.45]"), Info.DurationSeconds), Info.DurationSeconds >= 0.25 && Info.DurationSeconds <= 0.45);
		}
	});

	It("RoundsOddDimensionsDown", [this]()
	{
		Path = MakeTempVideoPath(TEXT("odd.mp4"));
		TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateMediaFoundationVideoFileWriter();
		FString Error;
		if (!TestTrue(TEXT("Writer opens"), Writer && Writer->Open(Path, FIntPoint(129, 97), 10.0, Error)))
		{
			AddError(Error);
			return;
		}
		TestEqual(TEXT("Dimensions round down to even"), Writer->GetDimensions(), FIntPoint(128, 96));
		const FIntPoint Size(128, 96);
		for (int32 Index = 0; Index < 2; ++Index)
		{
			if (!TestTrue(TEXT("Frame writes"), Writer->WriteFrame(MakeSplitFrame(Size, FColor(255, 0, 0), FColor::Black), Index * 0.1, Error)))
			{
				AddError(Error);
				return;
			}
		}
		if (!TestTrue(TEXT("Writer finalizes"), Writer->Finalize(Error)))
		{
			AddError(Error);
			return;
		}
		Writer.Reset();
		UE::MediaToolsetVideo::FVideoFileInfo Info;
		if (ReadVideoInfo(*this, Path, Info))
		{
			TestEqual(TEXT("Reader reports 128x96"), Info.Dimensions, FIntPoint(128, 96));
		}
	});

	It("CropsMacroblockPaddingToDisplayAperture", [this]()
	{
		Path = MakeTempVideoPath(TEXT("aperture.mp4"));
		// 100 is not a multiple of 16, so the decoder pads each frame to 112 rows of which only 100 are picture.
		const FIntPoint Size(128, 100);
		const double Times[] = { 0.0, 0.1, 0.2 };
		const bool bWritten = WriteVideo(Size, 10.0, Times, [Size](int32)
		{
			TArray<FColor> Pixels = MakeSplitFrame(Size, FColor::Black, FColor::Black);
			for (int32 Y = Size.Y - 4; Y < Size.Y; ++Y)
			{
				for (int32 X = 0; X < Size.X; ++X)
				{
					Pixels[Y * Size.X + X] = FColor(0, 255, 0);
				}
			}
			return Pixels;
		});
		if (!bWritten)
		{
			return;
		}
		TUniquePtr<UE::MediaToolsetVideo::IVideoFrameReader> Reader = UE::MediaToolsetVideo::CreateMediaFoundationVideoFrameReader();
		FString Error;
		if (!TestTrue(TEXT("Reader opens"), Reader && Reader->Open(Path, Error)))
		{
			AddError(Error);
			return;
		}
		TestEqual(TEXT("GetInfo reports the written 128x100"), Reader->GetInfo().Dimensions, Size);
		FImage Image;
		double ActualTime = 0.0;
		if (!TestTrue(TEXT("Frame decodes"), Reader->ReadFrameAt(0.1, Image, ActualTime, [] { return false; }, Error)))
		{
			AddError(Error);
			return;
		}
		// After the first decode, because the decoder announces its padded 128x112 output as a mid-stream type change.
		TestEqual(TEXT("GetInfo still reports 128x100 after decoding"), Reader->GetInfo().Dimensions, Size);
		if (TestEqual(TEXT("The decoded frame is 128x100"), FIntPoint(static_cast<int32>(Image.SizeX), static_cast<int32>(Image.SizeY)), Size))
		{
			const FColor BottomPixel = Image.AsBGRA8()[98 * Image.SizeX + 64];
			TestTrue(FString::Printf(TEXT("The pixel at (64, 98) is the written green, got %s"), *BottomPixel.ToString()), IsNear(BottomPixel, FColor(0, 255, 0)));
		}
	});

	It("RejectsDegenerateAndOversizedDimensions", [this]()
	{
		Path = MakeTempVideoPath(TEXT("degenerate.mp4"));
		const FString PartialPath = Path + TEXT(".partial");
		{
			TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateMediaFoundationVideoFileWriter();
			FString Error;
			TestFalse(TEXT("1x1 is rejected"), Writer->Open(Path, FIntPoint(1, 1), 10.0, Error));
			TestTrue(FString::Printf(TEXT("Error '%s' names the size"), *Error), Error.Contains(TEXT("1x1")));
		}
		{
			TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateMediaFoundationVideoFileWriter();
			FString Error;
			if (Writer->Open(Path, FIntPoint(8192, 8192), 10.0, Error))
			{
				AddInfo(TEXT("This machine's encoder accepted 8192x8192."));
				TestEqual(TEXT("Accepted dimensions"), Writer->GetDimensions(), FIntPoint(8192, 8192));
			}
			else
			{
				TestTrue(FString::Printf(TEXT("Error '%s' names the size"), *Error), Error.Contains(TEXT("8192x8192")));
			}
		}
		TestFalse(TEXT("No .mp4"), IFileManager::Get().FileExists(*Path));
		TestFalse(TEXT("No .partial"), IFileManager::Get().FileExists(*PartialPath));
	});

	It("VariableFrameRateGapKeepsTime", [this]()
	{
		Path = MakeTempVideoPath(TEXT("gap.mp4"));
		const FIntPoint Size(128, 96);
		const double Times[] = { 0.0, 0.1, 0.2, 1.0, 1.1 };
		const bool bWritten = WriteVideo(Size, 10.0, Times, [Size](int32 Index)
		{
			return Index < 3
				? MakeSplitFrame(Size, FColor(255, 0, 0), FColor::Black)
				: MakeSplitFrame(Size, FColor::Black, FColor(0, 0, 255));
		});
		if (!bWritten)
		{
			return;
		}
		FColor Bottom;
		double ActualTime = 0.0;
		if (ReadPixelAt(*this, Path, 1.05, FIntPoint(64, 72), Bottom, ActualTime))
		{
			TestTrue(FString::Printf(TEXT("Actual time %.4f is within 0.02 of 1.0"), ActualTime), FMath::Abs(ActualTime - 1.0) <= 0.02);
			TestTrue(FString::Printf(TEXT("Bottom is blue at 1.05, got %s"), *Bottom.ToString()), IsNear(Bottom, FColor(0, 0, 255)));
		}
		// Inside the gap the frame before it is still showing, not the one that ends it.
		FColor Top = FColor::Black;
		if (ReadPixelAt(*this, Path, 0.6, FIntPoint(64, 24), Top, ActualTime))
		{
			TestTrue(FString::Printf(TEXT("Top is red at 0.6, got %s"), *Top.ToString()), IsNear(Top, FColor(255, 0, 0)));
			TestTrue(FString::Printf(TEXT("Actual time %.4f at 0.6 is the pre-gap frame's 0.2"), ActualTime), FMath::Abs(ActualTime - 0.2) <= 0.02);
		}
		UE::MediaToolsetVideo::FVideoFileInfo Info;
		if (ReadVideoInfo(*this, Path, Info))
		{
			TestTrue(FString::Printf(TEXT("Duration %.4f is in [1.1, 1.3]"), Info.DurationSeconds), Info.DurationSeconds >= 1.1 && Info.DurationSeconds <= 1.3);
		}
	});

	It("OpenFailsOnExistingPartialAndLeavesIt", [this]()
	{
		Path = MakeTempVideoPath(TEXT("taken.mp4"));
		const FString PartialPath = Path + TEXT(".partial");
		const FString OtherContent = TEXT("another recording's partial");
		if (!TestTrue(TEXT("Wrote the other .partial"), FFileHelper::SaveStringToFile(OtherContent, *PartialPath)))
		{
			return;
		}
		{
			TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::IVideoFileWriter::Create();
			FString Error;
			TestFalse(TEXT("Open fails on an existing .partial"), Writer->Open(Path, FIntPoint(128, 96), 10.0, Error));
			TestTrue(FString::Printf(TEXT("Error '%s' names the .partial"), *Error), Error.Contains(PartialPath));
		}
		FString Content;
		TestTrue(TEXT("The other .partial survives the writer"), FFileHelper::LoadFileToString(Content, *PartialPath) && Content == OtherContent);
	});

	It("FinalizeFailsRatherThanReplaceExistingFile", [this]()
	{
		Path = MakeTempVideoPath(TEXT("existing.mp4"));
		const FString OtherContent = TEXT("another recording");
		const FIntPoint Size(128, 96);
		TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::IVideoFileWriter::Create();
		FString Error;
		if (!TestTrue(TEXT("Writer opens"), Writer && Writer->Open(Path, Size, 10.0, Error)))
		{
			AddError(Error);
			return;
		}
		TestTrue(TEXT("Wrote the other final file"), FFileHelper::SaveStringToFile(OtherContent, *Path));
		for (int32 Index = 0; Index < 2; ++Index)
		{
			TestTrue(TEXT("Frame writes"), Writer->WriteFrame(MakeSplitFrame(Size, FColor(255, 0, 0), FColor::Black), Index * 0.1, Error));
		}
		TestFalse(TEXT("Finalize fails"), Writer->Finalize(Error));
		TestTrue(FString::Printf(TEXT("Error '%s' names the file"), *Error), Error.Contains(Path));
		Writer.Reset();
		FString Content;
		TestTrue(TEXT("The other file is untouched"), FFileHelper::LoadFileToString(Content, *Path) && Content == OtherContent);
		TestFalse(TEXT("No .partial"), IFileManager::Get().FileExists(*(Path + TEXT(".partial"))));
	});

	It("TinyFrameRateOpensAndFinalizes", [this]()
	{
		const FIntPoint Size(128, 96);
		// 0.0001 rounds to a zero numerator in thousandths; 0.5 is a real rate, one frame every two seconds.
		for (const double FrameRate : { 0.0001, 0.5 })
		{
			Path = MakeTempVideoPath(TEXT("tinyrate.mp4"));
			const double Times[] = { 0.0, 2.0 };
			if (WriteVideo(Size, FrameRate, Times, [Size](int32) { return MakeSplitFrame(Size, FColor(255, 0, 0), FColor::Black); }))
			{
				TestTrue(FString::Printf(TEXT("The .mp4 at %g fps exists"), FrameRate), IFileManager::Get().FileExists(*Path));
			}
			IFileManager::Get().DeleteDirectory(*FPaths::GetPath(Path), false, true);
		}
	});

	It("HugeRequestTimeReadsLastFrame", [this]()
	{
		Path = MakeTempVideoPath(TEXT("hugetime.mp4"));
		const FIntPoint Size(128, 96);
		const double Times[] = { 0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9 };
		const bool bWritten = WriteVideo(Size, 10.0, Times, [Size](int32 Index)
		{
			return Index < 9
				? MakeSplitFrame(Size, FColor(255, 0, 0), FColor::Black)
				: MakeSplitFrame(Size, FColor::Black, FColor(0, 0, 255));
		});
		if (!bWritten)
		{
			return;
		}
		FColor Bottom;
		double ActualTime = 0.0;
		if (ReadPixelAt(*this, Path, 1.0e300, FIntPoint(64, 72), Bottom, ActualTime))
		{
			TestTrue(FString::Printf(TEXT("Actual time %.4f is the last frame's 0.9"), ActualTime), FMath::Abs(ActualTime - 0.9) <= 0.02);
			TestTrue(FString::Printf(TEXT("Bottom is the last frame's blue, got %s"), *Bottom.ToString()), IsNear(Bottom, FColor(0, 0, 255)));
		}
	});

	It("DestroyWithoutFinalizeLeavesNothing", [this]()
	{
		Path = MakeTempVideoPath(TEXT("abandoned.mp4"));
		const FIntPoint Size(128, 96);
		TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateMediaFoundationVideoFileWriter();
		FString Error;
		if (!TestTrue(TEXT("Writer opens"), Writer && Writer->Open(Path, Size, 10.0, Error)))
		{
			AddError(Error);
			return;
		}
		for (int32 Index = 0; Index < 3; ++Index)
		{
			if (!TestTrue(TEXT("Frame writes"), Writer->WriteFrame(MakeSplitFrame(Size, FColor(255, 0, 0), FColor::Black), Index * 0.1, Error)))
			{
				AddError(Error);
			}
		}
		Writer.Reset();
		TestFalse(TEXT("No .mp4"), IFileManager::Get().FileExists(*Path));
		TestFalse(TEXT("No .partial"), IFileManager::Get().FileExists(*(Path + TEXT(".partial"))));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS && MEDIATOOLSET_WITH_MEDIA_FOUNDATION
