// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaMaterialModule.h"
#include "MaterialBridge/AvaMaterialBridge.h"
#include "MaterialBridge/AvaMaterialBridgeLog.h"
#include "MaterialBridge/AvaMaterialBridgeRegistry.h"
#include "MaterialBridge/Common/AvaActorMaterialBridge.h"
#include "MaterialBridge/Common/AvaDecalComponentMaterialBridge.h"
#include "MaterialBridge/Common/AvaLevelMaterialBridge.h"
#include "MaterialBridge/Common/AvaPrimitiveComponentMaterialBridge.h"
#include "MaterialBridge/Common/AvaStaticMeshMaterialBridge.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogAvaMaterialBridge);

IMPLEMENT_MODULE(FAvaMaterialModule, AvalancheMaterial)

void FAvaMaterialModule::StartupModule()
{
	// Low priority for common bridges
	constexpr uint32 DefaultPriority = 0;

	// Register common material bridges
	UE::Ava::FMaterialBridgeRegistry& MaterialBridgeRegistry = UE::Ava::FMaterialBridgeRegistry::GetMutable();
	MaterialBridgeRegistry.Register<UE::Ava::FLevelMaterialBridge>(DefaultPriority);
	MaterialBridgeRegistry.Register<UE::Ava::FActorMaterialBridge>(DefaultPriority);
	MaterialBridgeRegistry.Register<UE::Ava::FPrimitiveComponentMaterialBridge>(DefaultPriority);
	MaterialBridgeRegistry.Register<UE::Ava::FDecalComponentMaterialBridge>(DefaultPriority);
	MaterialBridgeRegistry.Register<UE::Ava::FStaticMeshMaterialBridge>(DefaultPriority);
}
