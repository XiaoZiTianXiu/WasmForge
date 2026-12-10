// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Text.RegularExpressions;
using EpicGames.Core;
using Microsoft.Extensions.Logging;

namespace EpicGames.LogMatchers
{
	/// <summary>
	/// Matches events formatted as UE log channel output
	/// </summary>
	partial class LogChannelEventMatcher : ILogEventMatcher
	{
		[GeneratedRegex(
			@"^(\s*)" +
			@"(?:\[[\d\.\-: ]+\])*" +
			@"(?<channel>[a-zA-Z_][a-zA-Z0-9_]*):\s*" +
			@"(?<severity>Error|Warning|Display): "
		)]
		private static partial Regex PatternRegex();

		[GeneratedRegex(@"\[Callstack\]")]
		private static partial Regex CallstackLineRegex();

		[GeneratedRegex(@"=== Critical error: ===|=== Handled ensure: ===")]
		private static partial Regex CrashHeaderRegex();

		// Extracts the assertion/ensure condition and filename for platform-agnostic hashing
		[GeneratedRegex(
			@"(?<type>Assertion failed|Ensure condition failed): (?<condition>.+?)\s+\[File:(?:.*[/\\])?(?<file>[^\]]+)\]")]
		private static partial Regex AssertRegex();

		// Matches blank log channel lines like "LogWindows: Error:" that UE appends as padding after crash output
		[GeneratedRegex(
			@"^(\s*)" +
			@"(?:\[[\d\.\-: ]+\])*" +
			@"[a-zA-Z_][a-zA-Z0-9_]*:\s*" +
			@"(?:Error|Warning|Display):\s*$"
		)]
		private static partial Regex BlankChannelLineRegex();

		/// <inheritdoc/>
		public LogEventMatch? Match(ILogCursor input)
		{
			if (input.TryMatch(PatternRegex(), out Match? match))
			{
				if (input.Contains("There is not enough space on the disk."))
				{
					return new LogEventBuilder(input).ToMatch(LogEventPriority.Low, LogLevel.Error, KnownLogEvents.Systemic_OutOfDiskSpace);
				}

				LogEventBuilder builder = new(input);
				builder.Annotate(match.Groups["channel"], LogEventMarkup.Channel);
				builder.Annotate(match.Groups["severity"], LogEventMarkup.Severity);

				LogLevel level = match.Groups["severity"].Value switch
				{
					"Error" => LogLevel.Error,
					"Warning" => LogLevel.Warning,
					_ => LogLevel.Information,
				};

				// Crash header with callstack: consume header + context + all [Callstack] frames + trailing blank lines
				if (CrashHeaderRegex().IsMatch(input.CurrentLine ?? ""))
				{
					int callstackOffset = -1;
					for (int i = 1; i <= 20; i++)
					{
						if (!input.TryGetLine(i, out string? line))
						{
							break;
						}
						if (line.Contains("[Callstack]", System.StringComparison.Ordinal))
						{
							callstackOffset = i;
							break;
						}
					}

					if (callstackOffset > 0)
					{
						builder.AddProperty("Callstack", true);

						// Scan intermediate lines for an assertion/ensure message to use as
						// a platform-agnostic summary for cross-platform issue matching
						for (int j = 1; j < callstackOffset; j++)
						{
							if (input.TryGetLine(j, out string? intermediateLine))
							{
								Match assertMatch = AssertRegex().Match(intermediateLine);
								if (assertMatch.Success)
								{
									string summary = $"{assertMatch.Groups["type"].Value}: {assertMatch.Groups["condition"].Value.Trim()} [{assertMatch.Groups["file"].Value}]";
									builder.AddProperty("CrashSummary", summary);
									break;
								}
							}
						}

						// Skip directly to the first [Callstack] line using the known offset
						builder.MoveNext(callstackOffset - 1);
						while (builder.Next.IsMatch(CallstackLineRegex()))
						{
							builder.MoveNext();
						}
						while (builder.Next.IsMatch(BlankChannelLineRegex()))
						{
							builder.MoveNext();
						}
						return builder.ToMatch(LogEventPriority.Low, level, KnownLogEvents.Engine_LogChannel);
					}
				}

				// [Callstack] line without preceding header: group consecutive frames + trailing blank lines
				if (CallstackLineRegex().IsMatch(input.CurrentLine ?? ""))
				{
					builder.AddProperty("Callstack", true);
					while (builder.Next.IsMatch(CallstackLineRegex()))
					{
						builder.MoveNext();
					}
					while (builder.Next.IsMatch(BlankChannelLineRegex()))
					{
						builder.MoveNext();
					}
					return builder.ToMatch(LogEventPriority.Low, level, KnownLogEvents.Engine_LogChannel);
				}

				return builder.ToMatchWithHangingLines(LogEventPriority.Low, level, KnownLogEvents.Engine_LogChannel);

			}
			return null;
		}
	}
}
