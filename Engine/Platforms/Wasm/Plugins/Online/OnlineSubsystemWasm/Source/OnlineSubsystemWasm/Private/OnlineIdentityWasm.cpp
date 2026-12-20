// Copyright Epic Games, Inc. All Rights Reserved.

#include "OnlineIdentityWasm.h"
#include "OnlineSubsystemWasm.h"
#include "Bridge/OnlineAuthBridgeWasm.h"

#include "GenericPlatform/GenericPlatformHttp.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/Base64.h"
#include "Misc/CommandLine.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	constexpr double GWasmPkcePopupTimeoutSeconds = 180.0;
	constexpr double GWasmTokenExpiryLeadSeconds = 60.0;

	// Decodes only the non-secret subject/display claims of a JWT payload as a fallback when /userinfo is unconfigured.
	void TryExtractJwtSubjectClaims(const FString& Jwt, FString& OutSub, FString& OutDisplayName)
	{
		TArray<FString> Segments;
		Jwt.ParseIntoArray(Segments, TEXT("."), false);
		if (Segments.Num() < 2 || Segments[1].IsEmpty())
		{
			return;
		}
		FString Base64Payload = Segments[1];
		Base64Payload.ReplaceInline(TEXT("-"), TEXT("+"));
		Base64Payload.ReplaceInline(TEXT("_"), TEXT("/"));
		while ((Base64Payload.Len() % 4) != 0)
		{
			Base64Payload.AppendChar(TEXT('='));
		}

		TArray<uint8> DecodedBytes;
		if (!FBase64::Decode(Base64Payload, DecodedBytes) || DecodedBytes.IsEmpty())
		{
			return;
		}
		DecodedBytes.Add(0);
		const FString JsonStr = UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(DecodedBytes.GetData()));
		TSharedPtr<FJsonObject> Claims;
		if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonStr), Claims) && Claims.IsValid())
		{
			if (OutSub.IsEmpty())
			{
				Claims->TryGetStringField(TEXT("sub"), OutSub);
			}
			if (OutDisplayName.IsEmpty() && !Claims->TryGetStringField(TEXT("preferred_username"), OutDisplayName))
			{
				if (!Claims->TryGetStringField(TEXT("name"), OutDisplayName))
				{
					Claims->TryGetStringField(TEXT("nickname"), OutDisplayName);
				}
			}
		}
	}
}

bool FUserOnlineAccountWasm::GetUserAttribute(const FString& AttrName, FString& OutAttrValue) const
{
	if (const FString* Found = UserAttributes.Find(AttrName))
	{
		OutAttrValue = *Found;
		return true;
	}
	if (AttrName == USER_ATTR_ID)
	{
		OutAttrValue = UserIdPtr->ToString();
		return true;
	}
	if (AttrName == USER_ATTR_DISPLAYNAME || AttrName == USER_ATTR_PREFERRED_DISPLAYNAME)
	{
		OutAttrValue = DisplayName;
		return true;
	}
	if (AttrName == USER_ATTR_REALNAME)
	{
		OutAttrValue = GetRealName();
		return true;
	}
	return false;
}

bool FUserOnlineAccountWasm::SetUserLocalAttribute(const FString& AttrName, const FString& InAttrValue)
{
	return SetUserAttribute(AttrName, InAttrValue);
}

bool FUserOnlineAccountWasm::GetAuthAttribute(const FString& AttrName, FString& OutAttrValue) const
{
	if (const FString* Found = AdditionalAuthData.Find(AttrName))
	{
		OutAttrValue = *Found;
		return true;
	}
	return false;
}

bool FUserOnlineAccountWasm::SetUserAttribute(const FString& AttrName, const FString& AttrValue)
{
	const FString* Existing = UserAttributes.Find(AttrName);
	if (Existing && *Existing == AttrValue)
	{
		return false;
	}
	UserAttributes.Add(AttrName, AttrValue);
	return true;
}

FOnlineIdentityWasm::FOnlineIdentityWasm(FOnlineSubsystemWasm* InSubsystem)
	: WasmSubsystem(InSubsystem)
{
}

FOnlineIdentityWasm::~FOnlineIdentityWasm()
{
	if (PendingPkce.RequestId > 0)
	{
		wasm_auth_cancel_flow(PendingPkce.RequestId);
		PendingPkce = FPendingPkceFlow();
	}
	UserAccounts.Empty();
	UserIds.Empty();
}

bool FOnlineIdentityWasm::Login(int32 LocalUserNum, const FOnlineAccountCredentials& AccountCredentials)
{
	if (LocalUserNum < 0 || LocalUserNum >= MAX_LOCAL_PLAYERS)
	{
		FinalizeLoginFailure(LocalUserNum, TEXT("Invalid LocalUserNum"), false, nullptr);
		return false;
	}

	const FString CredType = AccountCredentials.Type.TrimStartAndEnd().ToLower();

	// 1. Pre-authenticated host token in Module['wasmAuth'] / window['UEWasmAuth'].
	if (CredType == TEXT("host") || (CredType.IsEmpty() && AccountCredentials.Token.IsEmpty()))
	{
		if (TryLoginFromHostToken(LocalUserNum))
		{
			return true;
		}
	}

	// 2. Explicit bearer / access token supplied in AccountCredentials.
	if ((CredType == TEXT("token") || CredType == TEXT("bearer") || CredType == TEXT("external")) && !AccountCredentials.Token.IsEmpty())
	{
		FetchUserInfoAndFinalize(
			LocalUserNum,
			AccountCredentials.Token,
			FString(),
			FString(),
			3600.0,
			AccountCredentials.Id,
			AccountCredentials.Id,
			false,
			nullptr);
		return true;
	}

	// 3. Explicit refresh_token exchange.
	if ((CredType == TEXT("refresh_token") || CredType == TEXT("persistentauth")) && !AccountCredentials.Token.IsEmpty())
	{
		ExchangeRefreshToken(LocalUserNum, AccountCredentials.Token, false, nullptr);
		return true;
	}

	// 4. Explicit guest / developer offline mode.
	if (CredType == TEXT("developer") || CredType == TEXT("guest") || CredType == TEXT("local"))
	{
		return CompleteOfflineGuestLogin(LocalUserNum, AccountCredentials.Id);
	}

	// 5. OAuth2 Authorization Code + PKCE browser popup flow when OAuth endpoints are configured.
	const FOnlineWasmEndpointConfig& Config = WasmSubsystem->GetEndpointConfig();
	if (Config.HasOAuthEndpoints())
	{
		return StartPkceAuthorization(LocalUserNum, true, nullptr);
	}

	// 6. BFF HttpOnly cookie refresh when token endpoint is configured without client-side authorize popup.
	if (Config.bUseBffCredentialsCookie && !Config.ResolveHttpUrl(Config.OAuthTokenUrl).IsEmpty())
	{
		ExchangeRefreshToken(LocalUserNum, FString(), false, nullptr);
		return true;
	}

	// 7. Offline guest fallback when enabled and no OAuth provider is configured.
	if (Config.bAllowOfflineGuestFallback)
	{
		return CompleteOfflineGuestLogin(LocalUserNum, AccountCredentials.Id);
	}

	FinalizeLoginFailure(LocalUserNum, TEXT("No Wasm OAuth2 provider or host token configured"), false, nullptr);
	return false;
}

