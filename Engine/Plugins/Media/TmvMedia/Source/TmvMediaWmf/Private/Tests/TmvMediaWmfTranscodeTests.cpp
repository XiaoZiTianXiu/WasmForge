// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "Decoder/ITmvMediaDemuxer.h"
#include "Decoder/ITmvMediaDemuxerFactory.h"
#include "Encoder/ITmvMediaEncoderFactory.h"
#include "Encoder/TmvMediaImageEncoderOptions.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "IImageWrapperModule.h"
#include "IMediaModule.h"
#include "IMediaPlayer.h"
#include "IMediaPlayerLifecycleManager.h"
#include "ITmvMediaModule.h"
#include "ImageCore.h"
#include "MediaPlayerFacade.h"
#include "Misc/CString.h"
#include "Misc/FileHelper.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Transcoder/ITmvMediaTranscodeJobRunner.h"
#include "Transcoder/TmvMediaTranscodeJob.h"
#include "Transcoder/TmvMediaTranscodeJobBuilder.h"
#include "Transcoder/TmvMediaTranscodeList.h"
#include "UObject/StrongObjectPtr.h"
#include "Utils/TmvMediaUtils.h"

#include <atomic>

namespace UE::TmvMedia::Wmf::Tests
{
	constexpr int32 NumFrames = 48;
	constexpr int32 FrameRate = 24;
	const FIntPoint FrameSize(320, 240);

	/** Colour of a source frame: identifies the frame after a lossy encode. */
	FColor FrameColor(int32 InFrame)
	{
		return FColor(static_cast<uint8>(InFrame * 5), static_cast<uint8>(255 - InFrame * 5), 128, 255);
	}

