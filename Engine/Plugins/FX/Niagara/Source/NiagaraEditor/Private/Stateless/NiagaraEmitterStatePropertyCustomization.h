// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PropertyHandle.h"
#include "IPropertyTypeCustomization.h"

struct FNiagaraEmitterStateData;

class FNiagaraEmitterStatePropertyCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override;

	const FNiagaraEmitterStateData* GetEmitterState() const;

	EVisibility GetEnableDistanceCullingVisibility() const;
	EVisibility GetMinDistanceVisibility() const;
	EVisibility GetMaxDistanceVisibility() const;

private:
	TSharedPtr<IPropertyHandle> EmitterStatePropertyHandle;
	TWeakObjectPtr<UObject>		EmitterStateOwnerObject;
};
