// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RemoteSessionHost.h"
#include "BackChannel/IBackChannelPacket.h"
#include "BackChannel/Transport/IBackChannelTransport.h"
#include "BackChannel/Protocol/OSC/BackChannelOSCConnection.h"
#include "Framework/Application/SlateApplication.h"
#include "BackChannel/Transport/IBackChannelSocketConnection.h"
#include "HAL/PlatformApplicationMisc.h"
#include "RemoteSessionModule.h"
#include "Trace/Trace.inl"
#include "Engine/Engine.h"
#include "IPAddress.h"
#include "SocketSubsystem.h"
#include "Sockets.h"

#define ENABLE_PIXEL_STREAMING_2 1

#if defined(MISSING_LIBEPICRTC) && WITH_EDITOR
// libpicrtc is necessary for editor connections
#undef WITH_EDITOR
#define WITH_EDITOR 0
#endif

#if ENABLE_PIXEL_STREAMING_2
#if WITH_EDITOR
#include "IPixelStreaming2Module.h"
#include "IPixelStreaming2EditorModule.h"
#include "IPixelStreaming2Streamer.h"
#include "PixelStreaming2PluginSettings.h"
#include "PixelStreaming2Servers.h"
#endif //WITH_EDITOR

#else //ENABLE_PIXEL_STREAMING_2

#if WITH_EDITOR
#include "IPixelStreamingModule.h"
#include "IPixelStreamingEditorModule.h"
#endif //WITH_EDITOR

#endif //ENABLE_PIXEL_STREAMING_2



namespace RemoteSessionEd
{
	static FAutoConsoleVariable SlateDragDistanceOverride(TEXT("RemoteSessionEd.SlateDragDistanceOverride"), 10.0f, TEXT("How many pixels you need to drag before a drag and drop operation starts in remote app"));

#if ENABLE_PIXEL_STREAMING_2 && WITH_EDITOR
	static FAutoConsoleVariable PixelStreamingStreamerPort(TEXT("Remote.PixelStreaming.StreamerPort"), 8888, TEXT("Streamer endpoint port for a signalling server RemoteSession hosts itself. Move this if another process already holds it."));

	// Defaults match the editor module so the port the client is told to dial does not depend on who hosts the server.
#if PLATFORM_LINUX
	static FAutoConsoleVariable PixelStreamingViewerPort(TEXT("Remote.PixelStreaming.ViewerPort"), 8080, TEXT("Player endpoint port for a signalling server RemoteSession hosts itself. Move this if another process already holds it."));
#else
	static FAutoConsoleVariable PixelStreamingViewerPort(TEXT("Remote.PixelStreaming.ViewerPort"), 80, TEXT("Player endpoint port for a signalling server RemoteSession hosts itself. Move this if another process already holds it."));
#endif //PLATFORM_LINUX
#endif //ENABLE_PIXEL_STREAMING_2 && WITH_EDITOR
};


FRemoteSessionHost::FRemoteSessionHost(TArray<FRemoteSessionChannelInfo> InSupportedChannels)
	: HostTCPPort(0)
	, IsListenerConnected(false)
{
	SupportedChannels = InSupportedChannels;
	SavedEditorDragTriggerDistance = FSlateApplication::Get().GetDragTriggerDistance();
}

FRemoteSessionHost::~FRemoteSessionHost()
{
	// close this manually to force the thread to stop before things start to be 
	// destroyed
	if (Listener.IsValid())
	{
		Listener->Close();
	}

	CloseConnections();
}

void FRemoteSessionHost::CloseConnections()
{
	FRemoteSessionRole::CloseConnections();

	RevokePixelStreamingClient();
	bIsUsingPixelStreaming = false;
	RemotePixelStreamingVersion.Empty();

	StopStandalonePixelStreaming();

	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetDragTriggerDistance(SavedEditorDragTriggerDistance);
	}
}

void FRemoteSessionHost::SetScreenSharing(const bool bEnabled)
{
}