bool FOnlineIdentityWasm::StartInteractiveLoginUI(int32 LocalUserNum, FPopupLoginCompletion OnUiClosed)
{
	if (LocalUserNum < 0 || LocalUserNum >= MAX_LOCAL_PLAYERS)
	{
		if (OnUiClosed)
		{
			OnUiClosed(nullptr, FOnlineError(EOnlineErrorResult::InvalidParams));
		}
		return false;
	}

	if (TryLoginFromHostToken(LocalUserNum, OnUiClosed))
	{
		return true;
	}

	const FOnlineWasmEndpointConfig& Config = WasmSubsystem->GetEndpointConfig();
	if (Config.HasOAuthEndpoints())
	{
		return StartPkceAuthorization(LocalUserNum, true, MoveTemp(OnUiClosed));
	}

	if (Config.bAllowOfflineGuestFallback)
	{
		return CompleteOfflineGuestLogin(LocalUserNum, FString(), MoveTemp(OnUiClosed));
	}

	if (OnUiClosed)
	{
		OnUiClosed(nullptr, FOnlineError(EOnlineErrorResult::MissingInterface));
	}
	return false;
}

bool FOnlineIdentityWasm::Logout(int32 LocalUserNum)
{
	FUniqueNetIdPtr ExistingId = GetUniquePlayerId(LocalUserNum);
	if (ExistingId.IsValid())
	{
		const FString UserIdStr = ExistingId->ToString();
		wasm_auth_clear_refresh_token(TCHAR_TO_UTF8(*UserIdStr));
		UserAccounts.Remove(ExistingId.ToSharedRef());
		UserIds.Remove(LocalUserNum);

		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), LocalUserNum, ExistingId]()
		{
			if (TSharedPtr<FOnlineIdentityWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnLoginChangedDelegates(LocalUserNum);
				Self->TriggerOnLoginStatusChangedDelegates(LocalUserNum, ELoginStatus::LoggedIn, ELoginStatus::NotLoggedIn, *ExistingId);
				Self->TriggerOnLogoutCompleteDelegates(LocalUserNum, true);
			}
		});
		return true;
	}

	WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), LocalUserNum]()
	{
		if (TSharedPtr<FOnlineIdentityWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
		{
			Self->TriggerOnLogoutCompleteDelegates(LocalUserNum, false);
		}
	});
	return false;
}

bool FOnlineIdentityWasm::AutoLogin(int32 LocalUserNum)
{
	if (LocalUserNum < 0 || LocalUserNum >= MAX_LOCAL_PLAYERS)
	{
		return false;
	}

	FString CmdLogin;
	FString CmdToken;
	FString CmdType;
	FParse::Value(FCommandLine::Get(), TEXT("AUTH_LOGIN="), CmdLogin);
	FParse::Value(FCommandLine::Get(), TEXT("AUTH_PASSWORD="), CmdToken);
	FParse::Value(FCommandLine::Get(), TEXT("AUTH_TYPE="), CmdType);
	if (!CmdLogin.IsEmpty() || !CmdToken.IsEmpty())
	{
		return Login(LocalUserNum, FOnlineAccountCredentials(CmdType.IsEmpty() ? TEXT("token") : CmdType, CmdLogin, CmdToken));
	}

	if (TryLoginFromHostToken(LocalUserNum))
	{
		return true;
	}

	const FOnlineWasmEndpointConfig& Config = WasmSubsystem->GetEndpointConfig();
	if (!Config.ResolveHttpUrl(Config.OAuthTokenUrl).IsEmpty() && PendingRefreshLookup.RequestId == 0)
	{
		const int32 LookupId = wasm_auth_load_refresh_token_start("");
		if (LookupId > 0)
		{
			PendingRefreshLookup.RequestId = LookupId;
			PendingRefreshLookup.LocalUserNum = LocalUserNum;
			PendingRefreshLookup.bAllowGuestFallbackOnMiss = Config.bAllowOfflineGuestFallback && !Config.HasOAuthEndpoints();
			return true;
		}
	}

	if (Config.bAllowOfflineGuestFallback && !Config.HasOAuthEndpoints())
	{
		return CompleteOfflineGuestLogin(LocalUserNum, FString());
	}

	FinalizeLoginFailure(LocalUserNum, TEXT("AutoLogin has no cached session"), false, nullptr);
	return false;
}

