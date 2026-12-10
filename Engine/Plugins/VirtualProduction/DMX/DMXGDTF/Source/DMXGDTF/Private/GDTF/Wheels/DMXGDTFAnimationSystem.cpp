// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GDTF/Wheels/DMXGDTFAnimationSystem.h"

#include "Serialization/DMXGDTFNodeInitializer.h"
#include "Serialization/DMXGDTFXmlNodeBuilder.h"

namespace UE::DMX::GDTF
{
	FDMXGDTFAnimationSystem::FDMXGDTFAnimationSystem(const TSharedRef<FDMXGDTFWheelSlot>& InWheelSlot)
		: OuterWheelSlot(InWheelSlot)
	{}

	void FDMXGDTFAnimationSystem::Initialize(const FXmlNode& XmlNode)
	{
		FDMXGDTFNodeInitializer(SharedThis(this), XmlNode)
			.GetAttribute(TEXT("P1"), P1)
			.GetAttribute(TEXT("P2"), P2)
			.GetAttribute(TEXT("P3"), P3)
			.GetAttribute(TEXT("Radius"), Radius);
	}

	FXmlNode* FDMXGDTFAnimationSystem::CreateXmlNode(FXmlNode& Parent)
	{
		const FDMXGDTFXmlNodeBuilder ChildBuilder = FDMXGDTFXmlNodeBuilder(Parent, *this)
			.SetAttribute(TEXT("P1"), P1)
			.SetAttribute(TEXT("P2"), P2)
			.SetAttribute(TEXT("P3"), P3)
			.SetAttribute(TEXT("Radius"), Radius);

		return ChildBuilder.GetIntermediateXmlNode();
	}
}
