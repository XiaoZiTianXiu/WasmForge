// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Input/DoodleSlateStylusInputEventHandler.h"
#include "IStylusInput.h"
#include "StylusInputPacket.h"
#include "StylusInputTabletContext.h"
#include "Features/IModularFeatures.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformTLS.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/EnumClassFlags.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

bool IsTouchingSurface(const StylusInput::FStylusInputPacket& InPacket)
{
	return InPacket.Type == StylusInput::EPacketType::OnDigitizer || InPacket.Type == StylusInput::EPacketType::StylusDown;
}

/** Determines whether the tablet supports normal pressure */
bool SupportsNormalPressure(const StylusInput::FStylusInputPacket& InPacket, StylusInput::IStylusInputInstance& InInstance)
{
	if (const TSharedPtr<StylusInput::IStylusInputTabletContext> TabletContext = InInstance.GetTabletContext(InPacket.TabletContextID))
	{
		return EnumHasAllFlags(TabletContext->GetSupportedProperties(), StylusInput::ETabletSupportedProperties::NormalPressure);
	}
	return false;
}

FStylusPacket MakePacket(const StylusInput::FStylusInputPacket& InPacket, bool bInSupportsPressure)
{
	TOptional<float> Pressure;
	if (bInSupportsPressure)
	{
		Pressure = FMath::Clamp(InPacket.NormalPressure, 0.f, 1.f);
	}

	return
		{
			.Position = { InPacket.X, InPacket.Y },
			.Pressure = Pressure,
			.bTouchingSurface = IsTouchingSurface(InPacket),
			.bBarrelButtonPressed = EnumHasAnyFlags(InPacket.PenStatus, StylusInput::EPenStatus::BarrelButtonPressed),
			.Time = FPlatformTime::Seconds(),
		};
}

} // Anonymous namespace
} // Private

FStylusInputEventHandler::~FStylusInputEventHandler()
{
	ReleaseInstance();
}

bool FStylusInputEventHandler::Register(TSharedRef<SWindow> InWindow)
{
	check(IsInGameThread());

	constexpr int32 MaxRegistrationAttempts = 3;

	if (WindowWeak != InWindow)
	{
		// Only one window is tracked at a time, so moving to another releases the current one
		ReleaseInstance();
		WindowWeak = InWindow;
		FailedAttemptCount = 0;
	}
	else if (IsRegistered() || FailedAttemptCount >= MaxRegistrationAttempts)
	{
		return IsRegistered();
	}

	StylusInput::IStylusInput* const StylusInputFeature = StylusInput::IStylusInput::GetPtr();

	UE::StylusInput::IStylusInputInstance* const NewInstance = StylusInputFeature ? StylusInputFeature->CreateInstance(*InWindow) : nullptr;
	if (!NewInstance)
	{
		++FailedAttemptCount;
		return false;
	}

	Instance.store(NewInstance, std::memory_order_release);

	// TODO: Currently only OnGameThread support, several handlers log an error when requesting Async, rather than gracefully failing.
	// This requires adding a StylusInput API to check whether Async is supported.
	if (!NewInstance->AddEventHandler(this, UE::StylusInput::EEventHandlerThread::OnGameThread))
	{
		ReleaseInstance();
		++FailedAttemptCount;
		return false;
	}

	FailedAttemptCount = 0;
	return true;
}

void FStylusInputEventHandler::ReleaseInstance()
{
	check(IsInGameThread());

	UE::StylusInput::IStylusInputInstance* const ReleasedInstance = Instance.exchange(nullptr, std::memory_order_acq_rel);
	if (ReleasedInstance)
	{
		// The stylus backends destroy their instances before the feature unregisters, so without it there is nothing left to release
		if (StylusInput::IStylusInput* const StylusInputFeature = StylusInput::IStylusInput::GetPtr())
		{
			ReleasedInstance->RemoveEventHandler(this);
			StylusInputFeature->ReleaseInstance(ReleasedInstance);
		}
	}

	// A delivery already past the instance check can still enqueue past this drain; only StylusInput can close that
	FStylusPacket Packet;
	while (PendingPackets.Dequeue(Packet))
	{
	}
}

void FStylusInputEventHandler::ProcessPackets(TFunctionRef<void(const FStylusPacket&)> InProcessPacketFunc)
{
	check(IsInGameThread());
	const int32 NumToProcess = PendingPackets.Num();

	FStylusPacket Packet;
	for (int32 Index = 0; Index < NumToProcess && PendingPackets.Dequeue(Packet); ++Index)
	{
		InProcessPacketFunc(Packet);
	}
}

TSharedPtr<SWindow> FStylusInputEventHandler::GetWindow() const
{
	return WindowWeak.Pin();
}

bool FStylusInputEventHandler::IsRegistered() const
{
	return Instance.load(std::memory_order_relaxed) != nullptr;
}

FString FStylusInputEventHandler::GetName()
{
	return TEXT("UE::Doodle::FStylusInputEventHandler");
}

void FStylusInputEventHandler::OnPacket(const UE::StylusInput::FStylusInputPacket& InPacket, UE::StylusInput::IStylusInputInstance* InInstance)
{
	if (InInstance && Instance.load(std::memory_order_acquire) == InInstance)
	{
		// Looked up per packet, as a tablet can reconnect under the same ID
		const bool bSupportsNormalPressure = Private::SupportsNormalPressure(InPacket, *InInstance);

		PendingPackets.Enqueue(Private::MakePacket(InPacket, bSupportsNormalPressure));
	}
}

} // UE::Doodle
