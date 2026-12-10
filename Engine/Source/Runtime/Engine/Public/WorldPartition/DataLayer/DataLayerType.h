// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataLayerType.generated.h"

UENUM(BlueprintType)
enum class EDataLayerType : uint8
{
	Runtime,
	Editor,
	Unknown UMETA(Hidden),

	Size UMETA(Hidden)
};