// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Logging/LogCategory.h"
#include "Misc/DateTime.h"
#include "Misc/Timespan.h"

template <typename T> class TCircularQueue;
template <typename T, typename Deleter> class TUniquePtr;

namespace UE::Net
{
	struct FReceivedPacket;

	class IIngressFlowControl
	{
	public:
		IIngressFlowControl() = default;
		IIngressFlowControl(IIngressFlowControl&&) = default;
		IIngressFlowControl(const IIngressFlowControl&) = default;
		IIngressFlowControl& operator=(IIngressFlowControl&&) = default;
		IIngressFlowControl& operator=(const IIngressFlowControl&) = default;
		virtual ~IIngressFlowControl() = default;

		// Called once per tick (frame) before processing incoming packets.
		virtual void ApplyFlowControl(TCircularQueue<UE::Net::FReceivedPacket>& Queue) = 0;

		// Called for each packet processed by the network layer (above).
		virtual void OnPacketProcessed(const FTimespan PacketProcessingTime) {}
	};

	// Create & return an ingress flow controller based on the current configuration.
	TUniquePtr<IIngressFlowControl> MakeIngressFlowController();

	// Base flow control implementation that handles common functionality like initializing the minimum packets to deliver.
	// Derived classes are responsible for ensuring MinPacketsToDeliver is adhered to in their ApplyFlowControl() implementation.
	class FIngressFlowControlBase : public IIngressFlowControl
	{
	public:
		FIngressFlowControlBase();

		uint32 GetMinPacketsToDeliver() const { return MinPacketsToDeliver; }

	private:
		uint32 MinPacketsToDeliver = 1;
	};

	// Flow control algorithm that drops all packets that have been queued longer than the target delay (or there are fewer than the configured
	// minimum).
	class FTargetDurationFlowControl final : public FIngressFlowControlBase
	{
	public:
		// Construct using the default target delay, which is the target frame duration (typically 33 ms). May be overridden by CVar.
		FTargetDurationFlowControl();
		explicit FTargetDurationFlowControl(const FTimespan InTargetDuration);

		virtual void ApplyFlowControl(TCircularQueue<UE::Net::FReceivedPacket>& Queue) override;

	private:
		FTimespan TargetDuration;
	};

	// Controlled Delay flow control (CoDel).
	// Active Queue Management (AQM) flow control algorithm that maintains low latency without harming maximum throughput.
	// Detects bufferbloat-induced latency and drops packets to provide backpressure to allow bloated buffers to drain back to their optimal level.
	// Based on standard Controlled Delay specified in RFC 8289 and widely implemented.
	class FCoDelFlowControl final : public FIngressFlowControlBase
	{
	public:
		static const FTimespan DefaultTarget;
		static const FTimespan DefaultInterval;

		FCoDelFlowControl();
		explicit FCoDelFlowControl(const FTimespan InTarget);

		// Update queue manager state and drop packets from queue as determined by the algorithm.
		virtual void ApplyFlowControl(TCircularQueue<UE::Net::FReceivedPacket>& Queue) override;

	private:
		// Get time since the packet arrived (ie. sojourn duration).
		FTimespan GetSojournDuration(const UE::Net::FReceivedPacket& Packet, const double PlatformTimeNow) const;

		// RFC 8289 calls this function control_law().
		FDateTime GetNextDropTimeUTC(const FDateTime NowUTC, const uint32 Count) const;

		// Whether it is OK to drop this packet, ie. whether the sojourn time has been more than TARGET for at least INTERVAL.
		// RFC 8289 calls this function dodequeue().
		bool IsOkToDrop(FTimespan const Sojourn, FDateTime const NowUTC, const uint32 QueuedPacketCount);

		// Drop the packet at the head of the queue and update drop counter.
		void DropPacket(TCircularQueue<UE::Net::FReceivedPacket>& Queue);

		// "Constants" (Initialized by CVar, then constant for the life of the flow control instance).
		FTimespan Target = DefaultTarget;
		FTimespan Interval = DefaultInterval;

		// Per-queue state (RFC 8289 § 5.2):
		FDateTime FirstAboveTimeUTC; //!< Time to declare sojourn time above TARGET
		FDateTime NextDropUTC; //!< Time to drop next packet
		uint32 DropCount = 0; //!< Packets dropped in drop state (RFC: Count)
		uint32 LastDropCount = 0; //!< Count from previous iteration (RFC: LastCount)
		bool bDropping = false; //!< Currently in drop state
	};

	// Aggressive flow controller that reduces the number of packets accepted per tick whenever packet processing takes longer than the target
	// duration. Slowly ramps the limit back up when packet processing completes within the target duration.
	class FAggroFlowControl final : public FIngressFlowControlBase
	{
	public:
		FAggroFlowControl();

		virtual void ApplyFlowControl(TCircularQueue<UE::Net::FReceivedPacket>& Queue) override;
		virtual void OnPacketProcessed(const FTimespan PacketProcessingTime) override;

	private:
		FTimespan TargetProcessingTime = FTimespan::FromMilliseconds(10);
		FTimespan AverageTimePerPacket{};
		uint32 PacketsProcessedThisTick = 0;
		uint32 PermittedPacketsPerTick = 1;
		uint32 MaxPacketsPerTick = 100; // Hard limit
	};

} // namespace UE::Net
