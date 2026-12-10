// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Variables/AnimNextSharedVariables_EditorData.h"
#include "UAFNotifyHandler_EditorData.generated.h"

#define UE_API UAFUNCOOKEDONLY_API

class UUAFNotifyHandlerFactory;

namespace UE::UAF::UncookedOnly
{
	struct FUtils;
}

/**
 * UAF Notify Handler Editor Data. 
 * 
 * Adds an event-graph entry so designers can author the four HandleNotify events.
 * Also automatically updates nodes to match latest notify class payloads on compile.
 */
UCLASS(MinimalAPI)
class UUAFNotifyHandler_EditorData : public UUAFSharedVariables_EditorData
{
	GENERATED_BODY()

protected:
	UE_API virtual TConstArrayView<TSubclassOf<UUAFRigVMAssetEntry>> GetEntryClasses() const override;

	// Refresh the notify-parameters trait on each event node from NotifyClass.
	UE_API virtual void OnPreCompileAsset(FRigVMCompileSettings& InSettings) override;

	friend class UUAFNotifyHandlerFactory;
	friend UE::UAF::UncookedOnly::FUtils;
};

#undef UE_API
