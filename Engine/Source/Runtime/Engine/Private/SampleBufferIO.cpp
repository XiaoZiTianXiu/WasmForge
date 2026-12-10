// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sound/SampleBufferIO.h"
#include "SampleBufferIOPrivate.h"
#include "Engine/Engine.h"
#include "HAL/PlatformFile.h"
#include "HAL/PlatformFileManager.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/CString.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "AudioDevice.h"
#include "Async/Async.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Sound/SoundWavePCMBuffer.h"

namespace Audio
{
	namespace SampleBufferIOPrivate
	{
		FString MakeSoundWavePackageName(FString InPath, const FString& InFileName)
		{
			FPaths::NormalizeDirectoryName(InPath);
			const FString AsGiven = (InPath + TEXT("/") + InFileName).Replace(TEXT("//"), TEXT("/"), ESearchCase::CaseSensitive);
			if (AsGiven.StartsWith(TEXT("/")) && FPackageName::IsValidPath(AsGiven))
			{
				return AsGiven;
			}
			return (TEXT("/Game/") + AsGiven).Replace(TEXT("//"), TEXT("/"), ESearchCase::CaseSensitive);
		}

		// The mixer only plays a new wave from compressed data, which outside the editor can't be built, so the wave plays
		// the samples itself.
		USoundWavePCMBuffer* MakePCMBufferSoundWave(const TSampleBuffer<>& InBuffer)
		{
			USoundWavePCMBuffer* SoundWave = NewObject<USoundWavePCMBuffer>();
			SoundWave->SetPCMData(TArray<int16>(InBuffer.GetData(), InBuffer.GetNumSamples()), InBuffer.GetNumChannels(), InBuffer.GetSampleRate());
			return SoundWave;
		}
	}

	FSoundWavePCMLoader::FSoundWavePCMLoader()
	{
	}

	void FSoundWavePCMLoader::LoadSoundWave(USoundWave* InSoundWave, TFunction<void(const USoundWave* SoundWave, const Audio::FSampleBuffer& OutSampleBuffer)> OnLoaded, bool bSynchronous /** = false */)
	{
		if (!InSoundWave)
		{
			return;
		}

		// Its samples are already in memory, so it doesn't need an audio device to decode them.
		if (const USoundWavePCMBuffer* PCMBufferWave = Cast<USoundWavePCMBuffer>(InSoundWave))
		{
			const TArray<int16> Samples = PCMBufferWave->GetPCMData();
			OnLoaded(InSoundWave, Audio::FSampleBuffer(Samples.GetData(), Samples.Num(), PCMBufferWave->NumChannels, static_cast<int32>(PCMBufferWave->GetSampleRateForCurrentPlatform())));
			return;
		}

		FAudioDeviceHandle AudioDevice = FAudioDevice::GetMainAudioDevice();
		if (!AudioDevice)
		{
			return;
		}

		FLoadingSoundWaveInfo LoadingSoundWaveInfo;

		const bool bRequestPrecache = InSoundWave->GetPrecacheState() != ESoundWavePrecacheState::Done ||
			!InSoundWave->RawPCMData ||
			InSoundWave->RawPCMDataSize == 0;
		if (bRequestPrecache)
		{
			LoadingSoundWaveInfo.Status = FLoadingSoundWaveInfo::LoadStatus::Loading;

			// Kick off a decompression/precache of the sound wave
			AudioDevice->Precache(InSoundWave, bSynchronous, false, true);
		}
		else
		{
			LoadingSoundWaveInfo.Status = FLoadingSoundWaveInfo::LoadStatus::Loaded;
		}

		if (bSynchronous)
		{
			check(InSoundWave->GetPrecacheState() == ESoundWavePrecacheState::Done);

			const Audio::DefaultUSoundWaveSampleType* RawPCMData = reinterpret_cast<const Audio::DefaultUSoundWaveSampleType*>(InSoundWave->RawPCMData);
			const int32 NumSamples = InSoundWave->RawPCMDataSize / sizeof(Audio::DefaultUSoundWaveSampleType);

			TSampleBuffer<> SampleBuffer(RawPCMData, NumSamples, InSoundWave->NumChannels, InSoundWave->GetSampleRateForCurrentPlatform());
			OnLoaded(InSoundWave, SampleBuffer);

		}
		else
		{
			LoadingSoundWaveInfo.SoundWave = InSoundWave;
			LoadingSoundWaveInfo.OnLoaded = MoveTemp(OnLoaded);

			LoadingSoundWaves.Add(LoadingSoundWaveInfo);
		}
	}


