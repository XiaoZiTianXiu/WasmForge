// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeUsdTranslatorBlueprintLibrary.h"

#include "SchemaHandlers/SchemaHandlerRegistry.h"

TArray<FSchemaHandlerEntry> UInterchangeUsdTranslatorBlueprintLibrary::GetDefaultSchemaHandlerEntries()
{
#if USE_USD_SDK
	return UE::Interchange::USD::FSchemaHandlerRegistry::RegisteredHandlerEntries;
#else
	return {};
#endif	  // USE_USD_SDK
}
