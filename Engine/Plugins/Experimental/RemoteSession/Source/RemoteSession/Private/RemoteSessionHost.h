// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RemoteSessionRole.h"

struct FRemoteSessionChannelInfo;

class IBackChannelSocketConnection;
class FRecordingMessageHandler;
class FFrameGrabber;
class IImageWrapper;
class FRemoteSessionInputChannel;

namespace UE::PixelStreaming2Servers
{
	class IServer;
}


// In editor builds, the peer's IP receives a PixelStreaming Origin-filter bypass after a compatible modern
// handshake advertises PixelStreaming support, before the host hello is sent to avoid a signalling race.
// This is compatibility negotiation, not authentication: other processes at that IP share the bypass.
// The bypass is revoked when the RemoteSession connection closes or is detected as dropped.

class FRemoteSessionHost : public FRemoteSessionRole, public TSharedFromThis<FRemoteSessionHost>
{
public:

	FRemoteSessionHost(TArray<FRemoteSessionChannelInfo> SupportedChannels);
	~FRemoteSessionHost();	

	bool StartListening(const uint16 Port);

	void SetScreenSharing(const bool bEnabled);

	virtual void Tick(float DeltaTime) override;

protected:

	/* Closes all connections. Called by public Close() function which first send a graceful goodbye */
	virtual void	CloseConnections() override;

	virtual bool 	ProcessStateChange(const ConnectionState NewState, const ConnectionState OldState) override;

	virtual void 	BindEndpoints(TBackChannelSharedPtr<IBackChannelConnection> InConnection) override;

	void			SendChannelListToConnection();
	
	bool			ProcessIncomingConnection(TSharedRef<IBackChannelSocketConnection> NewConnection);

	void			OnReceiveHello(IBackChannelPacket& Message);
	virtual void	AppendExtraInfoToBackChannelPacket(TBackChannelSharedPtr<IBackChannelPacket> Packet) override;
	virtual void	AppendExtraHelloV2Pairs(IBackChannelPacket& Packet) override;

	/* Adds the connected peer's address to the PixelStreaming Origin filtering bypass list. */
	void			AllowPixelStreamingClient();

	/* Clears any address added by AllowPixelStreamingClient. */
	void			RevokePixelStreamingClient();

	/* Stands up a signalling server and starts the default streamer, for hosts launched from -game clients. */
	void			StartStandalonePixelStreaming();

	/* Stops the streamer and signalling server started by StartStandalonePixelStreaming. */
	void			StopStandalonePixelStreaming();

	/* False when no signalling server will serve the client, such as when the standalone launch failed,
	   so the client falls back to MJPEG instead of negotiating PixelStreaming. */
	bool			IsPixelStreamingServerAvailable() const;

	/* Player endpoint port to advertise to the client, from whichever side owns the signalling server.
	   Returns 0 when this build cannot host PixelStreaming, so there is nothing to advertise. */
	int32			GetPixelStreamingViewerPort() const;

	TSharedPtr<IBackChannelSocketConnection> Listener;

	/** Saved information about the editor and viewport we possessed, so we can restore it after exiting VR mode */
	float SavedEditorDragTriggerDistance;

	/** Host's TCP port */
	uint16 HostTCPPort;

	/** True if the host TCP socket is connected*/
	bool IsListenerConnected;

	/** Address added to the signalling server's bypass list, kept so teardown can drop the same value */
	FString AllowedPixelStreamingClientIP;

	/** Signalling server this host launched itself; only valid when no editor module supplied one */
	TSharedPtr<UE::PixelStreaming2Servers::IServer> OwnedSignallingServer;
};
