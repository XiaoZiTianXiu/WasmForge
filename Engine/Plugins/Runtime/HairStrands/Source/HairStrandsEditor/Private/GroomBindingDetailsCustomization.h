// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"

class UGroomHairGroupsMapping;
class IDetailChildrenBuilder;
class IPropertyHandle;

struct FGroomBindingAttributeSelection
{
	int32 SelectedBindingAttribute = INDEX_NONE;
	TArray<FName> BindingAttributeNames;
};

class FGroomBindingDetailsCustomization : public IDetailCustomization
{
public:
	/** Begin IDetailCustomization interface */
	virtual void CustomizeDetails(IDetailLayoutBuilder& LayoutBuilder) override;
	/** End IDetailCustomization interface */
	static TSharedRef<IDetailCustomization> MakeInstance();
	FGroomBindingAttributeSelection BindingAttributeSelection;
};

class FGroomCreateBindingDetailsCustomization : public IDetailCustomization
{
public:
	/** Begin IDetailCustomization interface */
	virtual void CustomizeDetails(IDetailLayoutBuilder& LayoutBuilder) override;
	/** End IDetailCustomization interface */
	static TSharedRef<IDetailCustomization> MakeInstance();
	FGroomBindingAttributeSelection BindingAttributeSelection;
};

class FGroomHairGroomRemappingDetailsCustomization : public IDetailCustomization
{
public:
	/** Begin IDetailCustomization interface */
	virtual void CustomizeDetails(IDetailLayoutBuilder& LayoutBuilder) override;
	void OnGenerateElementForBindingAsset(TSharedRef<IPropertyHandle> StructProperty, int32 InIndex, IDetailChildrenBuilder& ChildrenBuilder, IDetailLayoutBuilder* DetailLayout, UGroomHairGroupsMapping* InMapping);
	/** End IDetailCustomization interface */
	static TSharedRef<IDetailCustomization> MakeInstance();
};
