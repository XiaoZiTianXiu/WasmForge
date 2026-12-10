// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "RpcMessage.h"
#include "PortalUserLoginMessages.generated.h"

USTRUCT()
struct FPortalUserLoginPromptUserForSignInRequest
	: public FRpcMessage
{
	GENERATED_USTRUCT_BODY()

	FPortalUserLoginPromptUserForSignInRequest()
	{ }
};


USTRUCT()
struct FPortalUserLoginPromptUserForSignInResponse
	: public FRpcMessage
{
	GENERATED_USTRUCT_BODY()

	UPROPERTY(EditAnywhere, Category = "Message")
	bool Result;

	FPortalUserLoginPromptUserForSignInResponse()
		: Result(false)
	{ }

	FPortalUserLoginPromptUserForSignInResponse(bool InResult)
		: Result(InResult)
	{ }
};
DECLARE_RPC(FPortalUserLoginPromptUserForSignIn, bool)