	FString MakeTestDir(const TCHAR* InName)
	{
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("TmvMediaWmf"), InName));
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		IFileManager::Get().MakeDirectory(*Dir, true);
		return Dir;
	}

	/** Frames with a white marker on the top-left quarter, so orientation survives the trip. */
	bool WriteFrames(const FString& InDir)
	{
		IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		for (int32 Frame = 0; Frame < NumFrames; ++Frame)
		{
			FImage Image(FrameSize.X, FrameSize.Y, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			TArrayView64<FColor> Pixels = Image.AsBGRA8();
			for (int32 Y = 0; Y < FrameSize.Y; ++Y)
			{
				for (int32 X = 0; X < FrameSize.X; ++X)
				{
					const bool bMarker = X < FrameSize.X / 2 && Y < FrameSize.Y / 2;
					Pixels[Y * FrameSize.X + X] = bMarker ? FColor::White : FrameColor(Frame);
				}
			}
			TArray64<uint8> Png;
			if (!ImageWrapperModule.CompressImage(Png, EImageFormat::PNG, Image, 0)
				|| !FFileHelper::SaveArrayToFile(Png, *FPaths::Combine(InDir, FString::Printf(TEXT("frame_%04d.png"), Frame))))
			{
				return false;
			}
		}
		return true;
	}

	/** A 440 Hz stereo tone as 16-bit 48 kHz WAV. */
	bool WriteToneWav(const FString& InPath, double InSeconds)
	{
		constexpr int32 SampleRate = 48000;
		constexpr int32 Channels = 2;
		const int32 Frames = static_cast<int32>(InSeconds * SampleRate);
		TArray<uint8> Wav;
		auto Append32 = [&Wav](uint32 InValue) { Wav.Append(reinterpret_cast<const uint8*>(&InValue), 4); };
		auto Append16 = [&Wav](uint16 InValue) { Wav.Append(reinterpret_cast<const uint8*>(&InValue), 2); };
		const uint32 DataBytes = Frames * Channels * 2;
		Wav.Append(reinterpret_cast<const uint8*>("RIFF"), 4);
		Append32(36 + DataBytes);
		Wav.Append(reinterpret_cast<const uint8*>("WAVEfmt "), 8);
		Append32(16);
		Append16(1);
		Append16(Channels);
		Append32(SampleRate);
		Append32(SampleRate * Channels * 2);
		Append16(Channels * 2);
		Append16(16);
		Wav.Append(reinterpret_cast<const uint8*>("data"), 4);
		Append32(DataBytes);
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			const int16 Value = static_cast<int16>(12000.0 * FMath::Sin(2.0 * UE_DOUBLE_PI * 440.0 * Frame / SampleRate));
			Append16(static_cast<uint16>(Value));
			Append16(static_cast<uint16>(Value));
		}
		return FFileHelper::SaveArrayToFile(Wav, *InPath);
	}

	FTmvMediaTranscodeListItem MakeItem(const FString& InInput, const FString& InOutputDir, bool bInContainer)
	{
		FTmvMediaTranscodeListItem Item;
		Item.Id = FGuid::NewGuid();
		Item.Name = TEXT("TmvMediaWmfTest");
		Item.Settings.InputSource = ETmvMediaTranscodeInputSource::File;
		Item.Settings.InputPath.FilePath = InInput;
		Item.Settings.OutputPath.Path = InOutputDir;
		Item.Settings.OutputBaseName = TEXT("Out");
		Item.Settings.bEnableMipMapping = false;
		if (bInContainer)
		{
			Item.Settings.OutputFormat = ETmvMediaTranscodeOutputFormat::Container;
			Item.Settings.Muxer.Name = TEXT("Mp4");
			Item.EncoderOptions.InitializeAs<FTmvMediaBgra8EncoderOptions>();
		}
		else
		{
			Item.Settings.OutputFormat = ETmvMediaTranscodeOutputFormat::FileSequence;
			Item.EncoderOptions.InitializeAs<FTmvMediaImageEncoderOptions>();
		}
		return Item;
	}

	/** Builds and enqueues the job; the returned flag turns true when it finishes, whatever the outcome. */
	TStrongObjectPtr<UTmvMediaTranscodeJob> Enqueue(const FTmvMediaTranscodeListItem& InItem, TSharedRef<bool> OutFinished)
	{
		UTmvMediaTranscodeJob* Job = FTmvMediaTranscodeJobBuilder(InItem).Build();
		if (!Job)
		{
			*OutFinished = true;
			return nullptr;
		}
		Job->GetOnTranscodeJobFinished().AddLambda([OutFinished](UTmvMediaTranscodeJob*) { *OutFinished = true; });
		ITmvMediaModule::GetOrLoad().GetTranscodeJobRunner()->EnqueueJob(Job);
		return TStrongObjectPtr<UTmvMediaTranscodeJob>(Job);
	}

	bool Succeeded(const TStrongObjectPtr<UTmvMediaTranscodeJob>& InJob)
	{
		return InJob && !InJob->bIsError && InJob->StopReason == ETmvMediaTranscodeJobStopReason::Completed;
	}

	/** Tracks of an MP4 file, read with the TMV transcoder's ISO BMFF demuxer. */
	TArray<FTmvMediaDemuxerTrackInfo> ReadTracks(const FString& InPath)
	{
		TArray<FTmvMediaDemuxerTrackInfo> Tracks;
		TArray<TWeakPtr<ITmvMediaDemuxerFactory, ESPMode::ThreadSafe>> Factories;
		ITmvMediaModule::GetOrLoad().GetDemuxerFactories(Factories);
		for (const TWeakPtr<ITmvMediaDemuxerFactory, ESPMode::ThreadSafe>& WeakFactory : Factories)
		{
			const TSharedPtr<ITmvMediaDemuxerFactory, ESPMode::ThreadSafe> Factory = WeakFactory.Pin();
			if (!Factory || Factory->GetName() != FName(TEXT("Tmv")))
			{
				continue;
			}
			const TSharedPtr<ITmvMediaDemuxer, ESPMode::ThreadSafe> Demuxer = Factory->CreateDemuxer();
			if (Demuxer && Demuxer->OpenFile(InPath) == ETmvMediaContainerResult::Success)
			{
				for (int32 Index = 0; Index < Demuxer->GetTrackCount(); ++Index)
				{
					FTmvMediaDemuxerTrackInfo Info;
					if (Demuxer->GetTrackInfo(Index, Info) == ETmvMediaContainerResult::Success)
					{
						Tracks.Add(MoveTemp(Info));
					}
				}
				Demuxer->Close();
			}
		}
		return Tracks;
	}

	const FTmvMediaDemuxerTrackInfo* FindTrack(const TArray<FTmvMediaDemuxerTrackInfo>& InTracks, ETmvMediaTrackType InType)
	{
		return InTracks.FindByPredicate([InType](const FTmvMediaDemuxerTrackInfo& Track) { return Track.TrackType == InType; });
	}

	/** Boxes of a sample entry (complete: size, type, payload) that have the given type. */
	TArray<const TArray<uint8>*> FindBoxes(const TArray<TArray<uint8>>& InBoxes, uint32 InType)
	{
		TArray<const TArray<uint8>*> Found;
		for (const TArray<uint8>& Box : InBoxes)
		{
			if (Box.Num() >= 8 && UE::TmvMedia::Utils::MakeFourCC(Box[4], Box[5], Box[6], Box[7]) == InType)
			{
				Found.Add(&Box);
			}
		}
		return Found;
	}

	bool LoadPng(const FString& InPath, FImage& OutImage)
	{
		TArray64<uint8> Bytes;
		IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		if (!FFileHelper::LoadFileToArray(Bytes, *InPath) || !ImageWrapperModule.DecompressImage(Bytes.GetData(), Bytes.Num(), OutImage))
		{
			return false;
		}
		OutImage.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		return true;
	}

	bool IsNearColor(const FColor& InA, const FColor& InB, int32 InTolerance)
	{
		return FMath::Abs(InA.R - InB.R) <= InTolerance && FMath::Abs(InA.G - InB.G) <= InTolerance && FMath::Abs(InA.B - InB.B) <= InTolerance;
	}

	/** The setting that turns frame pumping off (zero) or on; see UTmvMediaPlayerFrameProducer::PumpFrames. */
	IConsoleVariable* GetPumpBudgetVariable()
	{
		return IConsoleManager::Get().FindConsoleVariable(TEXT("TmvMedia.Transcode.MediaPlayer.PumpBudgetMs"));
	}

	/** The setting that has the producer run its player on a thread of the job's own (one) or on the game thread (zero). */
	IConsoleVariable* GetStepOnThreadVariable()
	{
		return IConsoleManager::Get().FindConsoleVariable(TEXT("TmvMedia.Transcode.MediaPlayer.StepOnThread"));
	}

	/** Counts the log lines that contain a text, such as the producer's end-of-run line only a job read on the step thread logs. */
	class FLogLineCounter : public FOutputDevice
	{
	public:
		explicit FLogLineCounter(const TCHAR* InNeedle)
			: Needle(InNeedle)
		{
		}

		const TCHAR* Needle;
		std::atomic<int32> Runs = 0;

		virtual void Serialize(const TCHAR* InText, ELogVerbosity::Type InVerbosity, const FName& InCategory) override
		{
			if (FCString::Strstr(InText, Needle))
			{
				++Runs;
			}
		}

		virtual bool CanBeUsedOnAnyThread() const override { return true; }
		virtual bool CanBeUsedOnMultipleThreads() const override { return true; }
	};

	/** A media player lifecycle manager that defers the next open until it's submitted, as Fortnite's does when it queues opens. */
	class FDeferringLifecycleManager : public IMediaPlayerLifecycleManagerDelegate
	{
	public:
		virtual bool OnMediaPlayerOpen(IControlRef InControl, IOpenRequestRef InOpenRequest) override
		{
			if (!bDefers)
			{
				return false;
			}
			Control = InControl;
			OpenRequest = InOpenRequest;
			bDefers = false;
			return true;
		}

		virtual void OnMediaPlayerCreated(IControlRef InControl) override {}
		virtual void OnMediaPlayerCreateFailed(IControlRef InControl) override {}
		virtual void OnMediaPlayerClosed(IControlRef InControl) override
		{
			const TSharedPtr<FMediaPlayerFacade, ESPMode::ThreadSafe> Facade = InControl.IsValid() ? InControl->GetFacade() : nullptr;
			const TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> Player = Facade.IsValid() ? Facade->GetPlayer() : nullptr;
			bClosedPlayerShutsDown = Player.IsValid() && Player->GetPlayerFeatureFlag(IMediaPlayer::EFeatureFlag::AllowShutdownOnClose);
			bClosed = true;
		}
		virtual void OnMediaPlayerDestroyed(IControlRef InControl) override { ++NumDestroyed; }
		virtual void OnMediaPlayerResourcesReleased(IControlRef InControl, uint32 InResourceFlags) override {}

		bool HasDeferredOpen() const { return Control.IsValid(); }

		int32 NumDestroyed = 0;
		bool bClosed = false;
		bool bClosedPlayerShutsDown = false;

		void SubmitDeferredOpen()
		{
			if (Control.IsValid())
			{
				Control->SubmitOpenRequest(MoveTemp(OpenRequest));
				Control.Reset();
			}
		}

	private:
		bool bDefers = true;
		IControlRef Control;
		IOpenRequestRef OpenRequest;
	};

	/** How the media player frame producer reads the player's frames. */
	enum class EReading
	{
		/** On the game thread, one frame per engine tick. */
		OnePerTick,
		/** On the game thread, frame after frame within each tick (UTmvMediaPlayerFrameProducer::PumpFrames). */
		Pumped,
		/** On a thread of the job's own (UTmvMediaPlayerFrameProducer::RunStepThread). */
		Stepped,
	};

	/** Frames with a white marker, skipping the frame numbers in InGaps. */
	bool WriteFramesWithGaps(const FString& InDir, const TArray<int32>& InGaps)
	{
		IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		for (int32 Frame = 0; Frame < NumFrames; ++Frame)
		{
			if (InGaps.Contains(Frame))
			{
				continue;
			}
			FImage Image(FrameSize.X, FrameSize.Y, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			TArrayView64<FColor> Pixels = Image.AsBGRA8();
			for (int32 Y = 0; Y < FrameSize.Y; ++Y)
			{
				for (int32 X = 0; X < FrameSize.X; ++X)
				{
					const bool bMarker = X < FrameSize.X / 2 && Y < FrameSize.Y / 2;
					Pixels[Y * FrameSize.X + X] = bMarker ? FColor::White : FrameColor(Frame);
				}
			}
			TArray64<uint8> Png;
			if (!ImageWrapperModule.CompressImage(Png, EImageFormat::PNG, Image, 0)
				|| !FFileHelper::SaveArrayToFile(Png, *FPaths::Combine(InDir, FString::Printf(TEXT("frame_%04d.png"), Frame))))
			{
				return false;
			}
		}
		return true;
	}

	/**
	 * Whether two folders hold the same frames: the same PNG file names, and pictures of the same size within
	 * InTolerance per channel. OutError says what differs.
	 */
	bool AreSameFrames(const FString& InDirA, const FString& InDirB, int32 InTolerance, int32& OutNumFrames, FString& OutError)
	{
		TArray<FString> FramesA;
		TArray<FString> FramesB;
		IFileManager::Get().FindFiles(FramesA, *InDirA, TEXT("png"));
		IFileManager::Get().FindFiles(FramesB, *InDirB, TEXT("png"));
		FramesA.Sort();
		FramesB.Sort();
		OutNumFrames = FramesA.Num();
		if (FramesA != FramesB)
		{
			OutError = FString::Printf(TEXT("%d frames against %d"), FramesA.Num(), FramesB.Num());
			return false;
		}
		for (const FString& Name : FramesA)
		{
			FImage A;
			FImage B;
			if (!LoadPng(FPaths::Combine(InDirA, Name), A) || !LoadPng(FPaths::Combine(InDirB, Name), B))
			{
				OutError = FString::Printf(TEXT("%s does not load"), *Name);
				return false;
			}
			if (A.SizeX != B.SizeX || A.SizeY != B.SizeY)
			{
				OutError = FString::Printf(TEXT("%s is %dx%d against %dx%d"), *Name, A.SizeX, A.SizeY, B.SizeX, B.SizeY);
				return false;
			}
			const TArrayView64<FColor> PixelsA = A.AsBGRA8();
			const TArrayView64<FColor> PixelsB = B.AsBGRA8();
			for (int64 Index = 0; Index < PixelsA.Num(); ++Index)
			{
				if (!IsNearColor(PixelsA[Index], PixelsB[Index], InTolerance))
				{
					OutError = FString::Printf(TEXT("%s differs at pixel %lld"), *Name, Index);
					return false;
				}
			}
		}
		return true;
	}
}

