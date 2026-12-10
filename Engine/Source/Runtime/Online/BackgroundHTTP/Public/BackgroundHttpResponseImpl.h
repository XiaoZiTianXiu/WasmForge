// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Interfaces/IBackgroundHttpResponse.h"

/**
 * Contains implementation of some common functions that don't vary between implementation
 */
class FBackgroundHttpResponseImpl 
	: public IBackgroundHttpResponse
{
public:
	FBackgroundHttpResponseImpl();
	FBackgroundHttpResponseImpl(FString InTempContentFilePath, int32 InResponseCode);
	virtual ~FBackgroundHttpResponseImpl() override = default;

	//IHttpBackgroundResponse
	virtual int32 GetResponseCode() const override;
	virtual const FString& GetTempContentFilePath() const override;

protected:	
	FString TempContentFilePath;
	int32 ResponseCode;
};
