// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantExternalAgentMode.h"

#include "Containers/Array.h"
#include "Containers/StringConv.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Char.h"
#include "Misc/Optional.h"
#include "Misc/Parse.h"
#include "PlatformHttp.h"

#include "AIAssistantConfig.h"

namespace UE::AIAssistant
{
	namespace
	{
		// Decode as URLSearchParams does, where only "%" followed by two hex digits is an escape.
		// FGenericPlatformHttp::UrlDecode also expands "%uXXXX", which the page does not. Leave "+"
		// as it is, because no name or value compared here contains a space.
		FString DecodeQueryComponent(const FString& Encoded)
		{
			const FTCHARToUTF8 Utf8(*Encoded, Encoded.Len());
			const UTF8CHAR* Chars = reinterpret_cast<const UTF8CHAR*>(Utf8.Get());
			TArray<UTF8CHAR> Decoded;
			for (int32 Index = 0; Index < Utf8.Length(); ++Index)
			{
				const UTF8CHAR Char = Chars[Index];
				if (Char == '%' && Index + 2 < Utf8.Length() &&
					FChar::IsHexDigit(static_cast<TCHAR>(Chars[Index + 1])) &&
					FChar::IsHexDigit(static_cast<TCHAR>(Chars[Index + 2])))
				{
					Decoded.Add(static_cast<UTF8CHAR>(
						(FParse::HexDigit(static_cast<TCHAR>(Chars[Index + 1])) << 4) |
						FParse::HexDigit(static_cast<TCHAR>(Chars[Index + 2]))));
					Index += 2;
				}
				else
				{
					Decoded.Add(Char);
				}
			}
			return FString::ConstructFromPtrSize(Decoded.GetData(), Decoded.Num());
		}

		// Match decoded names case-sensitively and ignore fragments, as URLSearchParams does.
		// FGenericPlatformHttp::GetUrlParameter ignores name case and can read inside a fragment.
		TOptional<FString> FindQueryParameter(const FString& Url, const FString& Name)
		{
			FString BeforeFragment;
			if (!Url.Split(TEXT("#"), &BeforeFragment, nullptr))
			{
				BeforeFragment = Url;
			}
			FString Query;
			if (!BeforeFragment.Split(TEXT("?"), nullptr, &Query))
			{
				return {};
			}
			TArray<FString> Parts;
			Query.ParseIntoArray(Parts, TEXT("&"));
			for (const FString& Part : Parts)
			{
				FString EncodedName = Part;
				FString EncodedValue;
				(void)Part.Split(TEXT("="), &EncodedName, &EncodedValue);
				if (DecodeQueryComponent(EncodedName).Equals(Name, ESearchCase::CaseSensitive))
				{
					return DecodeQueryComponent(EncodedValue);
				}
			}
			return {};
		}

		FString WithoutQueryOrFragment(const FString& Url)
		{
			int32 End = Url.Len();
			for (const TCHAR Delimiter : {TEXT('?'), TEXT('#')})
			{
				int32 Index = INDEX_NONE;
				if (Url.FindChar(Delimiter, Index))
				{
					End = FMath::Min(End, Index);
				}
			}
			return Url.Left(End);
		}

		// The path of a file URL after its authority, with a Windows drive letter capitalized as
		// the browser reports it.
		FString GetFilePath(const FString& Url, const FString& UrlBase)
		{
			FString Path = WithoutQueryOrFragment(Url).Mid(UrlBase.Len());
			if (Path.Len() >= 3 && Path[0] == TEXT('/') && FChar::IsAlpha(Path[1]) && Path[2] == TEXT(':'))
			{
				Path[1] = FChar::ToUpper(Path[1]);
			}
			return Path;
		}

		// The page router can omit the directory's trailing slash.
		bool IsInsideMainPageDirectory(const FString& MainUrl, const FString& Url)
		{
			const FString MainPath = FPlatformHttp::GetUrlPath(MainUrl);
			int32 LastSlash = INDEX_NONE;
			(void)MainPath.FindLastChar(TEXT('/'), LastSlash);
			const FString Directory = MainPath.Left(LastSlash + 1);
			const FString Path = FPlatformHttp::GetUrlPath(Url);
			// A server can decode these characters and resolve the path outside the directory.
			for (const TCHAR* Encoded : {TEXT("%2e"), TEXT("%2f"), TEXT("%5c")})
			{
				if (Path.Contains(Encoded, ESearchCase::IgnoreCase))
				{
					return false;
				}
			}
			return Path.StartsWith(Directory, ESearchCase::CaseSensitive)
				|| (Path + TEXT("/")).Equals(Directory, ESearchCase::CaseSensitive);
		}
	}

