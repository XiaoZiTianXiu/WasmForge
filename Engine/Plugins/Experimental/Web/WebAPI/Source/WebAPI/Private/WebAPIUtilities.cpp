// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WebAPIUtilities.h"
#include "WebAPIMessageResponse.h"

const FText& UWebAPIUtilities::GetResponseMessage(const FWebAPIMessageResponse& MessageResponse)
{
	return MessageResponse.GetMessage();
}

FString UWebAPIUtilities::GetHostFromUrl(const FString& InUrl)
{
	FString SchemeName;
	FParse::SchemeNameFromURI(*InUrl, SchemeName);
	FString Host = InUrl.Replace(*(SchemeName + TEXT("://")), TEXT(""));
		
	int32 DelimiterIdx = -1;
	if(Host.FindChar(TEXT('/'), DelimiterIdx))
	{
		Host = Host.Left(DelimiterIdx);
	}

	return Host;
}
