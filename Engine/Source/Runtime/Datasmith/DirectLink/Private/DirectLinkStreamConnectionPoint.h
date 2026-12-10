// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DirectLinkCommon.h"
#include "CoreTypes.h"

namespace DirectLink
{


class FStreamConnectionPoint
{
public:
	FStreamConnectionPoint(const FString& Name, EVisibility Visibility)
		: Name(Name)
		, Id(FGuid::NewGuid())
		, Visibility(Visibility)
	{}
	const FString GetName() const { return Name; }
	const FGuid& GetId() const { return Id; }
	EVisibility GetVisibility() const { return Visibility; }
	bool IsPublic() { return GetVisibility() == EVisibility::Public; }

private:
	FString Name;
	FGuid Id;
	EVisibility Visibility;
};


} // namespace DirectLink