bool FRemoteSessionHost::StartListening(const uint16 InPort)
{
	if (Listener.IsValid())
	{
		return false;
	}

	if (IBackChannelTransport* Transport = IBackChannelTransport::Get())
	{
		Listener = Transport->CreateConnection(IBackChannelTransport::TCP);

		if (Listener->Listen(InPort) == false)
		{
			Listener = nullptr;
		}
		HostTCPPort = InPort;
	}

	return Listener.IsValid();
}

bool FRemoteSessionHost::ProcessStateChange(const ConnectionState NewState, const ConnectionState OldState)
{
	if (NewState == FRemoteSessionRole::ConnectionState::UnversionedConnection)
	{
		BindEndpoints(OSCConnection);

		// Clients initiate version negotiation. Reply only after validating their hello,
		// so PixelStreaming access can be granted before the client receives our reply.
		SetPendingState(FRemoteSessionRole::ConnectionState::EstablishingVersion);
	}
	else if (NewState == FRemoteSessionRole::ConnectionState::Connected)
	{
		ClearChannels();

		IsListenerConnected = true;

		if (!IsLegacyConnection() && bIsUsingPixelStreaming && !RemotePixelStreamingVersion.IsEmpty())
		{
#if ENABLE_PIXEL_STREAMING_2
			if (FModuleManager::Get().IsModuleLoaded("PixelStreaming2"))
			{
				GEngine->Exec(GEngine->GetWorld(), TEXT("PixelStreaming2.WebRTC.DisableReceiveVideo 1"));
				GEngine->Exec(GEngine->GetWorld(), TEXT("PixelStreaming2.DecoupleFrameRate 1"));
				GEngine->Exec(GEngine->GetWorld(), TEXT("PixelStreaming2.WebRTC.MinBitrate 5000000"));
#if WITH_EDITOR
				if (FModuleManager::Get().IsModuleLoaded("PixelStreaming2Editor"))
				{
					bool IsStreaming = false;
					IPixelStreaming2Module::Get().ForEachStreamer([&](TSharedPtr<IPixelStreaming2Streamer> Streamer) {
						TSharedPtr<IPixelStreaming2VideoProducer> VideoProducer = Streamer->GetVideoProducer().Pin();
						if (VideoProducer.IsValid() && (VideoProducer->ToString() == TEXT("the PIE Viewport")))
						{
							if (!Streamer->IsStreaming())
							{
								Streamer->StartStreaming();
							}
						}
					});

					AllowPixelStreamingClient();

					IPixelStreaming2EditorModule::Get().StartSignalling();
				}
				else
				{
					// A -game process is an editor build with no editor module, so nothing else stands up a server.
					StartStandalonePixelStreaming();
				}
#endif //WITH_EDITOR
			}
#endif //ENABLE_PIXEL_STREAMING_2
		}

		// Reply in the negotiated protocol before sending channels. Modern clients start
		// signalling on receipt of our hello, after their access has been granted above.
		if (IsLegacyConnection())
		{
			SendLegacyVersionCheck();
		}
		else
		{
			SendHello();
		}

		SendChannelListToConnection();
	}

	return true;
}


void FRemoteSessionHost::BindEndpoints(TBackChannelSharedPtr<IBackChannelConnection> InConnection)
{
	FRemoteSessionRole::BindEndpoints(InConnection);

	auto Delegate = FBackChannelRouteDelegate::FDelegate::CreateRaw(this, &FRemoteSessionHost::OnReceiveHello);
	RegisterHelloRouteMessageDelegate(Delegate);
}


