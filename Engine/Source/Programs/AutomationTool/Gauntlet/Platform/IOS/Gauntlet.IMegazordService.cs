// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Threading.Tasks;

#nullable enable

namespace Gauntlet
{
	/// <summary>
	/// Snapshot of an iOS device's battery state returned by Megazord. All values are last-known
	/// readings recorded by the device farm; freshness depends on the Megazord update cadence.
	/// </summary>
	public class IOSDeviceBatteryInfo
	{
		/// <summary>Battery cycle count (lifetime number of full charge cycles).</summary>
		public int CycleCount { get; set; }

		/// <summary>Battery design capacity in mAh.</summary>
		public int DesignCapacityMah { get; set; }

		/// <summary>True if the device is connected to an external power source.</summary>
		public bool ExternalConnected { get; set; }

		/// <summary>True if the battery is reported as fully charged.</summary>
		public bool FullyCharged { get; set; }

		/// <summary>True if the battery is currently charging.</summary>
		public bool IsCharging { get; set; }

		/// <summary>Battery level as a percentage (0-100).</summary>
		public int LevelPercent { get; set; }

		/// <summary>Battery temperature in Celsius.</summary>
		public int TemperatureCelsius { get; set; }
	}

	/// <summary>
	/// iOS-specific portion of the <see cref="IMegazordService"/> contract.
	/// </summary>
	public partial interface IMegazordService
	{
		/// <summary>
		/// Get the base64-encoded lockdown pair record plist for an iOS device by its UUID/serial.
		/// Returns null if the device is not found or has no lockdown key.
		/// </summary>
		/// <param name="Serial">iOS device UDID</param>
		Task<string?> GetDeviceLockdownKeyAsync(string Serial);

		/// <summary>
		/// Get the base64-encoded SystemConfiguration plist for the host that paired the iOS device.
		/// Decoded contents are written to <c>/var/db/lockdown/SystemConfiguration.plist</c>.
		/// Returns null if the device is not found or has no system_config recorded.
		/// </summary>
		/// <param name="Serial">iOS device UDID</param>
		Task<string?> GetDeviceSystemConfigAsync(string Serial);

		/// <summary>
		/// Get the latest known battery state for an iOS device (cycle count, level, charging status,
		/// battery temperature, etc.). Returns null if the device is not found or the call fails.
		/// </summary>
		/// <param name="Serial">iOS device UDID</param>
		Task<IOSDeviceBatteryInfo?> GetDeviceBatteryInfoAsync(string Serial);
	}
}
