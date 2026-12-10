// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IKRigUAFModule.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Retargeter/IKRetargeter.h"
#include "RigVMCore/RigVMRegistry.h"

#if WITH_EDITOR
#include "AnimOps/UAFIKRigRetargetAnimOp.h"
#include "IKRigRetargetMethodDescCustomization.h"
#include "PropertyEditorModule.h"
#endif

void FIKRigUAFModule::StartupModule()
{
	// Make IK Retargeter assets available as graph variable types (the editors' type lists filter
	// through the RigVM registry's allowed classes)
	TArray<TPair<UClass*, FRigVMRegistry_NoLock::ERegisterObjectOperation>> ObjectTypes;
	ObjectTypes.Emplace(UIKRetargeter::StaticClass(), FRigVMRegistry_NoLock::ERegisterObjectOperation::Class);
	FRigVMRegistry::Get().RegisterObjectTypes(ObjectTypes);

#if WITH_EDITOR
	// Rebuild the method's variable bindings when the assigned IK Retargeter asset changes
	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	PropertyEditorModule.RegisterCustomPropertyTypeLayout(
		UE::UAF::FUAFIKRigRetargetMethodDesc::StaticStruct()->GetFName(),
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&UE::UAF::Editor::FIKRigRetargetMethodDescCustomization::MakeInstance));
#endif
}

void FIKRigUAFModule::ShutdownModule()
{
#if WITH_EDITOR
	// StaticStruct() dereferences a UObject; at shutdown this module can unload after the object system is torn down.
	if (UObjectInitialized() && !IsEngineExitRequested() && FModuleManager::Get().IsModuleLoaded(TEXT("PropertyEditor")))
	{
		FModuleManager::GetModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"))
			.UnregisterCustomPropertyTypeLayout(UE::UAF::FUAFIKRigRetargetMethodDesc::StaticStruct()->GetFName());
	}
#endif

	IModuleInterface::ShutdownModule();
}

IMPLEMENT_MODULE(FIKRigUAFModule, IKRigUAF)
