// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// UE 5.9 compat header. UE6 CL 55651118 moved FKismetNameValidator from UnrealEd's
// Kismet2/Kismet2NameValidators.h into BlueprintGraph as Kismet2/KismetNameValidators.h. UE 5.9 keeps the class
// in UnrealEd (UNREALED_API); this header lets code written against UE6's include path build unchanged.
#include "Kismet2/Kismet2NameValidators.h"
