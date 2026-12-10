// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Projection/ModularRigProjection.h"

#include "ControlRigRuntimeAsset.h"
#include "RigVMRuntimeAsset.h"
#include "RigVMCore/RigVMExternalVariable.h"
#include "RigVMCore/RigVMPropertyBag.h"
#include "Rigs/RigModuleDefines.h"
#include "Templates/Casts.h"
#include "UObject/Object.h"
#include "UObject/ScriptInterface.h"
#include "UObject/UnrealType.h"

FModularRigProjection FModularRigProjection::Make(const IControlRigRuntimeAssetInterface* InRuntimeAsset)
{
	FModularRigProjection Projection;
	if (InRuntimeAsset == nullptr)
	{
		return Projection;
	}

	const UObject* AssetObject = Cast<UObject>(InRuntimeAsset);
	if (AssetObject == nullptr)
	{
		return Projection;
	}

	Projection.Name = AssetObject->GetFName();
	Projection.Description = const_cast<IControlRigRuntimeAssetInterface*>(InRuntimeAsset)->GetRigModuleSettings().Description;
	Projection.Model = InRuntimeAsset->GetModularRigModel();

	// A generated class has no property bag, so we default to rebuilding from the external variable list.
	// todo: This may require a faster path.
	if (TScriptInterface<IRigVMRuntimeAssetInterface> RigVMAsset = IRigVMRuntimeAssetInterface::GetInterfaceOuter(AssetObject))
	{
		TArray<FRigVMPropertyDescription> PropertyDescriptions;
		for (const FRigVMExternalVariable& ExternalVariable : RigVMAsset->GetExternalVariables())
		{
			const FProperty* Property = ExternalVariable.GetProperty();
			if (Property == nullptr)
			{
				continue;
			}

			FString DefaultValue;
			if (const uint8* Memory = ExternalVariable.GetMemory())
			{
				Property->ExportText_Direct(DefaultValue, Memory, Memory, nullptr, PPF_None);
			}
			PropertyDescriptions.Emplace(Property, DefaultValue, ExternalVariable.GetName());
		}
		Projection.Variables.AddProperties(PropertyDescriptions);
	}

	return Projection;
}
