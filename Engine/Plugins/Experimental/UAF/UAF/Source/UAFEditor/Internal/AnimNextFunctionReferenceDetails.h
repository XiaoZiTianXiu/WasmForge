// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextFunctionReference.h"
#include "IPropertyTypeCustomization.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"

class UUAFRigVMAsset;

namespace UE::UAF::Editor
{

// Customisation for FAnimNextFunctionReference fields. Renders the SRigVMFunctionPicker against the asset-registry public-function exports. When no UUAFRigVMAsset is in the outer chain, gracefully degrades to a global picker (all public exports, no cross-VM filter, no "New Function").
class FAnimNextFunctionReferenceDetails : public IPropertyTypeCustomization
{
	// IPropertyTypeCustomization interface
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& InCustomizationUtils) override {}

	// Resolves the header for the current FunctionRef. Invalid on none / multi-edit / unresolved.
	FRigVMGraphFunctionHeader GetCurrentFunctionHeader();

	TSharedPtr<IPropertyHandle> PropertyHandle;

	TArray<TWeakObjectPtr<const UUAFRigVMAsset>> FilterAssets;

	TOptional<FAnimNextFunctionReference> CachedRef;
	FRigVMGraphFunctionHeader CachedHeader;
};

}