bool FOnlineIdentityWasm::TryLoginFromHostToken(int32 LocalUserNum, FPopupLoginCompletion UiCallback)
{
	char HostJsonBuf[8192] = {};
	const int32 BytesWritten = wasm_auth_read_host_config(HostJsonBuf, sizeof(HostJsonBuf));
	if (BytesWritten <= 0)
	{
		return false;
	}

	TSharedPtr<FJsonObject> HostObj;
	const bool bParsed = FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(UTF8_TO_TCHAR(HostJsonBuf)), HostObj) && HostObj.IsValid();
	FMemory::Memzero(HostJsonBuf, sizeof(HostJsonBuf));
	if (!bParsed)
	{
		return false;
	}

	FString AccessToken;
	HostObj->TryGetStringField(TEXT("accessToken"), AccessToken);
	if (AccessToken.IsEmpty())
	{
		return false;
	}

	FString IdToken;
	FString RefreshToken;
	FString HostUserId;
	FString HostDisplayName;
	double ExpiresIn = 3600.0;
	HostObj->TryGetStringField(TEXT("idToken"), IdToken);
	HostObj->TryGetStringField(TEXT("refreshToken"), RefreshToken);
	HostObj->TryGetStringField(TEXT("userId"), HostUserId);
	HostObj->TryGetStringField(TEXT("displayName"), HostDisplayName);
	HostObj->TryGetNumberField(TEXT("expiresIn"), ExpiresIn);

	FetchUserInfoAndFinalize(LocalUserNum, AccessToken, IdToken, RefreshToken, ExpiresIn, HostUserId, HostDisplayName, false, MoveTemp(UiCallback));
	return true;
}

bool FOnlineIdentityWasm::StartPkceAuthorization(int32 LocalUserNum, bool bOpenPopup, FPopupLoginCompletion UiCallback)
{
	if (PendingPkce.RequestId > 0)
	{
		wasm_auth_cancel_flow(PendingPkce.RequestId);
		PendingPkce = FPendingPkceFlow();
	}

	const FOnlineWasmEndpointConfig& Config = WasmSubsystem->GetEndpointConfig();
	const FString AuthorizeUrl = Config.ResolveHttpUrl(Config.OAuthAuthorizeUrl);
	const FString RedirectUri = Config.OAuthRedirectUri.IsEmpty()
		? (Config.BrowserOrigin.IsEmpty() ? FString() : (Config.BrowserOrigin + TEXT("/auth/callback.html")))
		: Config.ResolveHttpUrl(Config.OAuthRedirectUri);

	if (AuthorizeUrl.IsEmpty() || Config.OAuthClientId.IsEmpty() || RedirectUri.IsEmpty())
	{
		FinalizeLoginFailure(LocalUserNum, TEXT("Incomplete OAuth2 PKCE configuration"), false, MoveTemp(UiCallback));
		return false;
	}

	const int32 ReqId = wasm_auth_start_pkce_flow(
		TCHAR_TO_UTF8(*AuthorizeUrl),
		TCHAR_TO_UTF8(*Config.OAuthClientId),
		TCHAR_TO_UTF8(*RedirectUri),
		TCHAR_TO_UTF8(*Config.OAuthScope),
		bOpenPopup ? 1 : 0);

	if (ReqId <= 0)
	{
		FinalizeLoginFailure(LocalUserNum, TEXT("Failed to start browser OAuth2 PKCE flow"), false, MoveTemp(UiCallback));
		return false;
	}

	PendingPkce.RequestId = ReqId;
	PendingPkce.LocalUserNum = LocalUserNum;
	PendingPkce.StartedAtSeconds = FPlatformTime::Seconds();
	PendingPkce.UiCallback = MoveTemp(UiCallback);
	return true;
}

void FOnlineIdentityWasm::ExchangeAuthorizationCode(int32 LocalUserNum, const FString& Code, const FString& CodeVerifier, const FString& RedirectUri, FPopupLoginCompletion UiCallback)
{
	const FOnlineWasmEndpointConfig& Config = WasmSubsystem->GetEndpointConfig();
	const FString TokenUrl = Config.ResolveHttpUrl(Config.OAuthTokenUrl);
	if (TokenUrl.IsEmpty())
	{
		FinalizeLoginFailure(LocalUserNum, TEXT("OAuth2 token endpoint is not configured"), false, MoveTemp(UiCallback));
		return;
	}

	const FString FormBody = FString::Printf(
		TEXT("grant_type=authorization_code&code=%s&redirect_uri=%s&client_id=%s&code_verifier=%s"),
		*FGenericPlatformHttp::UrlEncode(Code),
		*FGenericPlatformHttp::UrlEncode(RedirectUri),
		*FGenericPlatformHttp::UrlEncode(Config.OAuthClientId),
		*FGenericPlatformHttp::UrlEncode(CodeVerifier));

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> HttpReq = FHttpModule::Get().CreateRequest();
	HttpReq->SetURL(TokenUrl);
	HttpReq->SetVerb(TEXT("POST"));
	HttpReq->SetHeader(TEXT("Content-Type"), TEXT("application/x-www-form-urlencoded"));
	HttpReq->SetHeader(TEXT("Accept"), TEXT("application/json"));
	HttpReq->SetContentAsString(FormBody);

	TWeakPtr<FOnlineIdentityWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	HttpReq->OnProcessRequestComplete().BindLambda(
		[WeakThis, LocalUserNum, Callback = MoveTemp(UiCallback)](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnectedSuccessfully) mutable
		{
			TSharedPtr<FOnlineIdentityWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
			if (!Self.IsValid())
			{
				return;
			}
			if (!bConnectedSuccessfully || !Response.IsValid() || !EHttpResponseCodes::IsOk(Response->GetResponseCode()))
			{
				const int32 CodeNum = Response.IsValid() ? Response->GetResponseCode() : 0;
				Self->FinalizeLoginFailure(LocalUserNum, FString::Printf(TEXT("OAuth2 token exchange failed (HTTP %d)"), CodeNum), false, MoveTemp(Callback));
				return;
			}

			TSharedPtr<FJsonObject> TokenJson;
			if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), TokenJson) || !TokenJson.IsValid())
			{
				Self->FinalizeLoginFailure(LocalUserNum, TEXT("Invalid JSON from OAuth2 token endpoint"), false, MoveTemp(Callback));
				return;
			}

			FString AccessToken;
			if (!TokenJson->TryGetStringField(TEXT("access_token"), AccessToken) || AccessToken.IsEmpty())
			{
				Self->FinalizeLoginFailure(LocalUserNum, TEXT("OAuth2 token response missing access_token"), false, MoveTemp(Callback));
				return;
			}

			FString IdToken;
			FString RefreshToken;
			double ExpiresIn = 3600.0;
			TokenJson->TryGetStringField(TEXT("id_token"), IdToken);
			TokenJson->TryGetStringField(TEXT("refresh_token"), RefreshToken);
			TokenJson->TryGetNumberField(TEXT("expires_in"), ExpiresIn);

			FString SubHint;
			FString NameHint;
			TokenJson->TryGetStringField(TEXT("sub"), SubHint);
			TokenJson->TryGetStringField(TEXT("display_name"), NameHint);

			Self->FetchUserInfoAndFinalize(LocalUserNum, AccessToken, IdToken, RefreshToken, ExpiresIn, SubHint, NameHint, false, MoveTemp(Callback));
		});

	HttpReq->ProcessRequest();
}

