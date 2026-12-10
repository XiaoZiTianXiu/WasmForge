// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaGameViewportMediaOutput.h"

#include "AvaGameViewportMediaCapture.h"

DEFINE_LOG_CATEGORY(LogAvaGameViewportMedia);

UMediaCapture* UAvaGameViewportMediaOutput::CreateMediaCaptureImpl()
{
	UMediaCapture* Result = NewObject<UAvaGameViewportMediaCapture>();
	if (Result)
	{
		Result->SetMediaOutput(this);
	}
	return Result;
}