// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"

class UObject;
class USceneComponent;
class UCaptureData;

namespace MetaHumanCaptureDataUtils
{
	METAHUMANCAPTUREDATAEDITOR_API USceneComponent* CreatePreviewComponent(UCaptureData* InCaptureData, UObject* InObject);
}