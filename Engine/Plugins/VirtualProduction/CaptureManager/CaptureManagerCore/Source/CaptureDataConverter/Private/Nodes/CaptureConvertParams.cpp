// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Nodes/CaptureConvertParams.h"

FCaptureConvertParams::FCaptureConvertParams() = default;
FCaptureConvertParams::~FCaptureConvertParams() = default;

void FCaptureConvertParams::SetParams(const FCaptureConvertDataNodeParams& InParams)
{
	Params = InParams;
}
