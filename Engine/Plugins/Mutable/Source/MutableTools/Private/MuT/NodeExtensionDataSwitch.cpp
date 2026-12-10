// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/NodeExtensionDataSwitch.h"

#include "Misc/AssertionMacros.h"
#include "MuT/NodeScalar.h"

namespace UE::Mutable::Private
{
	FNodeType NodeExtensionDataSwitch::StaticType = FNodeType(Node::EType::ExtensionDataSwitch, NodeExtensionData::GetStaticType());


	Ptr<NodeScalar> NodeExtensionDataSwitch::GetParameter() const
	{
		return Parameter.get();
	}

	void NodeExtensionDataSwitch::SetParameter(Ptr<NodeScalar> pNode)
	{
		Parameter = pNode;
	}

	void NodeExtensionDataSwitch::SetOptionCount(int InNumOptions)
	{
		check(InNumOptions >= 0);
		Options.SetNum(InNumOptions);
	}

	Ptr<NodeExtensionData> NodeExtensionDataSwitch::GetOption(int32 t) const
	{
		check(Options.IsValidIndex(t));
		return Options[t].get();
	}

	void NodeExtensionDataSwitch::SetOption(int32 t, Ptr<NodeExtensionData> pNode)
	{
		check(Options.IsValidIndex(t));
		Options[t] = pNode;
	}
}