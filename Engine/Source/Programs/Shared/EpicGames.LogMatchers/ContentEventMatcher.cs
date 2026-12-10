// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Text.RegularExpressions;
using EpicGames.Core;
using Microsoft.Extensions.Logging;

namespace EpicGames.LogMatchers
{
	/// <summary>
	/// Matches compile errors and annotates with the source file path and revision
	/// </summary>
	partial class ContentEventMatcher : ILogEventMatcher
	{
		[GeneratedRegex("Error:|Warning:")]
		private static partial Regex ErrorWarningRegex();

		[GeneratedRegex(
			@"^\s*" +
			@"(?:\[[\d\.\-: ]+\])*" +
			@"(?<channel>[a-zA-Z0-9]+):\s+" +
			@"(?<severity>Error:|Warning:)\s+" +
			@"(?:\[AssetLog\] )?" +
			@"(?<asset>(?:[a-zA-Z]:)?[^:]+(?:.uasset|.umap)):\s*" +
			@"(?<message>.*)")]
		private static partial Regex PatternRegex();

		/// <inheritdoc/>
		public LogEventMatch? Match(ILogCursor input)
		{
			// Do the match in two phases so we can early out if the strings "error" or "warning" are not present. The patterns before these strings can
			// produce many false positives, making them very slow to execute.
			if (input.IsMatch(ErrorWarningRegex()))
			{
				Match? match = PatternRegex().Match(input.CurrentLine!);
				if (match.Success)
				{
					LogEventBuilder builder = new(input);
					builder.Annotate(match.Groups["channel"], LogEventMarkup.Channel);
					builder.Annotate(match.Groups["severity"], LogEventMarkup.Severity);
					builder.AnnotateAsset(match.Groups["asset"]);
					builder.Annotate(match.Groups["message"], LogEventMarkup.Message);

					return builder.ToMatchWithHangingLines(LogEventPriority.AboveNormal, GetLogLevelFromSeverity(match), KnownLogEvents.Engine_AssetLog);
				}
			}
			return null;
		}

		static LogLevel GetLogLevelFromSeverity(Match match)
		{
			string severity = match.Groups["severity"].Value;
			if (severity.Equals("Warning:", StringComparison.Ordinal))
			{
				return LogLevel.Warning;
			}
			else
			{
				return LogLevel.Error;
			}
		}
	}
}