void FRemoteSessionHost::SendChannelListToConnection()
{	
	FRemoteSessionModule& RemoteSession = FModuleManager::GetModuleChecked<FRemoteSessionModule>("RemoteSession");

	TBackChannelSharedPtr<IBackChannelPacket> Packet = OSCConnection->CreatePacket();

	if (IsLegacyConnection())
	{
		Packet->SetPath(kLegacyChannelSelectionEndPoint);
	}
	else
	{
		Packet->SetPath(kChannelListEndPoint);
		Packet->Write(TEXT("ChannelCount"), SupportedChannels.Num());
	}
	

	// send these across as a name/mode pair
	for (const FRemoteSessionChannelInfo& Channel : SupportedChannels)
	{
		ERemoteSessionChannelMode ClientMode = (Channel.Mode == ERemoteSessionChannelMode::Write) ? ERemoteSessionChannelMode::Read : ERemoteSessionChannelMode::Write;

		Packet->Write(TEXT("ChannelName"), Channel.Type);

		if (IsLegacyConnection())
		{
			// legacy mode is an int where 0 = read and 1 = write
			int32 ClientInt = ClientMode == ERemoteSessionChannelMode::Read ? 0 : 1;
			Packet->Write(TEXT("ChannelMode"), ClientInt);
		}
		else
		{
			// new protocol is a string
			Packet->Write(TEXT("ChannelMode"), ::LexToString(ClientMode));
		}

		UE_LOGF(LogRemoteSession, Log, "Offering channel %ls with mode %d", *Channel.Type, int(ClientMode));
	}
	
	OSCConnection->SendPacket(Packet);

	if (IsLegacyConnection())
	{
		UE_LOGF(LogRemoteSession, Log, "Pre-creating channels for legacy connection");
		CreateChannels(SupportedChannels);
	}
}

void FRemoteSessionHost::AppendExtraInfoToBackChannelPacket(TBackChannelSharedPtr<IBackChannelPacket> Packet)
{
	if (Packet->GetPath() == kHelloEndPoint)
	{
#if ENABLE_PIXEL_STREAMING_2
		if (FModuleManager::Get().IsModuleLoaded("PixelStreaming2") && IsPixelStreamingServerAvailable())
		{
			Packet->Write(TEXT("PSVersion"), TEXT("PS2"));
#if WITH_EDITOR
			const int32 ViewerPort = GetPixelStreamingViewerPort();
			if (ViewerPort > 0)
			{
				Packet->Write(TEXT("PSHostPort"), FString::FromInt(ViewerPort));
			}
#endif //WITH_EDITOR
		}
#else //ENABLE_PIXEL_STREAMING_2
		if (FModuleManager::Get().IsModuleLoaded("PixelStreaming"))
		{
			Packet->Write(TEXT("PSVersion"), TEXT("PS1"));
#if WITH_EDITOR
			if (FModuleManager::Get().IsModuleLoaded("PixelStreamingEditor"))
			{
				FString ViewerPort;
				ViewerPort = FString::FromInt(IPixelStreamingEditorModule::Get().GetViewerPort());
				if (ViewerPort.IsEmpty() || !ViewerPort.IsNumeric())
				{
					ViewerPort = TEXT("80");
				}
				Packet->Write(TEXT("PSHostPort"), ViewerPort);
			}
#endif //WITH_EDITOR
		}
#endif //ENABLE_PIXEL_STREAMING_2
	}
}

void FRemoteSessionHost::AppendExtraHelloV2Pairs(IBackChannelPacket& Packet)
{
	// Advertise whether the host is set up to accept native gesture events. Clients use this to
	// gate gesture-event forwarding, so older clients without this CL simply ignore the pair.
	const FString Value = FPlatformApplicationMisc::AreNativeGesturesEnabled() ? TEXT("1") : TEXT("0");
	Packet.Write(TEXT("Key"), FString(TEXT("NativeGestures")));
	Packet.Write(TEXT("Value"), Value);
}

void FRemoteSessionHost::AllowPixelStreamingClient()
{
#if ENABLE_PIXEL_STREAMING_2 && WITH_EDITOR
	const bool bEditorModuleOwnsServer = FModuleManager::Get().IsModuleLoaded("PixelStreaming2Editor");
	if (!Connection.IsValid() || (!bEditorModuleOwnsServer && !OwnedSignallingServer.IsValid()))
	{
		return;
	}

	FSocket* PeerSocket = Connection->GetSocket();
	if (PeerSocket == nullptr)
	{
		return;
	}

	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (SocketSubsystem == nullptr)
	{
		return;
	}

	TSharedRef<FInternetAddr> PeerAddress = SocketSubsystem->CreateInternetAddr();
	if (!PeerSocket->GetPeerAddress(*PeerAddress))
	{
		return;
	}

	RevokePixelStreamingClient();

	// The client's Origin is just the host address it dialled, so it does not distinguish it from a browser's;
	// the connected peer is identified by address instead.
	AllowedPixelStreamingClientIP = PeerAddress->ToString(false);
	if (bEditorModuleOwnsServer)
	{
		IPixelStreaming2EditorModule::Get().AddAllowedClientIP(AllowedPixelStreamingClientIP);
	}
	else
	{
		OwnedSignallingServer->AddAllowedClientIP(AllowedPixelStreamingClientIP);
	}
#endif //ENABLE_PIXEL_STREAMING_2 && WITH_EDITOR
}

