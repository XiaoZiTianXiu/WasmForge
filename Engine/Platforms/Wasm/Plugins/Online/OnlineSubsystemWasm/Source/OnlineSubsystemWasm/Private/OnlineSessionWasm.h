// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "Misc/TransactionallySafeCriticalSection.h"
#include "OnlineSessionSettings.h"
#include "OnlineSubsystemWasmTypes.h"

class FOnlineSubsystemWasm;
class IHttpRequest;
class IWebSocket;
class FJsonObject;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnWasmSignalingMessageReceived, const FString& /*JsonPayload*/);

/**
 * HTTPS REST (/v1/sessions) lobby CRUD + WebSocket presence & WebRTC SDP/ICE signaling relay
 * interoperable with WasmWebRTCNet and browser voice chat.
 */
class ONLINESUBSYSTEMWASM_API FOnlineSessionWasm : public IOnlineSession, public TSharedFromThis<FOnlineSessionWasm, ESPMode::ThreadSafe>
{
protected:
	// IOnlineSession protected
	virtual FNamedOnlineSession* AddNamedSession(FName SessionName, const FOnlineSessionSettings& SessionSettings) override;
	virtual FNamedOnlineSession* AddNamedSession(FName SessionName, const FOnlineSession& Session) override;

public:
	explicit FOnlineSessionWasm(FOnlineSubsystemWasm* InSubsystem);
	virtual ~FOnlineSessionWasm();

	void Tick(float DeltaTime);
	void Shutdown();

	/** Sends a WebRTC SDP/ICE or room signaling JSON payload over the active session WebSocket. */
	bool SendSignalingMessage(const FString& JsonPayload);
	FOnWasmSignalingMessageReceived& OnSignalingMessageReceived() { return OnSignalingMessageReceivedDelegate; }

	// IOnlineSession
	virtual FUniqueNetIdPtr CreateSessionIdFromString(const FString& SessionIdStr) override;
	virtual FNamedOnlineSession* GetNamedSession(FName SessionName) override;
	virtual void RemoveNamedSession(FName SessionName) override;
	virtual bool HasPresenceSession() override;
	virtual EOnlineSessionState::Type GetSessionState(FName SessionName) const override;

	virtual bool CreateSession(int32 HostingPlayerNum, FName SessionName, const FOnlineSessionSettings& NewSessionSettings) override;
	virtual bool CreateSession(const FUniqueNetId& HostingPlayerId, FName SessionName, const FOnlineSessionSettings& NewSessionSettings) override;
	virtual bool StartSession(FName SessionName) override;
	virtual bool UpdateSession(FName SessionName, FOnlineSessionSettings& UpdatedSessionSettings, bool bShouldRefreshOnlineData = true) override;
	virtual bool EndSession(FName SessionName) override;
	virtual bool DestroySession(FName SessionName, const FOnDestroySessionCompleteDelegate& CompletionDelegate = FOnDestroySessionCompleteDelegate()) override;
	virtual bool IsPlayerInSession(FName SessionName, const FUniqueNetId& UniqueId) override;

	virtual bool StartMatchmaking(const TArray<FUniqueNetIdRef>& LocalPlayers, FName SessionName, const FOnlineSessionSettings& NewSessionSettings, TSharedRef<FOnlineSessionSearch>& SearchSettings) override;
	virtual bool CancelMatchmaking(int32 SearchingPlayerNum, FName SessionName) override;
	virtual bool CancelMatchmaking(const FUniqueNetId& SearchingPlayerId, FName SessionName) override;

	virtual bool FindSessions(int32 SearchingPlayerNum, const TSharedRef<FOnlineSessionSearch>& SearchSettings) override;
	virtual bool FindSessions(const FUniqueNetId& SearchingPlayerId, const TSharedRef<FOnlineSessionSearch>& SearchSettings) override;
	virtual bool FindSessionById(const FUniqueNetId& SearchingUserId, const FUniqueNetId& SessionId, const FUniqueNetId& FriendId, const FOnSingleSessionResultCompleteDelegate& CompletionDelegate) override;
	virtual bool CancelFindSessions() override;
	virtual bool PingSearchResults(const FOnlineSessionSearchResult& SearchResult) override;

