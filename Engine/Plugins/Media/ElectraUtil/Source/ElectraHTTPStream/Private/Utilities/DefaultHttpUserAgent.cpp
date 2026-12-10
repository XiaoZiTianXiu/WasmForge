// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Utilities/DefaultHttpUserAgent.h"

#include "Misc/EngineVersion.h"
#include "Misc/App.h"

namespace ElectraHTTPStream
{

static FString EscapeString(const FString& UnescapedString)
{
	if (UnescapedString.Contains(" ") || UnescapedString.Contains("/"))
	{
		FString EscapedString = UnescapedString;
		EscapedString.ReplaceInline(TEXT(" "), TEXT(""));
		EscapedString.ReplaceInline(TEXT("/"), TEXT("+"));
		return EscapedString;
	}
	else
	{
		return UnescapedString;
	}
}



FString GetDefaultUserAgent()
{
	//** strip/escape slashes and whitespace from components
	static FString CachedUserAgent = FString::Printf(TEXT("%s/%s %s/%s"),
		*EscapeString(FApp::GetProjectName()),
		*EscapeString(FApp::GetBuildVersion()),
		*EscapeString(FString(FPlatformProperties::IniPlatformName())),
		*EscapeString(FPlatformMisc::GetOSVersion()));
	return CachedUserAgent;
}

}
