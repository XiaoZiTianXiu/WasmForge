// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraitCore/TraitBinding.h"

#include "TraitCore/ITraitInterface.h"

namespace UE::UAF
{
	FTraitInterfaceUID FTraitBinding::GetInterfaceUID() const
	{
		return InterfaceThisOffset != -1 ? GetInterfaceTyped<ITraitInterface>()->GetInterfaceUID() : FTraitInterfaceUID();
	}
}
