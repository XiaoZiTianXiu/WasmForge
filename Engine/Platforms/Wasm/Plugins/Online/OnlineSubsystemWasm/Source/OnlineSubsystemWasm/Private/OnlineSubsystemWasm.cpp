// Copyright Epic Games, Inc. All Rights Reserved.

#include "OnlineSubsystemWasm.h"
#include "Bridge/OnlineAuthBridgeWasm.h"
#include "OnlineIdentityWasm.h"
#include "OnlineSessionWasm.h"
#include "OnlineUserCloudWasm.h"
#include "OnlineTitleFileWasm.h"
#include "OnlineExternalUIWasm.h"

#include "Misc/ConfigCacheIni.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FString FOnlineWasmEndpointConfig::ResolveHttpUrl(const FString& EndpointOrPath) const
{
	FString Trimmed = EndpointOrPath.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return FString();
	}
	if (Trimmed.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase) || Trimmed.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase))
	{
		return Trimmed;
	}
	if (Trimmed.StartsWith(TEXT("/")))
	{
		return BrowserOrigin.IsEmpty() ? FString() : (BrowserOrigin + Trimmed);
	}
	if (!ApiBaseUrl.IsEmpty())
	{
		FString Base = ResolveHttpUrl(ApiBaseUrl);
		Base.RemoveFromEnd(TEXT("/"));
		return Base.IsEmpty() ? FString() : (Base + TEXT("/") + Trimmed);
	}
	return BrowserOrigin.IsEmpty() ? FString() : (BrowserOrigin + TEXT("/") + Trimmed);
}

FString FOnlineWasmEndpointConfig::ResolveWebSocketUrl(const FString& EndpointOrPath) const
{
	FString Trimmed = EndpointOrPath.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return FString();
	}
	if (Trimmed.StartsWith(TEXT("wss://"), ESearchCase::IgnoreCase) || Trimmed.StartsWith(TEXT("ws://"), ESearchCase::IgnoreCase))
	{
		return Trimmed;
	}
	FString HttpResolved = ResolveHttpUrl(Trimmed);
	if (HttpResolved.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase))
	{
		return TEXT("wss://") + HttpResolved.RightChop(8);
	}
	if (HttpResolved.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase))
	{
		return TEXT("ws://") + HttpResolved.RightChop(7);
	}
	return FString();
}

bool FOnlineWasmEndpointConfig::HasOAuthEndpoints() const
{
	return !ResolveHttpUrl(OAuthAuthorizeUrl).IsEmpty()
		&& !ResolveHttpUrl(OAuthTokenUrl).IsEmpty()
		&& !OAuthClientId.IsEmpty();
}

bool FOnlineWasmEndpointConfig::HasRestApiBase() const
{
	return !ResolveHttpUrl(ApiBaseUrl).IsEmpty();
}

FOnlineSubsystemWasm::FOnlineSubsystemWasm(FName InInstanceName)
	: FOnlineSubsystemImpl(WASM_SUBSYSTEM, InInstanceName)
{
}

IOnlineSessionPtr FOnlineSubsystemWasm::GetSessionInterface() const
{
	return SessionInterface;
}

IOnlineFriendsPtr FOnlineSubsystemWasm::GetFriendsInterface() const
{
	return nullptr;
}

IOnlineUserCloudPtr FOnlineSubsystemWasm::GetUserCloudInterface() const
{
	return UserCloudInterface;
}

IOnlineExternalUIPtr FOnlineSubsystemWasm::GetExternalUIInterface() const
{
	return ExternalUIInterface;
}

IOnlineIdentityPtr FOnlineSubsystemWasm::GetIdentityInterface() const
{
	return IdentityInterface;
}

IOnlineTitleFilePtr FOnlineSubsystemWasm::GetTitleFileInterface() const
{
	return TitleFileInterface;
}

