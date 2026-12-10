// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigModule.h"

#include "ControlRigGizmoActor.h"
#include "Transform/TransformableRegistry.h"
#include "Modules/ModuleManager.h"
#include "ILevelSequenceModule.h"
#include "ControlRigObjectVersion.h"
#include "Constraints/ControlRigTransformableHandle.h"
#include "UObject/DevObjectVersion.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "ControlRig.h"

// Unique Control Rig Object version id
const FGuid FControlRigObjectVersion::GUID(0xA7820CFB, 0x20A74359, 0x8C542C14, 0x9623CF50);
// Register ControlRig custom version with Core
FDevVersionRegistration GRegisterControlRigObjectVersion(FControlRigObjectVersion::GUID, FControlRigObjectVersion::LatestVersion, TEXT("Dev-ControlRig"));

void FControlRigModule::StartupModule()
{
	ManipulatorMaterial = LoadObject<UMaterial>(nullptr, TEXT("/ControlRig/M_Manip.M_Manip"));

	RegisterTransformableCustomization();
	
	FShapeProxyComponentProviderRegistry& ProviderRegistry = FShapeProxyComponentProviderRegistry::Get();
	ProviderRegistry.RegisterDefaultProviders();

	// Cache the AssetRegistry on the game thread so the off-thread dynamic-import path
	// (UControlRigRuntimeAsset::InjectDynamicImportsFor, which runs on async-loading / cook worker threads)
	// can read it without calling FModuleManager off the game thread. Prefer the lock-free singleton; fall
	// back to a game-thread module load if it isn't up yet.
	AssetRegistry = IAssetRegistry::Get();
	if (AssetRegistry == nullptr)
	{
		AssetRegistry = &FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	}

	// Legacy ControlRig classes needing the linker's forced dynamic-import path are listed in
	// [CoreUObject.ForceDynamicImports] in the engine ini.
}

void FControlRigModule::ShutdownModule()
{
}

void FControlRigModule::RegisterTransformableCustomization() const
{
	// load the module to trigger default objects registration
	static const FName ConstraintsModuleName(TEXT("Constraints"));
	FModuleManager::Get().LoadModule(ConstraintsModuleName);
	
	// register UControlRig and AControlRigShapeActor
	auto CreateControlHandle = [](UObject* InObject, const FName& InControlName)->UTransformableHandle*
	{
		if (const UControlRig* ControlRig = Cast<UControlRig>(InObject))
		{
			return ControlRig->CreateTransformableControlHandle(InControlName);
		}
		return nullptr;
	};

	auto GetControlHash = [](const UObject* InObject, const FName& InControlName)->uint32
	{
		if (const UControlRig* ControlRig = Cast<UControlRig>(InObject))
		{
			return UTransformableControlHandle::ComputeHash(ControlRig, InControlName);
		}
		return 0;
	};
	
	auto CreateControlHandleFromActor = [CreateControlHandle](UObject* InObject, const FName&)->UTransformableHandle*
	{
		if (const AControlRigShapeActor* ControlActor = Cast<AControlRigShapeActor>(InObject))
		{
			return CreateControlHandle(ControlActor->ControlRig.Get(), ControlActor->ControlName);
		}
		return nullptr;
	};

	auto GetControlHashFromActor = [GetControlHash](const UObject* InObject, const FName&)->uint32
	{
		if (const AControlRigShapeActor* ControlActor = Cast<AControlRigShapeActor>(InObject))
		{
			return GetControlHash(ControlActor->ControlRig.Get(), ControlActor->ControlName);
		}
		return 0;
	};

	// Register UTransformableControlHandle and has function to handle control thru the transform constraints system
	// as AControlRigShapeActor is only available if the ControlRig plugin is loaded.
	FTransformableRegistry& Registry = FTransformableRegistry::Get();
	Registry.Register(AControlRigShapeActor::StaticClass(), CreateControlHandleFromActor, GetControlHashFromActor);
	Registry.Register(UControlRig::StaticClass(), CreateControlHandle, GetControlHash);
}

IMPLEMENT_MODULE(FControlRigModule, ControlRig)
