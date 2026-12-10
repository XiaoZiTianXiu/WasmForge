// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BlackmagicLib.h"

DECLARE_LOG_CATEGORY_EXTERN(LogBlackmagicMedia, Log, All);

namespace BlackmagicMediaOption
{
	static const FName DeviceIndex("DeviceIndex");
	static const FName TimecodeFormat("TimecodeFormat");
	static const FName CaptureAudio("CaptureAudio");
	static const FName AudioChannelOption("AudioChannel");
	static const FName MaxAudioFrameBuffer("MaxAudioFrameBuffer");
	static const FName CaptureVideo("CaptureVideo");
	static const FName BlackmagicVideoFormat("BlackmagicVideoFormat");
	static const FName ColorFormat("ColorFormat");
	static const FName MaxVideoFrameBuffer("MaxVideoFrameBuffer");
	static const FName LogDropFrame("LogDropFrame");
	static const FName EncodeTimecodeInTexel("EncodeTimecodeInTexel");
	static const FName SRGBInput("sRGBInput");

	static const BlackmagicDesign::FBlackmagicVideoFormat DefaultVideoFormat = 0x48703330; //1080p 30fps

}