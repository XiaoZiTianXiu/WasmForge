// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BaseCustomObjectProxyArchive.h"

namespace UE::LevelSnapshots::CustomSerialization
{
	class FLoadCustomObjectProxyArchive : public FBaseCustomObjectProxyArchive
	{
		const TArray<FSoftObjectPath>& TargetArray;
	public:

		FLoadCustomObjectProxyArchive(FArchive& InInnerArchive, const TArray<FSoftObjectPath>& TargetArray);

		virtual FArchive& operator<<(UObject*& Obj) override;
		virtual FArchive& operator<<(FSoftObjectPath& Value) override;
	};
}
