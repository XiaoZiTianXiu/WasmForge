// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WebAPILiquidJSSettings.h"

FString UWebAPILiquidJSSettings::GetServiceUrl(const FString& InSubPath)
{
	// Remove prefix / to avoid double-up
	FString SubPath = InSubPath;
	SubPath.RemoveFromStart(TEXT("/"));
	
	if(Port != FormattedWithPort)
	{
		FormattedServiceUrl = FString::Format(*ServiceUrl, FStringFormatNamedArguments(
			{{	TEXT("Port"), Port }}
		));
		FormattedServiceUrl.RemoveFromEnd(TEXT("/"));
		FormattedWithPort = Port;

		check(!FormattedServiceUrl.Contains(TEXT("{")));
		check(!FormattedServiceUrl.Contains(TEXT("}")));
	}

	return FormattedServiceUrl + TEXT("/") + SubPath;
}

FString UWebAPILiquidJSSettings::GetServiceUrl(const FString& InSubPath) const
{
	if(Port != FormattedWithPort)
	{
		// Need to call non-const version before this is ever called!
		checkNoEntry();
	}

	FString SubPath = InSubPath;
	SubPath.RemoveFromStart(TEXT("/"));

	return FormattedServiceUrl + TEXT("/") + SubPath;
}
