// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

// The ffmpeg backends launch ffmpeg as a child process, which only desktop platforms build.
#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_DESKTOP

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Ffmpeg/FfmpegProcess.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "ImageCore.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "Math/UnrealMathUtility.h"
#include "MediaToolsetVideo/FfmpegVideoBackends.h"
#include "MediaToolsetVideo/VideoFileWriter.h"
#include "MediaToolsetVideo/VideoFrameReader.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Templates/Function.h"
#include "Templates/Tuple.h"
#include "Templates/UniquePtr.h"
#include "VideoBackendSelection.h"

#if PLATFORM_UNIX || PLATFORM_MAC
#include <signal.h>
#endif

// Every name here carries "Ffmpeg": unity builds merge this file with VideoWriterTests.cpp, whose helpers are
// otherwise named alike.
namespace
{
	using FFfmpegTestWriterFactory = TFunction<TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter>()>;
	using FFfmpegTestReaderFactory = TFunction<TUniquePtr<UE::MediaToolsetVideo::IVideoFrameReader>()>;

	/** A writer and a reader to pass files between, either of which may be the Media Foundation one. */
	struct FFfmpegTestBackends
	{
		FString Name;
		FFfmpegTestWriterFactory MakeWriter;
		FFfmpegTestReaderFactory MakeReader;
		bool bFfmpegWriter = false;
		bool bFfmpegReader = false;
	};

	/** A path in a fresh directory, optionally inside a Subdirectory of it; the fresh directory is what AfterEach deletes. */
	FString MakeFfmpegTestVideoPath(const TCHAR* Name, const TCHAR* Subdirectory = nullptr)
	{
		FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp"), TEXT("FfmpegBackendTests"), FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		if (Subdirectory)
		{
			Dir = FPaths::Combine(Dir, Subdirectory);
		}
		IFileManager::Get().MakeDirectory(*Dir, true);
		return FPaths::Combine(Dir, Name);
	}

	/** Top half Top, bottom half Bottom: an orientation flip swaps them. */
	TArray<FColor> MakeFfmpegTestSplitFrame(FIntPoint Size, FColor Top, FColor Bottom)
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

	bool IsFfmpegTestColorNear(FColor A, FColor B, int32 Tolerance = 40)
	{
		return FMath::Abs(A.R - B.R) <= Tolerance && FMath::Abs(A.G - B.G) <= Tolerance && FMath::Abs(A.B - B.B) <= Tolerance;
	}

	/** A colour per frame index, at least 50 apart in some channel from every other index below 30. */
	FColor MakeFfmpegTestIndexColor(int32 Index)
	{
		return FColor(static_cast<uint8>(40 + (Index % 5) * 50), static_cast<uint8>(40 + ((Index / 5) % 6) * 40), 128);
	}

	/** The index whose MakeFfmpegTestIndexColor is closest to Color. */
	int32 FindFfmpegTestIndexOfColor(FColor Color, int32 IndexCount)
	{
		int32 BestIndex = INDEX_NONE;
		int32 BestDistance = MAX_int32;
		for (int32 Index = 0; Index < IndexCount; ++Index)
		{
			const FColor Candidate = MakeFfmpegTestIndexColor(Index);
			const int32 Distance = FMath::Abs(Candidate.R - Color.R) + FMath::Abs(Candidate.G - Color.G) + FMath::Abs(Candidate.B - Color.B);
			if (Distance < BestDistance)
			{
				BestDistance = Distance;
				BestIndex = Index;
			}
		}
		return BestIndex;
	}

	/** Polls Condition until it holds or TimeoutSeconds pass. */
	bool WaitForFfmpegTestCondition(TFunctionRef<bool()> Condition, double TimeoutSeconds)
	{
		const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
		while (!Condition())
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				return false;
			}
			FPlatformProcess::Sleep(0.01f);
		}
		return true;
	}

	TArray<FFfmpegTestBackends> MakeFfmpegTestBackendCombinations()
	{
		TArray<FFfmpegTestBackends> Combinations;
#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION
		Combinations.Add({ TEXT("FfmpegWriterMediaFoundationReader"), &UE::MediaToolsetVideo::CreateFfmpegVideoFileWriter, &UE::MediaToolsetVideo::CreateMediaFoundationVideoFrameReader, true, false });
		Combinations.Add({ TEXT("MediaFoundationWriterFfmpegReader"), &UE::MediaToolsetVideo::CreateMediaFoundationVideoFileWriter, &UE::MediaToolsetVideo::CreateFfmpegVideoFrameReader, false, true });
#endif
		Combinations.Add({ TEXT("FfmpegWriterFfmpegReader"), &UE::MediaToolsetVideo::CreateFfmpegVideoFileWriter, &UE::MediaToolsetVideo::CreateFfmpegVideoFrameReader, true, true });
		return Combinations;
	}
}

