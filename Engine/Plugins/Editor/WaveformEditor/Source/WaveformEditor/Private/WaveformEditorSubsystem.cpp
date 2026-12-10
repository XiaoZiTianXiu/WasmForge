// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WaveformEditorSubsystem.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetToolsModule.h"
#include "Audio.h"
#include "AudioEditorModule.h"
#include "AudioEditorScriptingUtils.h"
#include "DSP/FloatArrayMath.h"
#include "Misc/NamePermissionList.h"
#include "ScopedTransaction.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundWaveProcedural.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/Package.h"
#include "WaveformAudioAnalysisFunctions.h"
#include "WaveformEditorModule.h"
#include "WaveformEditorSequenceDataProvider.h"
#include "WaveformEditorTransformationsSettings.h"
#include "WaveformEditorWaveWriter.h"
#include "WaveformTransformationMarkers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WaveformEditorSubsystem)

#define LOCTEXT_NAMESPACE "WaveformEditorSubsystem"

namespace UE::WaveformEditorSubsystem::Private
{
	bool CheckCanEditMarkers(const TCHAR* FunctionName, USoundWave* SoundWave)
	{
		using namespace UE::Audio::EditorScripting;

		if (!SoundWave)
		{
			RaiseError(FunctionName, TEXT("SoundWave must not be None"));
			return false;
		}

		if (FModuleManager::LoadModuleChecked<IAudioEditorModule>("AudioEditor").IsRestrictedMode())
		{
			RaiseError(FunctionName, TEXT("the Waveform Editor isn't available in this editor"));
			return false;
		}

		if (!CheckCanWriteAsset(FunctionName, SoundWave))
		{
			return false;
		}

		// Without imported audio the transformations are never configured, so the markers would be wiped on their first update.
		if (SoundWave->IsA<USoundWaveProcedural>() || SoundWave->TotalSamples == 0)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' has no imported audio"), *ToDisplayPath(SoundWave)));
			return false;
		}

		// Not an error: scripts may stage markers before switching the origin.
		if (SoundWave->GetCuePointOrigin() == ESoundWaveCuePointOrigin::WaveFile)
		{
			FFrame::KismetExecutionMessage(*FString::Printf(TEXT("%s: '%s' plays the cue points from its .wav file, so marker edits won't be heard until its cue_point_origin is MARKER_TRANSFORMATION"),
				FunctionName, *ToDisplayPath(SoundWave)), ELogVerbosity::Warning);
		}

