// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WebAPIProvider.h"
#include "Async/Future.h"

TFuture<EWebAPIConversionResult> IWebAPIProviderInterface::ConvertToWebAPISchema(
	const TWeakObjectPtr<UWebAPIDefinition>& InDefinition)
{
	return MakeFulfilledPromise<EWebAPIConversionResult>(EWebAPIConversionResult::Failed).GetFuture();
}
