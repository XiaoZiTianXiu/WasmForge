// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomNodeBuilder.h"

class IDetailsView;
class IPropertyHandleArray;

class FAvaDataLinkControllerMappingsBuilder : public IDetailCustomNodeBuilder
{
public:
	explicit FAvaDataLinkControllerMappingsBuilder(const TSharedRef<IPropertyHandle>& InControllerMappingsHandle, TWeakPtr<IDetailsView> InDetailsViewWeak);

	//~ Begin IDetailCustomNodeBuilder
	virtual FName GetName() const override;
	virtual void SetOnRebuildChildren(FSimpleDelegate InOnRegenerateChildren) override;
	virtual void GenerateHeaderRowContent(FDetailWidgetRow& InNodeRow) override;
	virtual void GenerateChildContent(IDetailChildrenBuilder& InChildrenBuilder) override;
	virtual TSharedPtr<IPropertyHandle> GetPropertyHandle() const override;
	virtual bool InitiallyCollapsed() const { return false; }
	virtual bool RequiresTick() const override { return true; }
	virtual void Tick(float InDeltaTime) override;
	//~ End IDetailCustomNodeBuilder

private:
	TSharedRef<IPropertyHandle> ControllerMappingsHandle;

	TSharedRef<IPropertyHandleArray> ArrayHandle;

	FSimpleDelegate OnRegenerateChildren;
	
	TWeakPtr<IDetailsView> DetailsViewWeak;

	uint32 CachedNumChildren = 0;
};
