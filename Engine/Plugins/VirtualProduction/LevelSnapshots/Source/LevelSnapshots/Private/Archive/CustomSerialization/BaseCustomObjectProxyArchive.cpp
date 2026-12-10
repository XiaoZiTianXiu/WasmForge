// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BaseCustomObjectProxyArchive.h"

#include "Serialization/ArchiveUObject.h"
#include "UObject/SoftObjectPtr.h"

namespace UE::LevelSnapshots::CustomSerialization
{
	FArchive& FBaseCustomObjectProxyArchive::operator<<(FWeakObjectPtr& Obj)
	{
		return FArchiveUObject::SerializeWeakObjectPtr(*this, Obj);
	}
		
	FArchive& FBaseCustomObjectProxyArchive::operator<<(FSoftObjectPtr& Value)
	{
		if (IsLoading())
		{
			Value.ResetWeakPtr();
		}
		*this << Value.GetUniqueID();
		return *this;
	}
		
	FArchive& FBaseCustomObjectProxyArchive::operator<<(FObjectPtr& Obj)
	{
		return FArchiveUObject::SerializeObjectPtr(*this, Obj);
	}
}
