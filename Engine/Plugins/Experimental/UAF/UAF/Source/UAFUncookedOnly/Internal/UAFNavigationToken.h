// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Logging/TokenizedMessage.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/WeakObjectPtr.h"
#include "WorkspaceNavigation.h"

// Message token inserted by UAF compilation, allowing the compiler results to jump/navigate to message-corresponding locations
class FUAFNavigationToken : public IMessageToken
{
public:
	static TSharedRef<FUAFNavigationToken> Create(const UObject* InTarget, const TInstancedStruct<FWorkspaceNavigationRequest>& InRequest, const FText& InLabel)
	{
		return MakeShareable(new FUAFNavigationToken(InTarget, InRequest, InLabel));
	}

	// Piggyback on AssetName type shown as simple text label in the results window
	virtual EMessageToken::Type GetType() const override { return EMessageToken::AssetName; }

	const UObject* GetTarget() const { return Target.Get(); }

	// Type specific details as to how/where to navigate to
	const TInstancedStruct<FWorkspaceNavigationRequest>& GetRequest() const { return Request; }

private:
	FUAFNavigationToken(const UObject* InTarget, const TInstancedStruct<FWorkspaceNavigationRequest>& InRequest, const FText& InLabel)
		: Target(InTarget)
		, Request(InRequest)
	{
		CachedText = InLabel;
	}

	FWeakObjectPtr Target;
	TInstancedStruct<FWorkspaceNavigationRequest> Request;
};
