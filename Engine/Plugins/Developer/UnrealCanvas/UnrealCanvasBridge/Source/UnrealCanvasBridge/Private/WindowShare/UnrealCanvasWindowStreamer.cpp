// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WindowShare/UnrealCanvasWindowStreamer.h"

#include "Common/TcpListener.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Interfaces/IPv4/IPv4Endpoint.h"
#include "Misc/ScopeLock.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "SocketSubsystem.h"
#include "Sockets.h"
#include "UnrealCanvasBridgeModule.h"

namespace UE::UnrealCanvasBridge::WindowShare
{
	static_assert(PLATFORM_LITTLE_ENDIAN, "The window stream is little-endian");

	/** A frame is 4 MB at 1280x800: a client that has not taken it in this long is stuck and is dropped. */
	static constexpr double SendDeadlineSeconds = 0.5;

	/** A closed share's last picture is kept this long, for a client that asks again (a page reload), then only its
	 *  closed block is. */
	static constexpr double ClosedPictureSeconds = 60.0;

	static TSharedRef<FUnrealCanvasWindowFrame, ESPMode::ThreadSafe> MakeTinyClosedFrame(uint32 ShareId, EClosedReason Reason)
	{
		TSharedRef<FUnrealCanvasWindowFrame, ESPMode::ThreadSafe> Frame = MakeShared<FUnrealCanvasWindowFrame, ESPMode::ThreadSafe>();
		Frame->ShareId = ShareId;
		Frame->Width = 1;
		Frame->Height = 1;
		Frame->Rgba.SetNumZeroed(4);
		Frame->bClosed = true;
		Frame->ClosedReason = Reason;
		Frame->PublishTime = FPlatformTime::Seconds();
		return Frame;
	}

	template <typename T>
	static T ReadValue(const uint8* Data)
	{
		T Value;
		FMemory::Memcpy(&Value, Data, sizeof(T));
		return Value;
	}

	void FClientChannel::Receive(TConstArrayView<uint8> Bytes, double Now, TArray<FWindowInput>& OutInputs)
	{
		HeldBytes.Append(Bytes.GetData(), Bytes.Num());
		int32 Read = 0;
		while (Read < HeldBytes.Num())
		{
			const uint8 Byte = HeldBytes[Read];
			if (Byte == MessageTag && bSendsInput)
			{
				if (HeldBytes.Num() - Read < 3)
				{
					break;
				}
				const int32 Length = ReadValue<uint16>(&HeldBytes[Read + 1]);
				if (Length > MaxMessageBodyBytes)
				{
					// Not a message this editor can read: drop everything, the client is out of step.
					Read = HeldBytes.Num();
					break;
				}
				if (HeldBytes.Num() - Read < 3 + Length)
				{
					break;
				}
				ReadMessage(MakeArrayView(HeldBytes.GetData() + Read + 3, Length), Now, OutInputs);
				Read += 3 + Length;
				continue;
			}
			if (Byte == RequestByte)
			{
				if (bPendingRequest)
				{
					break;
				}
				bPendingRequest = true;
			}
			else if (Byte == InputHello)
			{
				bSendsInput = true;
			}
			++Read;
		}
		HeldBytes.RemoveAt(0, Read, EAllowShrinking::No);
	}

