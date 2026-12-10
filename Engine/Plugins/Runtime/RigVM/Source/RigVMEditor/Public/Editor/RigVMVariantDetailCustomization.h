// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IPropertyTypeCustomization.h"
#include "RigVMBlueprintLegacy.h"
#include "RigVMCore/RigVMVariant.h"
#include "Widgets/SRigVMLogWidget.h"

class IPropertyHandle;

class FRigVMVariantDetailCustomization : public IPropertyTypeCustomization
{
public:

	static TSharedRef<IPropertyTypeCustomization> MakeInstance()
	{
		return MakeShareable(new FRigVMVariantDetailCustomization);
	}

	/** IPropertyTypeCustomization interface */
	virtual void CustomizeHeader(TSharedRef<class IPropertyHandle> InStructPropertyHandle, class FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<class IPropertyHandle> InStructPropertyHandle, class IDetailChildrenBuilder& StructBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;

	FRigVMVariant GetVariant() const;
	FRigVMVariantRef GetSubjectVariantRef() const;
	TArray<FRigVMVariantRef> GetVariantRefs() const;
	
protected:

	UObject* GetVariantOwner() const;

	void OnVariantChanged(const FRigVMVariant& InNewVariant);
	void OnBrowseVariantRef(const FRigVMVariantRef& InVariantRef);
	TArray<FRigVMTag> OnGetTags() const;
	void OnAddTag(const FName& InTagName);
	void OnRemoveTag(const FName& InTagName);

	FRigVMEditorAssetInterfacePtr BlueprintBeingCustomized = nullptr;

	/** The log widget used for function variants */
	TSharedPtr<SRigVMLogWidget> VariantLog;
};
