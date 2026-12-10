// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UBACloud.Providers
{
	/// <summary>
	/// Lifecycle state of a helper instance as reported by the cloud.
	/// </summary>
	public enum HelperStatus
	{
		/// <summary>
		/// Created but not yet booted.
		/// </summary>
		Starting,

		/// <summary>
		/// Booted and running.
		/// </summary>
		Running,

		/// <summary>
		/// Being deleted; no longer alive.
		/// </summary>
		Deleting,
	}

	/// <summary>
	/// One helper instance of the install.
	/// </summary>
	/// <param name="InstanceId">Cloud instance id.</param>
	/// <param name="PublicIp">Address UBT connects to.</param>
	/// <param name="Spot">True for a spot (preemptible) instance.</param>
	/// <param name="Created">Creation time reported by the cloud.</param>
	/// <param name="Status">Lifecycle state.</param>
	/// <param name="InGroup">False for an instance tagged with the install but not managed by either group.</param>
	public record Helper(string InstanceId, string PublicIp, bool Spot, DateTimeOffset Created, HelperStatus Status, bool InGroup);

	/// <summary>
	/// Snapshot of the install's helpers and group targets.
	/// </summary>
	/// <param name="Helpers">All helpers, including those being deleted.</param>
	/// <param name="SpotTarget">Target size of the spot group.</param>
	/// <param name="OnDemandTarget">Target size of the on-demand group.</param>
	/// <param name="SpotStockoutSignal">True when the cloud reports it cannot create spot instances.</param>
	public record HelperInventory(IReadOnlyList<Helper> Helpers, int SpotTarget, int OnDemandTarget, bool SpotStockoutSignal);
}