void FOnlineIdentityWasm::ExchangeRefreshToken(int32 LocalUserNum, const FString& RefreshToken, bool bSilentRefresh, FPopupLoginCompletion UiCallback)
{
	const FOnlineWasmEndpointConfig& Config = WasmSubsystem->GetEndpointConfig();
	const FString TokenUrl = Config.ResolveHttpUrl(Config.OAuthTokenUrl);
	if (TokenUrl.IsEmpty())
	{
		if (!bSilentRefresh)
		{
			FinalizeLoginFailure(LocalUserNum, TEXT("OAuth2 token endpoint is not configured"), false, MoveTemp(UiCallback));
		}
		return;
	}

	FString FormBody = TEXT("grant_type=refresh_token");
	if (!Config.OAuthClientId.IsEmpty())
	{
		FormBody += TEXT("&client_id=") + FGenericPlatformHttp::UrlEncode(Config.OAuthClientId);
	}
	if (!RefreshToken.IsEmpty())
	{
		FormBody += TEXT("&refresh_token=") + FGenericPlatformHttp::UrlEncode(RefreshToken);
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> HttpReq = FHttpModule::Get().CreateRequest();
	HttpReq->SetURL(TokenUrl);
	HttpReq->SetVerb(TEXT("POST"));
	HttpReq->SetHeader(TEXT("Content-Type"), TEXT("application/x-www-form-urlencoded"));
	HttpReq->SetHeader(TEXT("Accept"), TEXT("application/json"));
	HttpReq->SetContentAsString(FormBody);

	TWeakPtr<FOnlineIdentityWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	HttpReq->OnProcessRequestComplete().BindLambda(
		[WeakThis, LocalUserNum, RefreshToken, bSilentRefresh, Callback = MoveTemp(UiCallback)](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnectedSuccessfully) mutable
		{
			TSharedPtr<FOnlineIdentityWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			if (!bConnectedSuccessfully || !Response.IsValid() || !EHttpResponseCodes::IsOk(Response->GetResponseCode()))
			{
				if (bSilentRefresh)
				{
					if (FUniqueNetIdPtr ExistingId = Self->GetUniquePlayerId(LocalUserNum))
					{
						if (TSharedRef<FUserOnlineAccountWasm>* Acc = Self->UserAccounts.Find(ExistingId.ToSharedRef()))
						{
							(*Acc)->bRefreshInFlight = false;
						}
					}
					Self->TriggerOnAuthAboutToExpireDelegates(LocalUserNum);
				}
				else
				{
					const int32 CodeNum = Response.IsValid() ? Response->GetResponseCode() : 0;
					Self->FinalizeLoginFailure(LocalUserNum, FString::Printf(TEXT("OAuth2 token refresh failed (HTTP %d)"), CodeNum), false, MoveTemp(Callback));
				}
				return;
			}

			TSharedPtr<FJsonObject> TokenJson;
			FString AccessToken;
			if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), TokenJson)
				|| !TokenJson.IsValid()
				|| !TokenJson->TryGetStringField(TEXT("access_token"), AccessToken)
				|| AccessToken.IsEmpty())
			{
				if (!bSilentRefresh)
				{
					Self->FinalizeLoginFailure(LocalUserNum, TEXT("Invalid refresh response"), false, MoveTemp(Callback));
				}
				return;
			}

			FString IdToken;
			FString NextRefreshToken = RefreshToken;
			double ExpiresIn = 3600.0;
			TokenJson->TryGetStringField(TEXT("id_token"), IdToken);
			TokenJson->TryGetStringField(TEXT("refresh_token"), NextRefreshToken);
			TokenJson->TryGetNumberField(TEXT("expires_in"), ExpiresIn);

			FString ExistingUserId;
			FString ExistingName;
			if (FUniqueNetIdPtr ExistingId = Self->GetUniquePlayerId(LocalUserNum))
			{
				ExistingUserId = ExistingId->ToString();
				ExistingName = Self->GetPlayerNickname(LocalUserNum);
			}

			Self->FetchUserInfoAndFinalize(LocalUserNum, AccessToken, IdToken, NextRefreshToken, ExpiresIn, ExistingUserId, ExistingName, bSilentRefresh, MoveTemp(Callback));
		});

	HttpReq->ProcessRequest();
}

