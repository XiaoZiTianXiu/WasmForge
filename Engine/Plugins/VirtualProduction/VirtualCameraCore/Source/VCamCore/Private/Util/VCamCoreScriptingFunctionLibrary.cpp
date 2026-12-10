// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Util/VCamCoreScriptingFunctionLibrary.h"

#include "IVCamCoreModule.h"
#include "Util/UnifiedActivationDelegateContainer.h"

void UVCamCoreScriptingFunctionLibrary::AddCanActivateOutputProviderDelegate(FCanChangeActiviationDynamicVCamDelegate Delegate)
{
	UE::VCamCore::IVCamCoreModule::Get().OnCanActivateOutputProvider().Add(MoveTemp(Delegate));
}

void UVCamCoreScriptingFunctionLibrary::RemoveCanActivateOutputProviderDelegate(UObject* Object)
{
	UE::VCamCore::IVCamCoreModule::Get().OnCanActivateOutputProvider().RemoveAll(Object);
}