		return true;
	}

	UWaveformTransformationMarkers* FindMarkerTransformation(const USoundWave& SoundWave)
	{
		for (const TObjectPtr<UWaveformTransformationBase>& Transformation : SoundWave.Transformations)
		{
			if (UWaveformTransformationMarkers* Markers = Cast<UWaveformTransformationMarkers>(Transformation))
			{
				return Markers;
			}
		}
		return nullptr;
	}

	// An imported cue and loop can share an ID; a caller after a loop gets the loop, as the Waveform Editor shows it.
	FSoundWaveCuePoint* FindMarker(TArray<FSoundWaveCuePoint>& CuePoints, int32 MarkerId, bool bPreferLoopRegion = false)
	{
		if (bPreferLoopRegion)
		{
			if (FSoundWaveCuePoint* LoopRegion = CuePoints.FindByPredicate([MarkerId](const FSoundWaveCuePoint& CuePoint) { return CuePoint.CuePointID == MarkerId && CuePoint.IsLoopRegion(); }))
			{
				return LoopRegion;
			}
		}
		return CuePoints.FindByPredicate([MarkerId](const FSoundWaveCuePoint& CuePoint)
		{
			return CuePoint.CuePointID == MarkerId;
		});
	}

	TArray<FSoundWaveCuePoint> GetCurrentMarkers(const USoundWave& SoundWave)
	{
		const UWaveformTransformationMarkers* MarkersTransformation = FindMarkerTransformation(SoundWave);
		if (!MarkersTransformation || !MarkersTransformation->Markers)
		{
			return SoundWave.GetSoundWaveCuePoints();
		}
		return MarkersTransformation->Markers->CuesAndLoops;
	}

	// Call inside a transaction.
	UWaveCueArray& GetOrAddMarkers(USoundWave& SoundWave)
	{
		SoundWave.Modify();

		UWaveformTransformationMarkers* MarkersTransformation = FindMarkerTransformation(SoundWave);
		if (!MarkersTransformation)
		{
			EObjectFlags Flags = SoundWave.GetMaskedFlags(RF_PropagateToSubObjects);
			if (SoundWave.HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
			{
				Flags |= RF_ArchetypeObject;
			}
			MarkersTransformation = NewObject<UWaveformTransformationMarkers>(&SoundWave, NAME_None, Flags);
			SoundWave.Transformations.Add(MarkersTransformation);
		}

		// Configuring can move state on any transformation, and the first configuration of the markers replaces them with the
		// wave's cue points, so all of it has to be in the transaction.
		for (const TObjectPtr<UWaveformTransformationBase>& Transformation : SoundWave.Transformations)
		{
			if (Transformation)
			{
				Transformation->Modify();
			}
		}
		check(MarkersTransformation->Markers);
		MarkersTransformation->Markers->Modify();
		SoundWave.UpdateTransformations();

		return *MarkersTransformation->Markers;
	}

	void NotifyTransformationsChanged(USoundWave& SoundWave)
	{
		FProperty* TransformationsProperty = FindFProperty<FProperty>(USoundWave::StaticClass(), GET_MEMBER_NAME_CHECKED(USoundWave, Transformations));
		FPropertyChangedEvent ChangedEvent(TransformationsProperty, EPropertyChangeType::ValueSet);
		SoundWave.PostEditChangeProperty(ChangedEvent);
		SoundWave.MarkPackageDirty();

		// An open Waveform Editor refreshes its view and transport on this, as for its own edits. It binds every
		// transformation it knows to the same handler, but not one this edit just added, so the first bound one is told.
		const TObjectPtr<UWaveformTransformationBase>* ListenedTransformation = SoundWave.Transformations.FindByPredicate([](const TObjectPtr<UWaveformTransformationBase>& Transformation)
		{
			return Transformation && Transformation->OnTransformationChanged.IsBound();
		});
		if (ListenedTransformation)
		{
			(*ListenedTransformation)->OnTransformationChanged.Execute(true /* bMarkDirty */);
		}
	}

	// Call inside Transaction. Raises and cancels Transaction if there's no such marker.
	FSoundWaveCuePoint* FindMarkerToEdit(const TCHAR* FunctionName, USoundWave& SoundWave, int32 MarkerId, FScopedTransaction& Transaction, bool bPreferLoopRegion = false)
	{
		using namespace UE::Audio::EditorScripting;

		// Don't add a Markers transformation only to find the ID isn't among the cue points it would start from.
		TArray<FSoundWaveCuePoint> ImportedCuePoints = SoundWave.GetSoundWaveCuePoints();
		FSoundWaveCuePoint* CuePoint = nullptr;
		if (FindMarkerTransformation(SoundWave) || FindMarker(ImportedCuePoints, MarkerId))
		{
			CuePoint = FindMarker(GetOrAddMarkers(SoundWave).CuesAndLoops, MarkerId, bPreferLoopRegion);
		}

		if (!CuePoint)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' has no marker with ID %d"), *ToDisplayPath(&SoundWave), MarkerId));
			Transaction.Cancel();
		}
		return CuePoint;
	}

	bool CheckMarkerRange(const TCHAR* FunctionName, const USoundWave& SoundWave, int64 FramePosition, int64 FrameLength, bool bIsLoopRegion)
	{
		using namespace UE::Audio::EditorScripting;

		const int64 NumFrames = static_cast<int64>(SoundWave.TotalSamples);
		if (FramePosition < 0 || FramePosition >= NumFrames)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("frame %lld is outside '%s', which has %lld frames"), FramePosition, *ToDisplayPath(&SoundWave), NumFrames));
			return false;
		}

		if (bIsLoopRegion && (FrameLength < UWaveCueArray::MinLoopSize || FrameLength > NumFrames - FramePosition))
		{
			RaiseError(FunctionName, FString::Printf(TEXT("a loop region must be at least %lld frames long and end within the %lld frames of '%s'"),
				UWaveCueArray::MinLoopSize, NumFrames, *ToDisplayPath(&SoundWave)));
			return false;
		}

		return true;
	}

	int32 AddCuePoint(const TCHAR* FunctionName, USoundWave* SoundWave, const FString& Label, int64 FramePosition, int64 FrameLength, bool bIsLoopRegion)
	{
		if (!CheckCanEditMarkers(FunctionName, SoundWave) || !CheckMarkerRange(FunctionName, *SoundWave, FramePosition, FrameLength, bIsLoopRegion))
		{
			return INDEX_NONE;
		}

		FScopedTransaction Transaction(bIsLoopRegion ? LOCTEXT("AddLoopRegion", "Add Loop Region") : LOCTEXT("AddMarker", "Add Marker"));
		UWaveCueArray& Markers = GetOrAddMarkers(*SoundWave);

		int32 HighestId = INDEX_NONE;
		for (const FSoundWaveCuePoint& CuePoint : Markers.CuesAndLoops)
		{
			HighestId = FMath::Max(HighestId, CuePoint.CuePointID);
		}
		if (HighestId == MAX_int32)
		{
			UE::Audio::EditorScripting::RaiseError(FunctionName, FString::Printf(TEXT("'%s' already uses the highest marker ID"), *UE::Audio::EditorScripting::ToDisplayPath(SoundWave)));
			Transaction.Cancel();
			return INDEX_NONE;
		}

		FSoundWaveCuePoint NewCuePoint;
		NewCuePoint.CuePointID = HighestId + 1;
		NewCuePoint.Label = Label;
		NewCuePoint.FramePosition = FramePosition;
		if (bIsLoopRegion)
		{
			NewCuePoint.FrameLength = FrameLength;
			NewCuePoint.SetLoopRegion(true);
		}
		Markers.CuesAndLoops.Add(NewCuePoint);

		NotifyTransformationsChanged(*SoundWave);
		return NewCuePoint.CuePointID;
	}

	// Measures what plays: the imported audio run through the wave's transformations, as the Waveform Editor does.
	bool AnalyzeTransformedLoudness(USoundWave& SoundWave)
	{
		TArray<uint8> RawPCMData;
		uint32 SampleRate = 0;
		TArray<EAudioSpeakers> ChannelOrder;
		if (!SoundWave.GetImportedSoundWaveData(RawPCMData, SampleRate, ChannelOrder) || SampleRate == 0 || ChannelOrder.IsEmpty())
		{
			return false;
		}

		const int32 NumSamples = RawPCMData.Num() / sizeof(int16);
		::Audio::FAlignedFloatBuffer Buffer;
		Buffer.SetNumUninitialized(NumSamples);
		::Audio::ArrayPcm16ToFloat(MakeArrayView(reinterpret_cast<const int16*>(RawPCMData.GetData()), NumSamples), Buffer);

		::Audio::FWaveformTransformationWaveInfo TransformationInfo;
		TransformationInfo.Audio = &Buffer;
		TransformationInfo.NumChannels = ChannelOrder.Num();
		TransformationInfo.SampleRate = SampleRate;
		for (const ::Audio::FTransformationPtr& Transformation : SoundWave.CreateTransformations())
		{
			Transformation->ProcessAudio(TransformationInfo);
		}

		if (Buffer.IsEmpty())
		{
			return false;
		}

		const float SamplePeakDB = WaveformAudioAnalysis::GetPeakSampleValue(Buffer);
		const float LUFS = WaveformAudioAnalysis::GetLUFS(Buffer, TransformationInfo.SampleRate, TransformationInfo.NumChannels, WaveformAnalysis::GetLoudnessChannelWeights(SoundWave, ChannelOrder));
		SoundWave.SetLoudnessValues(LUFS, SamplePeakDB);

		IAssetRegistry::GetChecked().AssetUpdateTags(&SoundWave, EAssetRegistryTagsCaller::FullUpdate);
		SoundWave.MarkPackageDirty();
		return true;
	}
}

