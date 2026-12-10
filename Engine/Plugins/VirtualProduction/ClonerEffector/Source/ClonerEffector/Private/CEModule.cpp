// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"

#include "Cloner/Logs/CEClonerLogs.h"
#include "Effector/Logs/CEEffectorLogs.h"

DEFINE_LOG_CATEGORY(LogCECloner);
DEFINE_LOG_CATEGORY(LogCEEffector);

IMPLEMENT_MODULE(FDefaultModuleImpl, ClonerEffector)