void FOnlineIdentityWasm::FetchUserInfoAndFinalize(
	int32 LocalUserNum,
	const FString& AccessToken,
	const FString& IdToken,
	const FString& RefreshToken,
	double ExpiresInSeconds,
	const FString& FallbackUserId,
	const FString& FallbackDisplayName,
	bool bSilentRefresh,
	FPopupLoginCompletion UiCallback)
{
	const FOnlineWasmEndpointConfig& Config = WasmSubsystem->GetEndpointConfig();
	const FString UserInfoUrl = Config.ResolveHttpUrl(Config.OAuthUserInfoUrl);

	FString JwtSub = FallbackUserId;
	FString JwtName = FallbackDisplayName;
	if (!IdToken.IsEmpty())
	{
		TryExtractJwtSubjectClaims(IdToken, JwtSub, JwtName);
	}
	if (JwtSub.IsEmpty())
	{
		TryExtractJwtSubjectClaims(AccessToken, JwtSub, JwtName);
	}

	if (UserInfoUrl.IsEmpty())
	{
		if (JwtSub.IsEmpty())
		{
			FinalizeLoginFailure(LocalUserNum, TEXT("Unable to resolve OIDC subject (sub) without OAuthUserInfoUrl"), false, MoveTemp(UiCallback));
			return;
		}
		FinalizeLoginSuccess(LocalUserNum, JwtSub, JwtName, AccessToken, IdToken, RefreshToken, ExpiresInSeconds, TMap<FString, FString>(), bSilentRefresh, MoveTemp(UiCallback));
		return;
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> HttpReq = FHttpModule::Get().CreateRequest();
	HttpReq->SetURL(UserInfoUrl);
	HttpReq->SetVerb(TEXT("GET"));
	HttpReq->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + AccessToken);
	HttpReq->SetHeader(TEXT("Accept"), TEXT("application/json"));

	TWeakPtr<FOnlineIdentityWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	HttpReq->OnProcessRequestComplete().BindLambda(
		[WeakThis, LocalUserNum, AccessToken, IdToken, RefreshToken, ExpiresInSeconds, JwtSub, JwtName, bSilentRefresh, Callback = MoveTemp(UiCallback)](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnectedSuccessfully) mutable
		{
			TSharedPtr<FOnlineIdentityWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			if (!bConnectedSuccessfully || !Response.IsValid() || !EHttpResponseCodes::IsOk(Response->GetResponseCode()))
			{
				if (!JwtSub.IsEmpty())
				{
					Self->FinalizeLoginSuccess(LocalUserNum, JwtSub, JwtName, AccessToken, IdToken, RefreshToken, ExpiresInSeconds, TMap<FString, FString>(), bSilentRefresh, MoveTemp(Callback));
					return;
				}
				const int32 CodeNum = Response.IsValid() ? Response->GetResponseCode() : 0;
				Self->FinalizeLoginFailure(LocalUserNum, FString::Printf(TEXT("OIDC /userinfo request failed (HTTP %d)"), CodeNum), false, MoveTemp(Callback));
				return;
			}

			TSharedPtr<FJsonObject> InfoJson;
			if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), InfoJson) || !InfoJson.IsValid())
			{
				Self->FinalizeLoginFailure(LocalUserNum, TEXT("Invalid JSON from OIDC /userinfo"), false, MoveTemp(Callback));
				return;
			}

			FString Sub = JwtSub;
			InfoJson->TryGetStringField(TEXT("sub"), Sub);
			if (Sub.IsEmpty())
			{
				InfoJson->TryGetStringField(TEXT("id"), Sub);
			}
			if (Sub.IsEmpty())
			{
				Self->FinalizeLoginFailure(LocalUserNum, TEXT("OIDC /userinfo response missing sub claim"), false, MoveTemp(Callback));
				return;
			}

			FString DisplayName = JwtName;
			if (!InfoJson->TryGetStringField(TEXT("display_name"), DisplayName))
			{
				if (!InfoJson->TryGetStringField(TEXT("preferred_username"), DisplayName))
				{
					if (!InfoJson->TryGetStringField(TEXT("name"), DisplayName))
					{
						InfoJson->TryGetStringField(TEXT("nickname"), DisplayName);
					}
				}
			}

			TMap<FString, FString> ExtraAttrs;
			FString Picture;
			if (InfoJson->TryGetStringField(TEXT("picture"), Picture) && !Picture.IsEmpty())
			{
				ExtraAttrs.Add(TEXT("picture"), Picture);
			}
			FString Locale;
			if (InfoJson->TryGetStringField(TEXT("locale"), Locale) && !Locale.IsEmpty())
			{
				ExtraAttrs.Add(TEXT("locale"), Locale);
			}

			Self->FinalizeLoginSuccess(LocalUserNum, Sub, DisplayName, AccessToken, IdToken, RefreshToken, ExpiresInSeconds, ExtraAttrs, bSilentRefresh, MoveTemp(Callback));
		});

	HttpReq->ProcessRequest();
}

void FOnlineIdentityWasm::FinalizeLoginSuccess(
	int32 LocalUserNum,
	const FString& SubUserId,
	const FString& DisplayName,
	const FString& AccessToken,
	const FString& IdToken,
	const FString& RefreshToken,
	double ExpiresInSeconds,
	const TMap<FString, FString>& ExtraUserAttrs,
	bool bSilentRefresh,
	FPopupLoginCompletion UiCallback)
{
	const ELoginStatus::Type OldStatus = GetLoginStatus(LocalUserNum);
	const FString FinalName = DisplayName.IsEmpty() ? SubUserId : DisplayName;

	TSharedRef<FUserOnlineAccountWasm> Account = MakeShared<FUserOnlineAccountWasm>(SubUserId, FinalName);
	Account->AccessToken = AccessToken;
	Account->ExpiresAtUtc = (ExpiresInSeconds > 0.0)
		? (FDateTime::UtcNow() + FTimespan::FromSeconds(FMath::Max(30.0, ExpiresInSeconds)))
		: FDateTime::MaxValue();
	Account->bExpiryNotified = false;
	Account->bRefreshInFlight = false;
	Account->UserAttributes = ExtraUserAttrs;
	Account->UserAttributes.Add(USER_ATTR_ID, SubUserId);
	Account->UserAttributes.Add(USER_ATTR_DISPLAYNAME, FinalName);

	if (!IdToken.IsEmpty())
	{
		Account->AdditionalAuthData.Add(AUTH_ATTR_ID_TOKEN, IdToken);
	}
	if (!RefreshToken.IsEmpty())
	{
		Account->AdditionalAuthData.Add(AUTH_ATTR_REFRESH_TOKEN, RefreshToken);
		wasm_auth_store_refresh_token(TCHAR_TO_UTF8(*SubUserId), TCHAR_TO_UTF8(*RefreshToken));
	}

	FUniqueNetIdWasmRef NetId = Account->UserIdPtr;
	UserIds.Add(LocalUserNum, NetId);
	UserAccounts.Add(NetId, Account);

	// Never log tokens or secrets — only the redacted UniqueNetId.
	UE_LOG_ONLINE_IDENTITY(Log, TEXT("Wasm user %d authenticated (%s)"), LocalUserNum, *NetId->ToDebugString());

	if (!bSilentRefresh)
	{
		TriggerOnLoginChangedDelegates(LocalUserNum);
		if (OldStatus != ELoginStatus::LoggedIn)
		{
			TriggerOnLoginStatusChangedDelegates(LocalUserNum, OldStatus, ELoginStatus::LoggedIn, *NetId);
		}
		TriggerOnLoginCompleteDelegates(LocalUserNum, true, *NetId, FString());
	}

	if (UiCallback)
	{
		UiCallback(NetId, FOnlineError::Success());
	}
}

