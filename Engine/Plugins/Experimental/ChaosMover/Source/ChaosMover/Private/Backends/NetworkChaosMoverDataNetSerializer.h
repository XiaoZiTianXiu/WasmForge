// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::Net
{

// Intentionally empty. The module calls it so this translation unit is linked in and its static
// Iris registry delegates are constructed before IrisCore freezes the registry.
CHAOSMOVER_API void RegisterNetworkChaosMoverIrisSerializers();

} // namespace UE::Net
