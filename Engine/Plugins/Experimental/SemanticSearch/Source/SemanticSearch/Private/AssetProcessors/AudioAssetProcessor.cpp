// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetProcessors/AudioAssetProcessor.h"

// #include "AITestsCommon.h"
#include <rapidjson/rapidjson.h>

#include "ImageCore.h"
#include "LandscapeWeightmapUsage.h"
#include "AssetProcessors/AssetProcessorUtils.h"

#include "AssetRegistry/AssetData.h"
#include "Sound/SoundGenerator.h"
#include "Sound/SoundWave.h"
#include "UObject/ReflectedTypeAccessors.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "AudioDevice.h"
#include "AudioMixerDevice.h"

#include "FileHelpers.h"
#include "Misc/FileHelper.h"
#include "AudioMixerBlueprintLibrary.h"
#include "Engine/World.h"


#include "Async/Async.h"
#include "DerivedDataRequestOwner.h"
#include "SemanticSearchModule.h"
#include "AssetTypeActions/AssetDefinition_SoundBase.h"


namespace UE::SemanticSearch::Private
{
	
struct FAudioSnapshot
{
	TArray<uint8>               AudioBytes;
	uint32                      SampleRate = 0;
	uint16                      NumChannels = 0;
	ESoundAssetCompressionType  CompressionType = ESoundAssetCompressionType::PCM;
	FString                     RejectReason;   // non-empty => fail without building
	FString                     SoundType;
	FString						AssetName;
};
	
static FString DetectAudioMimeType(const TArrayView<const uint8> Data, ESoundAssetCompressionType CompressionTypeHint)
{
	// Magic byte detection — works when Data contains a compressed audio file (e.g. from RawData).
	// GetImportedSoundWaveData returns decoded PCM which has no magic bytes, so we fall back to
	// the compression type hint in that case.
	if (Data.Num() >= 4)
	{
		if (Data[0] == 0x4F && Data[1] == 0x67 && Data[2] == 0x67 && Data[3] == 0x53) return TEXT("audio/ogg");   // OggS
		if (Data[0] == 0x52 && Data[1] == 0x49 && Data[2] == 0x46 && Data[3] == 0x46) return TEXT("audio/wav");   // RIFF
		if (Data[0] == 0x66 && Data[1] == 0x4C && Data[2] == 0x61 && Data[3] == 0x43) return TEXT("audio/flac");  // fLaC
		if (Data[0] == 0x46 && Data[1] == 0x4F && Data[2] == 0x52 && Data[3] == 0x4D) return TEXT("audio/aiff");  // FORM
	}
	if (Data.Num() >= 3 && Data[0] == 0x49 && Data[1] == 0x44 && Data[2] == 0x33) return TEXT("audio/mpeg");      // ID3
	if (Data.Num() >= 2 && Data[0] == 0xFF && (Data[1] & 0xE0) == 0xE0)           return TEXT("audio/mpeg");      // MP3 sync

	switch (CompressionTypeHint)
	{
		case ESoundAssetCompressionType::ADPCM:     return TEXT("audio/wav");
		case ESoundAssetCompressionType::PCM:       return TEXT("audio/pcm");
		case ESoundAssetCompressionType::Opus:      return TEXT("audio/opus");
		case ESoundAssetCompressionType::BinkAudio: return TEXT("audio/x-bink");
		default:                                    return TEXT("application/octet-stream");
	}
}
	
FAudioAssetProcessor::FAudioAssetProcessor()
{
	PopulateFromEnum(MetaDataValueStringToDisplayString, StaticEnum<ESoundAssetCompressionType>());
}

UClass& FAudioAssetProcessor::GetSupportedClass() const
{
	return *USoundWave::StaticClass();
}

bool FAudioAssetProcessor::SupportDerivedClasses() const
{
	return false;
}

TSharedPtr<FJsonObject> FAudioAssetProcessor::GetMetadata(const TSharedRef<const FAssetData>& InAsset) const
{
	TSharedPtr<FJsonObject> Metadata = MakeShared<FJsonObject>();

	static const FName NumChannelsTag(TEXT("NumChannels"));
	SetMetadata(Metadata, InAsset, NumChannelsTag, TEXTVIEW("Channels"));

	static const FName SampleRateTag(TEXT("SampleRate"));
	SetMetadata(Metadata, InAsset, SampleRateTag, TEXTVIEW("Sample Rate"));

	static const FName ImportedSampleRateTag(TEXT("ImportedSampleRate"));
	SetMetadata(Metadata, InAsset, ImportedSampleRateTag, TEXTVIEW("Imported Sample Rate"));

	static const FName CompressionQualityTag(TEXT("CompressionQuality"));
	SetMetadata(Metadata, InAsset, CompressionQualityTag, TEXTVIEW("Compression Quality"));

	static const FName SoundAssetCompressionTypeTag(TEXT("SoundAssetCompressionType"));
	SetMetadataWithDisplayString(Metadata, InAsset, SoundAssetCompressionTypeTag, TEXTVIEW("Compression Type"), MetaDataValueStringToDisplayString);

	return Metadata;
}
	
void FAudioAssetProcessor::GenerateCaptionRequest(
	const TSharedRef<const FAssetData>& InAsset,
	bool bUseSlowPath,
	DerivedData::FRequestOwner& RequestOwner,
	FOnRequestComplete OnRequestComplete) const
{
	
	if (IsEngineExitRequested())
	{
		OnRequestComplete(false, FCaptionRequest(), FString(), EAssetIndexFailureReason::PreProcessor);
		return;
	}
	

	// No fast path: asset loading required.
	if (!bUseSlowPath)
	{
		OnRequestComplete(false, FCaptionRequest(), FString(TEXT("SoundWave processor requires slow path")), EAssetIndexFailureReason::PreProcessor);
		return;
	}

	// CanLoadAsset performs AR enumeration which is game-thread-only — wrap the completion in a
	// shared ref so both the GT pre-load gate and the worker continuation can invoke it.
	TSharedRef<FOnRequestComplete> SharedOnComplete = MakeShared<FOnRequestComplete>(MoveTemp(OnRequestComplete));



	auto BuildOnWorker = [InAsset, &RequestOwner, SharedOnComplete, Metadata = GetMetadata(InAsset)](FAudioSnapshot Snapshot) mutable
	{
		DerivedData::FRequestBarrier WorkerBarrier(RequestOwner);
		if (!Snapshot.RejectReason.IsEmpty())
		{
			UE_LOG(LogSemanticSearch, Warning, TEXT("SlowPath (SoundWave): no live UObject for %s, aborting"),
				*InAsset->GetObjectPathString());
			(*SharedOnComplete)(false, FCaptionRequest(), TEXT("Failed to load SoundWave"), EAssetIndexFailureReason::PreProcessor);
			return;
		}

		TArray<uint8> WavFileData;
		SerializeWaveFile(WavFileData, Snapshot.AudioBytes.GetData(), Snapshot.AudioBytes.Num(), Snapshot.NumChannels, Snapshot.SampleRate);

		FAssetMedia Media;
		Media.MimeType = DetectAudioMimeType(WavFileData, Snapshot.CompressionType);
		Media.Data = MoveTemp(WavFileData);
			
		FCaptionRequest CaptionRequest;
		CaptionRequest.AssetPath = InAsset->GetObjectPathString();
		CaptionRequest.AssetType = InAsset->AssetClassPath.ToString();
		CaptionRequest.Metadata  = MoveTemp(Metadata);
		CaptionRequest.AssetMedia.Add(MoveTemp(Media));
		CaptionRequest.UserPrompt =
			TEXT("Describe the audio with maximum specificity so that similar sounds naturally cluster together based on your text.\n")
			TEXT("\n")
			TEXT("### Instructions:\n")
			TEXT("1. Respond as a veteran live sound engineer.\n")
			TEXT("2. Describe the Scene Setting: Identify the environment (e.g., indoor/outdoor, small concrete room, dense forest, crowded stadium, studio recording, Foley stage). Include the acoustic atmosphere/ambience (e.g., highly reverberant, dead/dry acoustics, low-fi hum).\n")
			TEXT("3. Describe the Action and Materials: Detail exactly what is happening, what items/objects are involved, and how they interact to create the sound (e.g., 'a metal key scraping against a rusty iron lock,' 'adult male voice-over speaking in a calm, authoritative tone with close-mic proximity').\n")
			TEXT("4. Avoid Subjective Adjectives: Do not use emotional or artistic descriptors (e.g., 'spooky,' 'beautiful,' 'aggressive'). Instead, use acoustic or physical equivalents (e.g., 'minor key synth pads,' 'high-velocity impact,' 'distorted low-end frequencies').\n")
			TEXT("5. Maintain Granularity: Capture subtle nuances like distance, speed, texture, and layering (e.g., foreground footsteps vs. background traffic).\n")
			TEXT("\n")
			TEXT("### Category-Specific Guidelines:\n")
			TEXT("- **SFX:** Identify the material (wood, metal, plastic, liquid), the action (scraping, smashing, clicking, dropping), and the force/speed.\n")
			TEXT("- **Voice Overs:** Specify the gender, approximate age, tone (whispering, shouting, monotone, energetic), and whether it is dry or has effects (reverb, echo, radio distortion). Do not transcribe the words unless necessary for context; describe the vocal delivery.\n")
			TEXT("- **Music:** Identify the dominant instruments, tempo (fast, slow, upbeat), genre/style, and production style (lo-fi, orchestral, electronic synthesizer).\n")
			TEXT("- **Ambience/BGE:** Describe the location (indoor, outdoor, forest, city), the weather, the density of the crowd, and any distinct background elements (distant traffic, wind rustling leaves).\n");
			
		(*SharedOnComplete)(true, MoveTemp(CaptionRequest), FString(), EAssetIndexFailureReason::None);
	};

	auto SnapshotOnGameThread = [this, InAsset, SharedOnComplete, Continuation = MoveTemp(BuildOnWorker)]() mutable
	{
		FString PreLoadError;
		if (!CanLoadAsset(*InAsset, PreLoadError))
		{
			UE_LOG(LogSemanticSearch, Log, TEXT("SlowPath (SoundWave): skipping %s — %s"),
				*InAsset->GetObjectPathString(), *PreLoadError);
			(*SharedOnComplete)(false, FCaptionRequest(),
				PreLoadError.IsEmpty() ? FString(TEXT("Slow path: SoundWave rejected by pre-load check")) : MoveTemp(PreLoadError),
				EAssetIndexFailureReason::PreProcessor);
			return;
		}
		FAudioSnapshot Snapshot;
		UObject* Asset = InAsset->GetAsset();
			if (!Asset)
			{
				Snapshot.RejectReason = TEXT("Unable to load Asset");
			}
			else
			{
				Snapshot.AssetName = (InAsset->AssetName).ToString();
				if (USoundWave* SoundWave = Cast<USoundWave>(Asset))
				{
					// Can be done in AnyBackground Thread
					Snapshot.SoundType = "SoundWave";
					if (!SoundWave->GetImportedSoundWaveData(Snapshot.AudioBytes, Snapshot.SampleRate, Snapshot.NumChannels) || Snapshot.AudioBytes.IsEmpty())
					{
						Snapshot.RejectReason = TEXT("SoundWave has no raw audio data");
					}
					else
					{
						Snapshot.CompressionType = SoundWave->GetSoundAssetCompressionType();
					}
				}
				else
				{
					Snapshot.RejectReason = TEXT("Unsupported Asset type");
				}
			}	
		
		AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask,
			[Continuation = MoveTemp(Continuation), Snapshot = MoveTemp(Snapshot)]() mutable
			{
				Continuation(MoveTemp(Snapshot));
			});
	};

	if (IsInGameThread())
	{
		SnapshotOnGameThread();
	}
	else
	{
		AsyncTask(ENamedThreads::GameThread, MoveTemp(SnapshotOnGameThread));
	}
}
	
	

}
