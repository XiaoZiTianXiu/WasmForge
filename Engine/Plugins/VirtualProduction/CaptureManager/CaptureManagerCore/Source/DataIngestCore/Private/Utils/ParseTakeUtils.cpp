// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Utils/ParseTakeUtils.h"

#include "ParseTakeUtils.h"

namespace UE::CaptureManager
{

FTimecode ParseTimecode(const FString& InTimecodeString)
{
	return ::ParseTimecode(InTimecodeString);
}

FFrameRate ParseFrameRate(double InFrameRate)
{
	return ::ConvertFrameRate(InFrameRate);
}

}