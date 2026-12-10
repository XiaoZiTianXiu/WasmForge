// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureVisuals/CaptureResult.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"

/**
 * Encode a numbered PNG sequence (image_0.png, image_1.png, ...) inside InDir to an H.264 MP4 at OutPath.
 * Frames must all share the same dimensions. Frames are loaded in lexicographic order of the numeric suffix.
 * Uses Windows Media Foundation Sink Writer (Windows-only).
 * Returns true on success, false on any failure (errors logged to LogSemanticSearchCapture).
 */
SEMANTICSEARCH_API bool EncodeImageSequenceToMP4(
	const FString& InDir,
	const FString& OutPath,
	int32          FPS = 30);

/**
 * Encode an in-memory sequence of FCaptureResult (each holding PNG-encoded bytes) directly to an H.264 MP4.
 * Frames must all share the same dimensions; mismatched frames cause a failure.
 * Useful when capture results are produced in memory and should be written as video without intermediate PNG files.
 */
SEMANTICSEARCH_API bool EncodeCaptureResultsToMP4(
	TConstArrayView<FCaptureResult> Results,
	const FString&                  OutPath,
	int32                           FPS = 30);
