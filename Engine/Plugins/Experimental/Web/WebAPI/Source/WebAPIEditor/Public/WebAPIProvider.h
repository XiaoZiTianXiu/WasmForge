// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"

class UWebAPIDefinition;

enum class EWebAPIConversionResult : uint8
{
	Failed = 0,
	Succeeded = 1,	
	FailedWithErrors = 2,
	FailedWithWarnings = 3
};

/** Interface for a provider of a WebAPI Schema */
class WEBAPIEDITOR_API IWebAPIProviderInterface
	: public TSharedFromThis<IWebAPIProviderInterface>
{
public:
	virtual ~IWebAPIProviderInterface() = default;

	/** Convert and modify the WebAPISchema for the given Definition. Returns true if successful. */
	virtual TFuture<EWebAPIConversionResult> ConvertToWebAPISchema(const TWeakObjectPtr<UWebAPIDefinition>& InDefinition) = 0;
};