USoundWave* UWaveformEditorSubsystem::ExportTransformedSoundWave(
	USoundWave* SoundWave,
	const FString& PackagePath,
	const FString& AssetName,
	EWaveformExportChannelFormat ChannelFormat)
{
	using namespace UE::Audio::EditorScripting;

	const TCHAR* FunctionName = TEXT("ExportTransformedSoundWave");
	if (!SoundWave)
	{
		RaiseError(FunctionName, TEXT("SoundWave must not be None"));
		return nullptr;
	}

	// The Waveform Editor doesn't register in restricted mode (UEFN), so its export isn't offered there either.
	if (FModuleManager::LoadModuleChecked<IAudioEditorModule>("AudioEditor").IsRestrictedMode())
	{
		RaiseError(FunctionName, TEXT("the Waveform Editor isn't available in this editor"));
		return nullptr;
	}

	if (!CheckCanReadAsset(FunctionName, SoundWave))
	{
		return nullptr;
	}

	if (SoundWave->IsA<USoundWaveProcedural>() || SoundWave->NumChannels == 0 || SoundWave->TotalSamples == 0)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' has no imported audio to export"), *ToDisplayPath(SoundWave)));
		return nullptr;
	}

	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	const TSharedRef<FPathPermissionList>& CreatePermissions = AssetTools.GetAssetClassPathPermissionList(EAssetClassAction::CreateAsset);
	if (CreatePermissions->HasFiltering() && !CreatePermissions->PassesFilter(USoundWave::StaticClass()->GetClassPathName().ToString()))
	{
		RaiseError(FunctionName, TEXT("sound waves can't be created in this editor"));
		return nullptr;
	}

	FString InternalPackagePath;
	if (!CheckCanCreateAsset(FunctionName, PackagePath, AssetName, InternalPackagePath))
	{
		return nullptr;
	}

	FWaveformEditorWaveWriter WaveWriter(SoundWave);
	if (ChannelFormat == EWaveformExportChannelFormat::Mono)
	{
		WaveWriter.SetExportChannelsFormat(WaveformEditorWaveWriter::EChannelFormat::Mono);
	}
	else if (ChannelFormat == EWaveformExportChannelFormat::Stereo)
	{
		WaveWriter.SetExportChannelsFormat(WaveformEditorWaveWriter::EChannelFormat::Stereo);
	}

	Audio::TSampleBuffer<int16> Buffer = WaveWriter.GenerateSampleBuffer();
	if (Buffer.GetNumSamples() == 0)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("couldn't read the imported audio of '%s'"), *ToDisplayPath(SoundWave)));
		return nullptr;
	}

	// The editor's export writes through FSoundWavePCMWriter, which caps the output at two channels.
	if (Buffer.GetNumChannels() > 2)
	{
		Buffer.MixBufferToChannels(2);
	}

	TArray<uint8> WaveFile;
	SerializeWaveFile(WaveFile, reinterpret_cast<const uint8*>(Buffer.GetData()), Buffer.GetNumSamples() * sizeof(int16), Buffer.GetNumChannels(), Buffer.GetSampleRate());

	// Using the source as the template copies its settings, as the editor's export does.
	UPackage* Package = CreatePackage(*(InternalPackagePath / AssetName));
	USoundWave* NewWave = NewObject<USoundWave>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional, SoundWave);
	NewWave->ResetInvalidTemplateArguments();
	NewWave->RawData.UpdatePayload(FSharedBuffer::Clone(WaveFile.GetData(), WaveFile.Num()));
	NewWave->Duration = static_cast<float>(Buffer.GetNumFrames()) / Buffer.GetSampleRate();
	NewWave->SetImportedSampleRate(Buffer.GetSampleRate());
	NewWave->SetSampleRate(Buffer.GetSampleRate());
	NewWave->NumChannels = Buffer.GetNumChannels();
	NewWave->TotalSamples = Buffer.GetNumFrames();
	NewWave->InvalidateCompressedData(true /* bFreeResources */);

	// The Markers transformation writes its cue points into the new data, shifted for any trim.
	NewWave->OverwriteSoundWaveDataWithTransformationData(SoundWave->Transformations);

	FAssetRegistryModule::AssetCreated(NewWave);
	NewWave->MarkPackageDirty();
	return NewWave;
}

