// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DMXInputPortReferenceCustomization.h"

#include "IO/DMXInputPortReference.h"

#include "PropertyHandle.h"


TSharedRef<IPropertyTypeCustomization> FDMXInputPortReferenceCustomization::MakeInstance()
{
	return MakeShared<FDMXInputPortReferenceCustomization>();
}

void FDMXInputPortReferenceCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle, class FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& StructCustomizationUtils)
{
	FDMXPortReferenceCustomizationBase::CustomizeHeader(StructPropertyHandle, HeaderRow, StructCustomizationUtils);}

void FDMXInputPortReferenceCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle, class IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils)
{
	PortGuidHandle = StructPropertyHandle->GetChildHandle(FDMXInputPortReference::GetPortGuidPropertyName());
	check(PortGuidHandle.IsValid());

	FDMXPortReferenceCustomizationBase::CustomizeChildren(StructPropertyHandle, ChildBuilder, StructCustomizationUtils);
}

const TSharedPtr<IPropertyHandle>& FDMXInputPortReferenceCustomization::GetPortGuidHandle() const
{
	return PortGuidHandle;
}