	void FSoundWavePCMLoader::Update()
	{
		for (int32 i = LoadingSoundWaves.Num() - 1; i >= 0; --i)
		{
			FLoadingSoundWaveInfo& LoadingSoundWaveInfo = LoadingSoundWaves[i];
			if (USoundWave* SoundWave = LoadingSoundWaveInfo.SoundWave)
			{
				if (SoundWave->GetPrecacheState() == ESoundWavePrecacheState::Done)
				{
					LoadingSoundWaveInfo.Status = FLoadingSoundWaveInfo::LoadStatus::Loaded;
				}

				if (LoadingSoundWaveInfo.Status == FLoadingSoundWaveInfo::LoadStatus::Loaded)
				{
					const Audio::DefaultUSoundWaveSampleType* RawPCMData = reinterpret_cast<const Audio::DefaultUSoundWaveSampleType*>(SoundWave->RawPCMData);
					const int32 NumSamples = SoundWave->RawPCMDataSize / sizeof(Audio::DefaultUSoundWaveSampleType);

					TSampleBuffer<> SampleBuffer(RawPCMData, NumSamples, SoundWave->NumChannels, SoundWave->GetSampleRateForCurrentPlatform());
					LoadingSoundWaveInfo.OnLoaded(SoundWave, SampleBuffer);
					LoadingSoundWaves.RemoveAtSwap(i, EAllowShrinking::No);
				}
			}
		}
	}

	void FSoundWavePCMLoader::AddReferencedObjects(FReferenceCollector& Collector)
	{
		for (FLoadingSoundWaveInfo& LoadingSoundWave : LoadingSoundWaves)
		{
			check(LoadingSoundWave.SoundWave);
			Collector.AddReferencedObject(LoadingSoundWave.SoundWave);
		}
	}

	FString FSoundWavePCMLoader::GetReferencerName() const
	{
		return TEXT("FSoundWavePCMLoader");
	}

	FSoundWavePCMWriter::FSoundWavePCMWriter(int32 InChunkSize)
		: CurrentSoundWave(0)
		, CurrentState(ESoundWavePCMWriterState::Idle)
		, bWasPreviouslyAddedToRoot(false)
		, ChunkSize(InChunkSize)
		, CurrentPackage(nullptr)
	{
	}


	FSoundWavePCMWriter::~FSoundWavePCMWriter()
	{
		Reset();
	}

	bool FSoundWavePCMWriter::BeginGeneratingSoundWaveFromBuffer(const TSampleBuffer<>& InSampleBuffer, USoundWave* SoundWaveToSaveTo, TFunction<void(const USoundWave*)> OnSuccess)
	{
		if (!IsDone())
		{
			UE_LOGF(LogAudio, Error, "This instance of FSoundWavePCMWriter is already processing another write operation.");
			return false;
		}

		CurrentState = ESoundWavePCMWriterState::Generating;

		// The editor keeps the asset-backed wave, which SaveFinishedSoundWaveToPath can save.
		if (SoundWaveToSaveTo == nullptr && !GIsEditor)
		{
			CurrentBuffer = InSampleBuffer;
			if (CurrentBuffer.GetNumChannels() > 2)
			{
				CurrentBuffer.MixBufferToChannels(2);
			}
			CurrentSoundWave = SampleBufferIOPrivate::MakePCMBufferSoundWave(CurrentBuffer);
			CurrentSoundWave->AddToRoot();
			bWasPreviouslyAddedToRoot = false;
			CurrentState = ESoundWavePCMWriterState::Suceeded;

			// Reset() unroots the wave, and the writer may be reset before this runs.
			AsyncTask(ENamedThreads::GameThread, [OnSuccess, Result = TStrongObjectPtr<USoundWave>(CurrentSoundWave)]()
			{
				OnSuccess(Result.Get());
			});
			return true;
		}

#if !WITH_EDITORONLY_DATA
		if (SoundWaveToSaveTo != nullptr)
		{
			UE_LOGF(LogAudio, Error, "Writing audio into an existing Sound Wave needs editor data, which this build doesn't have.");
			CurrentState = ESoundWavePCMWriterState::Failed;
			return false;
		}
#endif //!WITH_EDITORONLY_DATA

		// If SoundWaveToSaveTo is null, create a new object.
		if (SoundWaveToSaveTo == nullptr)
		{
			CurrentSoundWave = NewObject<USoundWave>();
			CurrentSoundWave->AddToRoot();
		}
		else
		{
			CurrentSoundWave = SoundWaveToSaveTo;
			bWasPreviouslyAddedToRoot = CurrentSoundWave->IsRooted();
			CurrentSoundWave->AddToRoot();
			// Ensure this sound wave is not currently in use:
			FAudioDeviceManager* AudioDeviceManager = GEngine->GetAudioDeviceManager();
			if (AudioDeviceManager)
			{
				AudioDeviceManager->StopSoundsUsingResource(CurrentSoundWave);
			}
		}

		CurrentBuffer = InSampleBuffer;

		// TODO: Support writing to multi-channel sound waves. For now, we mix down sound waves to stereo:
		if (CurrentBuffer.GetNumChannels() > 2)
		{
			CurrentBuffer.MixBufferToChannels(2);
		}

		CurrentOperation.Reset(new FAsyncSoundWavePCMWriterTask(this, ESoundWavePCMWriteTaskType::GenerateAndWriteSoundWave, OnSuccess));
		CurrentOperation->StartBackgroundTask();

		return true;
	}

