// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "DirectLinkCommon.h"
#include "DirectLinkScenePipe.h"
#include "DirectLinkStreamCommunicationInterface.h"


class FMessageEndpoint;
struct FMessageAddress;
struct FDirectLinkMsg_DeltaMessage;

namespace DirectLink
{


class FStreamReceiver
	: public IStreamReceiver
{
public:
	FStreamReceiver(
		TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> ThisEndpoint,
		const FMessageAddress& DestinationAddress,
		FStreamPort ReceiverStreamPort,
		const TSharedRef<ISceneReceiver>& Consumer);

	virtual void HandleDeltaMessage(FDirectLinkMsg_DeltaMessage& Message) override;

	virtual FCommunicationStatus GetCommunicationStatus() const override;

private:
	FScenePipeFromNetwork PipeFromNetwork;
};


} // namespace DirectLink
