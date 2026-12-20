// Copyright Epic Games, Inc. All Rights Reserved.

#include "OnlineSessionWasm.h"
#include "OnlineSubsystemWasm.h"
#include "OnlineIdentityWasm.h"
#include "Bridge/OnlineAuthBridgeWasm.h"
#include "Online/OnlineSessionNames.h"

#include "GenericPlatform/GenericPlatformHttp.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "IWebSocket.h"
#include "WebSocketsModule.h"
#include "Misc/Guid.h"
#include "Misc/ScopeLock.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

FOnlineSessionWasm::FOnlineSessionWasm(FOnlineSubsystemWasm* InSubsystem)
	: WasmSubsystem(InSubsystem)
{
}

FOnlineSessionWasm::~FOnlineSessionWasm()
{
	Shutdown();
}

void FOnlineSessionWasm::Shutdown()
{
	if (ActiveSearchRequest.IsValid())
	{
		ActiveSearchRequest->CancelRequest();
		ActiveSearchRequest.Reset();
	}
	CurrentSessionSearch.Reset();
	DisconnectSignalingChannel();

	UE::TScopeLock Lock(SessionLock);
	Sessions.Empty();
}

FNamedOnlineSession* FOnlineSessionWasm::AddNamedSession(FName SessionName, const FOnlineSessionSettings& SessionSettings)
{
	UE::TScopeLock Lock(SessionLock);
	return &Sessions.Emplace_GetRef(SessionName, SessionSettings);
}

FNamedOnlineSession* FOnlineSessionWasm::AddNamedSession(FName SessionName, const FOnlineSession& Session)
{
	UE::TScopeLock Lock(SessionLock);
	return &Sessions.Emplace_GetRef(SessionName, Session);
}

FUniqueNetIdPtr FOnlineSessionWasm::CreateSessionIdFromString(const FString& SessionIdStr)
{
	return SessionIdStr.IsEmpty() ? nullptr : FUniqueNetIdPtr(FUniqueNetIdWasm::Create(SessionIdStr));
}

FNamedOnlineSession* FOnlineSessionWasm::GetNamedSession(FName SessionName)
{
	UE::TScopeLock Lock(SessionLock);
	for (FNamedOnlineSession& Entry : Sessions)
	{
		if (Entry.SessionName == SessionName)
		{
			return &Entry;
		}
	}
	return nullptr;
}

void FOnlineSessionWasm::RemoveNamedSession(FName SessionName)
{
	UE::TScopeLock Lock(SessionLock);
	for (int32 i = 0; i < Sessions.Num(); ++i)
	{
		if (Sessions[i].SessionName == SessionName)
		{
			Sessions.RemoveAtSwap(i);
			return;
		}
	}
}

bool FOnlineSessionWasm::HasPresenceSession()
{
	UE::TScopeLock Lock(SessionLock);
	for (const FNamedOnlineSession& Entry : Sessions)
	{
		if (Entry.SessionSettings.bUsesPresence)
		{
			return true;
		}
	}
	return false;
}

EOnlineSessionState::Type FOnlineSessionWasm::GetSessionState(FName SessionName) const
{
	UE::TScopeLock Lock(SessionLock);
	for (const FNamedOnlineSession& Entry : Sessions)
	{
		if (Entry.SessionName == SessionName)
		{
			return Entry.SessionState;
		}
	}
	return EOnlineSessionState::NoSession;
}

FString FOnlineSessionWasm::ResolveSessionsRestUrl(const FString& SubPath) const
{
	const FOnlineWasmEndpointConfig& Config = WasmSubsystem->GetEndpointConfig();
	if (!Config.HasRestApiBase())
	{
		return FString();
	}
	FString Base = Config.ResolveHttpUrl(Config.ApiBaseUrl);
	Base.RemoveFromEnd(TEXT("/"));
	if (Base.IsEmpty())
	{
		return FString();
	}
	FString SessionsRoot = Base.EndsWith(TEXT("/sessions"), ESearchCase::IgnoreCase) ? Base : (Base + TEXT("/sessions"));
	if (!SubPath.IsEmpty())
	{
		FString CleanSub = SubPath;
		while (CleanSub.RemoveFromStart(TEXT("/"))) {}
		SessionsRoot += TEXT("/") + CleanSub;
	}
	return SessionsRoot;
}

void FOnlineSessionWasm::AttachAuthHeader(const TSharedRef<IHttpRequest, ESPMode::ThreadSafe>& Request, int32 LocalUserNum) const
{
	const FString Token = WasmSubsystem->GetBearerAccessToken(LocalUserNum);
	if (!Token.IsEmpty())
	{
		Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
	}
}

TSharedRef<FJsonObject> FOnlineSessionWasm::SerializeSessionToJson(const FNamedOnlineSession& Session)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("sessionName"), Session.SessionName.ToString());
	Root->SetStringField(TEXT("sessionId"), Session.GetSessionIdStr());
	if (Session.OwningUserId.IsValid())
	{
		Root->SetStringField(TEXT("ownerId"), Session.OwningUserId->ToString());
	}
	Root->SetStringField(TEXT("ownerName"), Session.OwningUserName);
	Root->SetNumberField(TEXT("numPublicConnections"), Session.SessionSettings.NumPublicConnections);
	Root->SetNumberField(TEXT("numPrivateConnections"), Session.SessionSettings.NumPrivateConnections);
	Root->SetNumberField(TEXT("numOpenPublicConnections"), Session.NumOpenPublicConnections);
	Root->SetNumberField(TEXT("numOpenPrivateConnections"), Session.NumOpenPrivateConnections);
	Root->SetBoolField(TEXT("shouldAdvertise"), Session.SessionSettings.bShouldAdvertise);
	Root->SetBoolField(TEXT("allowJoinInProgress"), Session.SessionSettings.bAllowJoinInProgress);
	Root->SetBoolField(TEXT("allowInvites"), Session.SessionSettings.bAllowInvites);
	Root->SetBoolField(TEXT("usesPresence"), Session.SessionSettings.bUsesPresence);
	Root->SetBoolField(TEXT("allowJoinViaPresence"), Session.SessionSettings.bAllowJoinViaPresence);
	Root->SetBoolField(TEXT("useLobbiesVoiceChat"), Session.SessionSettings.bUseLobbiesVoiceChatIfAvailable);
	Root->SetNumberField(TEXT("buildUniqueId"), Session.SessionSettings.BuildUniqueId);

	if (const FOnlineSessionInfoWasm* Info = static_cast<const FOnlineSessionInfoWasm*>(Session.SessionInfo.Get()))
	{
		Root->SetStringField(TEXT("connectAddress"), Info->ConnectAddress);
		Root->SetStringField(TEXT("roomId"), Info->RoomId);
		if (!Info->SignalingUrl.IsEmpty())
		{
			Root->SetStringField(TEXT("signalingUrl"), Info->SignalingUrl);
		}
	}

	TSharedRef<FJsonObject> SettingsObj = MakeShared<FJsonObject>();
	for (FSessionSettings::TConstIterator It(Session.SessionSettings.Settings); It; ++It)
	{
		const FName& Key = It.Key();
		const FOnlineSessionSetting& Setting = It.Value();
		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("type"), EOnlineKeyValuePairDataType::ToString(Setting.Data.GetType()));
		Entry->SetStringField(TEXT("value"), Setting.Data.ToString());
		SettingsObj->SetObjectField(Key.ToString(), Entry);
	}
	Root->SetObjectField(TEXT("settings"), SettingsObj);
	return Root;
}