void FRemoteSessionHost::RevokePixelStreamingClient()
{
#if ENABLE_PIXEL_STREAMING_2 && WITH_EDITOR
	if (AllowedPixelStreamingClientIP.IsEmpty())
	{
		return;
	}

	if (FModuleManager::Get().IsModuleLoaded("PixelStreaming2Editor"))
	{
		IPixelStreaming2EditorModule::Get().RemoveAllowedClientIP(AllowedPixelStreamingClientIP);
	}
	else if (OwnedSignallingServer.IsValid())
	{
		OwnedSignallingServer->RemoveAllowedClientIP(AllowedPixelStreamingClientIP);
	}

	AllowedPixelStreamingClientIP.Reset();
#endif //ENABLE_PIXEL_STREAMING_2 && WITH_EDITOR
}

void FRemoteSessionHost::StartStandalonePixelStreaming()
{
#if ENABLE_PIXEL_STREAMING_2 && WITH_EDITOR
	IPixelStreaming2Module& PixelStreamingModule = IPixelStreaming2Module::Get();
	TSharedPtr<IPixelStreaming2Streamer> Streamer = PixelStreamingModule.FindStreamer(PixelStreamingModule.GetDefaultStreamerID());
	if (!Streamer.IsValid())
	{
		UE_LOGF(LogRemoteSession, Warning, "No default PixelStreaming streamer found, so this host cannot serve PixelStreaming.");
		return;
	}

	// A connection URL that is already set names an external signalling server, so leave that one to serve the client.
	// A peer reconnecting into a server this host still owns skips the launch but still has to be let through below.
	if (!OwnedSignallingServer.IsValid() && PixelStreamingModule.GetDefaultConnectionURL().IsEmpty())
	{
		const int32 StreamerPort = RemoteSessionEd::PixelStreamingStreamerPort->GetInt();
		const int32 ViewerPort = GetPixelStreamingViewerPort();

		UE::PixelStreaming2Servers::FLaunchArgs LaunchArgs;
		LaunchArgs.bPollUntilReady = false;
		LaunchArgs.ProcessArgs = FString::Printf(TEXT("--HttpPort=%d --StreamerPort=%d --ServeHttps=false --EnableIPv6=true"), ViewerPort, StreamerPort);

		// Matching the editor module's posture, so a self-hosted server is no more open than a PIE-hosted one.
		const FString AllowedOrigins = UPixelStreaming2PluginSettings::CVarAllowedOrigins.GetValueOnAnyThread();
		if (!AllowedOrigins.IsEmpty())
		{
			LaunchArgs.ProcessArgs += FString::Printf(TEXT(" --AllowedOrigins=%s"), *AllowedOrigins);
		}

		TSharedPtr<UE::PixelStreaming2Servers::IServer> Server = UE::PixelStreaming2Servers::MakeSignallingServer();
		if (!Server->Launch(LaunchArgs))
		{
			UE_LOGF(LogRemoteSession, Warning, "Failed to launch a PixelStreaming signalling server on ports %d/%d. Another process may hold them; Remote.PixelStreaming.ViewerPort and .StreamerPort can move them.", ViewerPort, StreamerPort);
			return;
		}

		OwnedSignallingServer = Server;
		Streamer->SetConnectionURL(FString::Printf(TEXT("ws://127.0.0.1:%d"), StreamerPort));

		UE_LOGF(LogRemoteSession, Log, "Hosting a PixelStreaming signalling server on ports %d/%d.", ViewerPort, StreamerPort);
	}

	AllowPixelStreamingClient();

	if (!Streamer->IsStreaming())
	{
		Streamer->StartStreaming();
	}
#endif //ENABLE_PIXEL_STREAMING_2 && WITH_EDITOR
}

