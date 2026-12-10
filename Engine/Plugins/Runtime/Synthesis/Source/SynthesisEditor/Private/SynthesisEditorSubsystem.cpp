// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SynthesisEditorSubsystem.h"

#include "AssetToolsModule.h"
#include "AudioEditorScriptingUtils.h"
#include "AudioImpulseResponseAsset.h"
#include "EffectConvolutionReverb.h"
#include "Sound/SoundWave.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SynthesisEditorSubsystem)

UAudioImpulseResponse* USynthesisEditorSubsystem::CreateImpulseResponse(USoundWave* SoundWave, const FString& PackagePath, const FString& AssetName)
{
	using namespace UE::Audio::EditorScripting;

	const TCHAR* FunctionName = TEXT("CreateImpulseResponse");
	if (!SoundWave)
	{
		RaiseError(FunctionName, TEXT("SoundWave must not be None"));
		return nullptr;
	}

	if (!CheckCanReadAsset(FunctionName, SoundWave))
	{
		return nullptr;
	}

	if (SoundWave->IsProcedurallyGenerated())
	{
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' is procedural and has no audio to copy"), *ToDisplayPath(SoundWave)));
		return nullptr;
	}

	FString InternalPackagePath;
	if (!CheckCanCreateAssetClass(FunctionName, UAudioImpulseResponse::StaticClass()) || !CheckCanCreateAsset(FunctionName, PackagePath, AssetName, InternalPackagePath))
	{
		return nullptr;
	}

	// The factory makes an empty Impulse Response rather than failing, so check up front. Scoped so this copy is
	// freed before the factory loads its own.
	{
		TArray<uint8> ImportedData;
		uint32 SampleRate = 0;
		uint16 NumChannels = 0;
		if (!SoundWave->GetImportedSoundWaveData(ImportedData, SampleRate, NumChannels) || ImportedData.IsEmpty())
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' has no imported audio"), *ToDisplayPath(SoundWave)));
			return nullptr;
		}
	}

	UAudioImpulseResponseFactory* Factory = NewObject<UAudioImpulseResponseFactory>();
	Factory->StagedSoundWave = SoundWave;

	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	UAudioImpulseResponse* ImpulseResponse = Cast<UAudioImpulseResponse>(AssetTools.CreateAsset(AssetName, InternalPackagePath, UAudioImpulseResponse::StaticClass(), Factory));
	if (!ImpulseResponse)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("failed to create an Impulse Response at '%s'"), *ToDisplayPath(InternalPackagePath / AssetName)));
	}
	return ImpulseResponse;
}