	bool FSoundWavePCMWriter::BeginWriteToSoundWave(const FString& FileName, const TSampleBuffer<>& InSampleBuffer, FString InPath, TFunction<void(const USoundWave*)> OnSuccess, TObjectPtr<USoundWave> InSoundWaveTransformationTarget)
	{
		if (!IsDone())
		{
			UE_LOGF(LogAudio, Error, "This instance of FSoundWavePCMWriter is already processing another write operation.");
			return false;
		}

		if (!GIsEditor)
		{
			UE_LOGF(LogAudio, Error, "Writing to a SoundWave is only available in the editor.");
			return false;
		}

		CurrentState = ESoundWavePCMWriterState::Generating;

		AbsoluteFilePath = SampleBufferIOPrivate::MakeSoundWavePackageName(MoveTemp(InPath), FileName);

		FText InvalidPathReason;
		bool const bValidPackageName = FPackageName::IsValidLongPackageName(AbsoluteFilePath, false, &InvalidPathReason);

		if (!bValidPackageName)
		{
			UE_LOGF(LogAudio, Warning, "File path given was not valid (%ls): the recording output will be saved to a USoundWave at the root of the Content folder.", *InvalidPathReason.ToString());
			AbsoluteFilePath = TEXT("/Game/") + FString("/") + FileName;
			AbsoluteFilePath = AbsoluteFilePath.Replace(TEXT("//"), TEXT("/"), ESearchCase::CaseSensitive);
		}

		// Set up Package.
		CurrentPackage = CreatePackage( *AbsoluteFilePath);

		// Create a new USoundWave.
		CurrentSoundWave = NewObject<USoundWave>(CurrentPackage, *FileName, RF_Public | RF_Standalone | RF_Transactional, InSoundWaveTransformationTarget);
		CurrentSoundWave->AddToRoot();
		
#if WITH_EDITOR
		CurrentSoundWave->ResetInvalidTemplateArguments();

		// CurrentSoundwave::Transformations must be empty because all Transformation data will be written directly to the soundwave, not overlayed as a transformation
		check(CurrentSoundWave->Transformations.IsEmpty());
#endif //WITH_EDITOR

		CurrentBuffer = InSampleBuffer;

		// TODO: Support writing to multi-channel sound waves. For now, we mix down sound waves to stereo:
		if (CurrentBuffer.GetNumChannels() > 2)
		{
			CurrentBuffer.MixBufferToChannels(2);
		}
	
		CurrentOperation.Reset(new FAsyncSoundWavePCMWriterTask(this, ESoundWavePCMWriteTaskType::GenerateAndWriteSoundWave, [this, OnSuccess, InSoundWaveTransformationTarget](const USoundWave* InSoundWave)
		{
			if (!IsValid(CurrentSoundWave))
			{
				UE_LOGF(LogAudio, Error, "CurrentSoundWave is not valid in GenerateAndWriteSoundWave.");
				return;
			}

			// Invalidate compressed data on new soundwave so that it gets refreshed or the soundwave is not seekable
			// and causes this error: FMixerBuffer::CreateStreamingBuffer failed to StreamCompressedInfo on SoundWave
			CurrentSoundWave->InvalidateCompressedData(true); // calls CurrentSoundWave->FreeResources(), note the game thread is the audio thread in the editor

#if WITH_EDITOR
			if (InSoundWaveTransformationTarget && InSoundWaveTransformationTarget->Transformations.Num() > 0)
			{
				CurrentSoundWave->OverwriteSoundWaveDataWithTransformationData(InSoundWaveTransformationTarget->Transformations);
			}
#endif //WITH_EDITOR

			OnSuccess(InSoundWave);
		}));
		CurrentOperation->StartBackgroundTask();

		return true;
	}

	namespace SampleBufferIOPrivate
	{
		FString GetBounceDirectory()
		{
			return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("BouncedWavFiles"));
		}

		// Checks all Len() characters, including embedded NULs.
		bool HasControlCharacter(const FString& Text)
		{
			for (const TCHAR Character : Text)
			{
				if (Character < TEXT(' ') || Character == 0x7F)
				{
					return true;
				}
			}
			return false;
		}

		bool HasReservedCharacter(const FString& Text, const TCHAR* ReservedCharacters)
		{
			for (const TCHAR Character : Text)
			{
				// Strchr matches the terminator when given NUL.
				if (Character != TEXT('\0') && FCString::Strchr(ReservedCharacters, Character))
				{
					return true;
				}
			}
			return false;
		}

