// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UBACloud.Leases
{
	/// <summary>
	/// Registration sent by a helper agent at boot.
	/// </summary>
	/// <param name="IdentityToken">Cloud-signed instance identity document.</param>
	/// <param name="BootId">Random id of this boot; part of the agent secret.</param>
	/// <param name="Cores">Logical cores of the helper.</param>
	/// <param name="ComputePort">Listener port; honoured only with the fake cloud.</param>
	/// <param name="AdvertiseIp">Address UBT should connect to; honoured only with the fake cloud.</param>
	public sealed record RegisterRequest(string IdentityToken, Guid BootId, int Cores, int ComputePort, string? AdvertiseIp);

	/// <summary>
	/// Reply to a successful registration. Carries the agent secret, so it is sent once and never logged.
	/// </summary>
	/// <param name="AgentSecretHex">Agent secret of this boot as lowercase hex.</param>
	/// <param name="InstanceId">Instance id taken from the identity document.</param>
	/// <param name="HeartbeatSeconds">Interval between heartbeats.</param>
	/// <param name="WarmMinutes">Idle time after which the broker retires the helper.</param>
	public sealed record RegisterResponse(string AgentSecretHex, string InstanceId, int HeartbeatSeconds, int WarmMinutes);

	/// <summary>
	/// Periodic heartbeat, also used to report preemption. Authenticated by <see cref="Mac"/>.
	/// </summary>
	/// <param name="InstanceId">Instance id from the registration.</param>
	/// <param name="BootId">Boot id from the registration.</param>
	/// <param name="State">An <see cref="AgentState"/> name.</param>
	/// <param name="LeaseId">Lease currently attached, if any.</param>
	/// <param name="Ts">Agent time in unix seconds.</param>
	/// <param name="Mac"><see cref="LeaseCrypto.HeartbeatMac"/> over the other fields.</param>
	public sealed record HeartbeatRequest(string InstanceId, Guid BootId, string State, string? LeaseId, long Ts, string Mac);

	/// <summary>
	/// Reply to a heartbeat.
	/// </summary>
	/// <param name="Action"><see cref="ActionNone"/>, or <see cref="ActionRetire"/> when the broker is deleting the helper.</param>
	public sealed record HeartbeatResponse(string Action)
	{
		/// <summary>Keep running.</summary>
		public const string ActionNone = "None";

		/// <summary>Take no new leases; the broker is deleting the helper.</summary>
		public const string ActionRetire = "Retire";
	}
}
