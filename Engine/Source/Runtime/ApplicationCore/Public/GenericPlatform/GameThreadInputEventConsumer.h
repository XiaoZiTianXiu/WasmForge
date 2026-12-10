// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GenericPlatform/AsyncInputConsumer.h"
#include "Templates/SharedPointer.h"

class FGenericApplicationMessageHandler;

/**
 * The default game-thread input event consumer. This handler should only ever
 * have its input queue processed on the game thread.
 *
 * This will forward all input events to the Slate message handler for processing on
 * the game thread.
 */
class FGameThreadInputEventConsumer : public FAsyncInputConsumer
{
public:
	/**
	 * @param InInnerHandler        the real (Slate) handler drained events are replayed into.
	 * @param bInCoalesceAnalogAxis whether to collapse oversampled controller analog axes to the latest
	 *                              sample per (axis, device). True for the Game/device channel (gamepad
	 *                              axes are oversampled by the input thread); false for the Platform
	 *                              channel (keyboard/mouse carry no absolute analog axis to coalesce).
	 */
	APPLICATIONCORE_API explicit FGameThreadInputEventConsumer(const TSharedRef<FGenericApplicationMessageHandler>& InInnerHandler, bool bInCoalesceAnalogAxis = true);
	APPLICATIONCORE_API virtual ~FGameThreadInputEventConsumer() override;

	const TSharedRef<FGenericApplicationMessageHandler>& GetInnerHandler() const { return InnerHandler; }
	
	APPLICATIONCORE_API virtual void HandleInputEvent(const FGenericPlatformInputEvent& InEvent) override;

protected:
	APPLICATIONCORE_API virtual const TCHAR* GetConsumerName() const override;

private:
	TSharedRef<FGenericApplicationMessageHandler> InnerHandler;
};