		// Windows opens these devices instead of a file, even with an extension.
		bool IsReservedDeviceName(const FString& FileName)
		{
			FString Stem;
			FileName.Split(TEXT("."), &Stem, nullptr);
			Stem = (Stem.IsEmpty() ? FileName : Stem).TrimEnd();

			static const TCHAR* const DeviceNames[] =
			{
				TEXT("CON"), TEXT("PRN"), TEXT("AUX"), TEXT("NUL"), TEXT("CONIN$"), TEXT("CONOUT$"),
				TEXT("COM1"), TEXT("COM2"), TEXT("COM3"), TEXT("COM4"), TEXT("COM5"), TEXT("COM6"), TEXT("COM7"), TEXT("COM8"), TEXT("COM9"),
				TEXT("LPT1"), TEXT("LPT2"), TEXT("LPT3"), TEXT("LPT4"), TEXT("LPT5"), TEXT("LPT6"), TEXT("LPT7"), TEXT("LPT8"), TEXT("LPT9"),
				TEXT("COM\u00B9"), TEXT("COM\u00B2"), TEXT("COM\u00B3"), TEXT("LPT\u00B9"), TEXT("LPT\u00B2"), TEXT("LPT\u00B3"),
			};
			for (const TCHAR* DeviceName : DeviceNames)
			{
				if (Stem.Equals(DeviceName, ESearchCase::IgnoreCase))
				{
					return true;
				}
			}
			return false;
		}

