// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#include "Templates/TypeHash.h"

class FActorPlacementInfo 
{
public:

	FActorPlacementInfo( const FString& InObjectPath, const FString& InFactory )
		: ObjectPath( InObjectPath )
		, Factory( InFactory )
	{
	}

	FActorPlacementInfo( const FString& String )
	{
		if ( !String.Split( FString( TEXT(";") ), &ObjectPath, &Factory ) )
		{
			ObjectPath = String;
		}
	}

	bool operator==( const FActorPlacementInfo& Other ) const
	{
		return ObjectPath == Other.ObjectPath;
	}

	bool operator!=( const FActorPlacementInfo& Other ) const
	{
		return ObjectPath != Other.ObjectPath;
	}

	FString ToString() const
	{
		return ObjectPath + TEXT(";") + Factory;
	}


public:

	FString ObjectPath;
	FString Factory;
};

inline uint32 GetTypeHash(const FActorPlacementInfo& Object)
{
	return HashCombine(GetTypeHash(Object.ObjectPath), GetTypeHash(Object.Factory));
}