bool FOnlineSessionWasm::ParseSessionFromJson(const TSharedPtr<FJsonObject>& JsonObj, FOnlineSession& OutSession, const FString& FallbackSignalingUrl)
{
	if (!JsonObj.IsValid())
	{
		return false;
	}

	FString SessionIdStr;
	if (!JsonObj->TryGetStringField(TEXT("sessionId"), SessionIdStr) && !JsonObj->TryGetStringField(TEXT("id"), SessionIdStr))
	{
		return false;
	}
	if (SessionIdStr.IsEmpty())
	{
		return false;
	}

	FString OwnerIdStr;
	if (!JsonObj->TryGetStringField(TEXT("ownerId"), OwnerIdStr))
	{
		OwnerIdStr = TEXT("server-") + SessionIdStr;
	}
	OutSession.OwningUserId = FUniqueNetIdWasm::Create(OwnerIdStr);
	if (!JsonObj->TryGetStringField(TEXT("ownerName"), OutSession.OwningUserName))
	{
		OutSession.OwningUserName = OwnerIdStr;
	}

	int32 NumPub = 4, NumPriv = 0, OpenPub = 4, OpenPriv = 0, BuildId = GetBuildUniqueId();
	JsonObj->TryGetNumberField(TEXT("numPublicConnections"), NumPub);
	JsonObj->TryGetNumberField(TEXT("numPrivateConnections"), NumPriv);
	if (!JsonObj->TryGetNumberField(TEXT("numOpenPublicConnections"), OpenPub)) { OpenPub = NumPub; }
	if (!JsonObj->TryGetNumberField(TEXT("numOpenPrivateConnections"), OpenPriv)) { OpenPriv = NumPriv; }
	JsonObj->TryGetNumberField(TEXT("buildUniqueId"), BuildId);

	OutSession.SessionSettings.NumPublicConnections = NumPub;
	OutSession.SessionSettings.NumPrivateConnections = NumPriv;
	OutSession.NumOpenPublicConnections = OpenPub;
	OutSession.NumOpenPrivateConnections = OpenPriv;
	OutSession.SessionSettings.BuildUniqueId = BuildId;
	JsonObj->TryGetBoolField(TEXT("shouldAdvertise"), OutSession.SessionSettings.bShouldAdvertise);
	JsonObj->TryGetBoolField(TEXT("allowJoinInProgress"), OutSession.SessionSettings.bAllowJoinInProgress);
	JsonObj->TryGetBoolField(TEXT("allowInvites"), OutSession.SessionSettings.bAllowInvites);
	JsonObj->TryGetBoolField(TEXT("usesPresence"), OutSession.SessionSettings.bUsesPresence);
	JsonObj->TryGetBoolField(TEXT("allowJoinViaPresence"), OutSession.SessionSettings.bAllowJoinViaPresence);
	JsonObj->TryGetBoolField(TEXT("useLobbiesVoiceChat"), OutSession.SessionSettings.bUseLobbiesVoiceChatIfAvailable);

	FString ConnectAddr;
	if (!JsonObj->TryGetStringField(TEXT("connectAddress"), ConnectAddr) || ConnectAddr.IsEmpty())
	{
		ConnectAddr = TEXT("webrtc://") + SessionIdStr;
	}
	FString SignalingUrl = FallbackSignalingUrl;
	JsonObj->TryGetStringField(TEXT("signalingUrl"), SignalingUrl);

	TSharedRef<FOnlineSessionInfoWasm> Info = MakeShared<FOnlineSessionInfoWasm>(SessionIdStr, ConnectAddr, SignalingUrl);
	JsonObj->TryGetStringField(TEXT("roomId"), Info->RoomId);
	OutSession.SessionInfo = Info;

	const TSharedPtr<FJsonObject>* SettingsObj = nullptr;
	if (JsonObj->TryGetObjectField(TEXT("settings"), SettingsObj) && SettingsObj && SettingsObj->IsValid())
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*SettingsObj)->Values)
		{
			if (!Pair.Value.IsValid())
			{
				continue;
			}
			if (Pair.Value->Type == EJson::Object)
			{
				const TSharedPtr<FJsonObject> Entry = Pair.Value->AsObject();
				FString ValStr;
				if (Entry.IsValid() && Entry->TryGetStringField(TEXT("value"), ValStr))
				{
					OutSession.SessionSettings.Set(FName(*Pair.Key), ValStr, EOnlineDataAdvertisementType::ViaOnlineService);
				}
			}
			else if (Pair.Value->Type == EJson::String)
			{
				OutSession.SessionSettings.Set(FName(*Pair.Key), Pair.Value->AsString(), EOnlineDataAdvertisementType::ViaOnlineService);
			}
			else if (Pair.Value->Type == EJson::Number)
			{
				OutSession.SessionSettings.Set(FName(*Pair.Key), int32(Pair.Value->AsNumber()), EOnlineDataAdvertisementType::ViaOnlineService);
			}
			else if (Pair.Value->Type == EJson::Boolean)
			{
				OutSession.SessionSettings.Set(FName(*Pair.Key), Pair.Value->AsBool(), EOnlineDataAdvertisementType::ViaOnlineService);
			}
		}
	}

	return true;
}

bool FOnlineSessionWasm::MatchesSearchQuery(const FOnlineSession& Candidate, const FOnlineSearchSettings& Query)
{
	for (FSearchParams::TConstIterator It(Query.SearchParams); It; ++It)
	{
		const FName& Key = It.Key();
		const FOnlineSessionSearchParam& Param = It.Value();
		if (Key == FName(TEXT("PRESENCESEARCH")) || Key == SEARCH_LOBBIES)
		{
			continue;
		}
		const FOnlineSessionSetting* Found = Candidate.SessionSettings.Settings.Find(Key);
		if (!Found)
		{
			if (Param.ComparisonOp == EOnlineComparisonOp::NotEquals)
			{
				continue;
			}
			return false;
		}
		const bool bEqual = (Found->Data.ToString() == Param.Data.ToString());
		if (Param.ComparisonOp == EOnlineComparisonOp::Equals && !bEqual)
		{
			return false;
		}
		if (Param.ComparisonOp == EOnlineComparisonOp::NotEquals && bEqual)
		{
			return false;
		}
	}
	return true;
}

bool FOnlineSessionWasm::CreateSession(int32 HostingPlayerNum, FName SessionName, const FOnlineSessionSettings& NewSessionSettings)
{
	IOnlineIdentityPtr Identity = WasmSubsystem->GetIdentityInterface();
	FUniqueNetIdPtr HostId = Identity.IsValid() ? Identity->GetUniquePlayerId(HostingPlayerNum) : nullptr;
	if (!HostId.IsValid())
	{
		HostId = FUniqueNetIdWasm::Create(FString::Printf(TEXT("local-host-%d"), HostingPlayerNum));
	}
	return CreateSession(*HostId, SessionName, NewSessionSettings);
}

