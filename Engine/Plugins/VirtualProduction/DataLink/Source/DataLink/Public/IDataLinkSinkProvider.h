// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "IDataLinkSinkProvider.generated.h"

class UDataLinkSinkObject;
struct FDataLinkSink;

UINTERFACE(MinimalAPI)
class UDataLinkSinkProvider : public UInterface
{
	GENERATED_BODY()
};

class IDataLinkSinkProvider
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, Category="Data Link")
	DATALINK_API const UDataLinkSinkObject* GetSinkObject() const;

	virtual TSharedPtr<FDataLinkSink> GetSink() const
	{
		return nullptr;
	}
};