		// Windows trims trailing dots and spaces from folder names.
		bool HasUnsafeFolderName(const FString& Path)
		{
			TArray<FString> Segments;
			Path.Replace(TEXT("\\"), TEXT("/")).ParseIntoArray(Segments, TEXT("/"), true);
			for (const FString& Segment : Segments)
			{
				if (Segment == TEXT("..") || (Segment != TEXT(".") && (Segment.EndsWith(TEXT(".")) || Segment.EndsWith(TEXT(" ")))))
				{
					return true;
				}
			}
			return false;
		}
	}

	bool CanWriteBouncedWavFile(const FString& FileName, const FString& FilePath)
	{
		using namespace SampleBufferIOPrivate;

		const TCHAR* Reason = nullptr;
		if (FileName.IsEmpty())
		{
			Reason = TEXT("the file name is empty");
		}
		else if (HasControlCharacter(FileName) || HasControlCharacter(FilePath))
		{
			Reason = TEXT("it contains a control character");
		}
		else if (HasReservedCharacter(FileName, TEXT("/\\:*?\"<>|")) || FileName == TEXT(".") || FileName == TEXT("..") || IsReservedDeviceName(FileName))
		{
			Reason = TEXT("the file name must be a plain name, without a path or reserved characters");
		}
		else if (!FPaths::IsRelative(FilePath) || HasReservedCharacter(FilePath, TEXT(":*?\"<>|")))
		{
			Reason = TEXT("the path must be relative to the bounce folder");
		}
		else if (HasUnsafeFolderName(FilePath))
		{
			Reason = TEXT("the path must not contain \"..\" or folder names ending in a dot or space");
		}
		else
		{
			// The checks above should make this redundant; it guards against whatever they miss.
			const FString BounceDirectory = GetBounceDirectory();
			FString FullPath = FPaths::ConvertRelativePathToFull(BounceDirectory / FilePath / (FileName + TEXT(".wav")));
			FPaths::NormalizeFilename(FullPath);
			FPaths::CollapseRelativeDirectories(FullPath);
			if (!FPaths::IsUnderDirectory(FullPath, BounceDirectory))
			{
				Reason = TEXT("it resolves outside the bounce folder");
			}
		}

		if (Reason)
		{
			UE_LOGF(LogAudio, Warning, "Refusing to write wav file '%ls' in '%ls': %ls. Pass a name and a path relative to %ls.", *FileName, *FilePath, Reason, *SampleBufferIOPrivate::GetBounceDirectory());
			return false;
		}
		return true;
	}

	bool FSoundWavePCMWriter::PrepWavFileOutput(const TSampleBuffer<>& InSampleBuffer, const FString& FileName, const FString& FilePath)
	{
		if (SampleBufferIOPrivate::HasControlCharacter(FileName) || SampleBufferIOPrivate::HasControlCharacter(FilePath))
		{
			UE_LOGF(LogAudio, Error, "Write to Wav File failed: the file name or path contains a control character.");
			return false;
		}

		const bool bIsRelativePath = FPaths::IsRelative(FilePath);
		if (bIsRelativePath)
		{
			AbsoluteFilePath = FPaths::ProjectSavedDir() + TEXT("BouncedWavFiles/") + FilePath;
			AbsoluteFilePath = FPaths::ConvertRelativePathToFull(AbsoluteFilePath);
		}
		else
		{
			AbsoluteFilePath = FilePath;
		}

		// Fix up any slashes
		FPaths::NormalizeDirectoryName(AbsoluteFilePath);

		// Remove any "../.." from the path.
		FPaths::CollapseRelativeDirectories(AbsoluteFilePath);

		CurrentState = ESoundWavePCMWriterState::Generating;

		if (!CreateDirectoryIfNeeded(AbsoluteFilePath))
		{
			UE_LOGF(LogAudio, Error, "Write to Wav File failed: Invalid directory path %ls", *AbsoluteFilePath);
			CurrentState = ESoundWavePCMWriterState::Failed;
			return false;
		}

		// Now append the FileName
		AbsoluteFilePath = AbsoluteFilePath + TEXT("/") + FileName + TEXT(".wav");

		CurrentBuffer = InSampleBuffer;

		return true;
	}

	bool FSoundWavePCMWriter::BeginWriteToWavFile(const TSampleBuffer<>& InSampleBuffer, const FString& FileName, const FString& FilePath, TFunction<void()> OnSuccess)
	{
		if (!IsDone())
		{
			UE_LOGF(LogAudio, Error, "This instance of FSoundWavePCMWriter is already processing another write operation.");
			return false;
		}

		if (!PrepWavFileOutput(InSampleBuffer, FileName, FilePath))
		{
			return false;
		}

		// For convenience in our async task, we only take void(USoundWave*) type lambdas. So let's wrap our void() lambda here:
		TFunction<void(const USoundWave*)> WrappedCallback = [OnSuccess](const USoundWave*)
		{
			OnSuccess();
		};

		CurrentOperation.Reset(new FAsyncSoundWavePCMWriterTask(this, ESoundWavePCMWriteTaskType::WriteWavFile, WrappedCallback));
		CurrentOperation->StartBackgroundTask();

		return true;
	}

	bool FSoundWavePCMWriter::SynchronouslyWriteToWavFile(const TSampleBuffer<>& InSampleBuffer, const FString& FileName, const FString& FilePath, FString* OutFilePathName)
	{
		if (!IsDone())
		{
			UE_LOGF(LogAudio, Error, "This instance of FSoundWavePCMWriter is already processing another write operation.");
			return false;
		}

		if (!PrepWavFileOutput(InSampleBuffer, FileName, FilePath))
		{
			return false;
		}

		CurrentOperation.Reset(new FAsyncSoundWavePCMWriterTask(this, ESoundWavePCMWriteTaskType::WriteWavFile, [](const USoundWave*){}));
		CurrentOperation->StartSynchronousTask();

		if (OutFilePathName != nullptr)
		{
			*OutFilePathName = AbsoluteFilePath;
		}

		return true;
	}

	USoundWave* FSoundWavePCMWriter::SynchronouslyWriteSoundWave(const TSampleBuffer<>& InSampleBuffer, const FString* FileName, const FString* FilePath, TObjectPtr<USoundWave> InSoundWaveTransformationTarget)
	{
		if (!IsDone())
		{
			UE_LOGF(LogAudio, Error, "This instance of FSoundWavePCMWriter is already processing another write operation.");
			return nullptr;
		}

		CurrentState = ESoundWavePCMWriterState::Generating;
		
		bool bWillWriteToDisk = false;

		if (GIsEditor && FileName != nullptr)
		{
			AbsoluteFilePath = SampleBufferIOPrivate::MakeSoundWavePackageName(FilePath != nullptr ? *FilePath : FString(), *FileName);

			FText InvalidPathReason;
			bool const bValidPackageName = FPackageName::IsValidLongPackageName(AbsoluteFilePath, false, &InvalidPathReason);

			if (!bValidPackageName)
			{
				UE_LOGF(LogAudio, Warning, "File path given was not valid (%ls): the recording output will be saved to a USoundWave at the root of the Content folder.", *InvalidPathReason.ToString());
				AbsoluteFilePath = TEXT("/Game/") + *FileName;
				FPaths::NormalizeDirectoryName(AbsoluteFilePath);
				AbsoluteFilePath = AbsoluteFilePath.Replace(TEXT("//"), TEXT("/"), ESearchCase::CaseSensitive);
			}

			// Set up Package.
			CurrentPackage = CreatePackage( *AbsoluteFilePath);

			// Create a new USoundWave.
			CurrentSoundWave = NewObject<USoundWave>(CurrentPackage, **FileName, RF_Public | RF_Standalone);
			bWillWriteToDisk = true;
		}

		CurrentBuffer = InSampleBuffer;

		// TODO: Support writing to multi-channel sound waves. For now, we mix down sound waves to stereo:
		if (CurrentBuffer.GetNumChannels() > 2)
		{
			CurrentBuffer.MixBufferToChannels(2);
		}

		if (!bWillWriteToDisk)
		{
			CurrentSoundWave = SampleBufferIOPrivate::MakePCMBufferSoundWave(CurrentBuffer);
			CurrentState = ESoundWavePCMWriterState::Suceeded;
			return CurrentSoundWave;
		}

		CurrentOperation.Reset(new FAsyncSoundWavePCMWriterTask(this, ESoundWavePCMWriteTaskType::GenerateAndWriteSoundWave, [](const USoundWave* InSoundWave) {}));
		CurrentOperation->StartSynchronousTask();

		// Invalidate compressed data on new soundwave so that it gets refreshed or the soundwave is not seekable
		// and causes this error: FMixerBuffer::CreateStreamingBuffer failed to StreamCompressedInfo on SoundWave
		CurrentSoundWave->InvalidateCompressedData(true);


#if WITH_EDITOR
		if (InSoundWaveTransformationTarget && InSoundWaveTransformationTarget->Transformations.Num() > 0)
		{
			CurrentSoundWave->OverwriteSoundWaveDataWithTransformationData(InSoundWaveTransformationTarget->Transformations);
		}
#endif //WITH_EDITOR

		return CurrentSoundWave;
	}

	float FSoundWavePCMWriter::CheckStatus(ESoundWavePCMWriterState* OutCurrentState)
	{
		if (OutCurrentState)
		{
			*OutCurrentState = CurrentState;
		}

		return ((float)Progress.GetValue()) / (SerializedWavData.Num() + 1);
	}

	void FSoundWavePCMWriter::CancelWrite()
	{
		if (CurrentOperation.IsValid())
		{
			if (!CurrentOperation->Cancel())
			{
				CurrentOperation->EnsureCompletion(true);
			}

			CurrentOperation.Reset();
		}
		CurrentState = ESoundWavePCMWriterState::Cancelled;
	}

	bool FSoundWavePCMWriter::IsDone()
	{
		bool bCurrentOperationDone = true;
		if (CurrentOperation.IsValid())
		{
			bCurrentOperationDone = CurrentOperation->IsDone();
		}

		return ((CurrentState == ESoundWavePCMWriterState::Suceeded
			|| CurrentState == ESoundWavePCMWriterState::Failed
			|| CurrentState == ESoundWavePCMWriterState::Cancelled
			|| CurrentState == ESoundWavePCMWriterState::Idle) && bCurrentOperationDone);
	}

	void FSoundWavePCMWriter::Reset()
	{
		CancelWrite();

		if (CurrentSoundWave && CurrentSoundWave->IsValidLowLevel() && !bWasPreviouslyAddedToRoot)
		{
			CurrentSoundWave->RemoveFromRoot();
		}

		CurrentSoundWave = nullptr;
		CurrentPackage = nullptr;

		Progress.Set(0);
		CurrentState = ESoundWavePCMWriterState::Idle;
	}

	USoundWave* FSoundWavePCMWriter::GetFinishedSoundWave()
	{
		if (!IsDone())
		{
			UE_LOGF(LogAudio, Warning, "Failed to get finished soundwave: write operation currently still in progress.");
			return nullptr;
		}
		else if (CurrentState != ESoundWavePCMWriterState::Suceeded)
		{
			UE_LOGF(LogAudio, Warning, "Failed to get finished soundwave: write operation failed.");
			return nullptr;
		}

		if (CurrentSoundWave)
		{
			if (!bWasPreviouslyAddedToRoot)
			{
				CurrentSoundWave->RemoveFromRoot();
			}

			return CurrentSoundWave;
		}

		// If we did not initially create a SoundWave, we can create one here and apply the buffer to it.
		check(CurrentSoundWave == nullptr);
		CurrentSoundWave = NewObject<USoundWave>();
		ApplyBufferToSoundWave();

		return CurrentSoundWave;
	}

	void FSoundWavePCMWriter::SaveFinishedSoundWaveToPath(const FString& FileName, FString InPath)
	{
		// This is an editor only function.
		if (!GIsEditor)
		{
			UE_LOGF(LogAudio, Warning, "SoundWave assets can only be saved with the editor.");
			return;
		}
		else if (!IsDone())
		{
			UE_LOGF(LogAudio, Warning, "Failed to kick off save: write operation still in progress.");
			return;
		}
		else if (CurrentState != ESoundWavePCMWriterState::Suceeded)
		{
			UE_LOGF(LogAudio, Warning, "Failed to kick off save: write operation failed.");
			return;
		}

		if (!CreateDirectoryIfNeeded(InPath))
		{
			UE_LOGF(LogAudio, Warning, "Failed to kick off save: invalid directory %ls", *InPath);
			return;
		}

		AbsoluteFilePath = InPath + FString("/") + FileName;
		AbsoluteFilePath = AbsoluteFilePath.Replace(TEXT("//"), TEXT("/"), ESearchCase::CaseSensitive);
		SerializeSoundWaveToAsset();
	}

	// todo: this function needs to be revisited to have behavior similar to SerializeSoundWaveToAsset() in non-editor environments
	// todo: for now this only updates simple members and cleans up data and clears RawPCMData to avoid taking a deprecated decode path
	void FSoundWavePCMWriter::ApplyBufferToSoundWave()
	{
		// Since we just want to replace the PCM data to save it to disk. We don't need to compute anything platformdata related.
		CurrentSoundWave->InvalidateCompressedData(false /* bFreeResources */, false /* bRebuildStreamingChunk */);

		CurrentSoundWave->SetSampleRate(CurrentBuffer.GetSampleRate());
		CurrentSoundWave->NumChannels = CurrentBuffer.GetNumChannels();
		CurrentSoundWave->RawPCMDataSize = CurrentBuffer.GetNumSamples() * sizeof(int16);
		CurrentSoundWave->Duration = (float) CurrentBuffer.GetNumFrames() / CurrentBuffer.GetSampleRate();
		CurrentSoundWave->TotalSamples = CurrentBuffer.GetNumSamples();

		if (CurrentSoundWave->RawPCMData != nullptr)
		{
			FMemory::Free(CurrentSoundWave->RawPCMData);
			CurrentSoundWave->RawPCMData = nullptr;
		}

		CurrentSoundWave->RawPCMData = (uint8*)FMemory::Malloc(CurrentSoundWave->RawPCMDataSize);
		FMemory::Memcpy(CurrentSoundWave->RawPCMData, CurrentBuffer.GetData(), CurrentSoundWave->RawPCMDataSize);
	}

	void FSoundWavePCMWriter::SerializeSoundWaveToAsset()
	{
		check(CurrentSoundWave != nullptr);
		CurrentState = ESoundWavePCMWriterState::Generating;

		if (CurrentBuffer.GetNumSamples() == 0)
		{
			UE_LOGF(LogAudio, Error, "Writing out wav file failed- There was no audio data to write.");
			CurrentState = ESoundWavePCMWriterState::Failed;
			return;
		}

#if WITH_EDITORONLY_DATA
		SerializedWavData.Reset();
		SerializeWaveFile(SerializedWavData, (const uint8*)CurrentBuffer.GetData(), CurrentBuffer.GetNumSamples() * sizeof(int16), CurrentBuffer.GetNumChannels(), CurrentBuffer.GetSampleRate());

		UE_LOGF(LogAudio, Verbose, "Serializing %d sample file (%d bytes) to sound asset at %ls", CurrentBuffer.GetNumSamples(), SerializedWavData.Num(), *AbsoluteFilePath);

		// TODO: Check to see if we need to call USoundWave::FreeResources here.

		// Emplace wav data in the RawData component of the sound wave.
		FSharedBuffer Buffer = FSharedBuffer::Clone(SerializedWavData.GetData(), SerializedWavData.Num());

		CurrentSoundWave->RawData.UpdatePayload(Buffer);

		USoundWave* SavedSoundWave = CurrentSoundWave;

		AsyncTask(ENamedThreads::GameThread, [SavedSoundWave]() {
			FAssetRegistryModule::AssetCreated(SavedSoundWave);
			SavedSoundWave->MarkPackageDirty();
		});
		
		CurrentState = ESoundWavePCMWriterState::Suceeded;
#else //WITH_EDITORONLY_DATA
		UE_LOGF(LogAudio, Error, "Writing audio into an existing Sound Wave needs editor data, which this build doesn't have.");
		CurrentState = ESoundWavePCMWriterState::Failed;
#endif //WITH_EDITORONLY_DATA
	}

	void FSoundWavePCMWriter::SerializeBufferToWavFile()
	{
		CurrentState = ESoundWavePCMWriterState::Generating;

		if (CurrentBuffer.GetNumSamples() == 0)
		{
			UE_LOGF(LogAudio, Error, "Writing out wav file failed- There was no audio data to write.");
			CurrentState = ESoundWavePCMWriterState::Failed;
			return;
		}

		// Clamp buffer to prevent wraparound when serializing:
		CurrentBuffer.Clamp(0.9999f);
		SerializeWaveFile(SerializedWavData, (const uint8*) CurrentBuffer.GetData(), CurrentBuffer.GetNumSamples() * sizeof(int16), CurrentBuffer.GetNumChannels(), CurrentBuffer.GetSampleRate());
		UE_LOGF(LogAudio, Verbose, "Serializing %d sample file (%d bytes) to %ls", CurrentBuffer.GetNumSamples(), SerializedWavData.Num(), *AbsoluteFilePath);
		if (SerializedWavData.Num() == 0)
		{
			UE_LOGF(LogAudio, Error, "Wave serialize operation failed: failiure in SerializeWaveFile");
			CurrentState = ESoundWavePCMWriterState::Failed;
			return;
		}
		else
		{
			CurrentState = ESoundWavePCMWriterState::WritingToDisk;
			IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();

			IFileHandle* FileHandle = PlatformFile.OpenWrite(*AbsoluteFilePath);
			if (FileHandle)
			{
				int32 NumChunks = FMath::CeilToInt((float)SerializedWavData.Num() / ChunkSize);
				UE_LOGF(LogAudio, Verbose, "Writing wav file in %d chunks...", NumChunks);
				for (int32 ChunkIndex = 0; ChunkIndex < NumChunks; ChunkIndex++)
				{
					int32 BufferIndex = ChunkIndex * ChunkSize;
					uint8* BufferPtr = &(SerializedWavData.GetData()[BufferIndex]);
					
					// Account for leftover buffer part:
					int32 CurrentChunkSize = FMath::Min(ChunkSize, SerializedWavData.Num() - BufferIndex);
					
					if (!FileHandle->Write(BufferPtr, CurrentChunkSize))
					{
						UE_LOGF(LogAudio, Error, "Wave serialize operation failed: failiure in SerializeWaveFile. Chunk: %d Index: %d ChunkSize: %d", ChunkIndex, BufferIndex, CurrentChunkSize);
						SerializedWavData.Reset();
						delete FileHandle;
						CurrentState = ESoundWavePCMWriterState::Failed;
						return;
					}

					// Update progress:
					Progress.Add(CurrentChunkSize);
				}
				

				// IFileHandle's destructor will close the file.
				delete FileHandle;
			}
			else
			{
				UE_LOGF(LogAudio, Error, "Wave serialize operation failed: failiure in SerializeWaveFile");
				SerializedWavData.Reset();
				CurrentState = ESoundWavePCMWriterState::Failed;
				return;
			}
		}
		UE_LOGF(LogAudio, Verbose, "Succeeded in writing wav file.");
		CurrentState = ESoundWavePCMWriterState::Suceeded;
	}

	bool FSoundWavePCMWriter::CreateDirectoryIfNeeded(FString& DirectoryPath)
	{
		IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();

		if (!PlatformFile.DirectoryExists(*DirectoryPath))
		{
			if (!PlatformFile.CreateDirectoryTree(*DirectoryPath))
			{
				return false;
			}
		}
		return true;
	}

	FAsyncSoundWavePCMWriteWorker::FAsyncSoundWavePCMWriteWorker(FSoundWavePCMWriter* InWriter, ESoundWavePCMWriteTaskType InTaskType, TFunction<void(const USoundWave*)> OnSuccess)
		: Writer(InWriter)
		, TaskType(InTaskType)
		, CallbackOnSuccess(OnSuccess)
	{
	}

	FAsyncSoundWavePCMWriteWorker::~FAsyncSoundWavePCMWriteWorker()
	{
		FScopeLock AbandonLock(&NonAbandonableSection);
		Abandon();
	}

	void FAsyncSoundWavePCMWriteWorker::DoWork()
	{
	    check (Writer);
		
		switch (TaskType)
		{
			case Audio::ESoundWavePCMWriteTaskType::GenerateSoundWave:
			{
				if (Writer->CurrentSoundWave == nullptr)
				{
					Writer->CurrentState = ESoundWavePCMWriterState::Failed;
					return;
				}
			
				FScopeLock AbandonLock(&NonAbandonableSection);
				Writer->CurrentState = ESoundWavePCMWriterState::Generating;
				Writer->ApplyBufferToSoundWave();
				Writer->CurrentState = ESoundWavePCMWriterState::Suceeded;
				break;
			}

			case Audio::ESoundWavePCMWriteTaskType::GenerateAndWriteSoundWave:
			{
				if (Writer->CurrentSoundWave == nullptr)
				{
					Writer->CurrentState = ESoundWavePCMWriterState::Failed;
					return;
				}

				{
					FScopeLock AbandonLock(&NonAbandonableSection);
					Writer->CurrentState = ESoundWavePCMWriterState::Generating;
					Writer->ApplyBufferToSoundWave();
				}

				{
					FScopeLock AbandonLock(&NonAbandonableSection);
					Writer->CurrentState = ESoundWavePCMWriterState::WritingToDisk;
					Writer->SerializeSoundWaveToAsset();
				}

				break;
			}
			case Audio::ESoundWavePCMWriteTaskType::WriteSoundWave:
			{
				if (Writer->CurrentSoundWave == nullptr)
				{
					Writer->CurrentState = ESoundWavePCMWriterState::Failed;
					return;
				}

				FScopeLock AbandonLock(&NonAbandonableSection);
				Writer->CurrentState = ESoundWavePCMWriterState::WritingToDisk;
				Writer->SerializeSoundWaveToAsset();
				break;
			}

			case Audio::ESoundWavePCMWriteTaskType::WriteWavFile:
			{
				FScopeLock AbandonLock(&NonAbandonableSection);
				Writer->CurrentState = ESoundWavePCMWriterState::WritingToDisk;
				Writer->SerializeBufferToWavFile();
				break;
			}

			default:
				break;
			}

		check (Writer);
		if (Writer->CurrentSoundWave)
		{
			// force update the compression type
			if (IsInAudioThread())
			{
				Writer->CurrentSoundWave->SetSoundAssetCompressionType(ESoundAssetCompressionType::PCM);
			}
			
			// clear out RawPCMData
			if (Writer->CurrentSoundWave->RawPCMData)
			{
				FMemory::Free(Writer->CurrentSoundWave->RawPCMData);
				Writer->CurrentSoundWave->RawPCMData = nullptr;
			}
		}

		// Capture our callback and perform it on the game thread:
		const USoundWave* SoundWave = Writer->CurrentSoundWave;
		TFunction<void(const USoundWave*)> Callback = MoveTemp(CallbackOnSuccess);

		AsyncTask(ENamedThreads::GameThread, [Callback, SoundWave]() {
			Callback(SoundWave);
		});
	}

	void FAsyncSoundWavePCMWriteWorker::Abandon()
	{
		FScopeLock AbandonLock(&NonAbandonableSection);

		// Do any state cleanup here.
		Writer->CurrentState = ESoundWavePCMWriterState::Cancelled;
	}

}

