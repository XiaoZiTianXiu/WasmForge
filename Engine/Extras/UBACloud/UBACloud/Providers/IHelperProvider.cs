// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UBACloud.Providers
{
	/// <summary>
	/// The broker's only path to a cloud's compute and firewall APIs.
	/// </summary>
	public interface IHelperProvider
	{
		/// <summary>
		/// Lists the install's helpers and the current group targets.
		/// </summary>
		Task<HelperInventory> ListAsync(CancellationToken ct);

		/// <summary>
		/// Sets the target sizes of the spot and on-demand groups.
		/// </summary>
		Task SetTargetAsync(int spot, int onDemand, CancellationToken ct);

		/// <summary>
		/// Deletes one specific instance. Its group's target drops by one at once, or, where a deleting instance stays a group
		/// member until it is gone (Azure), on a later <see cref="SetTargetAsync"/> after the instance has left the listing.
		/// </summary>
		Task DeleteAsync(string instanceId, CancellationToken ct);

		/// <summary>
		/// Verifies a helper's identity document and returns its instance id, or null when invalid.
		/// </summary>
		Task<string?> VerifyIdentityAsync(string token, CancellationToken ct);

		/// <summary>
		/// Opens the helper ports to <paramref name="cidr"/> until <paramref name="until"/>, extending an existing rule for the same address.
		/// </summary>
		Task AllowIpAsync(string instanceId, string cidr, DateTimeOffset until, CancellationToken ct);

		/// <summary>
		/// Deletes broker-created rules whose expiry is before <paramref name="now"/>.
		/// </summary>
		Task RevokeExpiredAsync(DateTimeOffset now, CancellationToken ct);
	}
}
