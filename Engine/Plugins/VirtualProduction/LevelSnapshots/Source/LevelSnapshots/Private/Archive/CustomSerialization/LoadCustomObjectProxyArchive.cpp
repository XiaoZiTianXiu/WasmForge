// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoadCustomObjectProxyArchive.h"

#include "UObject/SoftObjectPath.h"

namespace UE::LevelSnapshots::CustomSerialization
{
	FLoadCustomObjectProxyArchive::FLoadCustomObjectProxyArchive(FArchive& InInnerArchive, const TArray<FSoftObjectPath>& TargetArray)
			: FBaseCustomObjectProxyArchive(InInnerArchive)
			, TargetArray(TargetArray)
	{
		check(InInnerArchive.IsLoading());
	}

	FArchive& FLoadCustomObjectProxyArchive::operator<<(UObject*& Obj)
	{
		FSoftObjectPath Path;
		*this << Path;
		Obj = Path.TryLoad();
		return *this;
	}
		
	FArchive& FLoadCustomObjectProxyArchive::operator<<(FSoftObjectPath& Value)
	{
		int32 ReferenceIndex;
		*this << ReferenceIndex;
		Value = TargetArray[ReferenceIndex];
		return *this;
	}
}