bool FOnlineSessionWasm::CreateSession(const FUniqueNetId& HostingPlayerId, FName SessionName, const FOnlineSessionSettings& NewSessionSettings)
{
	if (GetNamedSession(SessionName) != nullptr)
	{
		UE_LOG_ONLINE_SESSION(Warning, TEXT("Cannot create session '%s': session already exists."), *SessionName.ToString());
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), SessionName]()
		{
			if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnCreateSessionCompleteDelegates(SessionName, false);
			}
		});
		return false;
	}

	FNamedOnlineSession* Session = AddNamedSession(SessionName, NewSessionSettings);
	check(Session);
	Session->bHosting = true;
	Session->SessionState = EOnlineSessionState::Creating;
	Session->LocalOwnerId = FUniqueNetIdWasm::Create(HostingPlayerId.ToString());
	Session->OwningUserId = Session->LocalOwnerId;
	IOnlineIdentityPtr Identity = WasmSubsystem->GetIdentityInterface();
	Session->OwningUserName = Identity.IsValid() ? Identity->GetPlayerNickname(HostingPlayerId) : HostingPlayerId.ToString();
	Session->HostingPlayerNum = 0;
	Session->NumOpenPublicConnections = NewSessionSettings.NumPublicConnections;
	Session->NumOpenPrivateConnections = NewSessionSettings.NumPrivateConnections;

	TSharedRef<FOnlineSessionInfoWasm> SessionInfo = MakeShared<FOnlineSessionInfoWasm>();
	if (!NewSessionSettings.SessionIdOverride.IsEmpty())
	{
		SessionInfo->SetSessionId(NewSessionSettings.SessionIdOverride);
		SessionInfo->ConnectAddress = TEXT("webrtc://") + NewSessionSettings.SessionIdOverride;
	}
	else
	{
		SessionInfo->InitNewLocalSession(TEXT("webrtc://"));
	}
	SessionInfo->SignalingUrl = WasmSubsystem->GetEndpointConfig().SignalingWebSocketUrl;
	Session->SessionInfo = SessionInfo;
	Session->RegisteredPlayers.AddUnique(Session->LocalOwnerId.ToSharedRef());

	const FString RestUrl = ResolveSessionsRestUrl();
	if (RestUrl.IsEmpty())
	{
		Session->SessionState = EOnlineSessionState::Pending;
		const FString RoomId = SessionInfo->RoomId;
		const FString WsUrl = SessionInfo->SignalingUrl;
		const FString PeerId = Session->LocalOwnerId->ToString();
		ConnectSignalingChannel(SessionName, RoomId, WsUrl, PeerId, true);

		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), SessionName]()
		{
			if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnCreateSessionCompleteDelegates(SessionName, true);
			}
		});
		return true;
	}

	FString BodyStr;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&BodyStr);
	FJsonSerializer::Serialize(SerializeSessionToJson(*Session), Writer);

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(RestUrl);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	AttachAuthHeader(Request, 0);
	Request->SetContentAsString(BodyStr);

	TWeakPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	const FString LocalPeerId = Session->LocalOwnerId->ToString();
	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis, SessionName, LocalPeerId](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
		{
			TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			FNamedOnlineSession* NamedSession = Self->GetNamedSession(SessionName);
			if (!NamedSession)
			{
				Self->TriggerOnCreateSessionCompleteDelegates(SessionName, false);
				return;
			}

			if (!bConnected || !Response.IsValid() || !EHttpResponseCodes::IsOk(Response->GetResponseCode()))
			{
				Self->RemoveNamedSession(SessionName);
				Self->TriggerOnCreateSessionCompleteDelegates(SessionName, false);
				return;
			}

			TSharedPtr<FJsonObject> RespObj;
			if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), RespObj) && RespObj.IsValid())
			{
				FOnlineSessionInfoWasm* Info = static_cast<FOnlineSessionInfoWasm*>(NamedSession->SessionInfo.Get());
				if (Info)
				{
					FString AssignedId;
					if (RespObj->TryGetStringField(TEXT("sessionId"), AssignedId) || RespObj->TryGetStringField(TEXT("id"), AssignedId))
					{
						if (!AssignedId.IsEmpty())
						{
							Info->SetSessionId(AssignedId);
							Info->RoomId = AssignedId;
						}
					}
					RespObj->TryGetStringField(TEXT("connectAddress"), Info->ConnectAddress);
					if (Info->ConnectAddress.IsEmpty())
					{
						Info->ConnectAddress = TEXT("webrtc://") + Info->SessionId->ToString();
					}
					RespObj->TryGetStringField(TEXT("signalingUrl"), Info->SignalingUrl);
					RespObj->TryGetStringField(TEXT("roomId"), Info->RoomId);
				}
			}

			NamedSession->SessionState = EOnlineSessionState::Pending;
			if (const FOnlineSessionInfoWasm* Info = static_cast<const FOnlineSessionInfoWasm*>(NamedSession->SessionInfo.Get()))
			{
				Self->ConnectSignalingChannel(SessionName, Info->RoomId, Info->SignalingUrl, LocalPeerId, true);
			}
			Self->TriggerOnCreateSessionCompleteDelegates(SessionName, true);
		});

	Request->ProcessRequest();
	return true;
}

bool FOnlineSessionWasm::StartSession(FName SessionName)
{
	FNamedOnlineSession* Session = GetNamedSession(SessionName);
	if (!Session || (Session->SessionState != EOnlineSessionState::Pending && Session->SessionState != EOnlineSessionState::Ended))
	{
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), SessionName]()
		{
			if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnStartSessionCompleteDelegates(SessionName, false);
			}
		});
		return false;
	}

	Session->SessionState = EOnlineSessionState::Starting;
	const FString RestUrl = ResolveSessionsRestUrl(FGenericPlatformHttp::UrlEncode(Session->GetSessionIdStr()) + TEXT("/start"));
	if (RestUrl.IsEmpty())
	{
		Session->SessionState = EOnlineSessionState::InProgress;
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), SessionName]()
		{
			if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnStartSessionCompleteDelegates(SessionName, true);
			}
		});
		return true;
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(RestUrl);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	AttachAuthHeader(Request, 0);
	Request->SetContentAsString(TEXT("{}"));

	TWeakPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	Request->OnProcessRequestComplete().BindLambda([WeakThis, SessionName](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
		if (!Self.IsValid())
		{
			return;
		}
		const bool bOk = bConnected && Response.IsValid() && EHttpResponseCodes::IsOk(Response->GetResponseCode());
		if (FNamedOnlineSession* S = Self->GetNamedSession(SessionName))
		{
			S->SessionState = bOk ? EOnlineSessionState::InProgress : EOnlineSessionState::Pending;
		}
		Self->TriggerOnStartSessionCompleteDelegates(SessionName, bOk);
	});
	Request->ProcessRequest();
	return true;
}

bool FOnlineSessionWasm::UpdateSession(FName SessionName, FOnlineSessionSettings& UpdatedSessionSettings, bool bShouldRefreshOnlineData)
{
	FNamedOnlineSession* Session = GetNamedSession(SessionName);
	if (!Session)
	{
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), SessionName]()
		{
			if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnUpdateSessionCompleteDelegates(SessionName, false);
			}
		});
		return false;
	}

	Session->SessionSettings = UpdatedSessionSettings;
	const FString RestUrl = bShouldRefreshOnlineData
		? ResolveSessionsRestUrl(FGenericPlatformHttp::UrlEncode(Session->GetSessionIdStr()))
		: FString();

	if (RestUrl.IsEmpty())
	{
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), SessionName]()
		{
			if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnUpdateSessionCompleteDelegates(SessionName, true);
			}
		});
		return true;
	}

	FString BodyStr;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&BodyStr);
	FJsonSerializer::Serialize(SerializeSessionToJson(*Session), Writer);

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(RestUrl);
	Request->SetVerb(TEXT("PUT"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	AttachAuthHeader(Request, 0);
	Request->SetContentAsString(BodyStr);

	TWeakPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	Request->OnProcessRequestComplete().BindLambda([WeakThis, SessionName](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
		{
			const bool bOk = bConnected && Response.IsValid() && EHttpResponseCodes::IsOk(Response->GetResponseCode());
			Self->TriggerOnUpdateSessionCompleteDelegates(SessionName, bOk);
		}
	});
	Request->ProcessRequest();
	return true;
}

bool FOnlineSessionWasm::EndSession(FName SessionName)
{
	FNamedOnlineSession* Session = GetNamedSession(SessionName);
	if (!Session || Session->SessionState != EOnlineSessionState::InProgress)
	{
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), SessionName]()
		{
			if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnEndSessionCompleteDelegates(SessionName, false);
			}
		});
		return false;
	}

	Session->SessionState = EOnlineSessionState::Ending;
	const FString RestUrl = ResolveSessionsRestUrl(FGenericPlatformHttp::UrlEncode(Session->GetSessionIdStr()) + TEXT("/end"));
	if (RestUrl.IsEmpty())
	{
		Session->SessionState = EOnlineSessionState::Ended;
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), SessionName]()
		{
			if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnEndSessionCompleteDelegates(SessionName, true);
			}
		});
		return true;
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(RestUrl);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	AttachAuthHeader(Request, 0);
	Request->SetContentAsString(TEXT("{}"));

	TWeakPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	Request->OnProcessRequestComplete().BindLambda([WeakThis, SessionName](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
		{
			const bool bOk = bConnected && Response.IsValid() && EHttpResponseCodes::IsOk(Response->GetResponseCode());
			if (FNamedOnlineSession* S = Self->GetNamedSession(SessionName))
			{
				S->SessionState = EOnlineSessionState::Ended;
			}
			Self->TriggerOnEndSessionCompleteDelegates(SessionName, bOk);
		}
	});
	Request->ProcessRequest();
	return true;
}

