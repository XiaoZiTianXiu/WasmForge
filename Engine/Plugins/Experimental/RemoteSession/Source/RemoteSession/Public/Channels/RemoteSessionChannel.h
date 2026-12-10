// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BackChannel/Types.h"
#include "RemoteSessionTypes.h"

#define UE_API REMOTESESSION_API

class IBackChannelConnection;

class IRemoteSessionChannel
{
public:

	IRemoteSessionChannel(ERemoteSessionChannelMode InRole, TBackChannelSharedPtr<IBackChannelConnection> InConnection) {}

	virtual ~IRemoteSessionChannel() = default;

	virtual void Tick(const float InDeltaTime) = 0;

	virtual const TCHAR* GetType() const = 0;

	/**
	 * Called by the role with the remote peer's HelloV2 key/value pairs. Fires once when the role parses
	 * HelloV2 and once per channel at creation time so order-of-arrival doesn't matter. Default is a no-op.
	 */
	virtual void OnRemoteCapabilitiesUpdated(const TMap<FString, FString>& /*Pairs*/) {}
};

class IRemoteSessionChannelFactoryWorker
{
public:
	virtual ~IRemoteSessionChannelFactoryWorker() = default;
	virtual TSharedPtr<IRemoteSessionChannel> Construct(ERemoteSessionChannelMode InMode, TBackChannelSharedPtr<IBackChannelConnection> InConnection) const = 0;
};


class FRemoteSessionChannelRegistry
{
public:
	static FRemoteSessionChannelRegistry& Get()
	{
		static FRemoteSessionChannelRegistry Instance;
		return Instance;
	}

	UE_API void RegisterChannelFactory(const TCHAR* InChannelName, ERemoteSessionChannelMode InHostMode, TWeakPtr<IRemoteSessionChannelFactoryWorker> InFactory);
	UE_API void RemoveChannelFactory(TWeakPtr<IRemoteSessionChannelFactoryWorker> InFactory);

	UE_API TSharedPtr<IRemoteSessionChannel> CreateChannel(const FStringView InChannelName, ERemoteSessionChannelMode InMode, TBackChannelSharedPtr<IBackChannelConnection> InConnection);
	UE_API const TArray<FRemoteSessionChannelInfo>& GetRegisteredFactories() const;

protected:

	FRemoteSessionChannelRegistry() = default;
	TMap<FString, TWeakPtr<IRemoteSessionChannelFactoryWorker>> RegisteredFactories;
	TArray<FRemoteSessionChannelInfo> KnownChannels;
};


#define REGISTER_CHANNEL_FACTORY(ChannelName, FactoryClass, HostMode ) \
	class AutoRegister_##ChannelName { \
	public: \
		AutoRegister_##ChannelName() \
		{ \
			static auto Factory =  MakeShared<FactoryClass>(); \
			FRemoteSessionChannelRegistry::Get().RegisterChannelFactory(TEXT(#ChannelName), HostMode, Factory); \
		} \
	}; \
	AutoRegister_##ChannelName G##ChannelName

#undef UE_API
