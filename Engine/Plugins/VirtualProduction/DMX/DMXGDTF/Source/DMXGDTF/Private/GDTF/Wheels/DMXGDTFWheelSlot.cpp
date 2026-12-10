// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GDTF/Wheels/DMXGDTFWheelSlot.h"

#include "GDTF/Wheels/DMXGDTFAnimationSystem.h"
#include "GDTF/Wheels/DMXGDTFPrismFacet.h"
#include "Serialization/DMXGDTFNodeInitializer.h"
#include "Serialization/DMXGDTFXmlNodeBuilder.h"

namespace UE::DMX::GDTF
{
	FDMXGDTFWheelSlot::FDMXGDTFWheelSlot(const TSharedRef<FDMXGDTFWheel>& InWheel)
		: OuterWheel(InWheel)
	{}

	void FDMXGDTFWheelSlot::Initialize(const FXmlNode& XmlNode)
	{
		FDMXGDTFNodeInitializer(SharedThis(this), XmlNode)
			.GetAttribute(TEXT("Name"), Name)
			.GetAttribute(TEXT("Color"), Color)
			.GetAttribute(TEXT("MediaFileName"), MediaFileName)
			.CreateChildren(TEXT("Facet"), PrismFacetArray)
			.CreateOptionalChild(TEXT("AnimationSystem"), AnimationWheel);
	}

	FXmlNode* FDMXGDTFWheelSlot::CreateXmlNode(FXmlNode& Parent)
	{
		const FString DefaultMediaFileName = TEXT("");

		const FDMXGDTFXmlNodeBuilder ChildBuilder = FDMXGDTFXmlNodeBuilder(Parent, *this)
			.SetAttribute(TEXT("Name"), Name)
			.SetAttribute(TEXT("Color"), Color)
			.SetAttribute(TEXT("MediaFileName"), MediaFileName, DefaultMediaFileName)
			.AppendChildren(TEXT("Facet"), PrismFacetArray)
			.AppendOptionalChild(TEXT("AnimationSystem"), AnimationWheel);

		return ChildBuilder.GetIntermediateXmlNode();
	}
}