void FRemoteSessionHost::StopStandalonePixelStreaming()
{
#if ENABLE_PIXEL_STREAMING_2 && WITH_EDITOR
	if (!OwnedSignallingServer.IsValid())
	{
		return;
	}

	// The streamer outlives this host, so stop it rather than leave it dialling a server that is going away.
	if (IPixelStreaming2Module::IsAvailable())
	{
		IPixelStreaming2Module& PixelStreamingModule = IPixelStreaming2Module::Get();
		TSharedPtr<IPixelStreaming2Streamer> Streamer = PixelStreamingModule.FindStreamer(PixelStreamingModule.GetDefaultStreamerID());
		// Not gated on IsStreaming(): after an unexpected disconnect the streamer is Disconnected with its reconnect timer running.
		if (Streamer.IsValid())
		{
			Streamer->StopStreaming();
		}
	}

	OwnedSignallingServer->Stop();
	OwnedSignallingServer.Reset();
#endif //ENABLE_PIXEL_STREAMING_2 && WITH_EDITOR
}

bool FRemoteSessionHost::IsPixelStreamingServerAvailable() const
{
#if ENABLE_PIXEL_STREAMING_2 && WITH_EDITOR
	if (FModuleManager::Get().IsModuleLoaded("PixelStreaming2Editor") || OwnedSignallingServer.IsValid())
	{
		return true;
	}

	// An external connection URL names a server this host doesn't manage, so trust that it is there.
	return IPixelStreaming2Module::IsAvailable() && !IPixelStreaming2Module::Get().GetDefaultConnectionURL().IsEmpty();
#else
	return true;
#endif //ENABLE_PIXEL_STREAMING_2 && WITH_EDITOR
}

int32 FRemoteSessionHost::GetPixelStreamingViewerPort() const
{
#if ENABLE_PIXEL_STREAMING_2 && WITH_EDITOR
	if (FModuleManager::Get().IsModuleLoaded("PixelStreaming2Editor"))
	{
		return IPixelStreaming2EditorModule::Get().GetViewerPort();
	}

	// An external connection URL means another service owns the player endpoint, and the handshake carries
	// only a port, so there is no way to name it. Advertise nothing rather than a port this host won't serve.
	if (IPixelStreaming2Module::IsAvailable() && !IPixelStreaming2Module::Get().GetDefaultConnectionURL().IsEmpty())
	{
		return 0;
	}

	return RemoteSessionEd::PixelStreamingViewerPort->GetInt();
#else
	return 0;
#endif //ENABLE_PIXEL_STREAMING_2 && WITH_EDITOR
}

void FRemoteSessionHost::OnReceiveHello(IBackChannelPacket& Message)
{
	// Need to read the message values one by one to get the correct data we need
	Message.ResetReading();

	FString VerString;
	Message.Read(TEXT("Version"), VerString);

	RemotePixelStreamingVersion.Empty();
	Message.Read(TEXT("PSVersion"), RemotePixelStreamingVersion);
	if (RemotePixelStreamingVersion.IsEmpty())
	{
		bIsUsingPixelStreaming = false;
	}
	else
	{
		bIsUsingPixelStreaming = true;
	}
}

void FRemoteSessionHost::Tick(float DeltaTime)
{
	// non-threaded listener
	if (IsConnected() == false)
	{
		if (Listener.IsValid() && IsListenerConnected)
		{
			// A dropped peer nulls OSCConnection without going through CloseConnections, so stop the server here too.
			StopStandalonePixelStreaming();

			Listener->Close();
			Listener = nullptr;

			//reset the host TCP socket
			StartListening(HostTCPPort);
			IsListenerConnected = false;
		}
        
        if (Listener.IsValid())
        {
            Listener->WaitForConnection(0, [this](TSharedRef<IBackChannelSocketConnection> InConnection) {
                CloseConnections();
				Connection = InConnection;
                CreateOSCConnection(InConnection);
                return true;
            });
        }
	}
	
	FRemoteSessionRole::Tick(DeltaTime);

	// The base tick can drop OSCConnection without calling CloseConnections, including during
	// the handshake before IsListenerConnected is set. Revoke access in the same tick.
	if (!IsConnected())
	{
		RevokePixelStreamingClient();
	}
}
