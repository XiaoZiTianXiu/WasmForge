// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigDynamicsModule.h"
#include "RigDynamicsObjectVersion.h"

#include "UObject/DevObjectVersion.h"

#define LOCTEXT_NAMESPACE "FControlRigDynamicsModule"

DEFINE_LOG_CATEGORY(LogControlRigDynamics);


// Unique version id for serializing
const FGuid FRigDynamicsObjectVersion::GUID(0xA7C3E291, 0x5F8B4D06, 0x3E1A9C74, 0xD20F68B5);

// Register custom version with Core. 
FDevVersionRegistration GRegisterRigDynamicsObjectVersion(
	FRigDynamicsObjectVersion::GUID, FRigDynamicsObjectVersion::LatestVersion, TEXT("Dev-RigDynamics"));

//======================================================================================================================
void FControlRigDynamicsModule::StartupModule()
{
}

//======================================================================================================================
void FControlRigDynamicsModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FControlRigDynamicsModule, ControlRigDynamics)