void FOnlineSubsystemWasm::LoadEndpointConfig()
{
	const TCHAR* Section = TEXT("OnlineSubsystemWasm");

	char OriginBuf[1024] = {};
	if (wasm_auth_get_origin(OriginBuf, sizeof(OriginBuf)) > 0)
	{
		EndpointConfig.BrowserOrigin = UTF8_TO_TCHAR(OriginBuf);
		EndpointConfig.BrowserOrigin.RemoveFromEnd(TEXT("/"));
	}

	if (GConfig)
	{
		GConfig->GetString(Section, TEXT("AppId"), EndpointConfig.AppId, GEngineIni);
		GConfig->GetString(Section, TEXT("ApiBaseUrl"), EndpointConfig.ApiBaseUrl, GEngineIni);
		GConfig->GetString(Section, TEXT("SignalingWebSocketUrl"), EndpointConfig.SignalingWebSocketUrl, GEngineIni);
		GConfig->GetString(Section, TEXT("OAuthAuthorizeUrl"), EndpointConfig.OAuthAuthorizeUrl, GEngineIni);
		GConfig->GetString(Section, TEXT("OAuthTokenUrl"), EndpointConfig.OAuthTokenUrl, GEngineIni);
		GConfig->GetString(Section, TEXT("OAuthUserInfoUrl"), EndpointConfig.OAuthUserInfoUrl, GEngineIni);
		GConfig->GetString(Section, TEXT("OAuthRevokeUrl"), EndpointConfig.OAuthRevokeUrl, GEngineIni);
		GConfig->GetString(Section, TEXT("OAuthClientId"), EndpointConfig.OAuthClientId, GEngineIni);
		GConfig->GetString(Section, TEXT("OAuthRedirectUri"), EndpointConfig.OAuthRedirectUri, GEngineIni);
		GConfig->GetString(Section, TEXT("OAuthScope"), EndpointConfig.OAuthScope, GEngineIni);
		GConfig->GetBool(Section, TEXT("bAutoLoginAtStartup"), EndpointConfig.bAutoLoginAtStartup, GEngineIni);
		GConfig->GetBool(Section, TEXT("bAllowOfflineGuestFallback"), EndpointConfig.bAllowOfflineGuestFallback, GEngineIni);
		GConfig->GetBool(Section, TEXT("bUseBffCredentialsCookie"), EndpointConfig.bUseBffCredentialsCookie, GEngineIni);
	}

	if (EndpointConfig.OAuthScope.IsEmpty())
	{
		EndpointConfig.OAuthScope = TEXT("openid profile");
	}

	// Merge non-secret endpoint overrides from Module['wasmAuth'] / window['UEWasmAuth'] if supplied by the hosting page.
	char HostJsonBuf[8192] = {};
	if (wasm_auth_read_host_config(HostJsonBuf, sizeof(HostJsonBuf)) > 0)
	{
		TSharedPtr<FJsonObject> HostObj;
		if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(UTF8_TO_TCHAR(HostJsonBuf)), HostObj) && HostObj.IsValid())
		{
			auto OverrideIfPresent = [&HostObj](const TCHAR* Key, FString& Target)
			{
				FString Val;
				if (HostObj->TryGetStringField(Key, Val) && !Val.TrimStartAndEnd().IsEmpty())
				{
					Target = Val.TrimStartAndEnd();
				}
			};
			OverrideIfPresent(TEXT("appId"), EndpointConfig.AppId);
			OverrideIfPresent(TEXT("apiBaseUrl"), EndpointConfig.ApiBaseUrl);
			OverrideIfPresent(TEXT("signalingUrl"), EndpointConfig.SignalingWebSocketUrl);
			OverrideIfPresent(TEXT("authorizeUrl"), EndpointConfig.OAuthAuthorizeUrl);
			OverrideIfPresent(TEXT("tokenUrl"), EndpointConfig.OAuthTokenUrl);
			OverrideIfPresent(TEXT("userInfoUrl"), EndpointConfig.OAuthUserInfoUrl);
			OverrideIfPresent(TEXT("revokeUrl"), EndpointConfig.OAuthRevokeUrl);
			OverrideIfPresent(TEXT("clientId"), EndpointConfig.OAuthClientId);
			OverrideIfPresent(TEXT("redirectUri"), EndpointConfig.OAuthRedirectUri);
			OverrideIfPresent(TEXT("scope"), EndpointConfig.OAuthScope);

			bool bCookie = false;
			if (HostObj->TryGetBoolField(TEXT("useCredentialsCookie"), bCookie))
			{
				EndpointConfig.bUseBffCredentialsCookie = bCookie;
			}
		}
		FMemory::Memzero(HostJsonBuf, sizeof(HostJsonBuf));
	}
}

