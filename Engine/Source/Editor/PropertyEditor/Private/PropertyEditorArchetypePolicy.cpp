// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PropertyEditorArchetypePolicy.h"
#include "PropertyNode.h"

namespace PropertyEditorPolicy
{
	UObject* GetArchetype(const UObject* Object)
	{
		return FPropertyNode::GetArchetype(Object);
	}

	void RegisterArchetypePolicy(IArchetypePolicy* Policy)
	{
		FPropertyNode::RegisterArchetypePolicy(Policy);
	}

	void UnregisterArchetypePolicy(IArchetypePolicy* Policy)
	{
		FPropertyNode::UnregisterArchetypePolicy(Policy);
	}
}