void FOnlineIdentityWasm::FinalizeLoginFailure(int32 LocalUserNum, const FString& SafeErrorReason, bool bWasCancelled, FPopupLoginCompletion UiCallback)
{
	UE_LOG_ONLINE_IDENTITY(Warning, TEXT("Wasm login failed for user %d: %s"), LocalUserNum, *SafeErrorReason);

	WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), LocalUserNum, SafeErrorReason, bWasCancelled, Callback = MoveTemp(UiCallback)]() mutable
	{
		if (TSharedPtr<FOnlineIdentityWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
		{
			if (LocalUserNum >= 0 && LocalUserNum < MAX_LOCAL_PLAYERS)
			{
				Self->TriggerOnLoginCompleteDelegates(LocalUserNum, false, *FUniqueNetIdWasm::EmptyId(), SafeErrorReason);
			}
			if (Callback)
			{
				FOnlineError Err(bWasCancelled ? EOnlineErrorResult::Canceled : EOnlineErrorResult::InvalidCreds);
				Callback(nullptr, Err);
			}
		}
	});
}

bool FOnlineIdentityWasm::CompleteOfflineGuestLogin(int32 LocalUserNum, const FString& RequestedId, FPopupLoginCompletion UiCallback)
{
	const FString GuestId = RequestedId.TrimStartAndEnd().IsEmpty()
		? FString::Printf(TEXT("wasm-guest-%d-%s"), LocalUserNum, *FGuid::NewGuid().ToString(EGuidFormats::DigitsLower).Left(12))
		: RequestedId.TrimStartAndEnd();
	const FString GuestDisplay = RequestedId.TrimStartAndEnd().IsEmpty()
		? FString::Printf(TEXT("BrowserPlayer%d"), LocalUserNum + 1)
		: RequestedId.TrimStartAndEnd();

	WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), LocalUserNum, GuestId, GuestDisplay, Callback = MoveTemp(UiCallback)]() mutable
	{
		if (TSharedPtr<FOnlineIdentityWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
		{
			const ELoginStatus::Type OldStatus = Self->GetLoginStatus(LocalUserNum);
			TSharedRef<FUserOnlineAccountWasm> Account = MakeShared<FUserOnlineAccountWasm>(GuestId, GuestDisplay);
			Account->ExpiresAtUtc = FDateTime::MaxValue();
			Account->UserAttributes.Add(USER_ATTR_ID, GuestId);
			Account->UserAttributes.Add(USER_ATTR_DISPLAYNAME, GuestDisplay);

			FUniqueNetIdWasmRef NetId = Account->UserIdPtr;
			Self->UserIds.Add(LocalUserNum, NetId);
			Self->UserAccounts.Add(NetId, Account);

			Self->TriggerOnLoginChangedDelegates(LocalUserNum);
			if (OldStatus != ELoginStatus::UsingLocalProfile)
			{
				Self->TriggerOnLoginStatusChangedDelegates(LocalUserNum, OldStatus, ELoginStatus::UsingLocalProfile, *NetId);
			}
			Self->TriggerOnLoginCompleteDelegates(LocalUserNum, true, *NetId, FString());
			if (Callback)
			{
				Callback(NetId, FOnlineError::Success());
			}
		}
	});
	return true;
}