int32 UWaveformEditorSubsystem::AddMarker(USoundWave* SoundWave, const FString& Label, int64 FramePosition)
{
	return UE::WaveformEditorSubsystem::Private::AddCuePoint(TEXT("AddMarker"), SoundWave, Label, FramePosition, 0, false /* bIsLoopRegion */);
}

int32 UWaveformEditorSubsystem::AddLoopRegion(USoundWave* SoundWave, const FString& Label, int64 StartFrame, int64 NumFrames)
{
	return UE::WaveformEditorSubsystem::Private::AddCuePoint(TEXT("AddLoopRegion"), SoundWave, Label, StartFrame, NumFrames, true /* bIsLoopRegion */);
}

bool UWaveformEditorSubsystem::SetMarker(USoundWave* SoundWave, int32 MarkerId, const FString& Label, int64 FramePosition, int64 FrameLength)
{
	using namespace UE::WaveformEditorSubsystem::Private;

	const TCHAR* FunctionName = TEXT("SetMarker");
	if (!CheckCanEditMarkers(FunctionName, SoundWave))
	{
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetMarker", "Set Marker"));
	FSoundWaveCuePoint* CuePoint = FindMarkerToEdit(FunctionName, *SoundWave, MarkerId, Transaction);
	if (!CuePoint)
	{
		return false;
	}

	const bool bIsLoopRegion = CuePoint->IsLoopRegion();
	const int64 NewFrameLength = FrameLength == INDEX_NONE ? CuePoint->FrameLength : FrameLength;
	if (!CheckMarkerRange(FunctionName, *SoundWave, FramePosition, NewFrameLength, bIsLoopRegion))
	{
		Transaction.Cancel();
		return false;
	}

	CuePoint->Label = Label;
	CuePoint->FramePosition = FramePosition;
	if (bIsLoopRegion)
	{
		CuePoint->FrameLength = NewFrameLength;
	}

	NotifyTransformationsChanged(*SoundWave);
	return true;
}

bool UWaveformEditorSubsystem::SnapLoopRegionToZeroCrossing(USoundWave* SoundWave, int32 MarkerId, EWaveformLoopRegionEdge Edge, EWaveformZeroCrossingDirection Direction)
{
	using namespace UE::Audio::EditorScripting;
	using namespace UE::WaveformEditorSubsystem::Private;

	const TCHAR* FunctionName = TEXT("SnapLoopRegionToZeroCrossing");
	if (!CheckCanEditMarkers(FunctionName, SoundWave))
	{
		return false;
	}

	// The editor's data provider fails on a check if the imported audio can't be read.
	TArray<uint8> RawPCMData;
	uint32 SampleRate = 0;
	uint16 NumChannels = 0;
	if (!SoundWave->GetImportedSoundWaveData(RawPCMData, SampleRate, NumChannels) || SampleRate == 0 || NumChannels == 0 || RawPCMData.Num() < NumChannels * static_cast<int32>(sizeof(int16)))
	{
		RaiseError(FunctionName, FString::Printf(TEXT("couldn't read the imported audio of '%s'"), *ToDisplayPath(SoundWave)));
		return false;
	}

	// Configuring the transformations asserts on a zero sample rate, and on a wave too short for a trim to leave any audio.
	const float ConfiguredSampleRate = SoundWave->GetImportedSampleRate() > 0 ? static_cast<float>(SoundWave->GetImportedSampleRate()) : SoundWave->GetSampleRateForCurrentPlatform();
	if (ConfiguredSampleRate <= 0.f || SoundWave->TotalSamples / ConfiguredSampleRate <= UE_KINDA_SMALL_NUMBER)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' is too short or has no sample rate"), *ToDisplayPath(SoundWave)));
		return false;
	}

	// A freshly loaded wave's transformations aren't configured yet, and its markers aren't read from the cue points until
	// they are. Opening the Waveform Editor configures them the same way, outside any transaction; a snap that moves the edge
	// configures them again inside its own.
	SoundWave->UpdateTransformations();
	TArray<FSoundWaveCuePoint> CurrentMarkers = GetCurrentMarkers(*SoundWave);
	const FSoundWaveCuePoint* LoopRegion = FindMarker(CurrentMarkers, MarkerId, true);
	if (!LoopRegion)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' has no marker with ID %d"), *ToDisplayPath(SoundWave), MarkerId));
		return false;
	}
	if (!LoopRegion->IsLoopRegion())
	{
		RaiseError(FunctionName, FString::Printf(TEXT("marker %d of '%s' isn't a loop region"), MarkerId, *ToDisplayPath(SoundWave)));
		return false;
	}

	// Searches what the Waveform Editor shows: the transformed audio laid over the imported frames that cue points count from.
	const TSharedRef<FWaveformEditorSequenceDataProvider> DataProvider = MakeShared<FWaveformEditorSequenceDataProvider>(SoundWave);
	DataProvider->UpdateRenderElements();
	// One frame of padding lets the search, which stops before its bound, reach the last real frame.
	TArray<float> PCMArray = DataProvider->GetTransformedPCMData();
	const int64 LastFrame = PCMArray.Num() / NumChannels - 1;
	PCMArray.AddZeroed(NumChannels);
	const int64 StartFrame = LoopRegion->FramePosition;
	if (StartFrame < 0 || StartFrame > LastFrame)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("loop region %d starts outside the %lld frames of '%s'"), MarkerId, LastFrame + 1, *ToDisplayPath(SoundWave)));
		return false;
	}
	// The end is exclusive, so a loop running to the end of the audio ends on the padding frame.
	const int64 EndFrame = FMath::Clamp(StartFrame + LoopRegion->FrameLength, StartFrame, LastFrame + 1);

	// ModifyMarkerLoopRegion's bounds, narrowed so the region keeps its minimum length instead of the end being pushed out.
	// Later searches stop before SearchTo.
	const bool bLater = Direction == EWaveformZeroCrossingDirection::Later;
	int64 SearchFrom = StartFrame;
	int64 SearchTo = bLater ? EndFrame - UWaveCueArray::MinLoopSize + 1 : 0;
	if (Edge == EWaveformLoopRegionEdge::End)
	{
		SearchFrom = EndFrame;
		SearchTo = bLater ? LastFrame + 1 : StartFrame + UWaveCueArray::MinLoopSize;
	}
	if (bLater ? SearchTo <= SearchFrom : SearchTo > SearchFrom)
	{
		return false;
	}

	// Zero means no crossing: the search only reports one on a sign change from an earlier frame.
	const float NoiseThreshold = FMath::Pow(10.f, GetDefault<UWaveformEditorTransformationsSettings>()->NoiseThreshold / 20.f);
	const int64 FramesToMove = UWaveformTransformationMarkers::GetFramesToNextZeroCrossing(SearchFrom, SearchTo, PCMArray, bLater, NoiseThreshold, NumChannels);
	if (FramesToMove == 0)
	{
		return false;
	}
	const int64 TargetFrame = bLater ? SearchFrom + FramesToMove : SearchFrom - FramesToMove;

	FScopedTransaction Transaction(LOCTEXT("SnapLoopRegionToZeroCrossing", "Snap Loop Region to Zero Crossing"));
	FSoundWaveCuePoint* CuePoint = FindMarkerToEdit(FunctionName, *SoundWave, MarkerId, Transaction, true);
	if (!CuePoint)
	{
		return false;
	}

	if (Edge == EWaveformLoopRegionEdge::Start)
	{
		CuePoint->FrameLength = CuePoint->FramePosition + CuePoint->FrameLength - TargetFrame;
		CuePoint->FramePosition = TargetFrame;
	}
	else
	{
		CuePoint->FrameLength = TargetFrame - CuePoint->FramePosition;
	}
	// A loop imported shorter than the minimum grows to it, as the editor's own loop edits do.
	CuePoint->FrameLength = FMath::Max(CuePoint->FrameLength, UWaveCueArray::MinLoopSize);

	// Without an open Waveform Editor to resync it, a loop being previewed would keep playing its old bounds.
	FindMarkerTransformation(*SoundWave)->AdjustLoopPreviewIfNotAligned();

	NotifyTransformationsChanged(*SoundWave);
	return true;
}