	void FClientChannel::ReadMessage(TConstArrayView<uint8> Body, double Now, TArray<FWindowInput>& OutInputs)
	{
		if (Body.Num() < MessageBodyHeaderBytes)
		{
			return;
		}
		FWindowInput Input;
		Input.Kind = static_cast<EInputKind>(Body[0]);
		Input.Seq = ReadValue<uint32>(Body.GetData() + 1);
		Input.Modifiers = ReadValue<uint16>(Body.GetData() + 5);
		Input.ReceivedTime = Now;
		const uint8* Payload = Body.GetData() + MessageBodyHeaderBytes;
		const int32 PayloadBytes = Body.Num() - MessageBodyHeaderBytes;

		auto ReadPosition = [&Input, Payload]()
		{
			Input.X = ReadValue<float>(Payload);
			Input.Y = ReadValue<float>(Payload + 4);
			return FMath::IsFinite(Input.X) && FMath::IsFinite(Input.Y);
		};

		switch (Input.Kind)
		{
		case EInputKind::MouseMove:
			if (PayloadBytes < 8 || !ReadPosition())
			{
				return;
			}
			break;
		case EInputKind::MouseDown:
		case EInputKind::MouseUp:
		case EInputKind::MouseDoubleClick:
			if (PayloadBytes < 9 || !ReadPosition())
			{
				return;
			}
			Input.Button = Payload[8];
			break;
		case EInputKind::MouseWheel:
			if (PayloadBytes < 12 || !ReadPosition())
			{
				return;
			}
			Input.WheelDelta = ReadValue<float>(Payload + 8);
			if (!FMath::IsFinite(Input.WheelDelta))
			{
				return;
			}
			break;
		case EInputKind::KeyDown:
		case EInputKind::KeyUp:
		{
			const int32 CodeStart = Input.Kind == EInputKind::KeyDown ? 1 : 0;
			if (PayloadBytes < CodeStart + 1)
			{
				return;
			}
			Input.bRepeat = Input.Kind == EInputKind::KeyDown && Payload[0] != 0;
			const FUTF8ToTCHAR Code(reinterpret_cast<const UTF8CHAR*>(Payload + CodeStart), PayloadBytes - CodeStart);
			Input.Code = FString::ConstructFromPtrSize(Code.Get(), Code.Length());
			break;
		}
		case EInputKind::Char:
			if (PayloadBytes < 4)
			{
				return;
			}
			Input.Character = ReadValue<uint32>(Payload);
			break;
		case EInputKind::SelectWindow:
			if (PayloadBytes >= 4)
			{
				SelectedShare = ReadValue<uint32>(Payload);
			}
			return;
		case EInputKind::Configure:
			if (PayloadBytes >= 2)
			{
				const bool bWants = (Payload[0] & ConfigureSharedTextureFlag) != 0;
				const uint8 Fps = Payload[1];
				if (!bConfigured || bWants != bWantsSharedTexture || Fps != PixelFps)
				{
					++ConfigureCount;
				}
				bConfigured = true;
				bWantsSharedTexture = bWants;
				PixelFps = Fps;
			}
			return;
		default:
			return;
		}
		Input.ShareId = SelectedShare;
		OutInputs.Add(MoveTemp(Input));
	}

	static FSocket* CreateListenSocket(const FIPv4Endpoint& Endpoint, FString& OutError)
	{
		ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		const TSharedRef<FInternetAddr> Address = Endpoint.ToInternetAddr();
		FSocket* Socket = SocketSubsystem->CreateSocket(NAME_Stream, TEXT("UnrealCanvasWindowStreamer listener"), Address->GetProtocolType());
		if (!Socket || !Socket->SetReuseAddr(!PLATFORM_WINDOWS) || !Socket->SetNonBlocking(true))
		{
			OutError = FString::Printf(TEXT("could not create a listening socket for port %d"), Endpoint.Port);
			if (Socket)
			{
				SocketSubsystem->DestroySocket(Socket);
			}
			return nullptr;
		}
		if (!Socket->Bind(*Address) || !Socket->Listen(8))
		{
			const ESocketErrors Error = SocketSubsystem->GetLastErrorCode();
			OutError = FString::Printf(TEXT("could not listen on port %d (%s)"), Endpoint.Port, SocketSubsystem->GetSocketError(Error));
			SocketSubsystem->DestroySocket(Socket);
			return nullptr;
		}
		int32 SendBufferSize = 0;
		Socket->SetSendBufferSize(8 * 1024 * 1024, SendBufferSize);
		return Socket;
	}