bool FOnlineSessionWasm::DestroySession(FName SessionName, const FOnDestroySessionCompleteDelegate& CompletionDelegate)
{
	FNamedOnlineSession* Session = GetNamedSession(SessionName);
	if (!Session)
	{
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), SessionName, CompletionDelegate]()
		{
			CompletionDelegate.ExecuteIfBound(SessionName, false);
			if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnDestroySessionCompleteDelegates(SessionName, false);
			}
		});
		return false;
	}

	Session->SessionState = EOnlineSessionState::Destroying;
	const FString SessionIdStr = Session->GetSessionIdStr();
	const bool bWasHosting = Session->bHosting;

	if (ActiveSignalingSessionName == SessionName)
	{
		DisconnectSignalingChannel();
	}

	const FString RestUrl = ResolveSessionsRestUrl(
		FGenericPlatformHttp::UrlEncode(SessionIdStr) + (bWasHosting ? TEXT("") : TEXT("/leave")));
	RemoveNamedSession(SessionName);

	if (RestUrl.IsEmpty())
	{
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), SessionName, CompletionDelegate]()
		{
			CompletionDelegate.ExecuteIfBound(SessionName, true);
			if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnDestroySessionCompleteDelegates(SessionName, true);
			}
		});
		return true;
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(RestUrl);
	Request->SetVerb(bWasHosting ? TEXT("DELETE") : TEXT("POST"));
	AttachAuthHeader(Request, 0);

	TWeakPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	Request->OnProcessRequestComplete().BindLambda([WeakThis, SessionName, CompletionDelegate](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		const bool bOk = bConnected && Response.IsValid() && EHttpResponseCodes::IsOk(Response->GetResponseCode());
		CompletionDelegate.ExecuteIfBound(SessionName, bOk);
		if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
		{
			Self->TriggerOnDestroySessionCompleteDelegates(SessionName, bOk);
		}
	});
	Request->ProcessRequest();
	return true;
}

bool FOnlineSessionWasm::IsPlayerInSession(FName SessionName, const FUniqueNetId& UniqueId)
{
	return IsPlayerInSessionImpl(this, SessionName, UniqueId);
}

bool FOnlineSessionWasm::StartMatchmaking(const TArray<FUniqueNetIdRef>& LocalPlayers, FName SessionName, const FOnlineSessionSettings& NewSessionSettings, TSharedRef<FOnlineSessionSearch>& SearchSettings)
{
	if (LocalPlayers.IsEmpty() || bMatchmakingInProgress)
	{
		return false;
	}

	bMatchmakingInProgress = true;
	MatchmakingSessionName = SessionName;

	TWeakPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	const FUniqueNetIdWasmRef HostPlayer = FUniqueNetIdWasm::Create(LocalPlayers[0]->ToString());
	const FOnlineSessionSettings DesiredSettings = NewSessionSettings;

	FDelegateHandle TempHandle;
	TempHandle = OnFindSessionsCompleteDelegates.AddLambda(
		[WeakThis, SessionName, HostPlayer, DesiredSettings, SearchSettings, TempHandle](bool bWasSuccessful) mutable
		{
			TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
			if (!Self.IsValid())
			{
				return;
			}
			Self->OnFindSessionsCompleteDelegates.Remove(TempHandle);
			if (!Self->bMatchmakingInProgress)
			{
				return;
			}
			Self->bMatchmakingInProgress = false;

			if (bWasSuccessful && SearchSettings->SearchResults.Num() > 0)
			{
				const bool bJoined = Self->JoinSession(*HostPlayer, SessionName, SearchSettings->SearchResults[0]);
				Self->TriggerOnMatchmakingCompleteDelegates(SessionName, bJoined);
			}
			else
			{
				const bool bCreated = Self->CreateSession(*HostPlayer, SessionName, DesiredSettings);
				Self->TriggerOnMatchmakingCompleteDelegates(SessionName, bCreated);
			}
		});

	return FindSessions(*HostPlayer, SearchSettings);
}

bool FOnlineSessionWasm::CancelMatchmaking(int32 SearchingPlayerNum, FName SessionName)
{
	(void)SearchingPlayerNum;
	bMatchmakingInProgress = false;
	MatchmakingSessionName = NAME_None;
	CancelFindSessions();
	WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), SessionName]()
	{
		if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
		{
			Self->TriggerOnCancelMatchmakingCompleteDelegates(SessionName, true);
		}
	});
	return true;
}

bool FOnlineSessionWasm::CancelMatchmaking(const FUniqueNetId& SearchingPlayerId, FName SessionName)
{
	(void)SearchingPlayerId;
	return CancelMatchmaking(0, SessionName);
}

bool FOnlineSessionWasm::FindSessions(int32 SearchingPlayerNum, const TSharedRef<FOnlineSessionSearch>& SearchSettings)
{
	IOnlineIdentityPtr Identity = WasmSubsystem->GetIdentityInterface();
	FUniqueNetIdPtr SearcherId = Identity.IsValid() ? Identity->GetUniquePlayerId(SearchingPlayerNum) : nullptr;
	if (!SearcherId.IsValid())
	{
		SearcherId = FUniqueNetIdWasm::Create(FString::Printf(TEXT("searcher-%d"), SearchingPlayerNum));
	}
	return FindSessions(*SearcherId, SearchSettings);
}

bool FOnlineSessionWasm::FindSessions(const FUniqueNetId& SearchingPlayerId, const TSharedRef<FOnlineSessionSearch>& SearchSettings)
{
	(void)SearchingPlayerId;
	if (CurrentSessionSearch.IsValid() && CurrentSessionSearch->SearchState == EOnlineAsyncTaskState::InProgress)
	{
		return false;
	}

	CurrentSessionSearch = SearchSettings;
	SearchSettings->SearchResults.Empty();
	SearchSettings->SearchState = EOnlineAsyncTaskState::InProgress;

	const FString RestBase = ResolveSessionsRestUrl();
	if (RestBase.IsEmpty())
	{
		// Local fallback: surface any locally advertised sessions matching QuerySettings.
		{
			UE::TScopeLock Lock(SessionLock);
			for (const FNamedOnlineSession& Local : Sessions)
			{
				if (Local.SessionSettings.bShouldAdvertise && MatchesSearchQuery(Local, SearchSettings->QuerySettings))
				{
					FOnlineSessionSearchResult& Res = SearchSettings->SearchResults.AddDefaulted_GetRef();
					Res.Session = Local;
					Res.PingInMs = 1;
				}
			}
		}
		SearchSettings->SearchState = EOnlineAsyncTaskState::Done;
		CurrentSessionSearch.Reset();
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak()]()
		{
			if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnFindSessionsCompleteDelegates(true);
			}
		});
		return true;
	}

	FString QueryUrl = RestBase + FString::Printf(TEXT("?maxResults=%d&buildId=%d"),
		FMath::Clamp(SearchSettings->MaxSearchResults, 1, 200),
		GetBuildUniqueId());

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(QueryUrl);
	Request->SetVerb(TEXT("GET"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	AttachAuthHeader(Request, 0);
	ActiveSearchRequest = Request;

	TWeakPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	const FString DefaultSigUrl = WasmSubsystem->GetEndpointConfig().SignalingWebSocketUrl;
	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis, SearchSettings, DefaultSigUrl](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
		{
			TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
			if (!Self.IsValid())
			{
				return;
			}
			Self->ActiveSearchRequest.Reset();
			if (Self->CurrentSessionSearch == SearchSettings)
			{
				Self->CurrentSessionSearch.Reset();
			}

			if (!bConnected || !Response.IsValid() || !EHttpResponseCodes::IsOk(Response->GetResponseCode()))
			{
				SearchSettings->SearchState = EOnlineAsyncTaskState::Failed;
				Self->TriggerOnFindSessionsCompleteDelegates(false);
				return;
			}

			const FString Content = Response->GetContentAsString();
			TArray<TSharedPtr<FJsonValue>> SessionArray;
			TSharedPtr<FJsonObject> RootObj;
			if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Content), RootObj) && RootObj.IsValid())
			{
				const TArray<TSharedPtr<FJsonValue>>* Nested = nullptr;
				if (RootObj->TryGetArrayField(TEXT("sessions"), Nested) && Nested)
				{
					SessionArray = *Nested;
				}
			}
			else
			{
				FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Content), SessionArray);
			}

			for (const TSharedPtr<FJsonValue>& Val : SessionArray)
			{
				if (!Val.IsValid() || Val->Type != EJson::Object)
				{
					continue;
				}
				FOnlineSession ParsedSession;
				if (ParseSessionFromJson(Val->AsObject(), ParsedSession, DefaultSigUrl)
					&& MatchesSearchQuery(ParsedSession, SearchSettings->QuerySettings))
				{
					FOnlineSessionSearchResult& Entry = SearchSettings->SearchResults.AddDefaulted_GetRef();
					Entry.Session = MoveTemp(ParsedSession);
					int32 Ping = 25;
					Val->AsObject()->TryGetNumberField(TEXT("pingMs"), Ping);
					Entry.PingInMs = Ping;
					if (SearchSettings->MaxSearchResults > 0 && SearchSettings->SearchResults.Num() >= SearchSettings->MaxSearchResults)
					{
						break;
					}
				}
			}

			SearchSettings->SearchState = EOnlineAsyncTaskState::Done;
			Self->TriggerOnFindSessionsCompleteDelegates(true);
		});

	Request->ProcessRequest();
	return true;
}