void FOnlineIdentityWasm::Tick(float DeltaTime)
{
	(void)DeltaTime;

	// 1. Poll active OAuth2 PKCE popup callback only when a login flow is in flight.
	if (PendingPkce.RequestId > 0)
	{
		char ResultBuf[8192] = {};
		const int32 Status = wasm_auth_poll_flow(PendingPkce.RequestId, ResultBuf, sizeof(ResultBuf));
		if (Status != 0)
		{
			const FPendingPkceFlow FinishedFlow = MoveTemp(PendingPkce);
			PendingPkce = FPendingPkceFlow();

			const FString PayloadJson = UTF8_TO_TCHAR(ResultBuf);
			FMemory::Memzero(ResultBuf, sizeof(ResultBuf));

			TSharedPtr<FJsonObject> Parsed;
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(PayloadJson), Parsed);

			if (Status == 1 && Parsed.IsValid())
			{
				FString Code;
				FString Verifier;
				FString RedirectUri;
				Parsed->TryGetStringField(TEXT("code"), Code);
				Parsed->TryGetStringField(TEXT("codeVerifier"), Verifier);
				Parsed->TryGetStringField(TEXT("redirectUri"), RedirectUri);
				ExchangeAuthorizationCode(FinishedFlow.LocalUserNum, Code, Verifier, RedirectUri, FinishedFlow.UiCallback);
			}
			else
			{
				FString ErrMsg = Status == -2 ? TEXT("Login cancelled by user") : TEXT("OAuth2 PKCE callback failed");
				if (Parsed.IsValid())
				{
					Parsed->TryGetStringField(TEXT("error"), ErrMsg);
				}
				FinalizeLoginFailure(FinishedFlow.LocalUserNum, ErrMsg, Status == -2, FinishedFlow.UiCallback);
			}
		}
		else if ((FPlatformTime::Seconds() - PendingPkce.StartedAtSeconds) > GWasmPkcePopupTimeoutSeconds)
		{
			const FPendingPkceFlow TimedOutFlow = MoveTemp(PendingPkce);
			PendingPkce = FPendingPkceFlow();
			wasm_auth_cancel_flow(TimedOutFlow.RequestId);
			FinalizeLoginFailure(TimedOutFlow.LocalUserNum, TEXT("OAuth2 login timed out"), true, TimedOutFlow.UiCallback);
		}
	}

	// 2. Poll pending IndexedDB refresh-token read only when AutoLogin initiated one.
	if (PendingRefreshLookup.RequestId > 0)
	{
		char TokenBuf[4096] = {};
		const int32 Status = wasm_auth_load_refresh_token_poll(PendingRefreshLookup.RequestId, TokenBuf, sizeof(TokenBuf));
		if (Status != 0)
		{
			const FPendingRefreshLookup FinishedLookup = PendingRefreshLookup;
			PendingRefreshLookup = FPendingRefreshLookup();

			if (Status == 1)
			{
				const FString CachedRefreshToken = UTF8_TO_TCHAR(TokenBuf);
				FMemory::Memzero(TokenBuf, sizeof(TokenBuf));
				ExchangeRefreshToken(FinishedLookup.LocalUserNum, CachedRefreshToken, false, nullptr);
			}
			else
			{
				FMemory::Memzero(TokenBuf, sizeof(TokenBuf));
				if (WasmSubsystem->GetEndpointConfig().bUseBffCredentialsCookie)
				{
					ExchangeRefreshToken(FinishedLookup.LocalUserNum, FString(), false, nullptr);
				}
				else if (FinishedLookup.bAllowGuestFallbackOnMiss)
				{
					CompleteOfflineGuestLogin(FinishedLookup.LocalUserNum, FString());
				}
				else
				{
					FinalizeLoginFailure(FinishedLookup.LocalUserNum, TEXT("No stored refresh token available"), false, nullptr);
				}
			}
		}
	}

	// 3. Proactive access-token expiry check & background refresh.
	const FDateTime CheckTime = FDateTime::UtcNow() + FTimespan::FromSeconds(GWasmTokenExpiryLeadSeconds);
	for (const TPair<int32, FUniqueNetIdPtr>& Pair : UserIds)
	{
		if (!Pair.Value.IsValid())
		{
			continue;
		}
		if (TSharedRef<FUserOnlineAccountWasm>* FoundAccount = UserAccounts.Find(Pair.Value.ToSharedRef()))
		{
			FUserOnlineAccountWasm& Acc = **FoundAccount;
			if (!Acc.AccessToken.IsEmpty() && Acc.ExpiresAtUtc != FDateTime::MaxValue() && Acc.HasAccessTokenExpired(CheckTime))
			{
				FString RefreshToken;
				if (!Acc.bRefreshInFlight && Acc.GetAuthAttribute(AUTH_ATTR_REFRESH_TOKEN, RefreshToken) && !RefreshToken.IsEmpty())
				{
					Acc.bRefreshInFlight = true;
					ExchangeRefreshToken(Pair.Key, RefreshToken, true, nullptr);
				}
				else if (!Acc.bExpiryNotified)
				{
					Acc.bExpiryNotified = true;
					TriggerOnAuthAboutToExpireDelegates(Pair.Key);
				}
			}
		}
	}
}

TSharedPtr<FUserOnlineAccount> FOnlineIdentityWasm::GetUserAccount(const FUniqueNetId& UserId) const
{
	if (const TSharedRef<FUserOnlineAccountWasm>* Found = UserAccounts.Find(UserId.AsShared()))
	{
		return *Found;
	}
	return nullptr;
}

TArray<TSharedPtr<FUserOnlineAccount>> FOnlineIdentityWasm::GetAllUserAccounts() const
{
	TArray<TSharedPtr<FUserOnlineAccount>> Result;
	for (const TPair<FUniqueNetIdRef, TSharedRef<FUserOnlineAccountWasm>>& Pair : UserAccounts)
	{
		Result.Add(Pair.Value);
	}
	return Result;
}

FUniqueNetIdPtr FOnlineIdentityWasm::GetUniquePlayerId(int32 LocalUserNum) const
{
	if (const FUniqueNetIdPtr* Found = UserIds.Find(LocalUserNum))
	{
		return *Found;
	}
	return nullptr;
}

FUniqueNetIdPtr FOnlineIdentityWasm::CreateUniquePlayerId(uint8* Bytes, int32 Size)
{
	if (Bytes == nullptr || Size <= 0)
	{
		return nullptr;
	}
	if ((Size % sizeof(TCHAR)) == 0)
	{
		const int32 NumChars = Size / sizeof(TCHAR);
		const TCHAR* Chars = reinterpret_cast<const TCHAR*>(Bytes);
		const int32 TrimmedLen = (NumChars > 0 && Chars[NumChars - 1] == TEXT('\0')) ? (NumChars - 1) : NumChars;
		if (TrimmedLen > 0)
		{
			return FUniqueNetIdWasm::Create(FString(TrimmedLen, Chars));
		}
	}
	FUTF8ToTCHAR Conv(reinterpret_cast<const ANSICHAR*>(Bytes), Size);
	return Conv.Length() > 0 ? FUniqueNetIdPtr(FUniqueNetIdWasm::Create(FString(Conv.Length(), Conv.Get()))) : nullptr;
}

FUniqueNetIdPtr FOnlineIdentityWasm::CreateUniquePlayerId(const FString& Str)
{
	return Str.IsEmpty() ? nullptr : FUniqueNetIdPtr(FUniqueNetIdWasm::Create(Str));
}

ELoginStatus::Type FOnlineIdentityWasm::GetLoginStatus(int32 LocalUserNum) const
{
	FUniqueNetIdPtr UserId = GetUniquePlayerId(LocalUserNum);
	return UserId.IsValid() ? GetLoginStatus(*UserId) : ELoginStatus::NotLoggedIn;
}

ELoginStatus::Type FOnlineIdentityWasm::GetLoginStatus(const FUniqueNetId& UserId) const
{
	TSharedPtr<FUserOnlineAccount> Account = GetUserAccount(UserId);
	if (!Account.IsValid())
	{
		return ELoginStatus::NotLoggedIn;
	}
	return Account->GetAccessToken().IsEmpty() ? ELoginStatus::UsingLocalProfile : ELoginStatus::LoggedIn;
}

