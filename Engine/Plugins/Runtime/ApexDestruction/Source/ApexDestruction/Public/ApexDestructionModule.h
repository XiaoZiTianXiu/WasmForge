// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "PhysXPublic.h"

namespace nvidia
{

namespace apex
{
	class ModuleDestructible;
	struct DamageEventReportData;
}
}

extern nvidia::apex::ModuleDestructible* GApexModuleDestructible;