// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TmvMediaWmfAudioReader.h"

#include "HAL/FileManager.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/ScopeExit.h"
#include "Serialization/MemoryWriter.h"
#include "Templates/RefCounting.h"
#include "Templates/UniquePtr.h"
#include "TmvMediaWmfLog.h"

#if PLATFORM_WINDOWS

#include "Windows/AllowWindowsPlatformTypes.h"
#include "Windows/WindowsPlatformMisc.h"
THIRD_PARTY_INCLUDES_START
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"

namespace UE::TmvMedia::Wmf
{
	namespace AudioReader
	{
		constexpr int64 HundredNanosecondsPerSecond = 10000000;
	}

	EAudioReadResult ReadAudioPcm(const FString& InFilename, const FTimespan& InStart, const FTimespan& InDuration, FAudioPcm& OutPcm, FString& OutError)
	{
		using namespace AudioReader;
		OutPcm = FAudioPcm();

		TRefCountPtr<IMFSourceReader> Reader;
		HRESULT Result = MFCreateSourceReaderFromURL(*InFilename, nullptr, Reader.GetInitReference());
		if (FAILED(Result))
		{
			OutError = FString::Printf(TEXT("Media Foundation could not open \"%s\" (0x%08x)."), *InFilename, static_cast<uint32>(Result));
			return EAudioReadResult::Failed;
		}

		const DWORD AudioStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
		Reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), false);
		if (FAILED(Reader->SetStreamSelection(AudioStream, true)))
		{
			return EAudioReadResult::NoAudio;
		}

		TRefCountPtr<IMFMediaType> NativeType;
		if (FAILED(Reader->GetNativeMediaType(AudioStream, 0, NativeType.GetInitReference())))
		{
			return EAudioReadResult::NoAudio;
		}
		UINT32 NativeRate = 0;
		UINT32 NativeChannels = 0;
		NativeType->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &NativeRate);
		NativeType->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &NativeChannels);

		// Ask for 16-bit PCM at the track's own rate and channel count: the reader inserts the decoder.
		TRefCountPtr<IMFMediaType> PcmType;
		Result = MFCreateMediaType(PcmType.GetInitReference());
		if (SUCCEEDED(Result))
		{
			PcmType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
			PcmType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
			PcmType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
			if (NativeRate > 0)
			{
				PcmType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, NativeRate);
			}
			if (NativeChannels > 0)
			{
				PcmType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, NativeChannels);
			}
			Result = Reader->SetCurrentMediaType(AudioStream, nullptr, PcmType.GetReference());
		}
		if (FAILED(Result))
		{
			OutError = FString::Printf(TEXT("Media Foundation cannot decode the audio of \"%s\" (0x%08x)."), *InFilename, static_cast<uint32>(Result));
			return EAudioReadResult::Failed;
		}

		TRefCountPtr<IMFMediaType> DecodedType;
		if (FAILED(Reader->GetCurrentMediaType(AudioStream, DecodedType.GetInitReference())))
		{
			OutError = TEXT("Media Foundation did not report the decoded audio format.");
			return EAudioReadResult::Failed;
		}
		UINT32 SampleRate = 0;
		UINT32 NumChannels = 0;
		DecodedType->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &SampleRate);
		DecodedType->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &NumChannels);
		if (SampleRate == 0 || NumChannels == 0)
		{
			OutError = TEXT("The decoded audio has no sample rate or channels.");
			return EAudioReadResult::Failed;
		}

		const int64 StartTicks = FMath::Max<int64>(InStart.GetTicks(), 0);
		if (StartTicks > 0)
		{
			PROPVARIANT Position;
			PropVariantInit(&Position);
			Position.vt = VT_I8;
			Position.hVal.QuadPart = StartTicks;
			Reader->SetCurrentPosition(GUID_NULL, Position);
			PropVariantClear(&Position);
		}

		const int64 StartFrame = FMath::RoundToInt64(static_cast<double>(StartTicks) * SampleRate / HundredNanosecondsPerSecond);
		const int64 WantedFrames = InDuration > FTimespan::Zero()
			? FMath::RoundToInt64(InDuration.GetTotalSeconds() * SampleRate)
			: TNumericLimits<int64>::Max();

		OutPcm.SampleRate = SampleRate;
		OutPcm.NumChannels = static_cast<uint16>(NumChannels);
		int64 OutputFrames = 0;

		while (OutputFrames < WantedFrames)
		{
			DWORD Flags = 0;
			LONGLONG Timestamp = 0;
			TRefCountPtr<IMFSample> Sample;
			Result = Reader->ReadSample(AudioStream, 0, nullptr, &Flags, &Timestamp, Sample.GetInitReference());
			if (FAILED(Result))
			{
				OutError = FString::Printf(TEXT("Decoding the audio failed (0x%08x)."), static_cast<uint32>(Result));
				return EAudioReadResult::Failed;
			}
			if (Flags & MF_SOURCE_READERF_ENDOFSTREAM)
			{
				break;
			}
			if (!Sample)
			{
				continue;
			}

			// Skipping a sample would shift the rest of the audio against the video.
			TRefCountPtr<IMFMediaBuffer> Buffer;
			BYTE* Data = nullptr;
			DWORD Length = 0;
			Result = Sample->ConvertToContiguousBuffer(Buffer.GetInitReference());
			if (SUCCEEDED(Result))
			{
				Result = Buffer->Lock(&Data, nullptr, &Length);
			}
			if (FAILED(Result))
			{
				OutError = FString::Printf(TEXT("Reading decoded audio failed (0x%08x)."), static_cast<uint32>(Result));
				return EAudioReadResult::Failed;
			}

			const int16* Frames = reinterpret_cast<const int16*>(Data);
			const int64 NumFrames = Length / (sizeof(int16) * NumChannels);
			// Where this buffer's first frame falls relative to the requested start.
			const int64 BufferFrame = FMath::RoundToInt64(static_cast<double>(Timestamp) * SampleRate / HundredNanosecondsPerSecond) - StartFrame;

			// Audio that starts after the requested start begins with silence.
			const int64 Silence = (OutputFrames == 0 && BufferFrame > 0) ? FMath::Min(BufferFrame, WantedFrames) : 0;
			const int64 SkipFrames = FMath::Clamp<int64>(OutputFrames + Silence - BufferFrame, 0, NumFrames);
			const int64 KeepFrames = FMath::Min(NumFrames - SkipFrames, WantedFrames - OutputFrames - Silence);

			// The whole track is held in one array, and a WAV's data size is 32-bit.
			if (OutPcm.Samples.Num() + (Silence + FMath::Max<int64>(KeepFrames, 0)) * NumChannels > MAX_int32)
			{
				Buffer->Unlock();
				OutError = FString::Printf(TEXT("The audio of \"%s\" is too long to read: it can be at most %.0f minutes at %u Hz with %u channels."),
					*InFilename, static_cast<double>(MAX_int32 / NumChannels) / SampleRate / 60.0, SampleRate, NumChannels);
				return EAudioReadResult::Failed;
			}

			OutPcm.Samples.AddZeroed(Silence * NumChannels);
			OutputFrames += Silence;
			if (KeepFrames > 0)
			{
				OutPcm.Samples.Append(Frames + SkipFrames * NumChannels, KeepFrames * NumChannels);
				OutputFrames += KeepFrames;
			}
			Buffer->Unlock();
		}

		return EAudioReadResult::Read;
	}

	EAudioReadResult WriteAudioWav(const FString& InSource, const FTimespan& InStart, const FTimespan& InDuration, const FString& InOutput, FString& OutError)
	{
		if (!FWindowsPlatformMisc::CoInitialize(ECOMModel::Multithreaded))
		{
			OutError = TEXT("Failed to initialize COM.");
			return EAudioReadResult::Failed;
		}
		ON_SCOPE_EXIT
		{
			FWindowsPlatformMisc::CoUninitialize();
		};
		if (FAILED(MFStartup(MF_VERSION)))
		{
			OutError = TEXT("Failed to start Media Foundation.");
			return EAudioReadResult::Failed;
		}
		ON_SCOPE_EXIT
		{
			MFShutdown();
		};

		FAudioPcm Pcm;
		const EAudioReadResult Result = ReadAudioPcm(InSource, InStart, InDuration, Pcm, OutError);
		if (Result != EAudioReadResult::Read)
		{
			return Result;
		}

		// The 44-byte canonical PCM header, then the samples as decoded: little-endian int16, interleaved.
		uint32 DataBytes = static_cast<uint32>(FMath::Min<int64>(Pcm.Samples.Num() * sizeof(int16), MAX_uint32 - 36));
		uint32 RiffBytes = 36 + DataBytes;
		uint32 FormatBytes = 16;
		uint16 FormatTag = 1;
		uint16 NumChannels = Pcm.NumChannels;
		uint32 SampleRate = Pcm.SampleRate;
		uint16 BlockAlign = static_cast<uint16>(Pcm.NumChannels * sizeof(int16));
		uint32 ByteRate = Pcm.SampleRate * BlockAlign;
		uint16 BitsPerSample = 16;
		TArray<uint8> Header;
		FMemoryWriter Writer(Header);
		auto WriteTag = [&Writer](const ANSICHAR* InTag)
		{
			Writer.Serialize(const_cast<ANSICHAR*>(InTag), 4);
		};
		WriteTag("RIFF");
		Writer << RiffBytes;
		WriteTag("WAVE");
		WriteTag("fmt ");
		Writer << FormatBytes << FormatTag << NumChannels << SampleRate << ByteRate << BlockAlign << BitsPerSample;
		WriteTag("data");
		Writer << DataBytes;

		TUniquePtr<FArchive> File(IFileManager::Get().CreateFileWriter(*InOutput));
		if (!File)
		{
			OutError = FString::Printf(TEXT("Could not write \"%s\"."), *InOutput);
			return EAudioReadResult::Failed;
		}
		File->Serialize(Header.GetData(), Header.Num());
		File->Serialize(Pcm.Samples.GetData(), DataBytes);
		if (!File->Close())
		{
			OutError = FString::Printf(TEXT("Could not finish writing \"%s\"."), *InOutput);
			return EAudioReadResult::Failed;
		}
		return EAudioReadResult::Read;
	}
}

