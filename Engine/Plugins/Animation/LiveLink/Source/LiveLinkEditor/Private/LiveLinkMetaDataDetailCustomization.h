// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "IPropertyTypeCustomization.h"

class IPropertyHandle;

class FLiveLinkMetaDataDetailCustomization : public IPropertyTypeCustomization
{
public:
	// IDetailCustomization interface
	virtual void CustomizeHeader( TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils ) override {}
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override;

private:
	FText GetFrameNumber() const;
	FText GetTimecodeValue() const;
	FText GetTimecodeFrameRate() const;
	TSharedPtr<IPropertyHandle> SceneTimeHandle;
};
