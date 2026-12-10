// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/SpscQueue.h"
#include "Math/Vector2D.h"
#include "Misc/CoreMiscDefines.h"
#include "Misc/Optional.h"
#include "StylusInputInstance.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include <atomic>

class SWindow;

namespace UE::Doodle
{

/** One position sample taken from the stylus packet stream */
struct FStylusPacket
{
	FVector2f Position = FVector2f::ZeroVector;

	/** Pressure (0 to 1) of the sample, or unset when the stylus packet does not report any */
	TOptional<float> Pressure;

	bool bTouchingSurface = false;

	/** True if the button on the side of the pen is held. Some platforms do not report it. */
	bool bBarrelButtonPressed = false;

	/** When the packet was delivered, in FPlatformTime::Seconds */
	double Time = 0.0;
};

/** Doodle implementation of UE::StylusInput::IStylusInputEventHandler. */
class FStylusInputEventHandler : public UE::StylusInput::IStylusInputEventHandler
{
public:
	UE_NONCOPYABLE(FStylusInputEventHandler)

	FStylusInputEventHandler() = default;

	virtual ~FStylusInputEventHandler() override;

	bool Register(TSharedRef<SWindow> InWindow);
	void ProcessPackets(TFunctionRef<void(const FStylusPacket&)> InProcessPacketFunc);

	/** Window the last registration was attempted for */
	TSharedPtr<SWindow> GetWindow() const;

	/** Whether an instance is attached and delivering packets */
	bool IsRegistered() const;

	//~ Begin IStylusInputEventHandler
	virtual FString GetName() override;
	virtual void OnPacket(const UE::StylusInput::FStylusInputPacket& InPacket, UE::StylusInput::IStylusInputInstance* InInstance) override;
	//~ End IStylusInputEventHandler

private:
	/** Detaches and releases the current instance, if any */
	void ReleaseInstance();

	/** Window the last registration was attempted for */
	TWeakPtr<SWindow> WindowWeak;

	/**
	 * Packets received since the last process, oldest first.
	 * Produced by the packet delivery thread in OnPacket, consumed by the game thread.
	 */
	TSpscQueue<FStylusPacket> PendingPackets;

	/** Instance currently attached, or null once detached. */
	std::atomic<UE::StylusInput::IStylusInputInstance*> Instance = nullptr;

	/** Failed attempts for the window above, reset when it changes or an attempt succeeds */
	int32 FailedAttemptCount = 0;
};

} // UE::Doodle
