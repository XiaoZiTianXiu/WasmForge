// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GDTF/DMXModes/DMXGDTFMacroDMX.h"

#include "GDTF/DMXModes/DMXGDTFMacroDMXStep.h"
#include "Serialization/DMXGDTFNodeInitializer.h"
#include "Serialization/DMXGDTFXmlNodeBuilder.h"

namespace UE::DMX::GDTF
{
	FDMXGDTFMacroDMX::FDMXGDTFMacroDMX(const TSharedRef<FDMXGDTFFTMacro>& InFTMacro)
		: OuterFTMacro(InFTMacro)
	{}

	void FDMXGDTFMacroDMX::Initialize(const FXmlNode& XmlNode)
	{
		FDMXGDTFNodeInitializer(SharedThis(this), XmlNode)
			.CreateChildren(TEXT("MacroDMXStep"), MacroDMXStepArray);
	}

	FXmlNode* FDMXGDTFMacroDMX::CreateXmlNode(FXmlNode& Parent)
	{
		const FDMXGDTFXmlNodeBuilder ChildBuilder = FDMXGDTFXmlNodeBuilder(Parent, *this)
			.AppendChildren(TEXT("MacroDMXStep"), MacroDMXStepArray);

		return ChildBuilder.GetIntermediateXmlNode();
	}
}
