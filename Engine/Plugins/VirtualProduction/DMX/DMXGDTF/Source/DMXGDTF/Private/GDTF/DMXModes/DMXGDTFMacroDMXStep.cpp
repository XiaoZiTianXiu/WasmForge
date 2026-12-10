// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GDTF/DMXModes/DMXGDTFMacroDMXStep.h"

#include "GDTF/DMXModes/DMXGDTFMacroDMXValue.h"
#include "Serialization/DMXGDTFNodeInitializer.h"
#include "Serialization/DMXGDTFXmlNodeBuilder.h"

namespace UE::DMX::GDTF
{
	FDMXGDTFMacroDMXStep::FDMXGDTFMacroDMXStep(const TSharedRef<FDMXGDTFMacroDMX>& InMacroDMX)
		: OuterMacroDMX(InMacroDMX)
	{}

	void FDMXGDTFMacroDMXStep::Initialize(const FXmlNode& XmlNode)
	{
		FDMXGDTFNodeInitializer(SharedThis(this), XmlNode)
			.GetAttribute(TEXT("Duration"), Duration)
			.CreateChildren(TEXT("MacroDMXValue"), MacroDMXValueArray);
	}

	FXmlNode* FDMXGDTFMacroDMXStep::CreateXmlNode(FXmlNode& Parent)
	{
		const FDMXGDTFXmlNodeBuilder ChildBuilder = FDMXGDTFXmlNodeBuilder(Parent, *this)
			.SetAttribute(TEXT("Duration"), Duration)
			.AppendChildren(TEXT("MacroDMXValue"), MacroDMXValueArray);

		return ChildBuilder.GetIntermediateXmlNode();
	}
}
