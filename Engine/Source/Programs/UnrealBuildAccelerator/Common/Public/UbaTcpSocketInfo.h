// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace uba
{
	////////////////////////////////////////////////////////////////////////////////////////////////////

	struct TcpSocketInfo
	{
		u32 rttUs = 0;             // Smoothed round trip time
		u32 mss = 0;               // Effective max segment size (~1448 normal, ~8949 jumbo frames)
		u64 cwndBytes = 0;         // Congestion window
		u64 sndWndBytes = 0;       // Peer receive window
		u64 busyTimeUs = 0;        // Time with unacked data in flight (denominator for the stall times below)
		u64 rwndLimitedUs = 0;     // Time send was stalled waiting on peer receive window
		u64 sndbufLimitedUs = 0;   // Time send was stalled waiting on local send buffer
		u64 totalRetrans = 0;      // Retransmitted segments over the connection lifetime
		bool timestampsEnabled = false; // Needed for PAWS/high throughput; without it the 2^32 sequence space limits safe rate
		bool valid = false;
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
