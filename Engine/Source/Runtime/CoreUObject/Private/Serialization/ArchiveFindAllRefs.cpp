// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Serialization/ArchiveFindAllRefs.h"
#include "UObject/Object.h"


FArchiveFindAllRefs::FArchiveFindAllRefs( UObject* Src )
{
	// use the optimized RefLink to skip over properties which don't contain object references
	ArIsObjectReferenceCollector = true;

	ArIgnoreArchetypeRef				= false;
	ArIgnoreOuterRef					= true;
	ArIgnoreClassRef					= false;

	Src->Serialize( *this );
}

FArchive& FArchiveFindAllRefs::operator<<( class UObject*& Obj )
{
	if (Obj)
	{
		References.AddUnique(Obj);
	}
	return *this;
}
