// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosVDObjectPool.h"

bool FChaosVDObjectPoolCVars::bUseObjectPool = true;
FAutoConsoleVariableRef FChaosVDObjectPoolCVars::CVarUseObjectPool(TEXT("p.Chaos.VD.Tool.UseObjectPool"),FChaosVDObjectPoolCVars::bUseObjectPool, TEXT("Set to false to disable the use of a pool system for uobjects."));
