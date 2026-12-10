// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace Gauntlet
{
	/// <summary>
	/// Optional integration contract for device-farm-specific handling of iOS devices.
	/// <see cref="TargetDeviceIOS"/> discovers implementations via
	/// <see cref="Gauntlet.Utils.InterfaceHelpers"/> and calls them at the matching lifecycle points.
	/// Licensees can implement this to integrate their own device farms (host pairing, IP discovery,
	/// telemetry). When no implementation is registered, <see cref="TargetDeviceIOS"/> uses the
	/// baseline behaviour.
	/// </summary>
	public interface IIOSDeviceFarmProvider
	{
		/// <summary>Called during device construction. Return the device's IP if known, null otherwise.</summary>
		string QueryIPAddress(string UUID);

		/// <summary>Called immediately before Connect(). Set up any host-side pairing state.</summary>
		void SetUpHostPairing(string UUID);

		/// <summary>Called during Dispose(). Clean up host-side pairing state for this device.</summary>
		void CleanUpHostPairing(string UUID);

		/// <summary>On-demand: query the device's last-known battery info. Returns null if unavailable.</summary>
		IOSDeviceBatteryInfo QueryBatteryInfo(string UUID);
	}
}