bool FOnlineSessionWasm::FindSessionById(const FUniqueNetId& SearchingUserId, const FUniqueNetId& SessionId, const FUniqueNetId& FriendId, const FOnSingleSessionResultCompleteDelegate& CompletionDelegate)
{
	(void)SearchingUserId;
	(void)FriendId;

	const FString RestUrl = ResolveSessionsRestUrl(FGenericPlatformHttp::UrlEncode(SessionId.ToString()));
	if (RestUrl.IsEmpty())
	{
		FOnlineSessionSearchResult FoundResult;
		bool bFound = false;
		{
			UE::TScopeLock Lock(SessionLock);
			for (const FNamedOnlineSession& Local : Sessions)
			{
				if (Local.GetSessionIdStr() == SessionId.ToString())
				{
					FoundResult.Session = Local;
					FoundResult.PingInMs = 1;
					bFound = true;
					break;
				}
			}
		}
		WasmSubsystem->ExecuteNextTick([CompletionDelegate, bFound, FoundResult]()
		{
			CompletionDelegate.ExecuteIfBound(0, bFound, FoundResult);
		});
		return true;
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(RestUrl);
	Request->SetVerb(TEXT("GET"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	AttachAuthHeader(Request, 0);

	const FString DefaultSigUrl = WasmSubsystem->GetEndpointConfig().SignalingWebSocketUrl;
	Request->OnProcessRequestComplete().BindLambda(
		[CompletionDelegate, DefaultSigUrl](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
		{
			FOnlineSessionSearchResult Result;
			bool bOk = false;
			if (bConnected && Response.IsValid() && EHttpResponseCodes::IsOk(Response->GetResponseCode()))
			{
				TSharedPtr<FJsonObject> JsonObj;
				if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), JsonObj) && JsonObj.IsValid())
				{
					bOk = ParseSessionFromJson(JsonObj, Result.Session, DefaultSigUrl);
					Result.PingInMs = 25;
				}
			}
			CompletionDelegate.ExecuteIfBound(0, bOk, Result);
		});

	Request->ProcessRequest();
	return true;
}

bool FOnlineSessionWasm::CancelFindSessions()
{
	if (ActiveSearchRequest.IsValid())
	{
		ActiveSearchRequest->CancelRequest();
		ActiveSearchRequest.Reset();
	}
	if (CurrentSessionSearch.IsValid())
	{
		CurrentSessionSearch->SearchState = EOnlineAsyncTaskState::Failed;
		CurrentSessionSearch.Reset();
	}

	WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak()]()
	{
		if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
		{
			Self->TriggerOnCancelFindSessionsCompleteDelegates(true);
		}
	});
	return true;
}

bool FOnlineSessionWasm::PingSearchResults(const FOnlineSessionSearchResult& SearchResult)
{
	const bool bValid = SearchResult.IsSessionInfoValid();
	WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), bValid]()
	{
		if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
		{
			Self->TriggerOnPingSearchResultsCompleteDelegates(bValid);
		}
	});
	return bValid;
}

bool FOnlineSessionWasm::JoinSession(int32 LocalUserNum, FName SessionName, const FOnlineSessionSearchResult& DesiredSession)
{
	IOnlineIdentityPtr Identity = WasmSubsystem->GetIdentityInterface();
	FUniqueNetIdPtr JoinerId = Identity.IsValid() ? Identity->GetUniquePlayerId(LocalUserNum) : nullptr;
	if (!JoinerId.IsValid())
	{
		JoinerId = FUniqueNetIdWasm::Create(FString::Printf(TEXT("local-client-%d"), LocalUserNum));
	}
	return JoinSession(*JoinerId, SessionName, DesiredSession);
}

bool FOnlineSessionWasm::JoinSession(const FUniqueNetId& LocalUserId, FName SessionName, const FOnlineSessionSearchResult& DesiredSession)
{
	if (GetNamedSession(SessionName) != nullptr)
	{
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), SessionName]()
		{
			if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnJoinSessionCompleteDelegates(SessionName, EOnJoinSessionCompleteResult::AlreadyInSession);
			}
		});
		return false;
	}

	if (!DesiredSession.IsSessionInfoValid())
	{
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), SessionName]()
		{
			if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnJoinSessionCompleteDelegates(SessionName, EOnJoinSessionCompleteResult::SessionDoesNotExist);
			}
		});
		return false;
	}

	FNamedOnlineSession* Session = AddNamedSession(SessionName, DesiredSession.Session);
	check(Session);
	Session->bHosting = false;
	Session->HostingPlayerNum = 0;
	Session->LocalOwnerId = FUniqueNetIdWasm::Create(LocalUserId.ToString());
	Session->SessionState = EOnlineSessionState::Pending;
	Session->RegisteredPlayers.AddUnique(Session->LocalOwnerId.ToSharedRef());

	const FOnlineSessionInfoWasm* SourceInfo = static_cast<const FOnlineSessionInfoWasm*>(DesiredSession.Session.SessionInfo.Get());
	TSharedRef<FOnlineSessionInfoWasm> CopiedInfo = MakeShared<FOnlineSessionInfoWasm>(
		DesiredSession.GetSessionIdStr(),
		SourceInfo ? SourceInfo->ConnectAddress : (TEXT("webrtc://") + DesiredSession.GetSessionIdStr()),
		SourceInfo && !SourceInfo->SignalingUrl.IsEmpty() ? SourceInfo->SignalingUrl : WasmSubsystem->GetEndpointConfig().SignalingWebSocketUrl);
	if (SourceInfo && !SourceInfo->RoomId.IsEmpty())
	{
		CopiedInfo->RoomId = SourceInfo->RoomId;
	}
	Session->SessionInfo = CopiedInfo;

	const FString RestUrl = ResolveSessionsRestUrl(FGenericPlatformHttp::UrlEncode(CopiedInfo->SessionId->ToString()) + TEXT("/join"));
	const FString LocalPeerId = LocalUserId.ToString();

	if (RestUrl.IsEmpty())
	{
		ConnectSignalingChannel(SessionName, CopiedInfo->RoomId, CopiedInfo->SignalingUrl, LocalPeerId, false);
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), SessionName]()
		{
			if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnJoinSessionCompleteDelegates(SessionName, EOnJoinSessionCompleteResult::Success);
			}
		});
		return true;
	}

	TSharedRef<FJsonObject> JoinPayload = MakeShared<FJsonObject>();
	JoinPayload->SetStringField(TEXT("userId"), LocalPeerId);
	FString BodyStr;
	FJsonSerializer::Serialize(JoinPayload, TJsonWriterFactory<>::Create(&BodyStr));

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(RestUrl);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	AttachAuthHeader(Request, 0);
	Request->SetContentAsString(BodyStr);

	TWeakPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis, SessionName, LocalPeerId](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
		{
			TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			FNamedOnlineSession* NamedSession = Self->GetNamedSession(SessionName);
			if (!NamedSession)
			{
				Self->TriggerOnJoinSessionCompleteDelegates(SessionName, EOnJoinSessionCompleteResult::UnknownError);
				return;
			}

			const int32 Code = Response.IsValid() ? Response->GetResponseCode() : 0;
			if (!bConnected || !Response.IsValid() || !EHttpResponseCodes::IsOk(Code))
			{
				Self->RemoveNamedSession(SessionName);
				EOnJoinSessionCompleteResult::Type JoinErr = EOnJoinSessionCompleteResult::UnknownError;
				if (Code == 404) { JoinErr = EOnJoinSessionCompleteResult::SessionDoesNotExist; }
				else if (Code == 409) { JoinErr = EOnJoinSessionCompleteResult::SessionIsFull; }
				Self->TriggerOnJoinSessionCompleteDelegates(SessionName, JoinErr);
				return;
			}

			TSharedPtr<FJsonObject> RespObj;
			if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), RespObj) && RespObj.IsValid())
			{
				if (FOnlineSessionInfoWasm* Info = static_cast<FOnlineSessionInfoWasm*>(NamedSession->SessionInfo.Get()))
				{
					RespObj->TryGetStringField(TEXT("connectAddress"), Info->ConnectAddress);
					RespObj->TryGetStringField(TEXT("signalingUrl"), Info->SignalingUrl);
					RespObj->TryGetStringField(TEXT("roomId"), Info->RoomId);
				}
			}

			if (const FOnlineSessionInfoWasm* Info = static_cast<const FOnlineSessionInfoWasm*>(NamedSession->SessionInfo.Get()))
			{
				Self->ConnectSignalingChannel(SessionName, Info->RoomId, Info->SignalingUrl, LocalPeerId, false);
			}
			Self->TriggerOnJoinSessionCompleteDelegates(SessionName, EOnJoinSessionCompleteResult::Success);
		});

	Request->ProcessRequest();
	return true;
}

