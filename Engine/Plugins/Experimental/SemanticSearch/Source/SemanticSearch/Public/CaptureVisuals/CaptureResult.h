// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Interfaces/IEmbeddingProvider.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "Templates/Function.h"

// Single-image result: raw PNG bytes + camera metadata.
struct FCaptureResult
{
	UE::SemanticSearch::FAssetMedia Media;
	FVector  CameraPosition = FVector::ZeroVector;
	FRotator CameraRotation = FRotator::ZeroRotator;
	float    FOVDegrees     = 0.f;
};

// Uniform callback type for all four FCaptureVisuals entry points.
// AssetThumbnail delivers a one-element array; all others may return multiple images.
// On failure, Results is empty and Error is non-empty.
using FCaptureVisualsCallback = TFunction<void(TArray<FCaptureResult>&&, const FString& Error)>;
