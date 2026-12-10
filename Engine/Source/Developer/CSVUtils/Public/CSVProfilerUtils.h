// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"

namespace CsvUtils
{

	struct FCsvProfilerSample
	{
		FString Name;
		TArray<float> Values;
		float Average = 0.0f;
		double Total = 0.0;
	};

	struct FCsvProfilerEvent
	{
		FString Name;
		int32 Frame = INDEX_NONE;
		// Set for v4+ captures; unset for v1-v3 captures that carry no per-event timestamp.
		TOptional<double> Timestamp;
	};

	struct FCsvProfilerCapture
	{
		TMap<FString, FCsvProfilerSample> Samples;
		TArray<FCsvProfilerEvent> Events;
		TMap<FString, FString> Metadata;
	};

	/**
	 * Reads a csv profiler capture from the parameter file path into the parameter container.
	 * @param OutCapture The destination capture container.
	 * @param FilePath The source file path.
	 * @param OutErrors Optional output array to hold any reported errors.
	 * @return True if the capture was successfully read.
	 */
	CSVUTILS_API bool ReadFromCsv(FCsvProfilerCapture& OutCapture, const TCHAR* FilePath, TArray<FText>* OutErrors = nullptr);

	/**
	 * Reads a binary csv profiler capture from the parameter file path into the parameter container.
	 * @param OutCapture The destination capture container.
	 * @param FilePath The source file path.
	 * @param OutErrors Optional output array to hold any reported errors.
	 * @return True if the capture was successfully read.
	 */
	CSVUTILS_API bool ReadFromCsvBin(FCsvProfilerCapture& OutCapture, const TCHAR* FilePath, TArray<FText>* OutErrors = nullptr);

	/** Which reader a capture needs. Binary captures often ship with a .csv extension, so format is decided from content, not the name alone. */
	enum class ECsvFormat : uint8
	{
		Csv,
		CsvBin,
		Unknown
	};

	/**
	 * Classifies a capture as text or binary so the matching reader is chosen. Decides from the
	 * binary "CSVBIN" magic when present, otherwise from the file extension.
	 * @param FilePath Local path to the capture.
	 * @return CsvBin, Csv, or Unknown for an unrecognised extension.
	 */
	CSVUTILS_API ECsvFormat DetectCsvFormat(const FString& FilePath);

}