#else

namespace UE::TmvMedia::Wmf
{
	EAudioReadResult ReadAudioPcm(const FString& InFilename, const FTimespan& InStart, const FTimespan& InDuration, FAudioPcm& OutPcm, FString& OutError)
	{
		OutError = TEXT("Audio decoding needs Media Foundation (Windows).");
		return EAudioReadResult::Failed;
	}

	EAudioReadResult WriteAudioWav(const FString& InSource, const FTimespan& InStart, const FTimespan& InDuration, const FString& InOutput, FString& OutError)
	{
		OutError = TEXT("Audio decoding needs Media Foundation (Windows).");
		return EAudioReadResult::Failed;
	}
}

#endif

namespace UE::TmvMedia::Wmf
{
	void ConformForAac(FAudioPcm& InOutPcm)
	{
		if (InOutPcm.NumChannels == 0 || InOutPcm.Samples.IsEmpty())
		{
			return;
		}

		if (InOutPcm.NumChannels != 1 && InOutPcm.NumChannels != 2 && InOutPcm.NumChannels != 6)
		{
			// The first two channels are front left and right in every common layout; the rest fold in at half level.
			const int32 InChannels = InOutPcm.NumChannels;
			const int64 NumFrames = InOutPcm.GetNumFrames();
			TArray<int16> Stereo;
			Stereo.SetNumUninitialized(NumFrames * 2);
			for (int64 Frame = 0; Frame < NumFrames; ++Frame)
			{
				const int16* In = InOutPcm.Samples.GetData() + Frame * InChannels;
				float Left = In[0];
				float Right = InChannels > 1 ? In[1] : In[0];
				for (int32 Channel = 2; Channel < InChannels; ++Channel)
				{
					Left += 0.5f * In[Channel];
					Right += 0.5f * In[Channel];
				}
				Stereo[Frame * 2] = static_cast<int16>(FMath::Clamp(FMath::RoundToInt32(Left), -32768, 32767));
				Stereo[Frame * 2 + 1] = static_cast<int16>(FMath::Clamp(FMath::RoundToInt32(Right), -32768, 32767));
			}
			InOutPcm.Samples = MoveTemp(Stereo);
			InOutPcm.NumChannels = 2;
		}

		if (InOutPcm.SampleRate != 44100 && InOutPcm.SampleRate != 48000)
		{
			constexpr uint32 TargetRate = 48000;
			const int32 Channels = InOutPcm.NumChannels;
			const int64 InFrames = InOutPcm.GetNumFrames();
			const int64 OutFrames = FMath::Max<int64>(1, FMath::RoundToInt64(static_cast<double>(InFrames) * TargetRate / InOutPcm.SampleRate));
			const double Step = static_cast<double>(InOutPcm.SampleRate) / TargetRate;
			TArray<int16> Resampled;
			Resampled.SetNumUninitialized(OutFrames * Channels);
			for (int64 Frame = 0; Frame < OutFrames; ++Frame)
			{
				const double Position = Frame * Step;
				const int64 Index = FMath::Min<int64>(static_cast<int64>(Position), InFrames - 1);
				const int64 Next = FMath::Min<int64>(Index + 1, InFrames - 1);
				const float Fraction = static_cast<float>(Position - Index);
				for (int32 Channel = 0; Channel < Channels; ++Channel)
				{
					const float A = InOutPcm.Samples[Index * Channels + Channel];
					const float B = InOutPcm.Samples[Next * Channels + Channel];
					Resampled[Frame * Channels + Channel] = static_cast<int16>(FMath::RoundToInt32(A + (B - A) * Fraction));
				}
			}
			InOutPcm.Samples = MoveTemp(Resampled);
			InOutPcm.SampleRate = TargetRate;
		}
	}
}
