// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace HordeServer.Notifications.Sinks
{
	/// <summary>
	/// Context passed to ISlackActionHandler when a block_actions event is received.
	/// Channel and MessageTs come from the Slack payload — the message the button belongs to.
	/// </summary>
	public record SlackActionContext(
		string ActionValue,
		string? UserId,
		string? TriggerId,
		string? Channel,
		string? MessageTs);

	/// <summary>
	/// Plugin-extensible handler for Slack block_actions received via Socket Mode.
	/// Registered via DI; SlackNotificationSink routes unhandled actions by prefix match.
	/// </summary>
	public interface ISlackActionHandler
	{
		/// <summary>Prefix to match against action.Value (e.g. "horde_ai_").</summary>
		string ActionPrefix { get; }

		/// <summary>Handle the action. Called when action.Value starts with ActionPrefix.</summary>
		Task HandleAsync(SlackActionContext context, CancellationToken ct);
	}
}
