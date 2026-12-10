// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaNetworkBackend.h"
#include "UbaNetworkClient.h"

namespace uba
{
	enum MessagePriority : u8 { NormalPriority, HasPriority };

	struct NetworkMessage
	{
		NetworkMessage(NetworkClient& client, u8 serviceId, u8 messageType, BinaryWriter& sendWriter, MessagePriority priority = NormalPriority);
		NetworkMessage() {}
		~NetworkMessage();

		void Init(NetworkClient& client, u8 serviceId, u8 messageType, BinaryWriter& sendWriter, MessagePriority priority = NormalPriority);

		bool Send(BinaryReader& response);
		bool Send(BinaryReader& response, Timer& outTimer);
		bool Send();
		bool Send(Timer& outTimer);
		bool SendBatch(NetworkMessage** responseMessages, u32 responseMessageCount);

		using DoneFunc = void(bool error, void* userData);
		bool SendAsync(BinaryReader& response, DoneFunc* func, void* userData); // Try to minimize work in GetResponseFunc since it is running on receiving thread. func is always called exactly once, also when returning false (then possibly on another thread after return)
		void InitReceive(NetworkClient& client, BinaryReader& response, DoneFunc* func, void* userData); // Receive-only half of SendAsync; nothing is sent. Id is assigned and response routing armed by NetworkClient::SendBatch
		bool ProcessAsyncResults(BinaryReader& response); // Note, this must be called after GetResponseFunc has been called

		u32 GetError() const { return m_error; }
		u8 GetServiceId();
		u8 GetMessageType();

	private:
		void Done(bool shouldLock = true);

		NetworkClient* m_client = nullptr;
		BinaryWriter* m_sendWriter = nullptr;
		DoneFunc* m_doneFunc = nullptr;
		void* m_doneUserData = nullptr;
		void* m_response = nullptr;
		NetworkBackend::SendContext m_sendContext;
		u32 m_responseSize = 0;
		u32 m_responseCapacity = 0;
		u16 m_id = 0;
		MessagePriority m_priority;
		Atomic<bool> m_bodyRecvInFlight = false;
		Atomic<u32> m_error = 0;
		NetworkClient::Connection* m_connection = nullptr;
		Guid m_cryptoIV;
		friend NetworkClient;
		NetworkMessage(const NetworkMessage&) = delete;
		NetworkMessage(NetworkMessage&&) = delete;

		#if UBA_TRACK_NETWORK_TIMES
		u64 m_sendTime = 0;
		#endif
	};

	enum NetworkMessageError
	{
		NetworkMessageError_Disconnecting = 1,
	};
}
