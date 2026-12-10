// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FUnrealCanvasViewCamera;

class ISceneCaptureFrameSource
{
public:
	virtual ~ISceneCaptureFrameSource() = default;

	virtual bool TryConsumeColor(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight, int32 TargetWidth, int32 TargetHeight) = 0;
	virtual bool TryConsumeDepth(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight) = 0;
	virtual bool TryConsumeNormal(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight) = 0;
	virtual bool TryConsumeMatte(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight) = 0;
	virtual bool TryConsumeAnnotation(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight) = 0;

	virtual void GetVisibleStencilIds(TArray<uint8>& Out) = 0;

	virtual void GetAnnotationJson(TArray<uint8>& Out) = 0;

	virtual bool IsCaptureActive() const = 0;

	/** The camera of the view that rendered the color frame TryConsumeColor last handed out. Call it right after
	 *  that consume, on the same thread. False when the source does not know it. */
	virtual bool TryGetConsumedColorCamera(FUnrealCanvasViewCamera& /*OutCamera*/)
	{
		return false;
	}
};
