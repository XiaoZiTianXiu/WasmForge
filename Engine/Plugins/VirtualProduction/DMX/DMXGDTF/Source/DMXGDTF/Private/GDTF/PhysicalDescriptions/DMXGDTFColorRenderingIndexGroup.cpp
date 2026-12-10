// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GDTF/PhysicalDescriptions/DMXGDTFColorRenderingIndexGroup.h"

#include "GDTF/PhysicalDescriptions/DMXGDTFColorRenderingIndex.h"
#include "Serialization/DMXGDTFNodeInitializer.h"
#include "Serialization/DMXGDTFXmlNodeBuilder.h"

namespace UE::DMX::GDTF
{
	FDMXGDTFColorRenderingIndexGroup::FDMXGDTFColorRenderingIndexGroup(const TSharedRef<FDMXGDTFPhysicalDescriptions>& InPhysicalDescriptions)
		: OuterPhysicalDescriptions(InPhysicalDescriptions)
	{}

	void FDMXGDTFColorRenderingIndexGroup::Initialize(const FXmlNode& XmlNode)
	{
		FDMXGDTFNodeInitializer(SharedThis(this), XmlNode)
			.GetAttribute(TEXT("ColorTemperature"), ColorTemperature)
			.CreateChildren(TEXT("CRI"), CRIArray);
	}

	FXmlNode* FDMXGDTFColorRenderingIndexGroup::CreateXmlNode(FXmlNode& Parent)
	{
		const FDMXGDTFXmlNodeBuilder ChildBuilder = FDMXGDTFXmlNodeBuilder(Parent, *this)
			.SetAttribute(TEXT("ColorTemperature"), ColorTemperature)
			.AppendChildren(TEXT("CRI"), CRIArray);

		return ChildBuilder.GetIntermediateXmlNode();
	}
}
