// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GDTF/Protocols/RDM/DMXGDTFSoftwareVersionID.h"

#include "GDTF/Protocols/RDM/DMXGDTFDMXPersonality.h"
#include "Serialization/DMXGDTFNodeInitializer.h"
#include "Serialization/DMXGDTFXmlNodeBuilder.h"

namespace UE::DMX::GDTF::RDM
{
	FDMXGDTFSoftwareVersionID::FDMXGDTFSoftwareVersionID(const TSharedRef<FDMXGDTFProtocolFTRDM>& InProtocolRDM)
		: OuterProtocolRDM(InProtocolRDM)
	{}

	void FDMXGDTFSoftwareVersionID::Initialize(const FXmlNode& XmlNode)
	{
		FDMXGDTFNodeInitializer(SharedThis(this), XmlNode)
			.GetAttribute(TEXT("Value"), Value, &FParse::HexNumber)
			.CreateChildren(TEXT("DMXPersonality"), DMXPersonalityArray);
	}

	FXmlNode* FDMXGDTFSoftwareVersionID::CreateXmlNode(FXmlNode& Parent)
	{
		const FDMXGDTFXmlNodeBuilder ChildBuilder = FDMXGDTFXmlNodeBuilder(Parent, *this)
			.SetAttribute(TEXT("Value"), Value)
			.AppendChildren(TEXT("DMXPersonality"), DMXPersonalityArray);

		return ChildBuilder.GetIntermediateXmlNode();
	}
}