bool FOnlineSubsystemWasm::Init()
{
	LoadEndpointConfig();

	IdentityInterface = MakeShared<FOnlineIdentityWasm, ESPMode::ThreadSafe>(this);
	SessionInterface = MakeShared<FOnlineSessionWasm, ESPMode::ThreadSafe>(this);
	UserCloudInterface = MakeShared<FOnlineUserCloudWasm, ESPMode::ThreadSafe>(this);
	TitleFileInterface = MakeShared<FOnlineTitleFileWasm, ESPMode::ThreadSafe>(this);
	ExternalUIInterface = MakeShared<FOnlineExternalUIWasm, ESPMode::ThreadSafe>(this);

	StartTicker();

	if (EndpointConfig.bAutoLoginAtStartup && IdentityInterface.IsValid())
	{
		IdentityInterface->AutoLogin(0);
	}

	return true;
}

bool FOnlineSubsystemWasm::Shutdown()
{
	UE_LOG_ONLINE(VeryVerbose, TEXT("FOnlineSubsystemWasm::Shutdown()"));

	StopTicker();

	if (SessionInterface.IsValid())
	{
		SessionInterface->Shutdown();
		SessionInterface.Reset();
	}
	if (ExternalUIInterface.IsValid())
	{
		ExternalUIInterface.Reset();
	}
	if (UserCloudInterface.IsValid())
	{
		UserCloudInterface.Reset();
	}
	if (TitleFileInterface.IsValid())
	{
		TitleFileInterface.Reset();
	}
	if (IdentityInterface.IsValid())
	{
		IdentityInterface.Reset();
	}

	return FOnlineSubsystemImpl::Shutdown();
}

FString FOnlineSubsystemWasm::GetAppId() const
{
	return EndpointConfig.AppId;
}

bool FOnlineSubsystemWasm::Exec(UWorld* InWorld, const TCHAR* Cmd, FOutputDevice& Ar)
{
	return FOnlineSubsystemImpl::Exec(InWorld, Cmd, Ar);
}

FText FOnlineSubsystemWasm::GetOnlineServiceName() const
{
	return NSLOCTEXT("OnlineSubsystemWasm", "OnlineServiceName", "Wasm Web Services");
}

void FOnlineSubsystemWasm::ReloadConfigs(const TSet<FString>& ConfigSections)
{
	if (ConfigSections.IsEmpty() || ConfigSections.Contains(TEXT("OnlineSubsystemWasm")))
	{
		LoadEndpointConfig();
	}
}

bool FOnlineSubsystemWasm::Tick(float DeltaTime)
{
	if (!FOnlineSubsystemImpl::Tick(DeltaTime))
	{
		return false;
	}

	if (IdentityInterface.IsValid())
	{
		IdentityInterface->Tick(DeltaTime);
	}
	if (SessionInterface.IsValid())
	{
		SessionInterface->Tick(DeltaTime);
	}
	if (ExternalUIInterface.IsValid())
	{
		ExternalUIInterface->Tick(DeltaTime);
	}

	return true;
}

FString FOnlineSubsystemWasm::GetBearerAccessToken(int32 LocalUserNum) const
{
	return IdentityInterface.IsValid() ? IdentityInterface->GetAuthToken(LocalUserNum) : FString();
}

FString FOnlineSubsystemWasm::GetBearerAccessTokenForUser(const FUniqueNetId& UserId) const
{
	if (!IdentityInterface.IsValid())
	{
		return FString();
	}
	TSharedPtr<FUserOnlineAccount> Account = IdentityInterface->GetUserAccount(UserId);
	return Account.IsValid() ? Account->GetAccessToken() : IdentityInterface->GetAuthToken(0);
}