BEGIN_DEFINE_SPEC(FFfmpegVideoBackendSpec, "AIAssistant.Toolsets.MediaToolset.Ffmpeg",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	/** Set by each test from MakeFfmpegTestVideoPath; its directory is deleted after the test. */
	FString Path;

	/**
	 * Whether the backends a test needs can run here. When the ffmpeg ones cannot, adds a warning naming why, so
	 * the run reads as incomplete rather than passing quietly.
	 */
	bool AreBackendsAvailable(bool bNeedsFfmpegWriter, bool bNeedsFfmpegReader, bool bNeedsMediaFoundation = false);

	/** Opens a writer at Path, writes MakeFrame(Index) at each of Times, and finalizes. */
	bool WriteVideo(const FFfmpegTestWriterFactory& MakeWriter, FIntPoint Size, double FrameRate, TConstArrayView<double> Times, TFunctionRef<TArray<FColor>(int32)> MakeFrame);

	/** Reads the frame covering TimeSeconds and returns the pixel at At, or false. */
	bool ReadPixelAt(const FFfmpegTestReaderFactory& MakeReader, double TimeSeconds, FIntPoint At, FColor& OutColor, double& OutActualTime);

	/** Opens Path with a reader and returns its info, or false. */
	bool ReadVideoInfo(const FFfmpegTestReaderFactory& MakeReader, const FString& VideoPath, UE::MediaToolsetVideo::FVideoFileInfo& OutInfo);

	/** The round trips every writer and reader pairing must pass. */
	void DefineRoundTrips(const FFfmpegTestBackends& Backends);
END_DEFINE_SPEC(FFfmpegVideoBackendSpec)

// Defined out of the class body: MSVC flags TIntPoint's defaulted copy as deprecated when it is first used inside
// a spec class.
bool FFfmpegVideoBackendSpec::AreBackendsAvailable(bool bNeedsFfmpegWriter, bool bNeedsFfmpegReader, bool bNeedsMediaFoundation)
{
	FString Reason;
	if (bNeedsFfmpegWriter && !UE::MediaToolsetVideo::IsFfmpegWriterAvailable(Reason))
	{
		AddInfo(FString::Printf(TEXT("Skipped: the ffmpeg writer is unavailable. %s"), *Reason));
		return false;
	}
	if (bNeedsFfmpegReader && !UE::MediaToolsetVideo::IsFfmpegReaderAvailable(Reason))
	{
		AddInfo(FString::Printf(TEXT("Skipped: the ffmpeg reader is unavailable. %s"), *Reason));
		return false;
	}
#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION
	if (bNeedsMediaFoundation && !UE::MediaToolsetVideo::IsMediaFoundationInstalled(Reason))
	{
		AddInfo(FString::Printf(TEXT("Skipped: Media Foundation is unavailable. %s"), *Reason));
		return false;
	}
#else
	if (bNeedsMediaFoundation)
	{
		AddInfo(TEXT("Skipped: this platform has no Media Foundation backend."));
		return false;
	}
#endif
	return true;
}

bool FFfmpegVideoBackendSpec::WriteVideo(const FFfmpegTestWriterFactory& MakeWriter, FIntPoint Size, double FrameRate, TConstArrayView<double> Times, TFunctionRef<TArray<FColor>(int32)> MakeFrame)
{
	TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = MakeWriter();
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

bool FFfmpegVideoBackendSpec::ReadPixelAt(const FFfmpegTestReaderFactory& MakeReader, double TimeSeconds, FIntPoint At, FColor& OutColor, double& OutActualTime)
{
	TUniquePtr<UE::MediaToolsetVideo::IVideoFrameReader> Reader = MakeReader();
	FString Error;
	if (!TestTrue(TEXT("Reader opens"), Reader && Reader->Open(Path, Error)))
	{
		AddError(Error);
		return false;
	}
	FImage Image;
	if (!TestTrue(TEXT("Frame decodes"), Reader->ReadFrameAt(TimeSeconds, Image, OutActualTime, [] { return false; }, Error)))
	{
		AddError(Error);
		return false;
	}
	OutColor = Image.AsBGRA8()[At.Y * Image.SizeX + At.X];
	return true;
}

bool FFfmpegVideoBackendSpec::ReadVideoInfo(const FFfmpegTestReaderFactory& MakeReader, const FString& VideoPath, UE::MediaToolsetVideo::FVideoFileInfo& OutInfo)
{
	TUniquePtr<UE::MediaToolsetVideo::IVideoFrameReader> Reader = MakeReader();
	FString Error;
	if (!TestTrue(TEXT("Reader opens"), Reader && Reader->Open(VideoPath, Error)))
	{
		AddError(Error);
		return false;
	}
	OutInfo = Reader->GetInfo();
	return true;
}

void FFfmpegVideoBackendSpec::DefineRoundTrips(const FFfmpegTestBackends& Backends)
{
	It("RoundTripsOrientationAndChannels", [this, Backends]()
	{
		if (!AreBackendsAvailable(Backends.bFfmpegWriter, Backends.bFfmpegReader, !Backends.bFfmpegWriter || !Backends.bFfmpegReader))
		{
			return;
		}
		Path = MakeFfmpegTestVideoPath(TEXT("roundtrip.mp4"));
		const FIntPoint Size(128, 96);
		const double Times[] = { 0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9 };
		const bool bWritten = WriteVideo(Backends.MakeWriter, Size, 10.0, Times, [Size](int32 Index)
		{
			return Index < 5
				? MakeFfmpegTestSplitFrame(Size, FColor(255, 0, 0), FColor::Black)
				: MakeFfmpegTestSplitFrame(Size, FColor::Black, FColor(0, 0, 255));
		});
		if (!bWritten)
		{
			return;
		}
		TestTrue(TEXT("The .mp4 exists"), IFileManager::Get().FileExists(*Path));
		TestFalse(TEXT("The .partial is gone"), IFileManager::Get().FileExists(*(Path + TEXT(".partial"))));

		FColor Top = FColor::Black;
		FColor Bottom = FColor::Black;
		double ActualTime = 0.0;
		if (ReadPixelAt(Backends.MakeReader, 0.25, FIntPoint(64, 24), Top, ActualTime)
			&& ReadPixelAt(Backends.MakeReader, 0.25, FIntPoint(64, 72), Bottom, ActualTime))
		{
			TestTrue(FString::Printf(TEXT("Top is red at 0.25, got %s"), *Top.ToString()), IsFfmpegTestColorNear(Top, FColor(255, 0, 0)));
			TestTrue(FString::Printf(TEXT("Bottom is black at 0.25, got %s"), *Bottom.ToString()), IsFfmpegTestColorNear(Bottom, FColor::Black));
			TestTrue(FString::Printf(TEXT("Actual time %.4f is within 0.11 of 0.2"), ActualTime), FMath::Abs(ActualTime - 0.2) <= 0.11);
		}
		if (ReadPixelAt(Backends.MakeReader, 0.75, FIntPoint(64, 24), Top, ActualTime)
			&& ReadPixelAt(Backends.MakeReader, 0.75, FIntPoint(64, 72), Bottom, ActualTime))
		{
			TestTrue(FString::Printf(TEXT("Top is black at 0.75, got %s"), *Top.ToString()), IsFfmpegTestColorNear(Top, FColor::Black));
			TestTrue(FString::Printf(TEXT("Bottom is blue at 0.75, got %s"), *Bottom.ToString()), IsFfmpegTestColorNear(Bottom, FColor(0, 0, 255)));
		}
	});

	It("RoundTripsPureRed", [this, Backends]()
	{
		if (!AreBackendsAvailable(Backends.bFfmpegWriter, Backends.bFfmpegReader, !Backends.bFfmpegWriter || !Backends.bFfmpegReader))
		{
			return;
		}
		Path = MakeFfmpegTestVideoPath(TEXT("red.mp4"));
		const FIntPoint Size(128, 96);
		const double Times[] = { 0.0, 0.1, 0.2 };
		if (!WriteVideo(Backends.MakeWriter, Size, 10.0, Times, [Size](int32) { return MakeFfmpegTestSplitFrame(Size, FColor(255, 0, 0), FColor(255, 0, 0)); }))
		{
			return;
		}
		FColor Pixel = FColor::Black;
		double ActualTime = 0.0;
		if (ReadPixelAt(Backends.MakeReader, 0.1, FIntPoint(64, 48), Pixel, ActualTime))
		{
			// A red/blue swap would read back as (0, 0, 255).
			TestTrue(FString::Printf(TEXT("The pixel is red, got %s"), *Pixel.ToString()), IsFfmpegTestColorNear(Pixel, FColor(255, 0, 0)));
			TestEqual(TEXT("Alpha is opaque"), Pixel.A, static_cast<uint8>(255));
		}
		UE::MediaToolsetVideo::FVideoFileInfo Info;
		if (ReadVideoInfo(Backends.MakeReader, Path, Info))
		{
			TestTrue(FString::Printf(TEXT("Codec '%s' is H.264"), *Info.VideoCodec), Info.VideoCodec.Contains(TEXT("H.264")));
			TestTrue(FString::Printf(TEXT("Duration %.4f is in [0.25, 0.45]"), Info.DurationSeconds), Info.DurationSeconds >= 0.25 && Info.DurationSeconds <= 0.45);
		}
	});

	It("RoundsOddDimensionsDown", [this, Backends]()
	{
		if (!AreBackendsAvailable(Backends.bFfmpegWriter, Backends.bFfmpegReader, !Backends.bFfmpegWriter || !Backends.bFfmpegReader))
		{
			return;
		}
		Path = MakeFfmpegTestVideoPath(TEXT("odd.mp4"));
		TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = Backends.MakeWriter();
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
			if (!TestTrue(TEXT("Frame writes"), Writer->WriteFrame(MakeFfmpegTestSplitFrame(Size, FColor(255, 0, 0), FColor::Black), Index * 0.1, Error)))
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
		if (ReadVideoInfo(Backends.MakeReader, Path, Info))
		{
			TestEqual(TEXT("Reader reports 128x96"), Info.Dimensions, FIntPoint(128, 96));
		}
	});

	It("KeepsTheBottomRowsOfANonMacroblockHeight", [this, Backends]()
	{
		if (!AreBackendsAvailable(Backends.bFfmpegWriter, Backends.bFfmpegReader, !Backends.bFfmpegWriter || !Backends.bFfmpegReader))
		{
			return;
		}
		Path = MakeFfmpegTestVideoPath(TEXT("aperture.mp4"));
		// 100 is not a multiple of 16, so the encoder pads each frame to 112 rows of which only 100 are picture.
		const FIntPoint Size(128, 100);
		const double Times[] = { 0.0, 0.1, 0.2 };
		const bool bWritten = WriteVideo(Backends.MakeWriter, Size, 10.0, Times, [Size](int32)
		{
			TArray<FColor> Pixels = MakeFfmpegTestSplitFrame(Size, FColor::Black, FColor::Black);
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
		TUniquePtr<UE::MediaToolsetVideo::IVideoFrameReader> Reader = Backends.MakeReader();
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
		if (TestEqual(TEXT("The decoded frame is 128x100"), FIntPoint(static_cast<int32>(Image.SizeX), static_cast<int32>(Image.SizeY)), Size))
		{
			const FColor BottomPixel = Image.AsBGRA8()[98 * Image.SizeX + 64];
			TestTrue(FString::Printf(TEXT("The pixel at (64, 98) is the written green, got %s"), *BottomPixel.ToString()), IsFfmpegTestColorNear(BottomPixel, FColor(0, 255, 0)));
		}
	});

	It("VariableFrameRateGapKeepsTime", [this, Backends]()
	{
		if (!AreBackendsAvailable(Backends.bFfmpegWriter, Backends.bFfmpegReader, !Backends.bFfmpegWriter || !Backends.bFfmpegReader))
		{
			return;
		}
		Path = MakeFfmpegTestVideoPath(TEXT("gap.mp4"));
		const FIntPoint Size(128, 96);
		const double FrameRate = 10.0;
		const double Times[] = { 0.0, 0.1, 0.2, 1.0, 1.1 };
		const bool bWritten = WriteVideo(Backends.MakeWriter, Size, FrameRate, Times, [Size](int32 Index)
		{
			return Index < 3
				? MakeFfmpegTestSplitFrame(Size, FColor(255, 0, 0), FColor::Black)
				: MakeFfmpegTestSplitFrame(Size, FColor::Black, FColor(0, 0, 255));
		});
		if (!bWritten)
		{
			return;
		}
		FColor Bottom = FColor::Black;
		double ActualTime = 0.0;
		if (ReadPixelAt(Backends.MakeReader, 1.05, FIntPoint(64, 72), Bottom, ActualTime))
		{
			TestTrue(FString::Printf(TEXT("Actual time %.4f is within one output tick of 1.0"), ActualTime), FMath::Abs(ActualTime - 1.0) <= 1.0 / FrameRate);
			TestTrue(FString::Printf(TEXT("Bottom is blue at 1.05, got %s"), *Bottom.ToString()), IsFfmpegTestColorNear(Bottom, FColor(0, 0, 255)));
		}
		// Inside the gap the last frame before it is still showing, not the one that ends it.
		FColor Top = FColor::Black;
		if (ReadPixelAt(Backends.MakeReader, 0.6, FIntPoint(64, 24), Top, ActualTime))
		{
			TestTrue(FString::Printf(TEXT("Top is red at 0.6, got %s"), *Top.ToString()), IsFfmpegTestColorNear(Top, FColor(255, 0, 0)));
		}
		UE::MediaToolsetVideo::FVideoFileInfo Info;
		if (ReadVideoInfo(Backends.MakeReader, Path, Info))
		{
			TestTrue(FString::Printf(TEXT("Duration %.4f is in [1.1, 1.3]"), Info.DurationSeconds), Info.DurationSeconds >= 1.1 && Info.DurationSeconds <= 1.3);
		}
	});
}

void FFfmpegVideoBackendSpec::Define()
{
	AfterEach([this]()
	{
		if (!Path.IsEmpty())
		{
			const FString TestRoot = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp"), TEXT("FfmpegBackendTests")));
			FString Directory = FPaths::GetPath(Path);
			while (!FPaths::GetPath(Directory).Equals(TestRoot) && Directory.Len() > TestRoot.Len())
			{
				Directory = FPaths::GetPath(Directory);
			}
			IFileManager::Get().DeleteDirectory(*Directory, false, true);
			Path.Reset();
		}
	});

	for (const FFfmpegTestBackends& Backends : MakeFfmpegTestBackendCombinations())
	{
		Describe(Backends.Name, [this, Backends]()
		{
			DefineRoundTrips(Backends);

			if (!Backends.bFfmpegWriter)
			{
				return;
			}
			It("StampsFramesWithinOneOutputTick", [this, Backends]()
			{
				if (!AreBackendsAvailable(true, Backends.bFfmpegReader, !Backends.bFfmpegReader))
				{
					return;
				}
				Path = MakeFfmpegTestVideoPath(TEXT("timing.mp4"));
				const FIntPoint Size(64, 64);
				const double FrameRate = 30.0;
				// 0.51 lands in 0.5's tick and is dropped; the rest each start their own run of ticks.
				const double Times[] = { 0.0, 0.04, 0.09, 0.15, 0.5, 0.51, 0.8 };
				const int32 DroppedIndex = 5;
				const bool bWritten = WriteVideo(Backends.MakeWriter, Size, FrameRate, Times, [Size](int32 Index)
				{
					return MakeFfmpegTestSplitFrame(Size, MakeFfmpegTestIndexColor(Index), MakeFfmpegTestIndexColor(Index));
				});
				if (!bWritten)
				{
					return;
				}
				for (int32 Index = 0; Index < UE_ARRAY_COUNT(Times); ++Index)
				{
					FColor Pixel = FColor::Black;
					double ActualTime = 0.0;
					if (!ReadPixelAt(Backends.MakeReader, Times[Index], FIntPoint(32, 32), Pixel, ActualTime))
					{
						return;
					}
					const int32 ExpectedIndex = Index == DroppedIndex ? Index - 1 : Index;
					const double ExpectedTime = Times[ExpectedIndex];
					TestEqual(FString::Printf(TEXT("The frame at %.3f shows frame %d"), Times[Index], ExpectedIndex), FindFfmpegTestIndexOfColor(Pixel, UE_ARRAY_COUNT(Times)), ExpectedIndex);
					TestTrue(FString::Printf(TEXT("Frame %d is at %.4f, within one output tick of %.4f"), ExpectedIndex, ActualTime, ExpectedTime), FMath::Abs(ActualTime - ExpectedTime) <= 1.0 / FrameRate);
				}
			});
		});
	}

	Describe("Writer", [this]()
	{
		It("FinalizeRenamesThePartialFile", [this]()
		{
			if (!AreBackendsAvailable(true, true))
			{
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("finalized.mp4"));
			const FString PartialPath = Path + TEXT(".partial");
			const FIntPoint Size(128, 96);
			TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateFfmpegVideoFileWriter();
			FString Error;
			if (!TestTrue(TEXT("Writer opens"), Writer && Writer->Open(Path, Size, 10.0, Error)))
			{
				AddError(Error);
				return;
			}
			for (int32 Index = 0; Index < 10; ++Index)
			{
				if (!TestTrue(TEXT("Frame writes"), Writer->WriteFrame(MakeFfmpegTestSplitFrame(Size, FColor(255, 0, 0), FColor::Black), Index * 0.1, Error)))
				{
					AddError(Error);
					return;
				}
			}
			TestTrue(TEXT("ffmpeg writes to the .partial while the writer is open"), WaitForFfmpegTestCondition([&PartialPath] { return IFileManager::Get().FileExists(*PartialPath); }, 30.0));
			TestFalse(TEXT("Nothing is at the final path before Finalize"), IFileManager::Get().FileExists(*Path));
			if (!TestTrue(TEXT("Writer finalizes"), Writer->Finalize(Error)))
			{
				AddError(Error);
				return;
			}
			TestTrue(TEXT("The .mp4 exists"), IFileManager::Get().FileExists(*Path));
			TestFalse(TEXT("The .partial is gone"), IFileManager::Get().FileExists(*PartialPath));
			UE::MediaToolsetVideo::FVideoFileInfo Info;
			if (ReadVideoInfo(&UE::MediaToolsetVideo::CreateFfmpegVideoFrameReader, Path, Info))
			{
				TestTrue(FString::Printf(TEXT("Codec '%s' is H.264"), *Info.VideoCodec), Info.VideoCodec.Contains(TEXT("H.264")));
			}
		});

		It("DestroyWithoutFinalizeLeavesNothing", [this]()
		{
			if (!AreBackendsAvailable(true, false))
			{
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("abandoned.mp4"));
			const FString PartialPath = Path + TEXT(".partial");
			const FIntPoint Size(128, 96);
			TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateFfmpegVideoFileWriter();
			FString Error;
			if (!TestTrue(TEXT("Writer opens"), Writer && Writer->Open(Path, Size, 10.0, Error)))
			{
				AddError(Error);
				return;
			}
			for (int32 Index = 0; Index < 10; ++Index)
			{
				if (!TestTrue(TEXT("Frame writes"), Writer->WriteFrame(MakeFfmpegTestSplitFrame(Size, FColor(255, 0, 0), FColor::Black), Index * 0.1, Error)))
				{
					AddError(Error);
					return;
				}
			}
			// Waited for, so the destructor below is shown deleting a file that ffmpeg really had open.
			TestTrue(TEXT("ffmpeg has created the .partial"), WaitForFfmpegTestCondition([&PartialPath] { return IFileManager::Get().FileExists(*PartialPath); }, 30.0));
			Writer.Reset();
			TestFalse(TEXT("No .mp4"), IFileManager::Get().FileExists(*Path));
			TestFalse(TEXT("No .partial"), IFileManager::Get().FileExists(*PartialPath));
		});

		It("OpenFailureLeavesNothing", [this]()
		{
			if (!AreBackendsAvailable(true, false))
			{
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("unopened.mp4"));
			const FString PartialPath = Path + TEXT(".partial");
			{
				TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateFfmpegVideoFileWriter();
				FString Error;
				TestFalse(TEXT("1x1 is rejected"), Writer->Open(Path, FIntPoint(1, 1), 10.0, Error));
				TestTrue(FString::Printf(TEXT("Error '%s' names the size"), *Error), Error.Contains(TEXT("1x1")));
			}
			{
				UE::MediaToolsetVideo::FFfmpegWriterTestOptions Options;
				Options.ExecutablePath = FPaths::Combine(FPaths::GetPath(Path), TEXT("no-such-ffmpeg"), TEXT("ffmpeg.exe"));
				TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateFfmpegVideoFileWriterForTesting(Options);
				FString Error;
				TestFalse(TEXT("A missing ffmpeg fails Open"), Writer->Open(Path, FIntPoint(128, 96), 10.0, Error));
				TestTrue(FString::Printf(TEXT("Error '%s' names the missing executable"), *Error), Error.Contains(TEXT("no-such-ffmpeg")));
			}
			TestFalse(TEXT("No .mp4"), IFileManager::Get().FileExists(*Path));
			TestFalse(TEXT("No .partial"), IFileManager::Get().FileExists(*PartialPath));
		});

		It("FfmpegFailureLeavesNothing", [this]()
		{
			if (!AreBackendsAvailable(true, false))
			{
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("failed.mp4"));
			const FString PartialPath = Path + TEXT(".partial");
			const FIntPoint Size(128, 96);
			TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateFfmpegVideoFileWriterForTesting({});
			FString Error;
			if (!TestTrue(TEXT("Writer opens"), Writer->Open(Path, Size, 10.0, Error)))
			{
				AddError(Error);
				return;
			}
			int32 FrameIndex = 0;
			for (; FrameIndex < 10; ++FrameIndex)
			{
				if (!TestTrue(TEXT("Frame writes"), Writer->WriteFrame(MakeFfmpegTestSplitFrame(Size, FColor(255, 0, 0), FColor::Black), FrameIndex * 0.1, Error)))
				{
					AddError(Error);
					return;
				}
			}
			if (!TestTrue(TEXT("ffmpeg has created the .partial"), WaitForFfmpegTestCondition([&PartialPath] { return IFileManager::Get().FileExists(*PartialPath); }, 30.0)))
			{
				return;
			}

			// Stands in for ffmpeg crashing mid-recording, with the .partial already on disk.
			const uint32 ProcessId = UE::MediaToolsetVideo::GetFfmpegWriterProcessIdForTesting(*Writer);
			if (!TestTrue(TEXT("ffmpeg has a process id"), ProcessId != 0))
			{
				return;
			}
#if PLATFORM_UNIX || PLATFORM_MAC
			// OpenProcess there gives a handle TerminateProc cannot end, and the writer reaps its own child.
			TestEqual(TEXT("ffmpeg is killed"), ::kill(static_cast<pid_t>(ProcessId), SIGKILL), 0);
#else
			FProcHandle ProcessHandle = FPlatformProcess::OpenProcess(ProcessId);
			if (!TestTrue(TEXT("ffmpeg's process opens"), ProcessHandle.IsValid()))
			{
				return;
			}
			FPlatformProcess::TerminateProc(ProcessHandle, false);
			FPlatformProcess::WaitForProc(ProcessHandle);
			FPlatformProcess::CloseProc(ProcessHandle);
#endif

			bool bFailed = false;
			for (int32 Attempt = 0; Attempt < 3 && !bFailed; ++Attempt, ++FrameIndex)
			{
				bFailed = !Writer->WriteFrame(MakeFfmpegTestSplitFrame(Size, FColor(255, 0, 0), FColor::Black), FrameIndex * 0.1, Error);
			}
			if (!bFailed)
			{
				bFailed = !Writer->Finalize(Error);
			}
			TestTrue(TEXT("The dead ffmpeg fails the writer"), bFailed);
			TestFalse(TEXT("No .partial after the failure"), IFileManager::Get().FileExists(*PartialPath));
			FString LaterError;
			TestFalse(TEXT("Finalize after the failure fails"), Writer->Finalize(LaterError));
			Writer.Reset();
			TestFalse(TEXT("No .mp4"), IFileManager::Get().FileExists(*Path));
			TestFalse(TEXT("No .partial"), IFileManager::Get().FileExists(*PartialPath));
		});

		It("UnknownEncoderFailsWithFfmpegsMessage", [this]()
		{
			if (!AreBackendsAvailable(true, false))
			{
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("badencoder.mp4"));
			const FString PartialPath = Path + TEXT(".partial");
			const FIntPoint Size(128, 96);
			UE::MediaToolsetVideo::FFfmpegWriterTestOptions Options;
			Options.Encoder = TEXT("mediatoolset_no_such_encoder");
			TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateFfmpegVideoFileWriterForTesting(Options);
			FString Error;
			bool bFailed = !Writer->Open(Path, Size, 10.0, Error);
			for (int32 Index = 0; Index < 3 && !bFailed; ++Index)
			{
				bFailed = !Writer->WriteFrame(MakeFfmpegTestSplitFrame(Size, FColor(255, 0, 0), FColor::Black), Index * 0.1, Error);
			}
			if (!bFailed)
			{
				bFailed = !Writer->Finalize(Error);
			}
			TestTrue(TEXT("The bad encoder fails the write"), bFailed);
			TestTrue(FString::Printf(TEXT("Error '%s' carries ffmpeg's own message"), *Error), Error.Contains(TEXT("mediatoolset_no_such_encoder")));
			Writer.Reset();
			TestFalse(TEXT("No .mp4"), IFileManager::Get().FileExists(*Path));
			TestFalse(TEXT("No .partial"), IFileManager::Get().FileExists(*PartialPath));
		});

		It("StallWatchdogFailsAWriteThatIsNeverRead", [this]()
		{
			if (!AreBackendsAvailable(true, false))
			{
				return;
			}
			FString FfmpegPath;
			FString Error;
			if (!TestTrue(TEXT("ffmpeg resolves"), UE::MediaToolsetVideo::Ffmpeg::ResolveFfmpegExecutable(FfmpegPath, Error)))
			{
				AddError(Error);
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("stalled.mp4"));
			// A child that runs on indefinitely and never reads its stdin, so the first frame write fills the pipe
			// and blocks until the watchdog kills it.
			UE::MediaToolsetVideo::FFfmpegWriterTestOptions Options;
			Options.Encoder = TEXT("libx264");
			Options.StallTimeoutSeconds = 2.0;
			Options.ArgumentsOverride = {
				TEXT("-hide_banner"), TEXT("-nostdin"), TEXT("-loglevel"), TEXT("error"), TEXT("-re"),
				TEXT("-f"), TEXT("lavfi"), TEXT("-i"), TEXT("color=c=black:s=16x16:r=1"),
				TEXT("-f"), TEXT("null"), TEXT("-"),
			};
			TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateFfmpegVideoFileWriterForTesting(Options);
			// Larger than any pipe buffer, so one frame cannot fit without a reader.
			const FIntPoint Size(512, 512);
			if (!TestTrue(TEXT("Writer opens"), Writer->Open(Path, Size, 10.0, Error)))
			{
				AddError(Error);
				return;
			}
			TestTrue(TEXT("The first frame is only held"), Writer->WriteFrame(MakeFfmpegTestSplitFrame(Size, FColor::Black, FColor::Black), 0.0, Error));
			const double StartSeconds = FPlatformTime::Seconds();
			const bool bWritten = Writer->WriteFrame(MakeFfmpegTestSplitFrame(Size, FColor::Black, FColor::Black), 0.1, Error);
			const double ElapsedSeconds = FPlatformTime::Seconds() - StartSeconds;
			TestFalse(TEXT("The unread write fails"), bWritten);
			TestTrue(FString::Printf(TEXT("It failed after %.2f seconds, within the 2 second timeout plus a 3 second margin"), ElapsedSeconds), ElapsedSeconds >= 1.9 && ElapsedSeconds <= 5.0);
			TestTrue(FString::Printf(TEXT("Error '%s' names the stall"), *Error), Error.Contains(TEXT("accepted no input")));
			Writer.Reset();
			TestFalse(TEXT("No .partial"), IFileManager::Get().FileExists(*(Path + TEXT(".partial"))));
		});

		It("CollapsesGapsLongerThanTheFillLimit", [this]()
		{
			if (!AreBackendsAvailable(true, true))
			{
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("longgap.mp4"));
			const FIntPoint Size(64, 64);
			UE::MediaToolsetVideo::FFfmpegWriterTestOptions Options;
			Options.MaxGapFillSeconds = 2.0;
			TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateFfmpegVideoFileWriterForTesting(Options);
			FString Error;
			if (!TestTrue(TEXT("Writer opens"), Writer->Open(Path, Size, 10.0, Error)))
			{
				AddError(Error);
				return;
			}
			AddExpectedMessage(TEXT("No new frame arrived for 30.000 seconds"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
			// A 30 second stall between 0.1 and 30.1; the frames after it must follow on 2 seconds after the gap starts.
			const double Times[] = { 0.0, 0.1, 30.1, 30.2 };
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Times); ++Index)
			{
				if (!TestTrue(TEXT("Frame writes"), Writer->WriteFrame(MakeFfmpegTestSplitFrame(Size, MakeFfmpegTestIndexColor(Index), MakeFfmpegTestIndexColor(Index)), Times[Index], Error)))
				{
					AddError(Error);
					return;
				}
			}
			const TArray<UE::MediaToolsetVideo::FFfmpegCollapsedGap> Gaps = UE::MediaToolsetVideo::GetFfmpegWriterCollapsedGapsForTesting(*Writer);
			if (TestEqual(TEXT("One gap is recorded"), Gaps.Num(), 1))
			{
				TestTrue(FString::Printf(TEXT("It starts at %.4f in the file, the pre-gap frame's 0.1"), Gaps[0].MediaTimeSeconds), FMath::Abs(Gaps[0].MediaTimeSeconds - 0.1) <= 0.001);
				TestTrue(FString::Printf(TEXT("It really lasted %.4f, 30 seconds"), Gaps[0].RealSeconds), FMath::Abs(Gaps[0].RealSeconds - 30.0) <= 0.001);
			}
			if (!TestTrue(TEXT("Writer finalizes"), Writer->Finalize(Error)))
			{
				AddError(Error);
				return;
			}
			Writer.Reset();

			const double ExpectedTimes[] = { 0.0, 0.1, 2.1, 2.2 };
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(ExpectedTimes); ++Index)
			{
				FColor Pixel = FColor::Black;
				double ActualTime = 0.0;
				if (ReadPixelAt(&UE::MediaToolsetVideo::CreateFfmpegVideoFrameReader, ExpectedTimes[Index], FIntPoint(32, 32), Pixel, ActualTime))
				{
					TestEqual(FString::Printf(TEXT("%.1f in the file shows frame %d"), ExpectedTimes[Index], Index), FindFfmpegTestIndexOfColor(Pixel, UE_ARRAY_COUNT(Times)), Index);
					TestTrue(FString::Printf(TEXT("Frame %d is at %.4f"), Index, ActualTime), FMath::Abs(ActualTime - ExpectedTimes[Index]) <= 0.001);
				}
			}
			FColor HeldPixel = FColor::Black;
			double HeldTime = 0.0;
			if (ReadPixelAt(&UE::MediaToolsetVideo::CreateFfmpegVideoFrameReader, 1.5, FIntPoint(32, 32), HeldPixel, HeldTime))
			{
				TestEqual(TEXT("The pre-gap frame holds through the shortened gap"), FindFfmpegTestIndexOfColor(HeldPixel, UE_ARRAY_COUNT(Times)), 1);
			}
			UE::MediaToolsetVideo::FVideoFileInfo Info;
			if (ReadVideoInfo(&UE::MediaToolsetVideo::CreateFfmpegVideoFrameReader, Path, Info))
			{
				TestTrue(FString::Printf(TEXT("Duration %.4f is about 2.3, not 30.3"), Info.DurationSeconds), FMath::Abs(Info.DurationSeconds - 2.3) <= 0.05);
			}
		});

		It("SummarizesCollapsedGapsBeyondTheWarningLimit", [this]()
		{
			if (!AreBackendsAvailable(true, false))
			{
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("manygaps.mp4"));
			const FIntPoint Size(16, 16);
			UE::MediaToolsetVideo::FFfmpegWriterTestOptions Options;
			Options.MaxGapFillSeconds = 1.0;
			TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateFfmpegVideoFileWriterForTesting(Options);
			FString Error;
			if (!TestTrue(TEXT("Writer opens"), Writer->Open(Path, Size, 10.0, Error)))
			{
				AddError(Error);
				return;
			}
			// Only the first three gaps warn; the rest log at Log verbosity.
			AddExpectedMessage(TEXT("No new frame arrived for 3.000 seconds"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3, false);
			// Six 3 second gaps, the editor rendering one frame every 3 seconds; each is cut by 2 seconds.
			for (int32 Index = 0; Index <= 6; ++Index)
			{
				if (!TestTrue(TEXT("Frame writes"), Writer->WriteFrame(MakeFfmpegTestSplitFrame(Size, FColor::Black, FColor::Black), Index * 3.0, Error)))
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
			TArray<FString> Warnings;
			Writer->CollectWarnings(Warnings);
			Writer.Reset();
			if (TestEqual(TEXT("Three gap warnings and one summary"), Warnings.Num(), 4))
			{
				TestTrue(FString::Printf(TEXT("Summary '%s' counts the other three gaps and their 6 s"), *Warnings[3]),
					Warnings[3].StartsWith(TEXT("3 more gaps")) && Warnings[3].Contains(TEXT("6.0 s")));
			}
		});

		It("OpenFailsOnExistingPartialAndLeavesIt", [this]()
		{
			if (!AreBackendsAvailable(true, false))
			{
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("taken.mp4"));
			const FString PartialPath = Path + TEXT(".partial");
			const FString OtherContent = TEXT("another recording's partial");
			if (!TestTrue(TEXT("Wrote the other .partial"), FFileHelper::SaveStringToFile(OtherContent, *PartialPath)))
			{
				return;
			}
			{
				TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateFfmpegVideoFileWriter();
				FString Error;
				TestFalse(TEXT("Open fails on an existing .partial"), Writer->Open(Path, FIntPoint(64, 64), 10.0, Error));
				TestTrue(FString::Printf(TEXT("Error '%s' names the .partial"), *Error), Error.Contains(PartialPath));
			}
			FString Content;
			TestTrue(TEXT("The other .partial survives the writer"), FFileHelper::LoadFileToString(Content, *PartialPath) && Content == OtherContent);
		});

		It("FinalizeFailsRatherThanReplaceExistingFile", [this]()
		{
			if (!AreBackendsAvailable(true, false))
			{
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("existing.mp4"));
			const FString OtherContent = TEXT("another recording");
			const FIntPoint Size(64, 64);
			TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::CreateFfmpegVideoFileWriter();
			FString Error;
			if (!TestTrue(TEXT("Writer opens"), Writer->Open(Path, Size, 10.0, Error)))
			{
				AddError(Error);
				return;
			}
			TestTrue(TEXT("Wrote the other final file"), FFileHelper::SaveStringToFile(OtherContent, *Path));
			for (int32 Index = 0; Index < 2; ++Index)
			{
				TestTrue(TEXT("Frame writes"), Writer->WriteFrame(MakeFfmpegTestSplitFrame(Size, FColor(255, 0, 0), FColor::Black), Index * 0.1, Error));
			}
			TestFalse(TEXT("Finalize fails"), Writer->Finalize(Error));
			TestTrue(FString::Printf(TEXT("Error '%s' names the file"), *Error), Error.Contains(Path));
			Writer.Reset();
			FString Content;
			TestTrue(TEXT("The other file is untouched"), FFileHelper::LoadFileToString(Content, *Path) && Content == OtherContent);
			TestFalse(TEXT("No .partial"), IFileManager::Get().FileExists(*(Path + TEXT(".partial"))));
		});

		It("RoundTripsThroughAPathWithSpecialCharacters", [this]()
		{
			if (!AreBackendsAvailable(true, true))
			{
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("clip #1 & 50%.mp4"), TEXT("Ffmpeg Tests #%'&"));
			const FIntPoint Size(64, 64);
			const double Times[] = { 0.0, 0.1, 0.2 };
			if (!WriteVideo(&UE::MediaToolsetVideo::CreateFfmpegVideoFileWriter, Size, 10.0, Times, [Size](int32) { return MakeFfmpegTestSplitFrame(Size, FColor(255, 0, 0), FColor(0, 0, 255)); }))
			{
				return;
			}
			TestTrue(TEXT("The .mp4 exists"), IFileManager::Get().FileExists(*Path));
			TestFalse(TEXT("The .partial is gone"), IFileManager::Get().FileExists(*(Path + TEXT(".partial"))));
			FColor Top = FColor::Black;
			FColor Bottom = FColor::Black;
			double ActualTime = 0.0;
			if (ReadPixelAt(&UE::MediaToolsetVideo::CreateFfmpegVideoFrameReader, 0.1, FIntPoint(32, 8), Top, ActualTime)
				&& ReadPixelAt(&UE::MediaToolsetVideo::CreateFfmpegVideoFrameReader, 0.1, FIntPoint(32, 56), Bottom, ActualTime))
			{
				TestTrue(FString::Printf(TEXT("Top is red, got %s"), *Top.ToString()), IsFfmpegTestColorNear(Top, FColor(255, 0, 0)));
				TestTrue(FString::Printf(TEXT("Bottom is blue, got %s"), *Bottom.ToString()), IsFfmpegTestColorNear(Bottom, FColor(0, 0, 255)));
			}
		});

		It("CarriesFullHdFramesThroughBothPipes", [this]()
		{
			if (!AreBackendsAvailable(true, true))
			{
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("fullhd.mp4"));
			// About 8 MB a frame, each way: far past any pipe buffer, so partial reads and writes have to be stitched.
			const FIntPoint Size(1920, 1080);
			const double Times[] = { 0.0, 1.0 / 30.0, 2.0 / 30.0 };
			const bool bWritten = WriteVideo(&UE::MediaToolsetVideo::CreateFfmpegVideoFileWriter, Size, 30.0, Times, [Size](int32 Index)
			{
				return Index == 1
					? MakeFfmpegTestSplitFrame(Size, FColor(0, 0, 255), FColor(255, 0, 0))
					: MakeFfmpegTestSplitFrame(Size, FColor::Black, FColor::Black);
			});
			if (!bWritten)
			{
				return;
			}
			FColor Top = FColor::Black;
			FColor Bottom = FColor::Black;
			double ActualTime = 0.0;
			if (ReadPixelAt(&UE::MediaToolsetVideo::CreateFfmpegVideoFrameReader, 1.0 / 30.0, FIntPoint(960, 100), Top, ActualTime)
				&& ReadPixelAt(&UE::MediaToolsetVideo::CreateFfmpegVideoFrameReader, 1.0 / 30.0, FIntPoint(960, 1070), Bottom, ActualTime))
			{
				TestTrue(FString::Printf(TEXT("Top is blue, got %s"), *Top.ToString()), IsFfmpegTestColorNear(Top, FColor(0, 0, 255)));
				TestTrue(FString::Printf(TEXT("Bottom is red, got %s"), *Bottom.ToString()), IsFfmpegTestColorNear(Bottom, FColor(255, 0, 0)));
			}
		});
	});

	Describe("Reader", [this]()
	{
		It("ClampsOutOfRangeTimes", [this]()
		{
			if (!AreBackendsAvailable(true, true))
			{
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("clamp.mp4"));
			const FIntPoint Size(64, 64);
			const double Times[] = { 0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9 };
			const bool bWritten = WriteVideo(&UE::MediaToolsetVideo::CreateFfmpegVideoFileWriter, Size, 10.0, Times, [Size](int32 Index)
			{
				return MakeFfmpegTestSplitFrame(Size, MakeFfmpegTestIndexColor(Index), MakeFfmpegTestIndexColor(Index));
			});
			if (!bWritten)
			{
				return;
			}
			FColor Pixel = FColor::Black;
			double ActualTime = 0.0;
			if (ReadPixelAt(&UE::MediaToolsetVideo::CreateFfmpegVideoFrameReader, -5.0, FIntPoint(32, 32), Pixel, ActualTime))
			{
				TestEqual(TEXT("A time before the start reads frame 0"), FindFfmpegTestIndexOfColor(Pixel, 10), 0);
				TestTrue(FString::Printf(TEXT("and reports %.4f, the start"), ActualTime), FMath::Abs(ActualTime) <= 0.001);
			}
			if (ReadPixelAt(&UE::MediaToolsetVideo::CreateFfmpegVideoFrameReader, 100.0, FIntPoint(32, 32), Pixel, ActualTime))
			{
				TestEqual(TEXT("A time past the end reads the last frame"), FindFfmpegTestIndexOfColor(Pixel, 10), 9);
				TestTrue(FString::Printf(TEXT("and reports %.4f, its own time"), ActualTime), FMath::Abs(ActualTime - 0.9) <= 0.001);
			}
		});

		It("ReadsEveryFrameAtItsOwnTime", [this]()
		{
			if (!AreBackendsAvailable(true, true))
			{
				return;
			}
			const double FrameRate = 30.0;
			const int32 FrameCount = 30;
			TArray<double> Times;
			for (int32 Index = 0; Index < FrameCount; ++Index)
			{
				Times.Add(Index / FrameRate);
			}

			// The Media Foundation writer's file has a different time base and no B-frames, so it exercises seeking
			// through another container layout.
			TArray<TPair<FString, FFfmpegTestWriterFactory>> Writers;
			Writers.Emplace(TEXT("ffmpeg"), &UE::MediaToolsetVideo::CreateFfmpegVideoFileWriter);
#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION
			FString MediaFoundationError;
			if (UE::MediaToolsetVideo::IsMediaFoundationInstalled(MediaFoundationError))
			{
				Writers.Emplace(TEXT("Media Foundation"), &UE::MediaToolsetVideo::CreateMediaFoundationVideoFileWriter);
			}
#endif
			const FIntPoint Size(64, 64);
			for (const TPair<FString, FFfmpegTestWriterFactory>& Writer : Writers)
			{
				if (!Path.IsEmpty())
				{
					IFileManager::Get().DeleteDirectory(*FPaths::GetPath(Path), false, true);
				}
				Path = MakeFfmpegTestVideoPath(TEXT("everyframe.mp4"));
				const bool bWritten = WriteVideo(Writer.Value, Size, FrameRate, Times, [Size](int32 Index)
				{
					return MakeFfmpegTestSplitFrame(Size, MakeFfmpegTestIndexColor(Index), MakeFfmpegTestIndexColor(Index));
				});
				if (!bWritten)
				{
					return;
				}
				TUniquePtr<UE::MediaToolsetVideo::IVideoFrameReader> Reader = UE::MediaToolsetVideo::CreateFfmpegVideoFrameReader();
				FString Error;
				if (!TestTrue(TEXT("Reader opens"), Reader->Open(Path, Error)))
				{
					AddError(Error);
					return;
				}
				for (int32 Index = 0; Index < FrameCount; ++Index)
				{
					// Exactly on the frame, and halfway through its interval.
					for (const double Offset : { 0.0, 0.5 / FrameRate })
					{
						const double RequestTime = Times[Index] + Offset;
						FImage Image;
						double ActualTime = 0.0;
						if (!TestTrue(TEXT("Frame decodes"), Reader->ReadFrameAt(RequestTime, Image, ActualTime, [] { return false; }, Error)))
						{
							AddError(Error);
							return;
						}
						const FColor Pixel = Image.AsBGRA8()[32 * Image.SizeX + 32];
						TestEqual(FString::Printf(TEXT("%s file: %.4f shows frame %d"), *Writer.Key, RequestTime, Index), FindFfmpegTestIndexOfColor(Pixel, FrameCount), Index);
						TestTrue(FString::Printf(TEXT("%s file: %.4f reports %.4f, frame %d's time"), *Writer.Key, RequestTime, ActualTime, Index), FMath::Abs(ActualTime - Times[Index]) <= 0.001);
					}
				}
			}
		});

		It("ReadsAFileWhoseTimelineStartsLate", [this]()
		{
			if (!AreBackendsAvailable(true, true))
			{
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("source.mp4"));
			const FIntPoint Size(64, 64);
			const double Times[] = { 0.0, 0.1, 0.2 };
			if (!WriteVideo(&UE::MediaToolsetVideo::CreateFfmpegVideoFileWriter, Size, 10.0, Times, [Size](int32 Index)
			{
				return MakeFfmpegTestSplitFrame(Size, MakeFfmpegTestIndexColor(Index), MakeFfmpegTestIndexColor(Index));
			}))
			{
				return;
			}
			// The same frames on a timeline that starts at 2 seconds, as files from other tools often do.
			FString FfmpegPath;
			FString Error;
			if (!TestTrue(TEXT("ffmpeg resolves"), UE::MediaToolsetVideo::Ffmpeg::ResolveFfmpegExecutable(FfmpegPath, Error)))
			{
				AddError(Error);
				return;
			}
			const FString OffsetPath = FPaths::Combine(FPaths::GetPath(Path), TEXT("offset.mp4"));
			const FString Arguments[] = {
				TEXT("-hide_banner"), TEXT("-nostdin"), TEXT("-loglevel"), TEXT("error"),
				TEXT("-i"), UE::MediaToolsetVideo::Ffmpeg::MakeFfmpegFileUrl(Path),
				TEXT("-c"), TEXT("copy"), TEXT("-output_ts_offset"), TEXT("2"),
				TEXT("-f"), TEXT("mp4"), UE::MediaToolsetVideo::Ffmpeg::MakeFfmpegFileUrl(OffsetPath),
			};
			TArray<uint8> StdOut;
			FString StdErr;
			int32 ReturnCode = 0;
			if (!TestTrue(FString::Printf(TEXT("The offset copy is made (%s %s)"), *Error, *StdErr),
				UE::MediaToolsetVideo::Ffmpeg::RunProcess(FfmpegPath, Arguments, 60.0, StdOut, StdErr, ReturnCode, Error) && ReturnCode == 0))
			{
				return;
			}
			Path = OffsetPath;
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Times); ++Index)
			{
				FColor Pixel = FColor::Black;
				double ActualTime = 0.0;
				if (ReadPixelAt(&UE::MediaToolsetVideo::CreateFfmpegVideoFrameReader, Times[Index], FIntPoint(32, 32), Pixel, ActualTime))
				{
					TestEqual(FString::Printf(TEXT("%.1f s into playback shows frame %d"), Times[Index], Index), FindFfmpegTestIndexOfColor(Pixel, UE_ARRAY_COUNT(Times)), Index);
					TestTrue(FString::Printf(TEXT("Frame %d is reported at %.4f, counted from the start of playback"), Index, ActualTime), FMath::Abs(ActualTime - Times[Index]) <= 0.001);
				}
			}
		});

		It("AbortStopsTheReadAndItsProcess", [this]()
		{
			if (!AreBackendsAvailable(true, true))
			{
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("abort.mp4"));
			const FIntPoint Size(640, 480);
			const double Times[] = { 0.0, 0.1, 0.2 };
			if (!WriteVideo(&UE::MediaToolsetVideo::CreateFfmpegVideoFileWriter, Size, 10.0, Times, [Size](int32) { return MakeFfmpegTestSplitFrame(Size, FColor(255, 0, 0), FColor::Black); }))
			{
				return;
			}
			uint32 ProcessId = 0;
			TUniquePtr<UE::MediaToolsetVideo::IVideoFrameReader> Reader = UE::MediaToolsetVideo::CreateFfmpegVideoFrameReaderForTesting([&ProcessId](uint32 InProcessId)
			{
				ProcessId = InProcessId;
			});
			FString Error;
			if (!TestTrue(TEXT("Reader opens"), Reader->Open(Path, Error)))
			{
				AddError(Error);
				return;
			}
			bool bAbortedWhileRunning = false;
			FImage Image;
			double ActualTime = 0.0;
			const bool bRead = Reader->ReadFrameAt(0.1, Image, ActualTime, [&ProcessId, &bAbortedWhileRunning]
			{
				// Aborts at the first poll after launch, which comes before any read. The frame is far larger than a
				// pipe buffer, so ffmpeg cannot have delivered it and exited by then: the kill is what is tested.
				if (ProcessId == 0)
				{
					return false;
				}
				bAbortedWhileRunning = FPlatformProcess::IsApplicationRunning(ProcessId);
				return true;
			}, Error);
			TestFalse(TEXT("The aborted read fails"), bRead);
			TestTrue(TEXT("The abort came while ffmpeg was running"), bAbortedWhileRunning);
			TestTrue(FString::Printf(TEXT("Error '%s' names the abort"), *Error), Error.Contains(TEXT("stopped")));
			TestTrue(TEXT("No partial frame is returned"), Image.RawData.IsEmpty());
			TestTrue(TEXT("ffmpeg was started"), ProcessId != 0);
			TestFalse(TEXT("ffmpeg is gone after the abort"), FPlatformProcess::IsApplicationRunning(ProcessId));
		});

#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION
		It("GetInfoAgreesWithMediaFoundation", [this]()
		{
			if (!AreBackendsAvailable(true, true, true))
			{
				return;
			}
			Path = MakeFfmpegTestVideoPath(TEXT("ffmpeg-written.mp4"));
			const FString Directory = FPaths::GetPath(Path);
			const FIntPoint Size(160, 120);
			TArray<double> Times;
			for (int32 Index = 0; Index < 15; ++Index)
			{
				Times.Add(Index / 15.0);
			}
			const auto MakeFrame = [Size](int32 Index)
			{
				return MakeFfmpegTestSplitFrame(Size, MakeFfmpegTestIndexColor(Index), FColor::Black);
			};
			if (!WriteVideo(&UE::MediaToolsetVideo::CreateFfmpegVideoFileWriter, Size, 15.0, Times, MakeFrame))
			{
				return;
			}
			const FString FfmpegWrittenPath = Path;
			Path = FPaths::Combine(Directory, TEXT("mf-written.mp4"));
			if (!WriteVideo(&UE::MediaToolsetVideo::CreateMediaFoundationVideoFileWriter, Size, 15.0, Times, MakeFrame))
			{
				return;
			}
			TArray<FString> Files = { FfmpegWrittenPath, Path };

			// One file with an audio track, so the audio flag is compared as true as well as false.
			FString FfmpegPath;
			FString Error;
			if (UE::MediaToolsetVideo::Ffmpeg::ResolveFfmpegExecutable(FfmpegPath, Error))
			{
				const FString AudioPath = FPaths::Combine(Directory, TEXT("with-audio.mp4"));
				const FString Arguments[] = {
					TEXT("-hide_banner"), TEXT("-nostdin"), TEXT("-loglevel"), TEXT("error"), TEXT("-y"),
					TEXT("-f"), TEXT("lavfi"), TEXT("-i"), TEXT("testsrc=size=160x120:rate=25:duration=1"),
					TEXT("-f"), TEXT("lavfi"), TEXT("-i"), TEXT("sine=frequency=440:duration=1"),
					TEXT("-pix_fmt"), TEXT("yuv420p"), TEXT("-c:a"), TEXT("aac"), TEXT("-shortest"),
					TEXT("-f"), TEXT("mp4"), UE::MediaToolsetVideo::Ffmpeg::MakeFfmpegFileUrl(AudioPath),
				};
				TArray<uint8> StdOut;
				FString StdErr;
				int32 ReturnCode = 0;
				if (UE::MediaToolsetVideo::Ffmpeg::RunProcess(FfmpegPath, Arguments, 60.0, StdOut, StdErr, ReturnCode, Error) && ReturnCode == 0)
				{
					Files.Add(AudioPath);
				}
				else
				{
					AddInfo(FString::Printf(TEXT("Could not make a file with audio, so the audio flag is only compared as false: %s %s"), *Error, *StdErr));
				}
			}

			for (const FString& File : Files)
			{
				UE::MediaToolsetVideo::FVideoFileInfo FfmpegInfo;
				UE::MediaToolsetVideo::FVideoFileInfo MediaFoundationInfo;
				if (!ReadVideoInfo(&UE::MediaToolsetVideo::CreateFfmpegVideoFrameReader, File, FfmpegInfo)
					|| !ReadVideoInfo(&UE::MediaToolsetVideo::CreateMediaFoundationVideoFrameReader, File, MediaFoundationInfo))
				{
					return;
				}
				const FString Name = FPaths::GetCleanFilename(File);
				TestEqual(FString::Printf(TEXT("%s: dimensions"), *Name), FfmpegInfo.Dimensions, MediaFoundationInfo.Dimensions);
				TestEqual(FString::Printf(TEXT("%s: codec"), *Name), FfmpegInfo.VideoCodec, MediaFoundationInfo.VideoCodec);
				TestEqual(FString::Printf(TEXT("%s: audio"), *Name), FfmpegInfo.bHasAudio, MediaFoundationInfo.bHasAudio);
				TestEqual(FString::Printf(TEXT("%s: frame count"), *Name), FfmpegInfo.FrameCount, MediaFoundationInfo.FrameCount);
				TestTrue(FString::Printf(TEXT("%s: frame rate %.4f against %.4f"), *Name, FfmpegInfo.FrameRate, MediaFoundationInfo.FrameRate),
					FMath::Abs(FfmpegInfo.FrameRate - MediaFoundationInfo.FrameRate) <= 0.01);
				const double FrameInterval = MediaFoundationInfo.FrameRate > 0.0 ? 1.0 / MediaFoundationInfo.FrameRate : 0.1;
				TestTrue(FString::Printf(TEXT("%s: duration %.4f against %.4f"), *Name, FfmpegInfo.DurationSeconds, MediaFoundationInfo.DurationSeconds),
					FMath::Abs(FfmpegInfo.DurationSeconds - MediaFoundationInfo.DurationSeconds) <= FrameInterval);
			}
		});
#endif
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS && PLATFORM_DESKTOP