	virtual bool JoinSession(int32 LocalUserNum, FName SessionName, const FOnlineSessionSearchResult& DesiredSession) override;
	virtual bool JoinSession(const FUniqueNetId& LocalUserId, FName SessionName, const FOnlineSessionSearchResult& DesiredSession) override;

	virtual bool FindFriendSession(int32 LocalUserNum, const FUniqueNetId& Friend) override;
	virtual bool FindFriendSession(const FUniqueNetId& LocalUserId, const FUniqueNetId& Friend) override;
	virtual bool FindFriendSession(const FUniqueNetId& LocalUserId, const TArray<FUniqueNetIdRef>& FriendList) override;

	virtual bool SendSessionInviteToFriend(int32 LocalUserNum, FName SessionName, const FUniqueNetId& Friend) override;
	virtual bool SendSessionInviteToFriend(const FUniqueNetId& LocalUserId, FName SessionName, const FUniqueNetId& Friend) override;
	virtual bool SendSessionInviteToFriends(int32 LocalUserNum, FName SessionName, const TArray<FUniqueNetIdRef>& Friends) override;
	virtual bool SendSessionInviteToFriends(const FUniqueNetId& LocalUserId, FName SessionName, const TArray<FUniqueNetIdRef>& Friends) override;

	virtual bool GetResolvedConnectString(FName SessionName, FString& ConnectInfo, FName PortType = NAME_GamePort) override;
	virtual bool GetResolvedConnectString(const class FOnlineSessionSearchResult& SearchResult, FName PortType, FString& ConnectInfo) override;
	virtual FOnlineSessionSettings* GetSessionSettings(FName SessionName) override;
	virtual FString GetVoiceChatRoomName(int32 LocalUserNum, const FName& SessionName) override;

	virtual bool RegisterPlayer(FName SessionName, const FUniqueNetId& PlayerId, bool bWasInvited) override;
	virtual bool RegisterPlayers(FName SessionName, const TArray<FUniqueNetIdRef>& Players, bool bWasInvited = false) override;
	virtual bool UnregisterPlayer(FName SessionName, const FUniqueNetId& PlayerId) override;
	virtual bool UnregisterPlayers(FName SessionName, const TArray<FUniqueNetIdRef>& Players) override;
	virtual void RegisterLocalPlayer(const FUniqueNetId& PlayerId, FName SessionName, const FOnRegisterLocalPlayerCompleteDelegate& Delegate) override;
	virtual void UnregisterLocalPlayer(const FUniqueNetId& PlayerId, FName SessionName, const FOnUnregisterLocalPlayerCompleteDelegate& Delegate) override;

	virtual int32 GetNumSessions() override;
	virtual void DumpSessionState() override;

private:
	FOnlineSessionWasm() = delete;

	FString ResolveSessionsRestUrl(const FString& SubPath = FString()) const;
	void AttachAuthHeader(const TSharedRef<IHttpRequest, ESPMode::ThreadSafe>& Request, int32 LocalUserNum = 0) const;
	static TSharedRef<FJsonObject> SerializeSessionToJson(const FNamedOnlineSession& Session);
	static bool ParseSessionFromJson(const TSharedPtr<FJsonObject>& JsonObj, FOnlineSession& OutSession, const FString& FallbackSignalingUrl);
	static bool MatchesSearchQuery(const FOnlineSession& Candidate, const FOnlineSearchSettings& Query);

	void ConnectSignalingChannel(FName SessionName, const FString& RoomId, const FString& ExplicitWsUrl, const FString& LocalPeerId, bool bIsHost);
	void DisconnectSignalingChannel();
	void HandleInboundSignalingMessage(const FString& MessageString);

	FOnlineSubsystemWasm* WasmSubsystem;
	mutable FTransactionallySafeCriticalSection SessionLock;
	TArray<FNamedOnlineSession> Sessions;

	TSharedPtr<FOnlineSessionSearch> CurrentSessionSearch;
	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> ActiveSearchRequest;
	bool bMatchmakingInProgress = false;
	FName MatchmakingSessionName = NAME_None;

	TSharedPtr<IWebSocket> SignalingSocket;
	FName ActiveSignalingSessionName = NAME_None;
	FString ActiveSignalingRoomId;
	FString ActiveLocalPeerId;
	bool bActiveSignalingIsHost = false;
	TArray<FString> PendingSignalingOutbox;

	FOnWasmSignalingMessageReceived OnSignalingMessageReceivedDelegate;
};