TEST_CLASS(FTmvMediaWmfTranscodeTests, "System.Plugins.TmvMedia.Wmf.Transcode")
{
	FString Dir;
	FString SourceMp4;
	TStrongObjectPtr<UTmvMediaTranscodeJob> Job;
	TSharedRef<bool> bFinished = MakeShared<bool>(false);

	/** Encodes the test frames and tone into an H.264 and AAC MP4, the source of the later steps. */
	void MakeSourceMp4(const TCHAR* InName)
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		Dir = MakeTestDir(InName);
		const FString FramesDir = FPaths::Combine(Dir, TEXT("Frames"));
		IFileManager::Get().MakeDirectory(*FramesDir, true);
		ASSERT_THAT(IsTrue(WriteFrames(FramesDir)));
		const FString Wav = FPaths::Combine(Dir, TEXT("Tone.wav"));
		ASSERT_THAT(IsTrue(WriteToneWav(Wav, static_cast<double>(NumFrames) / FrameRate)));

		FTmvMediaTranscodeListItem Item = MakeItem(FPaths::Combine(FramesDir, TEXT("frame_%04d.png")), FPaths::Combine(Dir, TEXT("Source")), true);
		Item.Settings.bUseMediaPlayer = false;
		Item.Settings.FrameRate = FFrameRate(FrameRate, 1);
		Item.Settings.bIncludeAudio = true;
		Item.Settings.AudioInputPath.FilePath = Wav;
		SourceMp4 = FPaths::Combine(Dir, TEXT("Source"), TEXT("Out.mp4"));
		*bFinished = false;
		Job = Enqueue(Item, bFinished);
	}

	TEST_METHOD(ImageSequenceEncodesToMp4WithItsSoundTrack)
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		MakeSourceMp4(TEXT("Encode"));
		TestCommandBuilder
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				const TArray<FTmvMediaDemuxerTrackInfo> Tracks = ReadTracks(SourceMp4);
				const FTmvMediaDemuxerTrackInfo* Video = FindTrack(Tracks, ETmvMediaTrackType::Video);
				const FTmvMediaDemuxerTrackInfo* Audio = FindTrack(Tracks, ETmvMediaTrackType::Audio);
				ASSERT_THAT(IsNotNull(Video));
				ASSERT_THAT(IsNotNull(Audio));
				if (Video && Audio)
				{
					ASSERT_THAT(AreEqual(UE::TmvMedia::Utils::MakeFourCC('a', 'v', 'c', '1'), Video->SampleEntryFormat));
					ASSERT_THAT(AreEqual(static_cast<uint32>(FrameSize.X), Video->DisplayWidth));
					ASSERT_THAT(AreEqual(static_cast<uint32>(FrameSize.Y), Video->DisplayHeight));
					ASSERT_THAT(AreEqual(static_cast<uint32>(NumFrames), Video->NumSamples));
					ASSERT_THAT(AreEqual(48000u, Audio->SamplingRate));
					ASSERT_THAT(AreEqual(static_cast<uint16>(2), Audio->NumberOfChannels));
					const double AudioSeconds = static_cast<double>(Audio->Duration) / Audio->Timescale;
					ASSERT_THAT(IsNear(2.0, AudioSeconds, 0.05));
				}
			});
	}

	void TransformTrimRateAndAudio(const TCHAR* InName)
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		MakeSourceMp4(InName);
		const FString OutputDir = FPaths::Combine(Dir, TEXT("Transformed"));
		TestCommandBuilder
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, OutputDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FTmvMediaTranscodeListItem Item = MakeItem(SourceMp4, OutputDir, true);
				// The crop holds the marker's bottom-right corner in its top-left quarter, so the turn is visible.
				Item.Settings.bEnableTransform = true;
				Item.Settings.Transform.CropOrigin = FIntPoint(80, 60);
				Item.Settings.Transform.CropSize = FIntPoint(160, 120);
				Item.Settings.Transform.RotationDegrees = 90.0;
				Item.Settings.Transform.CanvasSize = FIntPoint(120, 160);
				Item.Settings.bEnableTrim = true;
				Item.Settings.TrimStartSeconds = 0.5;
				Item.Settings.TrimDurationSeconds = 1.0;
				Item.Settings.bEnableOutputFrameRate = true;
				Item.Settings.OutputFrameRate = FFrameRate(12, 1);
				Item.Settings.bIncludeAudio = true;
				*bFinished = false;
				Job = Enqueue(Item, bFinished);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, OutputDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				const TArray<FTmvMediaDemuxerTrackInfo> Tracks = ReadTracks(FPaths::Combine(OutputDir, TEXT("Out.mp4")));
				const FTmvMediaDemuxerTrackInfo* Video = FindTrack(Tracks, ETmvMediaTrackType::Video);
				const FTmvMediaDemuxerTrackInfo* Audio = FindTrack(Tracks, ETmvMediaTrackType::Audio);
				ASSERT_THAT(IsNotNull(Video));
				ASSERT_THAT(IsNotNull(Audio));
				if (Video && Audio)
				{
					ASSERT_THAT(AreEqual(120u, Video->DisplayWidth));
					ASSERT_THAT(AreEqual(160u, Video->DisplayHeight));
					ASSERT_THAT(AreEqual(12u, Video->NumSamples));
					const double AudioSeconds = static_cast<double>(Audio->Duration) / Audio->Timescale;
					ASSERT_THAT(IsNear(1.0, AudioSeconds, 0.05));
				}

				// Read the output's first frame back to check its pixels.
				FTmvMediaTranscodeListItem Item = MakeItem(FPaths::Combine(OutputDir, TEXT("Out.mp4")), FPaths::Combine(Dir, TEXT("TransformedFrame")), false);
				Item.Settings.bEnableTrim = true;
				Item.Settings.TrimDurationSeconds = 1.0 / 12.0;
				*bFinished = false;
				Job = Enqueue(Item, bFinished);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FImage Frame;
				ASSERT_THAT(IsTrue(LoadPng(FPaths::Combine(Dir, TEXT("TransformedFrame"), TEXT("Out00000.png")), Frame)));
				ASSERT_THAT(AreEqual(120, Frame.SizeX));
				ASSERT_THAT(AreEqual(160, Frame.SizeY));
				const TArrayView64<FColor> Pixels = Frame.AsBGRA8();
				// Turned a quarter clockwise, the crop's top-left (marker) is on the top right; the output starts at the
				// trim start, 0.5 s, which is source frame 12.
				const FColor TopRight = Pixels[40 * 120 + 90];
				const FColor BottomLeft = Pixels[120 * 120 + 30];
				const FColor TopLeft = Pixels[40 * 120 + 30];
				ASSERT_THAT(IsTrue(IsNearColor(TopRight, FColor::White, 10)));
				ASSERT_THAT(IsTrue(IsNearColor(BottomLeft, FrameColor(12), 10)));
				ASSERT_THAT(IsTrue(IsNearColor(TopLeft, FrameColor(12), 10)));
			});
	}

	/** One frame out, from its time: it is the frame shown then, turned the way the transform says. */
	void SingleFrameExtraction(const TCHAR* InName)
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		MakeSourceMp4(InName);
		const FString OutputDir = FPaths::Combine(Dir, TEXT("Frame"));
		TestCommandBuilder
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, OutputDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FTmvMediaTranscodeListItem Item = MakeItem(SourceMp4, OutputDir, false);
				Item.Settings.bEnableTrim = true;
				Item.Settings.TrimStartSeconds = 1.0;
				Item.Settings.TrimDurationSeconds = 1.0 / FrameRate;
				Item.Settings.bEnableTransform = true;
				Item.Settings.Transform.bFlipHorizontal = true;
				*bFinished = false;
				Job = Enqueue(Item, bFinished);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, OutputDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				TArray<FString> Pngs;
				IFileManager::Get().FindFiles(Pngs, *OutputDir, TEXT("png"));
				ASSERT_THAT(AreEqual(1, Pngs.Num()));
				FImage Frame;
				ASSERT_THAT(IsTrue(Pngs.Num() == 1 && LoadPng(FPaths::Combine(OutputDir, Pngs[0]), Frame)));
				ASSERT_THAT(AreEqual(FrameSize.X, Frame.SizeX));
				const TArrayView64<FColor> Pixels = Frame.AsBGRA8();
				// Frame 24 is the one on screen at 1 s; flipped, the marker is on the top right.
				const FColor Body = Pixels[(FrameSize.Y * 3 / 4) * FrameSize.X + FrameSize.X / 2];
				const FColor TopRight = Pixels[(FrameSize.Y / 4) * FrameSize.X + FrameSize.X * 3 / 4];
				const FColor TopLeft = Pixels[(FrameSize.Y / 4) * FrameSize.X + FrameSize.X / 4];
				ASSERT_THAT(IsTrue(IsNearColor(Body, FrameColor(24), 8)));
				ASSERT_THAT(IsTrue(IsNearColor(TopRight, FColor::White, 8)));
				ASSERT_THAT(IsTrue(IsNearColor(TopLeft, FrameColor(24), 8)));
			});
	}

	TEST_METHOD(VideoTransformsTrimsChangesRateAndKeepsAudio)
	{
		TransformTrimRateAndAudio(TEXT("Transform"));
	}

	TEST_METHOD(SingleFrameExtractionKeepsFrameIdentityAndOrientation)
	{
		SingleFrameExtraction(TEXT("Frame"));
	}

	/** The pump and step thread settings at the start of the test, restored after it. */
	float PumpBudgetMsBefore = 0.0f;
	int32 StepOnThreadBefore = 1;
	UE::TmvMedia::Wmf::Tests::FLogLineCounter StepThreadRuns{TEXT("Transcode Frame Producer: step thread stepped")};
	int32 StepThreadRunsAtEnqueue = 0;
	UE::TmvMedia::Wmf::Tests::FLogLineCounter StepThreadStarts{TEXT("Transcode Frame Producer: running the player on the step thread.")};
	int32 StepThreadStartsAtEnqueue = 0;
	TSharedPtr<UE::TmvMedia::Wmf::Tests::FDeferringLifecycleManager> DeferringManager;
	IMediaPlayerLifecycleManagerDelegate* PreviousLifecycleManager = nullptr;

	BEFORE_EACH()
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		if (IConsoleVariable* PumpBudget = GetPumpBudgetVariable())
		{
			PumpBudgetMsBefore = PumpBudget->GetFloat();
		}
		if (IConsoleVariable* StepOnThread = GetStepOnThreadVariable())
		{
			StepOnThreadBefore = StepOnThread->GetInt();
		}
		GLog->AddOutputDevice(&StepThreadRuns);
		GLog->AddOutputDevice(&StepThreadStarts);
	}

	AFTER_EACH()
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		GLog->RemoveOutputDevice(&StepThreadRuns);
		GLog->RemoveOutputDevice(&StepThreadStarts);
		if (DeferringManager.IsValid())
		{
			DeferringManager->SubmitDeferredOpen();
			FModuleManager::LoadModuleChecked<IMediaModule>("Media").SetPlayerLifecycleManagerDelegate(PreviousLifecycleManager);
			DeferringManager.Reset();
		}
		SetPumpBudgetMs(PumpBudgetMsBefore);
		if (IConsoleVariable* StepOnThread = GetStepOnThreadVariable())
		{
			StepOnThread->Set(StepOnThreadBefore, ECVF_SetByCode);
		}
	}

	/** Sets the pump budget; zero has the producer read one frame per engine tick. */
	void SetPumpBudgetMs(float InBudgetMs)
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		if (IConsoleVariable* PumpBudget = GetPumpBudgetVariable())
		{
			PumpBudget->Set(InBudgetMs, ECVF_SetByCode);
		}
	}

	/** Whether the last job was read on the step thread, rather than handed back to the game thread's pump. */
	bool WasReadOnStepThread()
	{
		GLog->Flush();
		return StepThreadRuns.Runs > StepThreadRunsAtEnqueue;
	}

	/** Enqueues InItem, its frames read as InReading says. */
	void EnqueueReadingAs(FTmvMediaTranscodeListItem& InItem, UE::TmvMedia::Wmf::Tests::EReading InReading)
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		IConsoleVariable* StepOnThread = GetStepOnThreadVariable();
		ASSERT_THAT(IsNotNull(StepOnThread));
		const int32 StepOnThreadWanted = (InReading == EReading::Stepped) ? 1 : 0;
		StepOnThread->Set(StepOnThreadWanted, ECVF_SetByCode);
		// A value set with a higher priority (the console, an ini) wins over this one, and the arm wouldn't read as asked.
		ASSERT_THAT(AreEqual(StepOnThread->GetInt(), StepOnThreadWanted));
		SetPumpBudgetMs(InReading == EReading::OnePerTick ? 0.0f : FMath::Max(PumpBudgetMsBefore, 20.0f));
		StepThreadRunsAtEnqueue = StepThreadRuns.Runs;
		StepThreadStartsAtEnqueue = StepThreadStarts.Runs;
		*bFinished = false;
		Job = Enqueue(InItem, bFinished);
	}

	void AssertSameFrames(const FString& InDirA, const FString& InDirB, int32 InExpectedFrames)
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		int32 NumFramesRead = 0;
		FString Error;
		const bool bSame = AreSameFrames(InDirA, InDirB, 2, NumFramesRead, Error);
		ASSERT_THAT(IsTrue(bSame, Error));
		ASSERT_THAT(AreEqual(InExpectedFrames, NumFramesRead));
	}

	/**
	 * Reading frame after frame within a tick, or on the step thread, keeps the frames reading one per tick keeps, through
	 * trim and rate.
	 */
	TEST_METHOD(PumpedReadingKeepsTheFramesOfReadingOnePerTick)
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		MakeSourceMp4(TEXT("PumpParity"));
		const FString TickedDir = FPaths::Combine(Dir, TEXT("Ticked"));
		const FString PumpedDir = FPaths::Combine(Dir, TEXT("Pumped"));
		const FString SteppedDir = FPaths::Combine(Dir, TEXT("Stepped"));
		auto MakeFramesItem = [this](const FString& InOutputDir)
		{
			FTmvMediaTranscodeListItem Item = MakeItem(SourceMp4, InOutputDir, false);
			Item.Settings.bEnableTrim = true;
			Item.Settings.TrimStartSeconds = 0.25;
			Item.Settings.TrimDurationSeconds = 1.0;
			Item.Settings.bEnableOutputFrameRate = true;
			Item.Settings.OutputFrameRate = FFrameRate(30, 1);
			Item.Settings.bEnableTransform = true;
			Item.Settings.Transform.bFlipHorizontal = true;
			return Item;
		};
		TestCommandBuilder
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, MakeFramesItem, TickedDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FTmvMediaTranscodeListItem Item = MakeFramesItem(TickedDir);
				EnqueueReadingAs(Item, EReading::OnePerTick);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, MakeFramesItem, PumpedDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FTmvMediaTranscodeListItem Item = MakeFramesItem(PumpedDir);
				EnqueueReadingAs(Item, EReading::Pumped);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, MakeFramesItem, SteppedDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FTmvMediaTranscodeListItem Item = MakeFramesItem(SteppedDir);
				EnqueueReadingAs(Item, EReading::Stepped);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, TickedDir, PumpedDir, SteppedDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				ASSERT_THAT(IsTrue(WasReadOnStepThread()));
				AssertSameFrames(TickedDir, PumpedDir, 30);
				AssertSameFrames(TickedDir, SteppedDir, 30);
			});
	}

	/**
	 * An output rate below half the source's drops the first source frame before it is captured; the step thread still
	 * reads the frames reading one per tick keeps.
	 */
	TEST_METHOD(SteppedReadingAtALowOutputRate)
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		MakeSourceMp4(TEXT("LowRate"));
		const FString TickedDir = FPaths::Combine(Dir, TEXT("Ticked"));
		const FString SteppedDir = FPaths::Combine(Dir, TEXT("Stepped"));
		auto MakeFramesItem = [this](const FString& InOutputDir)
		{
			FTmvMediaTranscodeListItem Item = MakeItem(SourceMp4, InOutputDir, false);
			Item.Settings.bEnableOutputFrameRate = true;
			Item.Settings.OutputFrameRate = FFrameRate(5, 1);
			return Item;
		};
		TestCommandBuilder
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, MakeFramesItem, TickedDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FTmvMediaTranscodeListItem Item = MakeFramesItem(TickedDir);
				EnqueueReadingAs(Item, EReading::OnePerTick);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, MakeFramesItem, SteppedDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FTmvMediaTranscodeListItem Item = MakeFramesItem(SteppedDir);
				EnqueueReadingAs(Item, EReading::Stepped);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, TickedDir, SteppedDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				ASSERT_THAT(IsTrue(WasReadOnStepThread()));
				AssertSameFrames(TickedDir, SteppedDir, 10);
			});
	}

	/**
	 * With a lifecycle manager that defers the open, as Fortnite's does, the step thread starts only once the open is
	 * submitted (the player doesn't exist before), and reads the same frames as the pump.
	 */
	TEST_METHOD(SteppedReadingWaitsForADeferredOpen)
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		if (FModuleManager::LoadModuleChecked<IMediaModule>("Media").GetPlayerLifecycleManagerDelegate() != nullptr)
		{
			TestRunner->AddInfo(TEXT("A media player lifecycle manager is installed: skipped, the test installs its own."));
			return;
		}
		MakeSourceMp4(TEXT("DeferredOpen"));
		const FString PumpedDir = FPaths::Combine(Dir, TEXT("Pumped"));
		const FString SteppedDir = FPaths::Combine(Dir, TEXT("Stepped"));
		const TSharedRef<int32> TicksDeferred = MakeShared<int32>(0);
		const TSharedRef<int32> StartsAtSubmit = MakeShared<int32>(0);
		TestCommandBuilder
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, PumpedDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FTmvMediaTranscodeListItem Item = MakeItem(SourceMp4, PumpedDir, false);
				EnqueueReadingAs(Item, EReading::Pumped);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, SteppedDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				IMediaModule& MediaModule = FModuleManager::LoadModuleChecked<IMediaModule>("Media");
				PreviousLifecycleManager = MediaModule.GetPlayerLifecycleManagerDelegate();
				DeferringManager = MakeShared<FDeferringLifecycleManager>();
				MediaModule.SetPlayerLifecycleManagerDelegate(DeferringManager.Get());
				FTmvMediaTranscodeListItem Item = MakeItem(SourceMp4, SteppedDir, false);
				EnqueueReadingAs(Item, EReading::Stepped);
			})
			.Until([this, TicksDeferred, StartsAtSubmit]()
			{
				// Hold the open for a few ticks, then submit it on the game thread, as the manager's own ticker would.
				if (!DeferringManager->HasDeferredOpen() || ++*TicksDeferred < 10)
				{
					return false;
				}
				GLog->Flush();
				*StartsAtSubmit = StepThreadStarts.Runs;
				DeferringManager->SubmitDeferredOpen();
				return true;
			}, FTimespan::FromSeconds(30.0))
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, PumpedDir, SteppedDir, StartsAtSubmit]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				ASSERT_THAT(AreEqual(StepThreadStartsAtEnqueue, *StartsAtSubmit));
				ASSERT_THAT(IsTrue(WasReadOnStepThread()));
				AssertSameFrames(PumpedDir, SteppedDir, NumFrames);
			})
			// Closed, a player that shuts down on close is destroyed on the game thread, without waiting for garbage collection.
			.Until([this]()
			{
				return DeferringManager->NumDestroyed > 0 || (DeferringManager->bClosed && !DeferringManager->bClosedPlayerShutsDown);
			}, FTimespan::FromSeconds(10.0))
			.Then([this]()
			{
				ASSERT_THAT(IsTrue(DeferringManager->bClosed));
				if (!DeferringManager->bClosedPlayerShutsDown)
				{
					TestRunner->AddInfo(TEXT("The player doesn't shut down on close: it keeps its native player, as on the pump path."));
					return;
				}
				ASSERT_THAT(IsTrue(DeferringManager->NumDestroyed > 0));
			});
	}

	/** A TMV transcode, with mips, writes the same frames read pumped, one per tick or on the step thread. */
	TEST_METHOD(TmvTranscodeIsTheSamePumpedOrOnePerTick)
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		MakeSourceMp4(TEXT("PumpTmv"));
		const TSharedPtr<ITmvMediaEncoderFactory, ESPMode::ThreadSafe> Apv = ITmvMediaModule::GetOrLoad().FindEncoderFactory(TEXT("OpenApv"));
		ASSERT_THAT(IsTrue(Apv.IsValid()));
		auto MakeTmvItem = [this, Apv](const FString& InOutputDir)
		{
			FTmvMediaTranscodeListItem Item = MakeItem(SourceMp4, InOutputDir, true);
			Item.Settings.Muxer.Name = TEXT("Tmv");
			Item.Settings.bEnableMipMapping = true;
			Apv->GetEncoderOptions(Item.EncoderOptions);
			return Item;
		};
		auto MakeReadBackItem = [this](const FString& InTmvDir, const FString& InOutputDir)
		{
			return MakeItem(FPaths::Combine(InTmvDir, TEXT("Out.tmv")), InOutputDir, false);
		};
		const FString TickedTmv = FPaths::Combine(Dir, TEXT("TickedTmv"));
		const FString PumpedTmv = FPaths::Combine(Dir, TEXT("PumpedTmv"));
		const FString SteppedTmv = FPaths::Combine(Dir, TEXT("SteppedTmv"));
		TestCommandBuilder
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, MakeTmvItem, TickedTmv]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FTmvMediaTranscodeListItem Item = MakeTmvItem(TickedTmv);
				EnqueueReadingAs(Item, EReading::OnePerTick);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, MakeTmvItem, PumpedTmv]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FTmvMediaTranscodeListItem Item = MakeTmvItem(PumpedTmv);
				EnqueueReadingAs(Item, EReading::Pumped);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, MakeTmvItem, SteppedTmv]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FTmvMediaTranscodeListItem Item = MakeTmvItem(SteppedTmv);
				EnqueueReadingAs(Item, EReading::Stepped);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, MakeReadBackItem, TickedTmv, PumpedTmv, SteppedTmv]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				ASSERT_THAT(IsTrue(WasReadOnStepThread()));
				for (const FString& TmvDir : { TickedTmv, PumpedTmv, SteppedTmv })
				{
					const TArray<FTmvMediaDemuxerTrackInfo> Tracks = ReadTracks(FPaths::Combine(TmvDir, TEXT("Out.tmv")));
					const FTmvMediaDemuxerTrackInfo* Video = FindTrack(Tracks, ETmvMediaTrackType::Video);
					ASSERT_THAT(IsNotNull(Video));
					ASSERT_THAT(AreEqual(static_cast<uint32>(NumFrames), Video ? Video->NumSamples : 0u));
				}
				FTmvMediaTranscodeListItem Item = MakeReadBackItem(TickedTmv, FPaths::Combine(Dir, TEXT("TickedFrames")));
				EnqueueReadingAs(Item, EReading::Pumped);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, MakeReadBackItem, PumpedTmv]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FTmvMediaTranscodeListItem Item = MakeReadBackItem(PumpedTmv, FPaths::Combine(Dir, TEXT("PumpedFrames")));
				EnqueueReadingAs(Item, EReading::Pumped);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, MakeReadBackItem, SteppedTmv]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FTmvMediaTranscodeListItem Item = MakeReadBackItem(SteppedTmv, FPaths::Combine(Dir, TEXT("SteppedFrames")));
				EnqueueReadingAs(Item, EReading::Pumped);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this]()
			{
				using namespace UE::TmvMedia::Wmf::Tests;
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				AssertSameFrames(FPaths::Combine(Dir, TEXT("TickedFrames")), FPaths::Combine(Dir, TEXT("PumpedFrames")), NumFrames);
				AssertSameFrames(FPaths::Combine(Dir, TEXT("TickedFrames")), FPaths::Combine(Dir, TEXT("SteppedFrames")), NumFrames);
			});
	}

	/**
	 * Checks the video track of an APV container output: an 'apv1' sample entry with the 'apvC' box the APV ISOBMFF
	 * binding requires (a FullBox, version 0, holding configuration version 1 and InNumEntries configuration entries),
	 * and a 'colr' box.
	 */
	void AssertApvSampleEntry(const FString& InPath, uint8 InNumEntries)
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		using UE::TmvMedia::Utils::MakeFourCC;
		const TArray<FTmvMediaDemuxerTrackInfo> Tracks = ReadTracks(InPath);
		const FTmvMediaDemuxerTrackInfo* Video = FindTrack(Tracks, ETmvMediaTrackType::Video);
		ASSERT_THAT(IsNotNull(Video));
		if (!Video)
		{
			return;
		}
		ASSERT_THAT(AreEqual(MakeFourCC('a', 'p', 'v', '1'), Video->SampleEntryFormat));

		const TArray<const TArray<uint8>*> Apvc = FindBoxes(Video->CodecSpecificBoxes, MakeFourCC('a', 'p', 'v', 'C'));
		ASSERT_THAT(AreEqual(1, Apvc.Num()));
		const TArray<uint8>& Box = *Apvc[0];
		ASSERT_THAT(IsTrue(Box.Num() > 14));
		ASSERT_THAT(IsTrue(Box[8] == 0 && Box[9] == 0 && Box[10] == 0 && Box[11] == 0));	// version, flags
		ASSERT_THAT(AreEqual(static_cast<uint8>(1), Box[12]));	// configurationVersion
		ASSERT_THAT(AreEqual(InNumEntries, Box[13]));	// number_of_configuration_entry

		ASSERT_THAT(AreEqual(1, FindBoxes(Video->CodecSpecificBoxes, MakeFourCC('c', 'o', 'l', 'r')).Num()));
	}

	/** The APV container outputs carry the decoder configuration of their sample entry: a TMV with mips and an APV MP4. */
	TEST_METHOD(ApvContainerOutputsCarryTheirDecoderConfiguration)
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		MakeSourceMp4(TEXT("ApvConfig"));
		const TSharedPtr<ITmvMediaEncoderFactory, ESPMode::ThreadSafe> Apv = ITmvMediaModule::GetOrLoad().FindEncoderFactory(TEXT("OpenApv"));
		ASSERT_THAT(IsTrue(Apv.IsValid()));
		auto MakeApvItem = [this, Apv](const FString& InOutputDir, const TCHAR* InMuxerName, bool bInEnableMips)
		{
			FTmvMediaTranscodeListItem Item = MakeItem(SourceMp4, InOutputDir, true);
			Item.Settings.Muxer.Name = InMuxerName;
			Item.Settings.bEnableMipMapping = bInEnableMips;
			Apv->GetEncoderOptions(Item.EncoderOptions);
			return Item;
		};
		const FString TmvDir = FPaths::Combine(Dir, TEXT("Tmv"));
		const FString Mp4Dir = FPaths::Combine(Dir, TEXT("ApvMp4"));
		TestCommandBuilder
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, MakeApvItem, TmvDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				*bFinished = false;
				Job = Enqueue(MakeApvItem(TmvDir, TEXT("Tmv"), true), bFinished);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, MakeApvItem, TmvDir, Mp4Dir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				AssertApvSampleEntry(FPaths::Combine(TmvDir, TEXT("Out.tmv")), 2);	// primary frames, mips
				*bFinished = false;
				Job = Enqueue(MakeApvItem(Mp4Dir, TEXT("ApvMp4"), false), bFinished);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, Mp4Dir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				AssertApvSampleEntry(FPaths::Combine(Mp4Dir, TEXT("Out.mp4")), 1);	// primary frames
			});
	}

	/**
	 * An image sequence read by the image media player, with a gap it fills with the frame before it (samples without
	 * pixels), gives the same frames pumped, one per tick or on the step thread.
	 */
	TEST_METHOD(ImageSequenceWithAGapIsTheSamePumpedOrOnePerTick)
	{
		using namespace UE::TmvMedia::Wmf::Tests;
		Dir = MakeTestDir(TEXT("PumpImgMedia"));
		const FString FramesDir = FPaths::Combine(Dir, TEXT("Frames"));
		IFileManager::Get().MakeDirectory(*FramesDir, true);
		ASSERT_THAT(IsTrue(WriteFramesWithGaps(FramesDir, { 10, 11 })));
		const FString FirstFrame = FPaths::Combine(FramesDir, TEXT("frame_0000.png"));
		const FString TickedDir = FPaths::Combine(Dir, TEXT("Ticked"));
		const FString PumpedDir = FPaths::Combine(Dir, TEXT("Pumped"));
		const FString SteppedDir = FPaths::Combine(Dir, TEXT("Stepped"));
		FTmvMediaTranscodeListItem TickedItem = MakeItem(FirstFrame, TickedDir, false);
		EnqueueReadingAs(TickedItem, EReading::OnePerTick);
		TestCommandBuilder
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, FirstFrame, PumpedDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FTmvMediaTranscodeListItem PumpedItem = MakeItem(FirstFrame, PumpedDir, false);
				EnqueueReadingAs(PumpedItem, EReading::Pumped);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, FirstFrame, SteppedDir]()
			{
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				FTmvMediaTranscodeListItem SteppedItem = MakeItem(FirstFrame, SteppedDir, false);
				EnqueueReadingAs(SteppedItem, EReading::Stepped);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, TickedDir, PumpedDir, SteppedDir]()
			{
				using namespace UE::TmvMedia::Wmf::Tests;
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				ASSERT_THAT(IsTrue(WasReadOnStepThread()));
				AssertSameFrames(TickedDir, PumpedDir, NumFrames);
				AssertSameFrames(TickedDir, SteppedDir, NumFrames);
			});
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
