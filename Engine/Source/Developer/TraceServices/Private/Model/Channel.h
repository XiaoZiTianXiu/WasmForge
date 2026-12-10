// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Misc/DateTime.h"
#include "TraceServices/Model/Channel.h"

namespace TraceServices
{

class FChannelProvider : public IChannelProvider
{
public:
	FChannelProvider();
	virtual ~FChannelProvider() = default;

	void AnnounceChannel(const TCHAR* ChannelName, uint32 Id, bool bReadOnly);
	void UpdateChannel(uint32 Id, bool bEnabled);

	virtual uint64 GetChannelCount() const override;
	virtual const TArray<FChannelEntry>& GetChannels() const override;

	virtual FDateTime GetTimeStamp() const override;

private:
	TArray<FChannelEntry> Channels;
	FDateTime TimeStamp;
};

} // namespace TraceServices
