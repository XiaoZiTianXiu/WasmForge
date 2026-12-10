// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GDTF/DMXModes/DMXGDTFFTMacro.h"

#include "GDTF/DMXModes/DMXGDTFDMXMode.h"
#include "GDTF/DMXModes/DMXGDTFMacroDMX.h"
#include "Serialization/DMXGDTFNodeInitializer.h"
#include "Serialization/DMXGDTFXmlNodeBuilder.h"

namespace UE::DMX::GDTF
{
	FDMXGDTFFTMacro::FDMXGDTFFTMacro(const TSharedRef<FDMXGDTFDMXMode>& InDMXMode)
		: OuterDMXMode(InDMXMode)
	{}

	void FDMXGDTFFTMacro::Initialize(const FXmlNode& XmlNode)
	{
		FDMXGDTFNodeInitializer(SharedThis(this), XmlNode)
			.GetAttribute(TEXT("Name"), Name)
			.GetAttribute(TEXT("ChannelFunction"), ChannelFunction)
			.CreateChildren(TEXT("MacroDMX"), MacroDMXArray);
	}

	FXmlNode* FDMXGDTFFTMacro::CreateXmlNode(FXmlNode& Parent)
	{
		const FString DefaultChannelFunction = TEXT("");

		const FDMXGDTFXmlNodeBuilder ChildBuilder = FDMXGDTFXmlNodeBuilder(Parent, *this)
			.SetAttribute(TEXT("Name"), Name)
			.SetAttribute(TEXT("ChannelFunction"), ChannelFunction, DefaultChannelFunction)
			.AppendChildren(TEXT("MacroDMX"), MacroDMXArray);

		return ChildBuilder.GetIntermediateXmlNode();
	}

	TSharedPtr<FDMXGDTFChannelFunction> FDMXGDTFFTMacro::ResolveChannelFunction() const
	{
		if (const TSharedPtr<FDMXGDTFDMXMode> DMXMode = OuterDMXMode.Pin())
		{
			TSharedPtr<class FDMXGDTFDMXChannel> Dummy;
			TSharedPtr<FDMXGDTFChannelFunction> ResolvedChannelFunction;
			DMXMode->ResolveChannel(ChannelFunction, Dummy, ResolvedChannelFunction);

			return ResolvedChannelFunction;
		}

		return nullptr;
	}
}