	static void CloseClientSocket(FSocket* Socket)
	{
		Socket->SetLinger(true, 0);
		Socket->Close();
		ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Socket);
	}

	static bool SendBytes(FSocket* Socket, const uint8* Data, int32 Length)
	{
		int32 TotalSent = 0;
		const double Deadline = FPlatformTime::Seconds() + SendDeadlineSeconds;
		while (TotalSent < Length)
		{
			int32 Sent = 0;
			const bool bOk = Socket->Send(Data + TotalSent, Length - TotalSent, Sent);
			if (bOk && Sent > 0)
			{
				TotalSent += Sent;
				continue;
			}
			const bool bWouldBlock = !bOk && ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->GetLastErrorCode() == SE_EWOULDBLOCK;
			if ((bWouldBlock || (bOk && Sent == 0)) && FPlatformTime::Seconds() < Deadline)
			{
				FPlatformProcess::SleepNoStats(0.0f);
				continue;
			}
			return false;
		}
		return true;
	}

	template <typename T>
	static void AppendValue(TArray<uint8>& Out, const T Value)
	{
		Out.Append(reinterpret_cast<const uint8*>(&Value), sizeof(T));
	}

	/** A window block sub-block with a one-byte body: [tag][len:u16 = 1][value]. */
	static void AppendByteSubBlock(TArray<uint8>& Out, uint8 Tag, uint8 Value)
	{
		AppendValue<uint8>(Out, Tag);
		AppendValue<uint16>(Out, 1);
		AppendValue<uint8>(Out, Value);
	}

	/**
	 * The window block of Frame. State is null for a client that never sent Configure, which gets the block as it was
	 * before Configure existed. Otherwise its cursor wins over the frame's, it adds the size sub-block, and the shared
	 * texture's when bSharedTexture.
	 */
	static TArray<uint8> MakeWindowBlock(const FUnrealCanvasWindowFrame& Frame, const FUnrealCanvasWindowShareState* State, bool bSharedTexture)
	{
		const ECursorShape Cursor = State ? State->Cursor : Frame.Cursor;
		TArray<uint8> Block;
		Block.Reserve(WindowBlockFixedBytes + 96);
		AppendValue<uint32>(Block, Frame.ShareId);
		AppendValue<uint8>(Block, Frame.bClosed ? 1 : 0);
		AppendValue<uint32>(Block, Frame.AppliedSeq);
		AppendValue<double>(Block, Frame.AppliedTime);
		AppendValue<double>(Block, Frame.CopyTime);
		AppendValue<double>(Block, Frame.PublishTime);
		AppendValue<uint8>(Block, Frame.Layers);
		AppendValue<uint8>(Block, static_cast<uint8>(Cursor));
		check(Block.Num() == WindowBlockFixedBytes);
		AppendByteSubBlock(Block, CursorBlockTag, static_cast<uint8>(Cursor));
		if (Frame.bClosed)
		{
			AppendByteSubBlock(Block, ClosedBlockTag, static_cast<uint8>(Frame.ClosedReason));
		}
		if (!State)
		{
			return Block;
		}
		AppendValue<uint8>(Block, SizeBlockTag);
		AppendValue<uint16>(Block, 4 + 4 + 4);
		AppendValue<uint32>(Block, static_cast<uint32>(FMath::Max(State->Width, 0)));
		AppendValue<uint32>(Block, static_cast<uint32>(FMath::Max(State->Height, 0)));
		AppendValue<float>(Block, State->DpiScale);
		if (bSharedTexture && !Frame.bClosed && !State->SharedTextureName.IsEmpty())
		{
			const FTCHARToUTF8 Name(*State->SharedTextureName);
			const uint16 NameBytes = static_cast<uint16>(FMath::Min(Name.Length(), 1024));
			AppendValue<uint8>(Block, SharedTextureBlockTag);
			AppendValue<uint16>(Block, static_cast<uint16>(1 + 2 + NameBytes));
			AppendValue<uint8>(Block, State->bSharedTexturePaused ? SharedTexturePausedFlag : 0);
			AppendValue<uint16>(Block, NameBytes);
			Block.Append(reinterpret_cast<const uint8*>(Name.Get()), NameBytes);
		}
		return Block;
	}
}

FUnrealCanvasWindowStreamer::FUnrealCanvasWindowStreamer() = default;

FUnrealCanvasWindowStreamer::~FUnrealCanvasWindowStreamer()
{
	Stop();
}

bool FUnrealCanvasWindowStreamer::Start(int32 InPort, FString& OutError)
{
	using namespace UE::UnrealCanvasBridge::WindowShare;
	if (bRunning)
	{
		return true;
	}
	const FIPv4Endpoint Endpoint(FIPv4Address(127, 0, 0, 1), static_cast<uint16>(FMath::Clamp(InPort, 0, 65535)));
	ListenSocket = CreateListenSocket(Endpoint, OutError);
	if (!ListenSocket)
	{
		return false;
	}
	Port = ListenSocket->GetPortNo();
	Listener = MakeUnique<FTcpListener>(*ListenSocket, FTimespan::FromMilliseconds(50));
	Listener->OnConnectionAccepted().BindRaw(this, &FUnrealCanvasWindowStreamer::OnClientConnected);

	bWorkerRun.store(true, std::memory_order_relaxed);
	Worker = FThread(TEXT("UnrealCanvasWindowStreamWorker"), [this]()
	{
		WorkerLoop();
	});
	bRunning = true;
	UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] stream listening on port %d", Port);
	return true;
}