FString FOnlineIdentityWasm::GetPlayerNickname(int32 LocalUserNum) const
{
	FUniqueNetIdPtr UserId = GetUniquePlayerId(LocalUserNum);
	return UserId.IsValid() ? GetPlayerNickname(*UserId) : FString();
}

FString FOnlineIdentityWasm::GetPlayerNickname(const FUniqueNetId& UserId) const
{
	TSharedPtr<FUserOnlineAccount> Account = GetUserAccount(UserId);
	return Account.IsValid() ? Account->GetDisplayName() : UserId.ToString();
}

FString FOnlineIdentityWasm::GetAuthToken(int32 LocalUserNum) const
{
	FUniqueNetIdPtr UserId = GetUniquePlayerId(LocalUserNum);
	if (UserId.IsValid())
	{
		TSharedPtr<FUserOnlineAccount> Account = GetUserAccount(*UserId);
		if (Account.IsValid())
		{
			return Account->GetAccessToken();
		}
	}
	return FString();
}

void FOnlineIdentityWasm::RevokeAuthToken(const FUniqueNetId& LocalUserId, const FOnRevokeAuthTokenCompleteDelegate& Delegate)
{
	TSharedRef<FUserOnlineAccountWasm>* FoundAccount = UserAccounts.Find(LocalUserId.AsShared());
	FString TokenToRevoke;
	if (FoundAccount)
	{
		if (!(*FoundAccount)->GetAuthAttribute(AUTH_ATTR_REFRESH_TOKEN, TokenToRevoke) || TokenToRevoke.IsEmpty())
		{
			TokenToRevoke = (*FoundAccount)->AccessToken;
		}
		(*FoundAccount)->AccessToken.Empty();
		(*FoundAccount)->AdditionalAuthData.Remove(AUTH_ATTR_REFRESH_TOKEN);
	}
	wasm_auth_clear_refresh_token(TCHAR_TO_UTF8(*LocalUserId.ToString()));

	const FOnlineWasmEndpointConfig& Config = WasmSubsystem->GetEndpointConfig();
	const FString RevokeUrl = Config.ResolveHttpUrl(Config.OAuthRevokeUrl);
	FUniqueNetIdWasmRef NetIdCopy = FUniqueNetIdWasm::Create(LocalUserId.ToString());

	if (RevokeUrl.IsEmpty() || TokenToRevoke.IsEmpty())
	{
		WasmSubsystem->ExecuteNextTick([NetIdCopy, Delegate]()
		{
			Delegate.ExecuteIfBound(*NetIdCopy, FOnlineError::Success());
		});
		return;
	}

	FString FormBody = TEXT("token=") + FGenericPlatformHttp::UrlEncode(TokenToRevoke);
	if (!Config.OAuthClientId.IsEmpty())
	{
		FormBody += TEXT("&client_id=") + FGenericPlatformHttp::UrlEncode(Config.OAuthClientId);
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> HttpReq = FHttpModule::Get().CreateRequest();
	HttpReq->SetURL(RevokeUrl);
	HttpReq->SetVerb(TEXT("POST"));
	HttpReq->SetHeader(TEXT("Content-Type"), TEXT("application/x-www-form-urlencoded"));
	HttpReq->SetContentAsString(FormBody);
	HttpReq->OnProcessRequestComplete().BindLambda([NetIdCopy, Delegate](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		const bool bOk = bConnected && Response.IsValid() && EHttpResponseCodes::IsOk(Response->GetResponseCode());
		Delegate.ExecuteIfBound(*NetIdCopy, bOk ? FOnlineError::Success() : FOnlineError(EOnlineErrorResult::RequestFailure));
	});
	HttpReq->ProcessRequest();
}

void FOnlineIdentityWasm::ClearCachedAuthToken(const FUniqueNetId& UserId)
{
	if (TSharedRef<FUserOnlineAccountWasm>* FoundAccount = UserAccounts.Find(UserId.AsShared()))
	{
		(*FoundAccount)->AccessToken.Empty();
	}
}

void FOnlineIdentityWasm::GetUserPrivilege(const FUniqueNetId& LocalUserId, EUserPrivileges::Type Privilege, const FOnGetUserPrivilegeCompleteDelegate& Delegate, EShowPrivilegeResolveUI ShowResolveUI)
{
	(void)ShowResolveUI;
	const ELoginStatus::Type Status = GetLoginStatus(LocalUserId);
	uint32 Result = uint32(EPrivilegeResults::NoFailures);
	if (Status == ELoginStatus::NotLoggedIn)
	{
		Result = uint32(EPrivilegeResults::UserNotLoggedIn);
	}
	else if (Privilege == EUserPrivileges::CanPlayOnline && Status != ELoginStatus::LoggedIn && !WasmSubsystem->GetEndpointConfig().bAllowOfflineGuestFallback)
	{
		Result = uint32(EPrivilegeResults::OnlinePlayRestricted);
	}

	FUniqueNetIdWasmRef NetIdCopy = FUniqueNetIdWasm::Create(LocalUserId.ToString());
	WasmSubsystem->ExecuteNextTick([NetIdCopy, Privilege, Result, Delegate]()
	{
		Delegate.ExecuteIfBound(*NetIdCopy, Privilege, Result);
	});
}

FPlatformUserId FOnlineIdentityWasm::GetPlatformUserIdFromUniqueNetId(const FUniqueNetId& UniqueNetId) const
{
	for (int32 i = 0; i < MAX_LOCAL_PLAYERS; ++i)
	{
		FUniqueNetIdPtr CurrentId = GetUniquePlayerId(i);
		if (CurrentId.IsValid() && (*CurrentId == UniqueNetId))
		{
			return GetPlatformUserIdFromLocalUserNum(i);
		}
	}
	return PLATFORMUSERID_NONE;
}

FString FOnlineIdentityWasm::GetAuthType() const
{
	return TEXT("wasm_oidc");
}
