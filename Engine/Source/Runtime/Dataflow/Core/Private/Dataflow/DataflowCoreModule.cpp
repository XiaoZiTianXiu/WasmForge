// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowCoreModule.h"

#include "CoreMinimal.h"
#include "Dataflow/DataflowNodeFactory.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "DataflowCore"

void IDataflowCoreModule::StartupModule()
{/*Never Called ?*/}

void IDataflowCoreModule::ShutdownModule()
{/*Never Called ?*/ }

IMPLEMENT_MODULE(IDataflowCoreModule, DataflowCore)

#undef LOCTEXT_NAMESPACE