	const FString ExternalAgentModeUrlParameter(TEXT("externalAgent"));

	bool IsExternalAgentModeRequested(const FString& MainUrl)
	{
		const TOptional<FString> Value = FindQueryParameter(MainUrl, ExternalAgentModeUrlParameter);
		if (!Value.IsSet())
		{
			return false;
		}
		return Value.GetValue() != TEXT("0") && !Value.GetValue().Equals(
			TEXT("false"), ESearchCase::IgnoreCase);
	}

	bool IsAgentProcessHostEnabled(const FConfig& Config)
	{
		return Config.Agent.IsSet() && CanMainUrlUseAgents(Config.MainUrl);
	}

	bool CanMainUrlUseAgents(const FString& MainUrl)
	{
		// IsSecureProtocol compares the scheme ignoring case.
		const TOptional<bool> bIsSecure = FPlatformHttp::IsSecureProtocol(MainUrl);
		if (bIsSecure.IsSet())
		{
			if (bIsSecure.GetValue())
			{
				return true;
			}
			// Plain HTTP is safe only from this machine, where nothing on the network can change
			// the page on its way to the panel. GetUrlDomain keeps user information such as
			// localhost:pw@ in http://localhost:pw@example.com/, which the browser would send to
			// example.com, so read the authority here and refuse any with user information.
			const int32 AuthorityStart = MainUrl.Find(TEXT("://")) + 3;
			int32 AuthorityEnd = AuthorityStart;
			while (AuthorityEnd < MainUrl.Len() && MainUrl[AuthorityEnd] != TEXT('/')
				&& MainUrl[AuthorityEnd] != TEXT('?') && MainUrl[AuthorityEnd] != TEXT('#'))
			{
				++AuthorityEnd;
			}
			const FString Authority = MainUrl.Mid(AuthorityStart, AuthorityEnd - AuthorityStart);
			if (Authority.Contains(TEXT("@")))
			{
				return false;
			}
			FString Host = Authority;
			Authority.Split(TEXT(":"), &Host, nullptr);
			return Host.Equals(TEXT("localhost"), ESearchCase::IgnoreCase) || Host == TEXT("127.0.0.1");
		}
		// Not file URLs: a path can name a network drive or share whose pages others can change.
		return false;
	}

	bool IsMainPageUrl(const FString& MainUrl, const FString& Url)
	{
		// Compare scheme and authority as written, ignoring case. Equivalent spellings such as
		// an explicit default port can differ, causing the link to open in the system browser.
		const FString MainUrlBase = FPlatformHttp::GetUrlBase(MainUrl);
		if (!FPlatformHttp::GetUrlBase(Url).Equals(MainUrlBase, ESearchCase::IgnoreCase))
		{
			return false;
		}
		// A site can serve pages that other people write, so allow only the main page's directory.
		// Outside the web, a URL's authority such as file://localhost spans a whole file system,
		// so allow only the main page itself.
		// IsSecureProtocol compares the scheme with TStringView's operator==, which ignores case, so
		// a main_url such as HTTPS://... also gets the directory rule.
		if (FPlatformHttp::IsSecureProtocol(MainUrl).IsSet())
		{
			return IsInsideMainPageDirectory(MainUrl, Url);
		}
		// The scheme and authority matched above. A volume can tell paths apart by case alone, so
		// compare the rest exactly. The browser capitalizes only a drive letter.
		return GetFilePath(Url, FPlatformHttp::GetUrlBase(Url)).Equals(
			GetFilePath(MainUrl, MainUrlBase), ESearchCase::CaseSensitive);
	}

	bool IsAgentSelectionAllowed(const FConfig* Config, const FString& PageUrl)
	{
		return Config != nullptr && IsMainPageUrl(Config->MainUrl, PageUrl);
	}

	EMainFrameNavigation GetMainFrameNavigation(const FConfig& Config, const FString& Url)
	{
		if (!IsAgentProcessHostEnabled(Config))
		{
			return EMainFrameNavigation::Allow;
		}
		if (IsMainPageUrl(Config.MainUrl, Url) || Url == TEXT("about:blank"))
		{
			return EMainFrameNavigation::Allow;
		}
		// Limit external launches to web and mail links. Other schemes can invoke custom handlers.
		for (const TCHAR* Scheme : {TEXT("http:"), TEXT("https:"), TEXT("mailto:")})
		{
			if (Url.StartsWith(Scheme, ESearchCase::IgnoreCase))
			{
				return EMainFrameNavigation::OpenInSystemBrowser;
			}
		}
		return EMainFrameNavigation::Refuse;
	}
}