bool UWaveformEditorSubsystem::RemoveMarker(USoundWave* SoundWave, int32 MarkerId)
{
	using namespace UE::WaveformEditorSubsystem::Private;

	const TCHAR* FunctionName = TEXT("RemoveMarker");
	if (!CheckCanEditMarkers(FunctionName, SoundWave))
	{
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveMarker", "Remove Marker"));
	if (!FindMarkerToEdit(FunctionName, *SoundWave, MarkerId, Transaction))
	{
		return false;
	}

	UWaveformTransformationMarkers* MarkersTransformation = FindMarkerTransformation(*SoundWave);
	UWaveCueArray& Markers = *MarkersTransformation->Markers;
	const int32 Index = Markers.CuesAndLoops.IndexOfByPredicate([MarkerId](const FSoundWaveCuePoint& CuePoint)
	{
		return CuePoint.CuePointID == MarkerId;
	});
	if (Markers.CuesAndLoops[Index].IsLoopRegion())
	{
		MarkersTransformation->ResetLoopPreviewing();
	}
	Markers.CuesAndLoops.RemoveAt(Index);
	if (Markers.SelectedCue == MarkerId)
	{
		Markers.SelectedCue = INDEX_NONE;
	}

	NotifyTransformationsChanged(*SoundWave);
	return true;
}

TArray<FSoundWaveCuePoint> UWaveformEditorSubsystem::GetMarkers(USoundWave* SoundWave)
{
	using namespace UE::Audio::EditorScripting;

	const TCHAR* FunctionName = TEXT("GetMarkers");
	if (!SoundWave)
	{
		RaiseError(FunctionName, TEXT("SoundWave must not be None"));
		return {};
	}

	if (!CheckCanReadAsset(FunctionName, SoundWave))
	{
		return {};
	}

	return UE::WaveformEditorSubsystem::Private::GetCurrentMarkers(*SoundWave);
}

void UWaveformEditorSubsystem::AnalyzeLoudness(USoundWave* SoundWave)
{
	using namespace UE::Audio::EditorScripting;

	const TCHAR* FunctionName = TEXT("AnalyzeLoudness");
	if (!SoundWave)
	{
		RaiseError(FunctionName, TEXT("SoundWave must not be None"));
		return;
	}

	if (!CheckCanWriteAsset(FunctionName, SoundWave))
	{
		return;
	}

	if (SoundWave->IsA<USoundWaveProcedural>() || SoundWave->TotalSamples == 0)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' has no imported audio"), *ToDisplayPath(SoundWave)));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("AnalyzeLoudness", "Analyze Loudness"));
	// The analysis dirties the package itself, and only once it has new values.
	SoundWave->Modify(false /* bAlwaysMarkDirty */);
	const bool bAnalyzed = SoundWave->Transformations.IsEmpty()
		? WaveformAnalysis::AnalyzeSoundWaveLoudness(SoundWave)
		: UE::WaveformEditorSubsystem::Private::AnalyzeTransformedLoudness(*SoundWave);
	if (!bAnalyzed)
	{
		Transaction.Cancel();
		RaiseError(FunctionName, FString::Printf(TEXT("couldn't read the imported audio of '%s'"), *ToDisplayPath(SoundWave)));
	}
}

#undef LOCTEXT_NAMESPACE