bool FOnlineSessionWasm::FindFriendSession(int32 LocalUserNum, const FUniqueNetId& Friend)
{
	const FString RestBase = ResolveSessionsRestUrl();
	if (RestBase.IsEmpty())
	{
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), LocalUserNum]()
		{
			if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				TArray<FOnlineSessionSearchResult> Empty;
				Self->TriggerOnFindFriendSessionCompleteDelegates(LocalUserNum, false, Empty);
			}
		});
		return false;
	}

	const FString Url = RestBase + TEXT("?friendId=") + FGenericPlatformHttp::UrlEncode(Friend.ToString());
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(Url);
	Request->SetVerb(TEXT("GET"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	AttachAuthHeader(Request, LocalUserNum);

	TWeakPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	const FString DefaultSigUrl = WasmSubsystem->GetEndpointConfig().SignalingWebSocketUrl;
	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis, LocalUserNum, DefaultSigUrl](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
		{
			TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			TArray<FOnlineSessionSearchResult> Results;
			bool bOk = false;
			if (bConnected && Response.IsValid() && EHttpResponseCodes::IsOk(Response->GetResponseCode()))
			{
				TSharedPtr<FJsonObject> RootObj;
				if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), RootObj) && RootObj.IsValid())
				{
					const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
					if (RootObj->TryGetArrayField(TEXT("sessions"), Arr) && Arr)
					{
						for (const TSharedPtr<FJsonValue>& Val : *Arr)
						{
							FOnlineSession Parsed;
							if (Val.IsValid() && Val->Type == EJson::Object && ParseSessionFromJson(Val->AsObject(), Parsed, DefaultSigUrl))
							{
								FOnlineSessionSearchResult& Entry = Results.AddDefaulted_GetRef();
								Entry.Session = MoveTemp(Parsed);
								Entry.PingInMs = 25;
							}
						}
					}
					else
					{
						FOnlineSession SingleParsed;
						if (ParseSessionFromJson(RootObj, SingleParsed, DefaultSigUrl))
						{
							FOnlineSessionSearchResult& Entry = Results.AddDefaulted_GetRef();
							Entry.Session = MoveTemp(SingleParsed);
							Entry.PingInMs = 25;
						}
					}
					bOk = Results.Num() > 0;
				}
			}
			Self->TriggerOnFindFriendSessionCompleteDelegates(LocalUserNum, bOk, Results);
		});
	Request->ProcessRequest();
	return true;
}

bool FOnlineSessionWasm::FindFriendSession(const FUniqueNetId& LocalUserId, const FUniqueNetId& Friend)
{
	(void)LocalUserId;
	return FindFriendSession(0, Friend);
}

bool FOnlineSessionWasm::FindFriendSession(const FUniqueNetId& LocalUserId, const TArray<FUniqueNetIdRef>& FriendList)
{
	(void)LocalUserId;
	if (FriendList.IsEmpty())
	{
		return false;
	}
	return FindFriendSession(0, *FriendList[0]);
}

bool FOnlineSessionWasm::SendSessionInviteToFriend(int32 LocalUserNum, FName SessionName, const FUniqueNetId& Friend)
{
	TArray<FUniqueNetIdRef> Friends;
	Friends.Add(FUniqueNetIdWasm::Create(Friend.ToString()));
	return SendSessionInviteToFriends(LocalUserNum, SessionName, Friends);
}

bool FOnlineSessionWasm::SendSessionInviteToFriend(const FUniqueNetId& LocalUserId, FName SessionName, const FUniqueNetId& Friend)
{
	TArray<FUniqueNetIdRef> Friends;
	Friends.Add(FUniqueNetIdWasm::Create(Friend.ToString()));
	return SendSessionInviteToFriends(LocalUserId, SessionName, Friends);
}

bool FOnlineSessionWasm::SendSessionInviteToFriends(int32 LocalUserNum, FName SessionName, const TArray<FUniqueNetIdRef>& Friends)
{
	IOnlineIdentityPtr Identity = WasmSubsystem->GetIdentityInterface();
	FUniqueNetIdPtr SenderId = Identity.IsValid() ? Identity->GetUniquePlayerId(LocalUserNum) : nullptr;
	if (!SenderId.IsValid())
	{
		SenderId = FUniqueNetIdWasm::Create(TEXT("local-inviter"));
	}
	return SendSessionInviteToFriends(*SenderId, SessionName, Friends);
}

bool FOnlineSessionWasm::SendSessionInviteToFriends(const FUniqueNetId& LocalUserId, FName SessionName, const TArray<FUniqueNetIdRef>& Friends)
{
	FNamedOnlineSession* Session = GetNamedSession(SessionName);
	if (!Session || Friends.IsEmpty())
	{
		return false;
	}

	for (const FUniqueNetIdRef& Friend : Friends)
	{
		TSharedRef<FJsonObject> Msg = MakeShared<FJsonObject>();
		Msg->SetStringField(TEXT("type"), TEXT("invite"));
		Msg->SetStringField(TEXT("room"), Session->GetSessionIdStr());
		Msg->SetStringField(TEXT("fromPeer"), LocalUserId.ToString());
		Msg->SetStringField(TEXT("toPeer"), Friend->ToString());
		Msg->SetObjectField(TEXT("session"), SerializeSessionToJson(*Session));

		FString Payload;
		FJsonSerializer::Serialize(Msg, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Payload));
		SendSignalingMessage(Payload);
	}
	return true;
}

bool FOnlineSessionWasm::GetResolvedConnectString(FName SessionName, FString& ConnectInfo, FName PortType)
{
	(void)PortType;
	FNamedOnlineSession* Session = GetNamedSession(SessionName);
	if (!Session || !Session->SessionInfo.IsValid())
	{
		return false;
	}
	const FOnlineSessionInfoWasm* Info = static_cast<const FOnlineSessionInfoWasm*>(Session->SessionInfo.Get());
	if (!Info || Info->ConnectAddress.IsEmpty())
	{
		return false;
	}
	ConnectInfo = Info->ConnectAddress;
	return true;
}

