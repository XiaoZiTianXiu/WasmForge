// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DirectLinkStreamConnectionPoint.h"

#include "CoreTypes.h"
#include "Templates/SharedPointer.h"


namespace DirectLink
{
class IConnectionRequestHandler;

class FStreamDestination
	: public FStreamConnectionPoint
{
public:
	FStreamDestination(const FString& Name, EVisibility Visibility, const TSharedPtr<IConnectionRequestHandler>& Provider)
		: FStreamConnectionPoint(Name, Visibility)
		, Provider(Provider)
	{}

	const TSharedPtr<IConnectionRequestHandler>& GetProvider() const { return Provider; }

private:
	TSharedPtr<IConnectionRequestHandler> Provider;
};


} // namespace DirectLink
