// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"

class UDataLinkGraph;
struct FDataLinkInputData;
struct FInstancedStruct;

class FDataLinkInstanceCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance(bool bInGenerateHeader)
	{
		return MakeShared<FDataLinkInstanceCustomization>(bInGenerateHeader);
	}

	explicit FDataLinkInstanceCustomization(bool bInGenerateHeader);

	virtual ~FDataLinkInstanceCustomization() override;

protected:
	//~ Begin IPropertyTypeCustomization
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& InCustomizationUtils) override;
	//~ End IPropertyTypeCustomization

	void OnGraphCompiled(UDataLinkGraph* InDataLinkGraph);

	UDataLinkGraph* GetDataLinkGraph() const;

	TArray<FDataLinkInputData>* GetInputData() const;

	void OnGraphChanged();
	void UpdateInputData();

	TSharedPtr<IPropertyHandle> DataLinkGraphHandle;
	TSharedPtr<IPropertyHandle> InputDataHandle;

	bool bGenerateHeader;
};