bool FOnlineSessionWasm::GetResolvedConnectString(const FOnlineSessionSearchResult& SearchResult, FName PortType, FString& ConnectInfo)
{
	(void)PortType;
	if (!SearchResult.IsSessionInfoValid())
	{
		return false;
	}
	const FOnlineSessionInfoWasm* Info = static_cast<const FOnlineSessionInfoWasm*>(SearchResult.Session.SessionInfo.Get());
	if (!Info || Info->ConnectAddress.IsEmpty())
	{
		return false;
	}
	ConnectInfo = Info->ConnectAddress;
	return true;
}

FOnlineSessionSettings* FOnlineSessionWasm::GetSessionSettings(FName SessionName)
{
	FNamedOnlineSession* Session = GetNamedSession(SessionName);
	return Session ? &Session->SessionSettings : nullptr;
}

FString FOnlineSessionWasm::GetVoiceChatRoomName(int32 LocalUserNum, const FName& SessionName)
{
	(void)LocalUserNum;
	FNamedOnlineSession* Session = GetNamedSession(SessionName);
	if (!Session || !Session->SessionSettings.bUseLobbiesVoiceChatIfAvailable)
	{
		return FString();
	}
	if (const FOnlineSessionInfoWasm* Info = static_cast<const FOnlineSessionInfoWasm*>(Session->SessionInfo.Get()))
	{
		return Info->RoomId.IsEmpty() ? Session->GetSessionIdStr() : Info->RoomId;
	}
	return Session->GetSessionIdStr();
}

bool FOnlineSessionWasm::RegisterPlayer(FName SessionName, const FUniqueNetId& PlayerId, bool bWasInvited)
{
	TArray<FUniqueNetIdRef> Players;
	Players.Add(FUniqueNetIdWasm::Create(PlayerId.ToString()));
	return RegisterPlayers(SessionName, Players, bWasInvited);
}

bool FOnlineSessionWasm::RegisterPlayers(FName SessionName, const TArray<FUniqueNetIdRef>& Players, bool bWasInvited)
{
	(void)bWasInvited;
	FNamedOnlineSession* Session = GetNamedSession(SessionName);
	if (!Session)
	{
		TriggerOnRegisterPlayersCompleteDelegates(SessionName, Players, false);
		return false;
	}

	TArray<FUniqueNetIdRef> Registered;
	for (const FUniqueNetIdRef& Player : Players)
	{
		FUniqueNetIdWasmRef TypedId = FUniqueNetIdWasm::Create(Player->ToString());
		if (!Session->RegisteredPlayers.Contains(TypedId))
		{
			Session->RegisteredPlayers.Add(TypedId);
			if (Session->NumOpenPublicConnections > 0)
			{
				--Session->NumOpenPublicConnections;
			}
		}
		Registered.Add(TypedId);
	}

	TriggerOnRegisterPlayersCompleteDelegates(SessionName, Registered, true);
	return true;
}

bool FOnlineSessionWasm::UnregisterPlayer(FName SessionName, const FUniqueNetId& PlayerId)
{
	TArray<FUniqueNetIdRef> Players;
	Players.Add(FUniqueNetIdWasm::Create(PlayerId.ToString()));
	return UnregisterPlayers(SessionName, Players);
}

bool FOnlineSessionWasm::UnregisterPlayers(FName SessionName, const TArray<FUniqueNetIdRef>& Players)
{
	FNamedOnlineSession* Session = GetNamedSession(SessionName);
	if (!Session)
	{
		TriggerOnUnregisterPlayersCompleteDelegates(SessionName, Players, false);
		return false;
	}

	TArray<FUniqueNetIdRef> Unregistered;
	for (const FUniqueNetIdRef& Player : Players)
	{
		const int32 Removed = Session->RegisteredPlayers.RemoveAll([&Player](const FUniqueNetIdRef& Candidate)
		{
			return *Candidate == *Player;
		});
		if (Removed > 0)
		{
			Session->NumOpenPublicConnections = FMath::Min(
				Session->SessionSettings.NumPublicConnections,
				Session->NumOpenPublicConnections + Removed);
			Unregistered.Add(FUniqueNetIdWasm::Create(Player->ToString()));
		}
	}

	TriggerOnUnregisterPlayersCompleteDelegates(SessionName, Unregistered, true);
	return true;
}

void FOnlineSessionWasm::RegisterLocalPlayer(const FUniqueNetId& PlayerId, FName SessionName, const FOnRegisterLocalPlayerCompleteDelegate& Delegate)
{
	const bool bOk = RegisterPlayer(SessionName, PlayerId, false);
	Delegate.ExecuteIfBound(PlayerId, bOk ? EOnJoinSessionCompleteResult::Success : EOnJoinSessionCompleteResult::UnknownError);
}

void FOnlineSessionWasm::UnregisterLocalPlayer(const FUniqueNetId& PlayerId, FName SessionName, const FOnUnregisterLocalPlayerCompleteDelegate& Delegate)
{
	const bool bOk = UnregisterPlayer(SessionName, PlayerId);
	Delegate.ExecuteIfBound(PlayerId, bOk);
}

int32 FOnlineSessionWasm::GetNumSessions()
{
	UE::TScopeLock Lock(SessionLock);
	return Sessions.Num();
}

void FOnlineSessionWasm::DumpSessionState()
{
	UE::TScopeLock Lock(SessionLock);
	for (const FNamedOnlineSession& Session : Sessions)
	{
		DumpNamedSession(&Session);
	}
}

void FOnlineSessionWasm::ConnectSignalingChannel(FName SessionName, const FString& RoomId, const FString& ExplicitWsUrl, const FString& LocalPeerId, bool bIsHost)
{
	DisconnectSignalingChannel();

#if WITH_WEBSOCKETS
	const FOnlineWasmEndpointConfig& Config = WasmSubsystem->GetEndpointConfig();
	const FString RawWs = ExplicitWsUrl.IsEmpty() ? Config.SignalingWebSocketUrl : ExplicitWsUrl;
	const FString ResolvedWsUrl = Config.ResolveWebSocketUrl(RawWs);
	if (ResolvedWsUrl.IsEmpty() || RoomId.IsEmpty())
	{
		return;
	}

	ActiveSignalingSessionName = SessionName;
	ActiveSignalingRoomId = RoomId;
	ActiveLocalPeerId = LocalPeerId;
	bActiveSignalingIsHost = bIsHost;

	TMap<FString, FString> Headers;
	const FString Token = WasmSubsystem->GetBearerAccessToken(0);
	if (!Token.IsEmpty())
	{
		Headers.Add(TEXT("Authorization"), TEXT("Bearer ") + Token);
	}

	TSharedRef<IWebSocket> Socket = FWebSocketsModule::Get().CreateWebSocket(ResolvedWsUrl, TEXT("ue-wasm-signaling"), Headers);
	SignalingSocket = Socket;
	wasm_auth_signaling_set_active(1);

	TWeakPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	Socket->OnConnected().AddLambda([WeakThis]()
	{
		TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
		if (!Self.IsValid() || !Self->SignalingSocket.IsValid())
		{
			return;
		}

		// Announce room membership (and WebRTC P2P listen-server host registration when hosting).
		{
			TSharedRef<FJsonObject> JoinMsg = MakeShared<FJsonObject>();
			JoinMsg->SetStringField(TEXT("type"), TEXT("join"));
			JoinMsg->SetStringField(TEXT("room"), Self->ActiveSignalingRoomId);
			JoinMsg->SetStringField(TEXT("fromPeer"), Self->ActiveLocalPeerId);
			JoinMsg->SetStringField(TEXT("role"), Self->bActiveSignalingIsHost ? TEXT("host") : TEXT("client"));
			FString JoinStr;
			FJsonSerializer::Serialize(JoinMsg, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&JoinStr));
			Self->SignalingSocket->Send(JoinStr);
		}
		if (Self->bActiveSignalingIsHost)
		{
			TSharedRef<FJsonObject> HostMsg = MakeShared<FJsonObject>();
			HostMsg->SetStringField(TEXT("type"), TEXT("host-register"));
			HostMsg->SetStringField(TEXT("roomId"), Self->ActiveSignalingRoomId);
			HostMsg->SetStringField(TEXT("room"), Self->ActiveSignalingRoomId);
			HostMsg->SetStringField(TEXT("fromPeer"), Self->ActiveLocalPeerId);
			FString HostStr;
			FJsonSerializer::Serialize(HostMsg, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&HostStr));
			Self->SignalingSocket->Send(HostStr);
		}

		for (const FString& Queued : Self->PendingSignalingOutbox)
		{
			Self->SignalingSocket->Send(Queued);
		}
		Self->PendingSignalingOutbox.Reset();
	});

	Socket->OnMessage().AddLambda([WeakThis](const FString& MessageString)
	{
		if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
		{
			Self->HandleInboundSignalingMessage(MessageString);
		}
	});

	Socket->OnConnectionError().AddLambda([WeakThis](const FString& Error)
	{
		UE_LOG_ONLINE_SESSION(Warning, TEXT("Wasm session signaling WebSocket error: %s"), *Error);
		if (TSharedPtr<FOnlineSessionWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
		{
			Self->TriggerOnSessionFailureDelegates(*FUniqueNetIdWasm::EmptyId(), ESessionFailure::ServiceConnectionLost);
		}
	});

	Socket->Connect();
#else
	(void)SessionName;
	(void)RoomId;
	(void)ExplicitWsUrl;
	(void)LocalPeerId;
	(void)bIsHost;
#endif
}