void FUnrealCanvasWindowStreamer::Stop()
{
	using namespace UE::UnrealCanvasBridge::WindowShare;
	if (!bRunning)
	{
		return;
	}
	bRunning = false;
	// The listener first, so no connection arrives after the clients are closed.
	Listener.Reset();
	if (ListenSocket)
	{
		ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(ListenSocket);
		ListenSocket = nullptr;
	}
	bWorkerRun.store(false, std::memory_order_relaxed);
	if (Worker.IsJoinable())
	{
		Worker.Join();
	}
	{
		FScopeLock Lock(&ClientsMutex);
		for (FClient& Client : Clients)
		{
			CloseClientSocket(Client.Socket);
		}
		Clients.Reset();
		ClientCount.store(0, std::memory_order_relaxed);
	}
	{
		FScopeLock Lock(&FramesMutex);
		Frames.Reset();
		OpenShares.Reset();
	}
	{
		FScopeLock Lock(&WantedMutex);
		Demands.Reset();
	}
}

bool FUnrealCanvasWindowStreamer::OnClientConnected(FSocket* ClientSocket, const FIPv4Endpoint& Endpoint)
{
	ClientSocket->SetNonBlocking(true);
	ClientSocket->SetNoDelay(true);
	int32 SendBufferSize = 0;
	ClientSocket->SetSendBufferSize(8 * 1024 * 1024, SendBufferSize);
	FScopeLock Lock(&ClientsMutex);
	FClient& Client = Clients.AddDefaulted_GetRef();
	Client.Socket = ClientSocket;
	ClientCount.fetch_add(1, std::memory_order_relaxed);
	UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] client connected from %ls", *Endpoint.ToString());
	return true;
}

void FUnrealCanvasWindowStreamer::OpenShare(uint32 ShareId)
{
	FScopeLock Lock(&FramesMutex);
	OpenShares.Add(ShareId);
}

void FUnrealCanvasWindowStreamer::Publish(const TSharedRef<FUnrealCanvasWindowFrame, ESPMode::ThreadSafe>& Frame)
{
	FScopeLock Lock(&FramesMutex);
	// A composite still running on a worker when its share closed must not take the closed frame's place.
	if (!OpenShares.Contains(Frame->ShareId))
	{
		return;
	}
	FPublished& Published = Frames.FindOrAdd(Frame->ShareId);
	// The capture composites a share's frames one at a time and in plan order. A frame of an older plan is refused here
	// as well, against the newest plan offered even when its frame showed nothing new: it would put the popups back where
	// they were.
	if (Frame->PlanSeq < Published.PlanSeq)
	{
		return;
	}
	Published.PlanSeq = Frame->PlanSeq;
	const bool bSamePicture = Published.Frame.IsValid() && Published.Frame->Hash == Frame->Hash
		&& Published.Frame->Width == Frame->Width && Published.Frame->Height == Frame->Height;
	if (bSamePicture && Published.Frame->Cursor == Frame->Cursor)
	{
		return;
	}
	Published.Frame = Frame;
	++Published.FrameId;
	if (!bSamePicture)
	{
		++Published.PixelsId;
	}
}

void FUnrealCanvasWindowStreamer::SetShareState(uint32 ShareId, const FUnrealCanvasWindowShareState& State)
{
	FScopeLock Lock(&FramesMutex);
	if (!OpenShares.Contains(ShareId))
	{
		return;
	}
	FPublished& Published = Frames.FindOrAdd(ShareId);
	if (Published.State.IsValid() && *Published.State == State)
	{
		return;
	}
	Published.State = MakeShared<const FUnrealCanvasWindowShareState, ESPMode::ThreadSafe>(State);
	++Published.StateId;
}

