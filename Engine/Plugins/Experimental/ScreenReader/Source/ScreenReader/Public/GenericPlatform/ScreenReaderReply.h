// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"
#include "ScreenReaderReply.generated.h"
/**
* A struct passed around the the screen reader framework to indicate if a request has been successfully handled.
* Use this class to determine if a request to the screen reader user was successfully handled and provide user feedback accordingly.
* // @TODOAccessibility: Provide examples 
* @see FScreenReaderUser
*/
USTRUCT(BlueprintType)
struct SCREENREADER_API FScreenReaderReply
{
	GENERATED_BODY()
public:
	FScreenReaderReply() = default;
	~FScreenReaderReply() = default;

	static FScreenReaderReply Handled()
	{
		return FScreenReaderReply(true);
	}

	static FScreenReaderReply Unhandled()
	{
		return FScreenReaderReply(false);
	}

	bool IsHandled() const
	{
		return bHandled;
	}
private:
	FScreenReaderReply(bool bInHandled)
		: bHandled(bInHandled)
	{

	}
	UPROPERTY(BlueprintReadOnly, Category=ScreenReaderReply, meta=(AllowPrivateAccess = "true"))
	bool bHandled = false;
};