// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraitCore/TraitHandle.h"
#include "TraitCore/TraitReader.h"
#include "Serialization/Archive.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TraitHandle)

bool FAnimNextTraitHandle::Serialize(FArchive& Ar)
{
	Ar << PackedTraitIndexAndNodeHandle;

	if (Ar.IsLoading() && IsValid())
	{
		// On load, we hold a node ID that needs fix-up
		check(GetNodeHandle().IsNodeID());

		UE::UAF::FTraitReader& TraitReader = static_cast<UE::UAF::FTraitReader&>(Ar);
		*this = TraitReader.ResolveTraitHandle(*this);
		check(GetNodeHandle().IsSharedOffset());
	}

	return true;
}
