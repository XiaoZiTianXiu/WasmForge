// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GDTF/Protocols/RDM/DMXGDTFProtocolFTRDM.h"

#include "GDTF/Protocols/RDM/DMXGDTFSoftwareVersionID.h"
#include "Serialization/DMXGDTFNodeInitializer.h"
#include "Serialization/DMXGDTFXmlNodeBuilder.h"

namespace UE::DMX::GDTF::RDM
{
	FDMXGDTFProtocolFTRDM::FDMXGDTFProtocolFTRDM(const TSharedRef<FDMXGDTFProtocols>& InProtocols)
		: OuterProtocols(InProtocols)
	{}

	void FDMXGDTFProtocolFTRDM::Initialize(const FXmlNode& XmlNode)
	{
		FDMXGDTFNodeInitializer(SharedThis(this), XmlNode)
			.GetAttribute(TEXT("ManufacturerID"), ManufacturerID, &FParse::HexNumber)
			.GetAttribute(TEXT("DeviceModelID"), DeviceModelID, &FParse::HexNumber)
			.CreateChildren(TEXT("SoftwareVersionID"), SoftwareVersionIDArray);
	}

	FXmlNode* FDMXGDTFProtocolFTRDM::CreateXmlNode(FXmlNode& Parent)
	{
		const FDMXGDTFXmlNodeBuilder ChildBuilder = FDMXGDTFXmlNodeBuilder(Parent, *this)
			.SetAttribute(TEXT("ManufacturerID"), ManufacturerID)
			.SetAttribute(TEXT("DeviceModelID"), DeviceModelID)
			.AppendChildren(TEXT("SoftwareVersionID"), SoftwareVersionIDArray);

		return ChildBuilder.GetIntermediateXmlNode();
	}
}
