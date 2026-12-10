// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "IWaveformTransformation.h"

#include "WaveformEditorSubsystem.generated.h"

#define UE_API WAVEFORMEDITOR_API

class USoundWave;

/** Channel layout of a sound wave exported by UWaveformEditorSubsystem::ExportTransformedSoundWave. */
UENUM(meta = (PythonType))
enum class EWaveformExportChannelFormat : uint8
{
	/** Mono stays mono; anything else is written as stereo, as the Waveform Editor does. */
	Default,
	Mono,
	Stereo
};

/** The edge of a loop region that UWaveformEditorSubsystem::SnapLoopRegionToZeroCrossing moves. */
UENUM(meta = (PythonType))
enum class EWaveformLoopRegionEdge : uint8
{
	Start,
	End
};

/** Which way UWaveformEditorSubsystem::SnapLoopRegionToZeroCrossing looks for a zero crossing. */
UENUM(meta = (PythonType))
enum class EWaveformZeroCrossingDirection : uint8
{
	Earlier,
	Later
};

/** Scriptable versions of the Waveform Editor's actions. */
UCLASS(MinimalAPI)
class UWaveformEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/**
	 * Renders SoundWave through its transformations into a new sound wave at PackagePath/AssetName, like the Waveform
	 * Editor's Export Waveform. The new wave copies SoundWave's settings and markers but has no transformations of its own.
	 * It is created unsaved. Raises if the asset can't be created there, or where the Waveform Editor isn't available.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Wave")
	UE_API USoundWave* ExportTransformedSoundWave(
		USoundWave* SoundWave,
		const FString& PackagePath,
		const FString& AssetName,
		EWaveformExportChannelFormat ChannelFormat = EWaveformExportChannelFormat::Default);

	/**
	 * Adds a marker at FramePosition, like the Waveform Editor's Create Marker, and returns its ID. Frames count from the
	 * start of the imported audio. The first edit to a wave starts from the cue points imported with it.
	 * Markers are only heard while SoundWave's cue_point_origin is MARKER_TRANSFORMATION. Waves imported with cue points
	 * default to WAVE_FILE; edits to those still succeed but log a warning, and the origin is left unchanged.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Wave")
	UE_API int32 AddMarker(USoundWave* SoundWave, const FString& Label, int64 FramePosition);

	/**
	 * Adds a loop region of NumFrames starting at StartFrame, like the Waveform Editor's Create Loop Region, and returns
	 * its ID. Warns like AddMarker if SoundWave's cue_point_origin is WAVE_FILE.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Wave")
	UE_API int32 AddLoopRegion(USoundWave* SoundWave, const FString& Label, int64 StartFrame, int64 NumFrames);

	/**
	 * Changes the marker or loop region with MarkerId. FrameLength only applies to loop regions; -1 keeps the current
	 * length. Warns like AddMarker if SoundWave's cue_point_origin is WAVE_FILE.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Wave")
	UE_API bool SetMarker(USoundWave* SoundWave, int32 MarkerId, const FString& Label, int64 FramePosition, int64 FrameLength = -1);

	/**
	 * Moves one edge of the loop region with MarkerId to the next zero crossing in Direction, like the Waveform Editor's
	 * zero-crossing loop commands: it searches the audio after transformations, with the editor's Noise Threshold setting.
	 * The region keeps at least the minimum loop length. Returns false, leaving the region unchanged, if there's no zero
	 * crossing that way. Raises if MarkerId isn't a loop region that starts within the audio. Warns like AddMarker.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Wave")
	UE_API bool SnapLoopRegionToZeroCrossing(USoundWave* SoundWave, int32 MarkerId, EWaveformLoopRegionEdge Edge, EWaveformZeroCrossingDirection Direction);

	/** Removes the marker or loop region with MarkerId. Warns like AddMarker if SoundWave's cue_point_origin is WAVE_FILE. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Wave")
	UE_API bool RemoveMarker(USoundWave* SoundWave, int32 MarkerId);

	/** Returns SoundWave's markers and loop regions, which are its imported cue points until the first edit. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Wave")
	UE_API TArray<FSoundWaveCuePoint> GetMarkers(USoundWave* SoundWave);

	// Measures SoundWave's loudness and stores it in its lufs and sample_peak_db. A wave with transformations is measured
	// after them, as the Waveform Editor does; one without is measured as imported. Waves too short or quiet to measure get
	// -inf LUFS. Raises if SoundWave can't be edited or has no imported audio.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Wave")
	UE_API void AnalyzeLoudness(USoundWave* SoundWave);
};

#undef UE_API
