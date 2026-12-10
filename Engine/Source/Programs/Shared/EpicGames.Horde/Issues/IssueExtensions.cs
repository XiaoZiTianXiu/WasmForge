// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using EpicGames.Core;
using Microsoft.Extensions.Logging;

namespace EpicGames.Horde.Issues
{
	/// <summary>
	/// Extension methods for logging issue data
	/// </summary>
	public static class IssueExtensions
	{
		/// <summary>
		/// Adds an issue fingerprint to a log event
		/// </summary>
		/// <param name="logEvent">Log event to modify</param>
		/// <param name="fingerprint">Fingerprint for the issue</param>
		public static void AddIssueFingerprint(this LogEvent logEvent, IssueFingerprint fingerprint)
			=> logEvent.AddProperty("@$issue", fingerprint);

		/// <summary>
		/// Enters a scope which annotates log messages with the supplied issue fingerprint
		/// </summary>
		/// <param name="logger">Logger device to operate on</param>
		/// <param name="fingerprint">Fingerprint for the issue</param>
		/// <returns>Disposable object for the lifetime of this scope</returns>
		public static IDisposable? BeginIssueScope(this ILogger logger, IssueFingerprint fingerprint)
		{
			Dictionary<string, object> properties = new(1);
			properties.Add("@$issue", fingerprint);

			return logger.BeginScope(properties);
		}
	}
}
