// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EpicRtcWebsocketFactory.h"

namespace UE::PixelStreaming2
{

	EpicRtcErrorCode FEpicRtcWebsocketFactory::CreateWebsocket(EpicRtcWebsocketInterface** OutWebsocket)
	{
		EpicRtcWebsocketInterface* Websocket = new FEpicRtcWebsocket(bSendKeepAlive, nullptr);
		// Because the ptr was created with new, we need to call AddRef ourself (ms spec compliant)
		Websocket->AddRef();

		*OutWebsocket = Websocket;
		return EpicRtcErrorCode::Ok;
	}

} // namespace UE::PixelStreaming2