void FUnrealCanvasWindowStreamer::MarkClosed(uint32 ShareId, UE::UnrealCanvasBridge::WindowShare::EClosedReason Reason)
{
	using namespace UE::UnrealCanvasBridge::WindowShare;
	FScopeLock Lock(&FramesMutex);
	OpenShares.Remove(ShareId);
	FPublished& Published = Frames.FindOrAdd(ShareId);
	TSharedRef<FUnrealCanvasWindowFrame, ESPMode::ThreadSafe> Closed = MakeTinyClosedFrame(ShareId, Reason);
	if (Published.Frame.IsValid() && !Published.Frame->bClosed)
	{
		*Closed = *Published.Frame;
		Closed->bClosed = true;
		Closed->ClosedReason = Reason;
		Closed->PublishTime = FPlatformTime::Seconds();
	}
	Published.Frame = Closed;
	++Published.FrameId;
	++Published.PixelsId;
	ShrinkOldClosedFrames(Closed->PublishTime);
}

void FUnrealCanvasWindowStreamer::ShrinkOldClosedFrames(double Now)
{
	using namespace UE::UnrealCanvasBridge::WindowShare;
	for (TPair<uint32, FPublished>& Entry : Frames)
	{
		const TSharedPtr<FUnrealCanvasWindowFrame, ESPMode::ThreadSafe>& Frame = Entry.Value.Frame;
		if (Frame.IsValid() && Frame->bClosed && Frame->Rgba.Num() > 4 && Now - Frame->PublishTime > ClosedPictureSeconds)
		{
			// Same frame id: a client that has it is not sent it again.
			Entry.Value.Frame = MakeTinyClosedFrame(Entry.Key, Frame->ClosedReason);
		}
	}
}

void FUnrealCanvasWindowStreamer::FlushClosedFrames(double TimeoutSeconds)
{
	if (!bRunning)
	{
		return;
	}
	const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
	while (ServiceClients() > 0 && FPlatformTime::Seconds() < Deadline)
	{
		FPlatformProcess::SleepNoStats(0.002f);
	}
}

TSharedPtr<FUnrealCanvasWindowFrame, ESPMode::ThreadSafe> FUnrealCanvasWindowStreamer::GetLatestFrame(uint32 ShareId, uint32& OutFrameId) const
{
	FScopeLock Lock(&FramesMutex);
	if (const FPublished* Published = Frames.Find(ShareId))
	{
		OutFrameId = Published->FrameId;
		return Published->Frame;
	}
	OutFrameId = 0;
	return nullptr;
}

void FUnrealCanvasWindowStreamer::DrainInput(TArray<UE::UnrealCanvasBridge::WindowShare::FWindowInput>& OutInputs)
{
	FScopeLock Lock(&InputMutex);
	OutInputs.Append(MoveTemp(PendingInput));
	PendingInput.Reset();
	for (UE::UnrealCanvasBridge::WindowShare::FWindowInput& Input : OutInputs)
	{
		Input.ShareId = ResolveShare(Input.ShareId);
	}
}

bool FUnrealCanvasWindowStreamer::IsShareWanted(uint32 ShareId) const
{
	FScopeLock Lock(&WantedMutex);
	return Demands.Contains(ShareId);
}

bool FUnrealCanvasWindowStreamer::GetShareDemand(uint32 ShareId, FUnrealCanvasWindowShareDemand& OutDemand) const
{
	FScopeLock Lock(&WantedMutex);
	if (const FUnrealCanvasWindowShareDemand* Demand = Demands.Find(ShareId))
	{
		OutDemand = *Demand;
		return true;
	}
	OutDemand = FUnrealCanvasWindowShareDemand();
	return false;
}

uint32 FUnrealCanvasWindowStreamer::ResolveShare(uint32 Selected) const
{
	return Selected != 0 ? Selected : DefaultShare.load(std::memory_order_relaxed);
}

void FUnrealCanvasWindowStreamer::WorkerLoop()
{
	while (bWorkerRun.load(std::memory_order_relaxed))
	{
		ServiceClients();
		FPlatformProcess::SleepNoStats(0.001f);
	}
}

