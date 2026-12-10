// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TmvMediaWmfMp4Muxer.h"

#include "Async/Async.h"
#include "Async/ParallelFor.h"
#include "HAL/FileManager.h"
#include "Internationalization/Internationalization.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "Templates/RefCounting.h"
#include "TmvMediaWmfAudioReader.h"
#include "TmvMediaWmfLog.h"
#include "Utils/TmvMediaUtils.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include "Windows/WindowsPlatformMisc.h"
THIRD_PARTY_INCLUDES_START
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <codecapi.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace UE::TmvMedia::Wmf
{
	namespace Mp4Muxer
	{
		constexpr uint64 HundredNanosecondsPerSecond = 10000000;

		/** Largest audio chunk written at once, in sample frames. */
		constexpr int64 MaxAudioChunkFrames = 4096;

		/**
		 * Converts BGRA8 to NV12 with BT.709 limited-range coefficients, chroma averaged over each 2x2 block. Done here
		 * rather than by Media Foundation's colour converter, which picks BT.601 or BT.709 by itself depending on the
		 * encoder it ends up in front of, while the stream is tagged BT.709 either way.
		 */
		void ConvertBgraToNv12(const uint8* InBgra, int64 InStride, uint32 InWidth, uint32 InHeight, uint8* OutNv12)
		{
			constexpr double Kr = 0.2126;
			constexpr double Kb = 0.0722;
			constexpr double Kg = 1.0 - Kr - Kb;
			constexpr double LumaScale = 219.0 / 255.0;
			constexpr double ChromaScale = 224.0 / 255.0;
			constexpr int32 Shift = 16;
			constexpr int32 One = 1 << Shift;
			constexpr int32 YR = static_cast<int32>(Kr * LumaScale * One + 0.5);
			constexpr int32 YG = static_cast<int32>(Kg * LumaScale * One + 0.5);
			constexpr int32 YB = static_cast<int32>(Kb * LumaScale * One + 0.5);
			// Cb = (B - Y) / (2 (1 - Kb)), Cr = (R - Y) / (2 (1 - Kr)), scaled to 224 codes.
			const int32 UR = static_cast<int32>(FMath::RoundToDouble(-Kr / (2.0 * (1.0 - Kb)) * ChromaScale * One));
			const int32 UG = static_cast<int32>(FMath::RoundToDouble(-Kg / (2.0 * (1.0 - Kb)) * ChromaScale * One));
			const int32 UB = static_cast<int32>(FMath::RoundToDouble(0.5 * ChromaScale * One));
			const int32 VR = static_cast<int32>(FMath::RoundToDouble(0.5 * ChromaScale * One));
			const int32 VG = static_cast<int32>(FMath::RoundToDouble(-Kg / (2.0 * (1.0 - Kr)) * ChromaScale * One));
			const int32 VB = static_cast<int32>(FMath::RoundToDouble(-Kb / (2.0 * (1.0 - Kr)) * ChromaScale * One));

			uint8* LumaPlane = OutNv12;
			uint8* ChromaPlane = OutNv12 + static_cast<int64>(InWidth) * InHeight;
			ParallelFor(InHeight / 2, [InBgra, InStride, InWidth, LumaPlane, ChromaPlane, YR, YG, YB, UR, UG, UB, VR, VG, VB](int32 BlockRow)
			{
				for (uint32 BlockX = 0; BlockX < InWidth / 2; ++BlockX)
				{
					int32 SumR = 0;
					int32 SumG = 0;
					int32 SumB = 0;
					for (int32 DY = 0; DY < 2; ++DY)
					{
						const uint32 Y = BlockRow * 2 + DY;
						const uint8* Row = InBgra + Y * InStride;
						for (int32 DX = 0; DX < 2; ++DX)
						{
							const uint32 X = BlockX * 2 + DX;
							const uint8* Pixel = Row + X * 4;
							const int32 B = Pixel[0];
							const int32 G = Pixel[1];
							const int32 R = Pixel[2];
							LumaPlane[static_cast<int64>(Y) * InWidth + X] = static_cast<uint8>(16 + ((YR * R + YG * G + YB * B + (One >> 1)) >> Shift));
							SumR += R;
							SumG += G;
							SumB += B;
						}
					}
					// Sums of four pixels: the extra two bits of the shift average them.
					const int32 U = 128 + ((UR * SumR + UG * SumG + UB * SumB + (One << 1)) >> (Shift + 2));
					const int32 V = 128 + ((VR * SumR + VG * SumG + VB * SumB + (One << 1)) >> (Shift + 2));
					uint8* Chroma = ChromaPlane + static_cast<int64>(BlockRow) * InWidth + BlockX * 2;
					Chroma[0] = static_cast<uint8>(FMath::Clamp(U, 16, 240));
					Chroma[1] = static_cast<uint8>(FMath::Clamp(V, 16, 240));
				}
			});
		}

		/** Bits per second for the video: enough for an intermediate that is re-encoded later without visible loss. */
		uint32 GetVideoBitRate(int32 InWidth, int32 InHeight, double InFrameRate)
		{
			constexpr double BitsPerPixel = 0.2;
			const double BitRate = static_cast<double>(InWidth) * InHeight * FMath::Max(InFrameRate, 1.0) * BitsPerPixel;
			return static_cast<uint32>(FMath::Clamp(BitRate, 1.0e6, 120.0e6));
		}
	}

	FTmvMediaWmfMp4Muxer::FTmvMediaWmfMp4Muxer()
		: FrameArrived(EEventMode::AutoReset)
		, WorkerDone(EEventMode::ManualReset)
	{
	}

	FTmvMediaWmfMp4Muxer::~FTmvMediaWmfMp4Muxer()
	{
		bAbort = true;
		FrameArrived->Trigger();
		if (bWorkerRunning)
		{
			WorkerDone->Wait();
		}
	}

	ETmvMediaContainerResult FTmvMediaWmfMp4Muxer::Configure(const FTmvMediaMuxerConfig& InConfig)
	{
		if (InConfig.OutputFilename.IsEmpty())
		{
			SetError(TEXT("No output file name."));
			return ETmvMediaContainerResult::Fail;
		}
		Config = InConfig;
		return ETmvMediaContainerResult::Success;
	}

	int32 FTmvMediaWmfMp4Muxer::AddTrack(const FTmvMediaMuxerTrackConfig& InTrackConfig)
	{
		if (bHasVideoTrack || InTrackConfig.TrackType != ETmvMediaTrackType::Video)
		{
			SetError(TEXT("The MP4 muxer takes one video track; audio comes from the configured audio source."));
			return INDEX_NONE;
		}
		if (InTrackConfig.SampleEntryFormat != UE::TmvMedia::Utils::MakeFourCC('B', 'G', 'R', 'A'))
		{
			SetError(TEXT("The MP4 muxer encodes BGRA8 frames: use the Bgra8 encoder."));
			return INDEX_NONE;
		}
		if (InTrackConfig.DisplayWidth < 2 || InTrackConfig.DisplayHeight < 2 || InTrackConfig.Timescale == 0 || InTrackConfig.ConstantSampleDuration == 0)
		{
			SetError(FString::Printf(TEXT("Invalid video track: %ux%u at %u/%u."), InTrackConfig.DisplayWidth, InTrackConfig.DisplayHeight, InTrackConfig.Timescale, InTrackConfig.ConstantSampleDuration));
			return INDEX_NONE;
		}
		VideoTrack = InTrackConfig;
		bHasVideoTrack = true;
		return 0;
	}

	ETmvMediaContainerResult FTmvMediaWmfMp4Muxer::Start(FSampleRequestDelegate InSampleRequestDelegate, FStatusDelegate InStatusDelegate)
	{
		if (!bHasVideoTrack)
		{
			SetError(TEXT("No video track."));
			return ETmvMediaContainerResult::Fail;
		}

		SampleRequestDelegate = MoveTemp(InSampleRequestDelegate);
		StatusDelegate = MoveTemp(InStatusDelegate);
		bWorkerRunning = true;
		WorkerDone->Reset();

		// The worker keeps the muxer alive for as long as it runs.
		Async(EAsyncExecution::Thread, [This = AsShared()]()
		{
			This->bSucceeded = This->Run();
			if (!This->bSucceeded && This->bOutputCreated)
			{
				// Run released the sink writer: what it wrote can't be played, and an empty file would pass for an output.
				IFileManager::Get().Delete(*This->Config.OutputFilename, /*bRequireExists*/ false, /*bEvenReadOnly*/ false, /*bQuiet*/ true);
			}
			This->StatusDelegate.ExecuteIfBound(This->bSucceeded ? EStatus::Finished : EStatus::Failed);
			This->bWorkerRunning = false;
			This->WorkerDone->Trigger();
		});
		return ETmvMediaContainerResult::Success;
	}

	ETmvMediaContainerResult FTmvMediaWmfMp4Muxer::AddSample(int32 InTrackIndex, const FTmvMediaMuxerSample& InSample)
	{
		if (InTrackIndex != 0)
		{
			SetError(FString::Printf(TEXT("No track %d."), InTrackIndex));
			return ETmvMediaContainerResult::Fail;
		}

		FFrame Frame;
		Frame.Data = TArray64<uint8>(InSample.Data.GetData(), InSample.Data.Num());
		Frame.bIsFinal = InSample.bIsFinalSample;
		{
			FScopeLock ScopeLock(&Lock);
			ReceivedFrames.Add(InSample.SampleNumber, MoveTemp(Frame));
		}
		FrameArrived->Trigger();
		return ETmvMediaContainerResult::Success;
	}

	ETmvMediaContainerResult FTmvMediaWmfMp4Muxer::Finalize()
	{
		// Called once the transcode has stopped sending frames: a worker still waiting for one would wait forever.
		bAbort = true;
		FrameArrived->Trigger();
		if (bWorkerRunning)
		{
			WorkerDone->Wait();
		}
		return bSucceeded ? ETmvMediaContainerResult::Success : ETmvMediaContainerResult::Fail;
	}

	FString FTmvMediaWmfMp4Muxer::GetLastError() const
	{
		FScopeLock ScopeLock(&Lock);
		return LastError;
	}

	void FTmvMediaWmfMp4Muxer::SetError(const FString& InError)
	{
		UE_LOGF(LogTmvMediaWmf, Error, "MP4 muxer: %ls", *InError);
		FScopeLock ScopeLock(&Lock);
		if (LastError.IsEmpty())
		{
			LastError = InError;
		}
	}

	bool FTmvMediaWmfMp4Muxer::WaitForFrame(uint32 InSampleNumber, FFrame& OutFrame)
	{
		while (!bAbort)
		{
			{
				FScopeLock ScopeLock(&Lock);
				if (FFrame* Found = ReceivedFrames.Find(InSampleNumber))
				{
					OutFrame = MoveTemp(*Found);
					ReceivedFrames.Remove(InSampleNumber);
					return true;
				}
			}
			FrameArrived->Wait(FTimespan::FromMilliseconds(100));
		}
		return false;
	}

#if PLATFORM_WINDOWS
	bool FTmvMediaWmfMp4Muxer::Run()
	{
		using namespace Mp4Muxer;

		if (!FWindowsPlatformMisc::CoInitialize(ECOMModel::Multithreaded))
		{
			SetError(TEXT("Failed to initialize COM."));
			return false;
		}
		ON_SCOPE_EXIT
		{
			FWindowsPlatformMisc::CoUninitialize();
		};
		if (FAILED(MFStartup(MF_VERSION)))
		{
			SetError(TEXT("Failed to start Media Foundation."));
			return false;
		}
		ON_SCOPE_EXIT
		{
			MFShutdown();
		};

		// The source's audio, decoded up front: an audio track that cannot be carried fails the job rather than
		// silently leaving the output mute.
		FAudioPcm Audio;
		if (!Config.AudioSourceFilename.IsEmpty())
		{
			FString AudioError;
			switch (ReadAudioPcm(Config.AudioSourceFilename, Config.AudioStartTime, Config.AudioDuration, Audio, AudioError))
			{
			case EAudioReadResult::Read:
				ConformForAac(Audio);
				break;
			case EAudioReadResult::NoAudio:
				UE_LOGF(LogTmvMediaWmf, Verbose, "MP4 muxer: \"%ls\" has no audio track.", *Config.AudioSourceFilename);
				break;
			case EAudioReadResult::Failed:
				SetError(FString::Printf(TEXT("The source's audio could not be carried: %s"), *AudioError));
				return false;
			}
		}
		const bool bWriteAudio = Audio.GetNumFrames() > 0;

		// 4:2:0 H.264 needs even dimensions: an odd frame loses its last column or row (no resampling, no border).
		const uint32 SourceWidth = VideoTrack.DisplayWidth;
		const uint32 SourceHeight = VideoTrack.DisplayHeight;
		const uint32 Width = SourceWidth & ~1u;
		const uint32 Height = SourceHeight & ~1u;
		const uint32 RateNumerator = VideoTrack.Timescale;
		const uint32 RateDenominator = VideoTrack.ConstantSampleDuration;
		const double FrameRate = static_cast<double>(RateNumerator) / RateDenominator;

		TRefCountPtr<IMFAttributes> WriterAttributes;
		MFCreateAttributes(WriterAttributes.GetInitReference(), 2);
		if (WriterAttributes)
		{
			WriterAttributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, 1);
			WriterAttributes->SetUINT32(CODECAPI_AVLowLatencyMode, 0);
		}

		TRefCountPtr<IMFSinkWriter> Writer;
		HRESULT Result = MFCreateSinkWriterFromURL(*Config.OutputFilename, nullptr, WriterAttributes.GetReference(), Writer.GetInitReference());
		if (FAILED(Result))
		{
			SetError(FString::Printf(TEXT("Failed to create \"%s\" (0x%08x)."), *Config.OutputFilename, static_cast<uint32>(Result)));
			return false;
		}
		bOutputCreated = true;

		DWORD VideoStream = 0;
		DWORD AudioStream = 0;
		{
			TRefCountPtr<IMFMediaType> OutType;
			Result = MFCreateMediaType(OutType.GetInitReference());
			if (SUCCEEDED(Result))
			{
				OutType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
				OutType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
				OutType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
				MFSetAttributeSize(OutType.GetReference(), MF_MT_FRAME_SIZE, Width, Height);
				MFSetAttributeRatio(OutType.GetReference(), MF_MT_FRAME_RATE, RateNumerator, RateDenominator);
				MFSetAttributeRatio(OutType.GetReference(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
				OutType->SetUINT32(MF_MT_AVG_BITRATE, GetVideoBitRate(Width, Height, FrameRate));
				OutType->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
				OutType->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
				OutType->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
				OutType->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
				OutType->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
				Result = Writer->AddStream(OutType.GetReference(), &VideoStream);
			}

			TRefCountPtr<IMFMediaType> InType;
			if (SUCCEEDED(Result))
			{
				Result = MFCreateMediaType(InType.GetInitReference());
			}
			if (SUCCEEDED(Result))
			{
				InType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
				InType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
				InType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
				MFSetAttributeSize(InType.GetReference(), MF_MT_FRAME_SIZE, Width, Height);
				MFSetAttributeRatio(InType.GetReference(), MF_MT_FRAME_RATE, RateNumerator, RateDenominator);
				MFSetAttributeRatio(InType.GetReference(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
				InType->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, 1);
				InType->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
				InType->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
				InType->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
				InType->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
				// An explicit positive stride keeps every encoder reading rows top-down.
				InType->SetUINT32(MF_MT_DEFAULT_STRIDE, Width);
				InType->SetUINT32(MF_MT_SAMPLE_SIZE, Width * Height * 3 / 2);
				Result = Writer->SetInputMediaType(VideoStream, InType.GetReference(), nullptr);
			}
			if (FAILED(Result))
			{
				SetError(FString::Printf(TEXT("Media Foundation has no H.264 encoder for %ux%u at %.3f fps (0x%08x)."), Width, Height, FrameRate, static_cast<uint32>(Result)));
				return false;
			}
		}

		if (bWriteAudio)
		{
			TRefCountPtr<IMFMediaType> OutType;
			Result = MFCreateMediaType(OutType.GetInitReference());
			if (SUCCEEDED(Result))
			{
				OutType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
				OutType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
				OutType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
				OutType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, Audio.SampleRate);
				OutType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, Audio.NumChannels);
				// The AAC encoder takes 12000, 16000, 20000 or 24000 bytes per second.
				OutType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, Audio.NumChannels == 1 ? 16000 : 24000);
				Result = Writer->AddStream(OutType.GetReference(), &AudioStream);
			}

			TRefCountPtr<IMFMediaType> InType;
			if (SUCCEEDED(Result))
			{
				Result = MFCreateMediaType(InType.GetInitReference());
			}
			if (SUCCEEDED(Result))
			{
				const uint32 BlockAlign = Audio.NumChannels * sizeof(int16);
				InType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
				InType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
				InType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
				InType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, Audio.SampleRate);
				InType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, Audio.NumChannels);
				InType->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, BlockAlign);
				InType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, BlockAlign * Audio.SampleRate);
				InType->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, 1);
				Result = Writer->SetInputMediaType(AudioStream, InType.GetReference(), nullptr);
			}
			if (FAILED(Result))
			{
				SetError(FString::Printf(TEXT("Media Foundation cannot encode AAC for %u Hz, %u channels (0x%08x)."), Audio.SampleRate, Audio.NumChannels, static_cast<uint32>(Result)));
				return false;
			}
		}

		Result = Writer->BeginWriting();
		if (FAILED(Result))
		{
			SetError(FString::Printf(TEXT("Media Foundation could not start writing (0x%08x)."), static_cast<uint32>(Result)));
			return false;
		}

		auto FrameTime = [RateNumerator, RateDenominator](uint64 InFrame) -> LONGLONG
		{
			return static_cast<LONGLONG>(InFrame * HundredNanosecondsPerSecond * RateDenominator / RateNumerator);
		};

		int64 AudioFramesWritten = 0;
		auto WriteAudioUntil = [this, &Writer, &Audio, &AudioFramesWritten, AudioStream](int64 InEndFrame) -> bool
		{
			const int64 EndFrame = FMath::Min(InEndFrame, Audio.GetNumFrames());
			while (AudioFramesWritten < EndFrame)
			{
				const int64 Frames = FMath::Min(MaxAudioChunkFrames, EndFrame - AudioFramesWritten);
				const DWORD Bytes = static_cast<DWORD>(Frames * Audio.NumChannels * sizeof(int16));
				TRefCountPtr<IMFMediaBuffer> Buffer;
				TRefCountPtr<IMFSample> Sample;
				HRESULT AudioResult = MFCreateMemoryBuffer(Bytes, Buffer.GetInitReference());
				BYTE* Destination = nullptr;
				if (SUCCEEDED(AudioResult))
				{
					AudioResult = Buffer->Lock(&Destination, nullptr, nullptr);
				}
				if (SUCCEEDED(AudioResult))
				{
					FMemory::Memcpy(Destination, Audio.Samples.GetData() + AudioFramesWritten * Audio.NumChannels, Bytes);
					Buffer->Unlock();
					Buffer->SetCurrentLength(Bytes);
					AudioResult = MFCreateSample(Sample.GetInitReference());
				}
				if (SUCCEEDED(AudioResult))
				{
					Sample->AddBuffer(Buffer.GetReference());
					Sample->SetSampleTime(static_cast<LONGLONG>(AudioFramesWritten * HundredNanosecondsPerSecond / Audio.SampleRate));
					Sample->SetSampleDuration(static_cast<LONGLONG>(Frames * HundredNanosecondsPerSecond / Audio.SampleRate));
					AudioResult = Writer->WriteSample(AudioStream, Sample.GetReference());
				}
				if (FAILED(AudioResult))
				{
					SetError(FString::Printf(TEXT("Writing audio failed (0x%08x)."), static_cast<uint32>(AudioResult)));
					return false;
				}
				AudioFramesWritten += Frames;
			}
			return true;
		};

		const int64 ExpectedFrameBytes = static_cast<int64>(SourceWidth) * SourceHeight * 4;
		for (uint32 FrameNumber = 0; ; ++FrameNumber)
		{
			TArray<FSampleRequest> Requests;
			Requests.Add({ 0, FrameNumber });
			SampleRequestDelegate.ExecuteIfBound(Requests);

			FFrame Frame;
			if (!WaitForFrame(FrameNumber, Frame))
			{
				SetError(TEXT("Muxing was aborted."));
				return false;
			}

			if (!Frame.Data.IsEmpty())
			{
				if (Frame.Data.Num() != ExpectedFrameBytes)
				{
					SetError(FString::Printf(TEXT("Frame %u has %lld bytes, expected %lld."), FrameNumber, Frame.Data.Num(), ExpectedFrameBytes));
					return false;
				}

				TRefCountPtr<IMFMediaBuffer> Buffer;
				TRefCountPtr<IMFSample> Sample;
				const DWORD Bytes = Width * Height * 3 / 2;
				Result = MFCreateMemoryBuffer(Bytes, Buffer.GetInitReference());
				BYTE* Destination = nullptr;
				if (SUCCEEDED(Result))
				{
					Result = Buffer->Lock(&Destination, nullptr, nullptr);
				}
				if (SUCCEEDED(Result))
				{
					ConvertBgraToNv12(Frame.Data.GetData(), static_cast<int64>(SourceWidth) * 4, Width, Height, Destination);
					Buffer->Unlock();
					Buffer->SetCurrentLength(Bytes);
				}
				if (SUCCEEDED(Result))
				{
					Result = MFCreateSample(Sample.GetInitReference());
				}
				if (SUCCEEDED(Result))
				{
					Sample->AddBuffer(Buffer.GetReference());
					Sample->SetSampleTime(FrameTime(FrameNumber));
					Sample->SetSampleDuration(FrameTime(FrameNumber + 1) - FrameTime(FrameNumber));
					Result = Writer->WriteSample(VideoStream, Sample.GetReference());
				}
				if (FAILED(Result))
				{
					SetError(FString::Printf(TEXT("Writing frame %u failed (0x%08x)."), FrameNumber, static_cast<uint32>(Result)));
					return false;
				}

				if (bWriteAudio && !WriteAudioUntil(FMath::RoundToInt64(static_cast<double>(FrameTime(FrameNumber + 1)) * Audio.SampleRate / HundredNanosecondsPerSecond)))
				{
					return false;
				}
			}

			if (Frame.bIsFinal)
			{
				break;
			}
		}

		if (bWriteAudio && !WriteAudioUntil(Audio.GetNumFrames()))
		{
			return false;
		}

		Result = Writer->Finalize();
		if (FAILED(Result))
		{
			SetError(FString::Printf(TEXT("Finishing \"%s\" failed (0x%08x)."), *Config.OutputFilename, static_cast<uint32>(Result)));
			return false;
		}
		return true;
	}
#else
	bool FTmvMediaWmfMp4Muxer::Run()
	{
		SetError(TEXT("MP4 encoding needs Media Foundation (Windows)."));
		return false;
	}
#endif

	FName FTmvMediaWmfMp4MuxerFactory::GetName() const
	{
		static const FName Name(TEXT("Mp4"));
		return Name;
	}

	FText FTmvMediaWmfMp4MuxerFactory::GetDisplayName() const
	{
		return NSLOCTEXT("TmvMediaWmf", "Mp4MuxerDisplayName", "MP4 (H.264 and AAC, Media Foundation)");
	}

	TArray<FString> FTmvMediaWmfMp4MuxerFactory::GetSupportedContainerFormats() const
	{
		return { TEXT("mp4") };
	}

	FString FTmvMediaWmfMp4MuxerFactory::GetFileExtension() const
	{
		return TEXT("mp4");
	}

	TSharedPtr<ITmvMediaMuxer, ESPMode::ThreadSafe> FTmvMediaWmfMp4MuxerFactory::CreateMuxer()
	{
		return MakeShared<FTmvMediaWmfMp4Muxer, ESPMode::ThreadSafe>();
	}
}