void FOnlineSessionWasm::DisconnectSignalingChannel()
{
	wasm_auth_signaling_set_active(0);
	PendingSignalingOutbox.Reset();

	if (SignalingSocket.IsValid())
	{
		if (SignalingSocket->IsConnected() && !ActiveSignalingRoomId.IsEmpty())
		{
			TSharedRef<FJsonObject> LeaveMsg = MakeShared<FJsonObject>();
			LeaveMsg->SetStringField(TEXT("type"), TEXT("leave"));
			LeaveMsg->SetStringField(TEXT("room"), ActiveSignalingRoomId);
			LeaveMsg->SetStringField(TEXT("fromPeer"), ActiveLocalPeerId);
			FString LeaveStr;
			FJsonSerializer::Serialize(LeaveMsg, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&LeaveStr));
			SignalingSocket->Send(LeaveStr);
		}
		SignalingSocket->Close();
		SignalingSocket.Reset();
	}

	ActiveSignalingSessionName = NAME_None;
	ActiveSignalingRoomId.Empty();
	ActiveLocalPeerId.Empty();
	bActiveSignalingIsHost = false;
}

bool FOnlineSessionWasm::SendSignalingMessage(const FString& JsonPayload)
{
	if (JsonPayload.IsEmpty() || !SignalingSocket.IsValid())
	{
		return false;
	}
	if (SignalingSocket->IsConnected())
	{
		SignalingSocket->Send(JsonPayload);
		return true;
	}
	if (PendingSignalingOutbox.Num() < 128)
	{
		PendingSignalingOutbox.Add(JsonPayload);
		return true;
	}
	return false;
}

void FOnlineSessionWasm::HandleInboundSignalingMessage(const FString& MessageString)
{
	TSharedPtr<FJsonObject> MsgObj;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(MessageString), MsgObj) || !MsgObj.IsValid())
	{
		return;
	}

	FString Type;
	MsgObj->TryGetStringField(TEXT("type"), Type);
	if (Type.IsEmpty())
	{
		return;
	}

	// Relay WebRTC SDP/ICE and room roster frames to both C++ listeners and JS Module['wasmSessionSignaling'].
	if (Type == TEXT("offer") || Type == TEXT("answer") || Type == TEXT("candidate")
		|| Type == TEXT("roster") || Type == TEXT("host-register")
		|| Type == TEXT("join") || Type == TEXT("leave"))
	{
		OnSignalingMessageReceivedDelegate.Broadcast(MessageString);
		wasm_auth_signaling_deliver_to_js(TCHAR_TO_UTF8(*MessageString));
	}

	const FName SessionName = ActiveSignalingSessionName;
	if (Type == TEXT("participant_joined") || Type == TEXT("join"))
	{
		FString PeerId;
		if ((MsgObj->TryGetStringField(TEXT("userId"), PeerId) || MsgObj->TryGetStringField(TEXT("fromPeer"), PeerId))
			&& !PeerId.IsEmpty() && PeerId != ActiveLocalPeerId && SessionName != NAME_None)
		{
			FUniqueNetIdWasmRef PeerNetId = FUniqueNetIdWasm::Create(PeerId);
			RegisterPlayer(SessionName, *PeerNetId, false);
			TriggerOnSessionParticipantJoinedDelegates(SessionName, *PeerNetId);
		}
	}
	else if (Type == TEXT("participant_left") || Type == TEXT("leave"))
	{
		FString PeerId;
		if ((MsgObj->TryGetStringField(TEXT("userId"), PeerId) || MsgObj->TryGetStringField(TEXT("fromPeer"), PeerId))
			&& !PeerId.IsEmpty() && PeerId != ActiveLocalPeerId && SessionName != NAME_None)
		{
			FUniqueNetIdWasmRef PeerNetId = FUniqueNetIdWasm::Create(PeerId);
			UnregisterPlayer(SessionName, *PeerNetId);
			TriggerOnSessionParticipantLeftDelegates(SessionName, *PeerNetId, EOnSessionParticipantLeftReason::Left);
		}
	}
	else if (Type == TEXT("session_updated") && SessionName != NAME_None)
	{
		const TSharedPtr<FJsonObject>* SessionObj = nullptr;
		if (MsgObj->TryGetObjectField(TEXT("session"), SessionObj) && SessionObj && SessionObj->IsValid())
		{
			FOnlineSession Updated;
			if (ParseSessionFromJson(*SessionObj, Updated, WasmSubsystem->GetEndpointConfig().SignalingWebSocketUrl))
			{
				if (FNamedOnlineSession* Named = GetNamedSession(SessionName))
				{
					Named->SessionSettings = Updated.SessionSettings;
					TriggerOnSessionSettingsUpdatedDelegates(SessionName, Named->SessionSettings);
				}
			}
		}
	}
	else if (Type == TEXT("invite"))
	{
		FString FromPeer, ToPeer;
		MsgObj->TryGetStringField(TEXT("fromPeer"), FromPeer);
		MsgObj->TryGetStringField(TEXT("toPeer"), ToPeer);
		const TSharedPtr<FJsonObject>* SessionObj = nullptr;
		if (!FromPeer.IsEmpty() && (ToPeer.IsEmpty() || ToPeer == ActiveLocalPeerId)
			&& MsgObj->TryGetObjectField(TEXT("session"), SessionObj) && SessionObj && SessionObj->IsValid())
		{
			FOnlineSessionSearchResult InviteResult;
			if (ParseSessionFromJson(*SessionObj, InviteResult.Session, WasmSubsystem->GetEndpointConfig().SignalingWebSocketUrl))
			{
				InviteResult.PingInMs = 20;
				FUniqueNetIdWasmRef LocalNetId = FUniqueNetIdWasm::Create(ActiveLocalPeerId.IsEmpty() ? TEXT("local") : ActiveLocalPeerId);
				FUniqueNetIdWasmRef FromNetId = FUniqueNetIdWasm::Create(FromPeer);
				TriggerOnSessionInviteReceivedDelegates(*LocalNetId, *FromNetId, WasmSubsystem->GetAppId(), InviteResult);
			}
		}
	}
	else if (Type == TEXT("session_closed") && SessionName != NAME_None)
	{
		TriggerOnDestroySessionRequestedDelegates(0, SessionName);
	}
}

void FOnlineSessionWasm::Tick(float DeltaTime)
{
	(void)DeltaTime;

	// Drain outbound WebRTC SDP/ICE messages queued from JS Module['wasmSessionSignaling'] only while connected.
	if (SignalingSocket.IsValid() && SignalingSocket->IsConnected())
	{
		char OutboundBuf[16384] = {};
		int32 Drained = 0;
		while (Drained < 32 && wasm_auth_signaling_poll_from_js(OutboundBuf, sizeof(OutboundBuf)) > 0)
		{
			SignalingSocket->Send(UTF8_TO_TCHAR(OutboundBuf));
			++Drained;
		}
	}
}
