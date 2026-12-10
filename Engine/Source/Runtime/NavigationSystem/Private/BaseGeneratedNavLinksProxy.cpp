// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BaseGeneratedNavLinksProxy.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BaseGeneratedNavLinksProxy)

UBaseGeneratedNavLinksProxy::UBaseGeneratedNavLinksProxy(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UBaseGeneratedNavLinksProxy::GetLinkData(FVector& LeftPt, FVector& RightPt, ENavLinkDirection::Type& Direction) const
{
	ensureMsgf(false, TEXT("Should not be called on a generated navlink proxy since it's not representing a single link."));
}

FNavLinkId UBaseGeneratedNavLinksProxy::GetId() const
{
	return LinkProxyId;
}

void UBaseGeneratedNavLinksProxy::UpdateLinkId(FNavLinkId ProxyId)
{
	LinkProxyId = ProxyId;
}

UObject* UBaseGeneratedNavLinksProxy::GetLinkOwner() const
{
	return Owner;
}