int32 FUnrealCanvasWindowStreamer::ServiceClients()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::WindowStreamServiceClients);
	using namespace UE::UnrealCanvasBridge::WindowShare;

	const double Now = FPlatformTime::Seconds();
	TArray<FWindowInput> Inputs;
	TMap<uint32, FUnrealCanvasWindowShareDemand> NewDemands;
	int32 AwaitingClosed = 0;

	FScopeLock Lock(&ClientsMutex);
	for (int32 Index = Clients.Num() - 1; Index >= 0; --Index)
	{
		FClient& Client = Clients[Index];
		uint8 Received[2048];
		int32 BytesRead = 0;
		const int32 FreeBytes = Client.Channel.GetFreeBytes();
		if (FreeBytes > 0
			&& !Client.Socket->Recv(Received, FMath::Min<int32>(FreeBytes, UE_ARRAY_COUNT(Received)), BytesRead, ESocketReceiveFlags::None))
		{
			CloseClientSocket(Client.Socket);
			Clients.RemoveAt(Index);
			ClientCount.fetch_sub(1, std::memory_order_relaxed);
			continue;
		}
		Client.Channel.Receive(MakeArrayView(Received, BytesRead), Now, Inputs);

		const uint32 ShareId = ResolveShare(Client.Channel.GetSelectedShare());
		const bool bConfigured = Client.Channel.IsConfigured();
		if (ShareId != 0)
		{
			FUnrealCanvasWindowShareDemand& Demand = NewDemands.FindOrAdd(ShareId);
			Demand.bSharedTexture |= Client.Channel.WantsSharedTexture();
			Demand.MaxPixelFps = FMath::Max(Demand.MaxPixelFps, Client.Channel.GetPixelFps());
		}

		uint32 FrameId = 0;
		uint32 PixelsId = 0;
		uint32 StateId = 0;
		TSharedPtr<FUnrealCanvasWindowFrame, ESPMode::ThreadSafe> Frame;
		TSharedPtr<const FUnrealCanvasWindowShareState, ESPMode::ThreadSafe> State;
		{
			FScopeLock FramesLock(&FramesMutex);
			if (const FPublished* Published = Frames.Find(ShareId))
			{
				Frame = Published->Frame;
				FrameId = Published->FrameId;
				PixelsId = Published->PixelsId;
				State = Published->State;
				StateId = Published->StateId;
			}
			else if (ShareId != 0 && !OpenShares.Contains(ShareId))
			{
				Frame = MakeTinyClosedFrame(ShareId, EClosedReason::NotShared);
				FrameId = 1;
				PixelsId = 1;
			}
		}
		const bool bSameShare = Client.bHasSentFrame && Client.LastSentShare == ShareId;
		const bool bHasPicture = Frame.IsValid() && Frame->Rgba.Num() > 0;
		bool bSend = false;
		bool bWithPixels = false;
		bool bClosedNotSent = false;
		if (!bConfigured)
		{
			bSend = bHasPicture && !(bSameShare && Client.LastSentFrameId == FrameId);
			bWithPixels = true;
			bClosedNotSent = bSend && Frame->bClosed;
		}
		else
		{
			const bool bPixelsNew = bHasPicture && !(bSameShare && Client.LastSentPixelsId == PixelsId);
			const bool bStateNew = State.IsValid() && !(bSameShare && Client.LastSentStateId == StateId);
			// What the client wants changed: the frame it holds may lack or carry the shared texture wrongly.
			const bool bConfigureNew = Client.LastSentConfigureCount != Client.Channel.GetConfigureCount();
			const uint8 PixelFps = Client.Channel.GetPixelFps();
			const bool bPixelsDue = PixelFps == EveryFramePixelFps || (PixelFps > 0 && Now >= Client.NextPixelsTime);
			// A closed frame is the card's last picture, whatever its pixel rate.
			bWithPixels = bPixelsNew && (bPixelsDue || Frame->bClosed);
			bSend = bWithPixels || bStateNew || bConfigureNew;
			bClosedNotSent = bPixelsNew && Frame->bClosed;
		}

		if (!Client.Channel.HasPendingRequest())
		{
			if (BytesRead == 0 && Client.Socket->GetConnectionState() == ESocketConnectionState::SCS_NotConnected)
			{
				CloseClientSocket(Client.Socket);
				Clients.RemoveAt(Index);
				ClientCount.fetch_sub(1, std::memory_order_relaxed);
			}
			else if (bClosedNotSent)
			{
				++AwaitingClosed;
			}
			continue;
		}
		if (!bSend)
		{
			continue;
		}
		Client.Channel.ClearPendingRequest();
		Client.bHasSentFrame = true;
		Client.LastSentShare = ShareId;
		Client.LastSentFrameId = FrameId;
		Client.LastSentStateId = StateId;
		Client.LastSentConfigureCount = Client.Channel.GetConfigureCount();
		if (bWithPixels)
		{
			Client.LastSentPixelsId = PixelsId;
			const uint8 PixelFps = Client.Channel.GetPixelFps();
			if (PixelFps > 0 && PixelFps < EveryFramePixelFps)
			{
				// The time of this send, not of the loop's start: a slow send to another client can come between them.
				Client.NextPixelsTime = NextPixelsDueTime(Client.NextPixelsTime, FPlatformTime::Seconds(), PixelFps);
			}
		}
		else if (!bSameShare)
		{
			Client.LastSentPixelsId = 0;
		}

		// A state without a picture yet still goes to a configured client, in a frame of nothing but that state.
		FUnrealCanvasWindowFrame NoPicture;
		NoPicture.ShareId = ShareId;
		const FUnrealCanvasWindowFrame& Source = Frame.IsValid() ? *Frame : NoPicture;
		FUnrealCanvasWindowShareState FrameState;
		if (bConfigured && !State.IsValid())
		{
			FrameState.Width = Source.Width;
			FrameState.Height = Source.Height;
			FrameState.Cursor = Source.Cursor;
		}
		const FUnrealCanvasWindowShareState* BlockState = !bConfigured ? nullptr : State.IsValid() ? State.Get() : &FrameState;
		const int32 PixelBytes = bWithPixels ? Source.Rgba.Num() : 0;

		uint32 SentFrameId = FrameId;
		if (bConfigured)
		{
			FScopeLock FramesLock(&FramesMutex);
			if (FPublished* Published = Frames.Find(ShareId))
			{
				Published->LastConfiguredFrameId = FMath::Max(Published->LastConfiguredFrameId + 1, FrameId + StateId);
				SentFrameId = Published->LastConfiguredFrameId;
			}
		}

		TArray<uint8> Header;
		Header.Reserve(32);
		AppendValue<uint8>(Header, FrameProto);
		AppendValue<uint8>(Header, FrameProtoVersion);
		AppendValue<uint32>(Header, SentFrameId);
		AppendValue<uint32>(Header, static_cast<uint32>(bWithPixels ? Source.Width : 0));
		AppendValue<uint32>(Header, static_cast<uint32>(bWithPixels ? Source.Height : 0));
		AppendValue<uint32>(Header, static_cast<uint32>(PixelBytes));

		TArray<uint8> Trailer;
		Trailer.Reserve(128);
		AppendValue<uint8>(Trailer, WindowBlockFlag | (Client.Channel.SendsInput() ? InputAcceptedFlag : 0));
		const TArray<uint8> Block = MakeWindowBlock(Source, BlockState, Client.Channel.WantsSharedTexture());
		AppendValue<uint32>(Trailer, static_cast<uint32>(Block.Num()));
		Trailer.Append(Block);

		// Qualified: a unity build can also see the viewport streamer's file-scope SendBytes.
		namespace WindowShare = UE::UnrealCanvasBridge::WindowShare;
		const bool bOk = WindowShare::SendBytes(Client.Socket, Header.GetData(), Header.Num())
			&& (PixelBytes == 0 || WindowShare::SendBytes(Client.Socket, Source.Rgba.GetData(), PixelBytes))
			&& WindowShare::SendBytes(Client.Socket, Trailer.GetData(), Trailer.Num());
		if (!bOk)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[WindowShare] dropped a client that did not take a frame in %.1f s", SendDeadlineSeconds);
			CloseClientSocket(Client.Socket);
			Clients.RemoveAt(Index);
			ClientCount.fetch_sub(1, std::memory_order_relaxed);
		}
	}

	{
		FScopeLock WantedLock(&WantedMutex);
		Demands = MoveTemp(NewDemands);
	}
	if (Inputs.Num() > 0)
	{
		FScopeLock InputLock(&InputMutex);
		PendingInput.Append(MoveTemp(Inputs));
	}
	return AwaitingClosed;
}
