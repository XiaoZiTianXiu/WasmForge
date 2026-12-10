// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Text.RegularExpressions;
using EpicGames.Core;
using Microsoft.Extensions.Logging;

namespace EpicGames.LogMatchers
{
	/// <summary>
	/// Matcher for engine crashes
	/// </summary>
	partial class CrashEventMatcher : ILogEventMatcher
	{
		[GeneratedRegex(@"ExitCode=(3|139|255)(?!\d)")]
		private static partial Regex ExitCodeRegex();

		[GeneratedRegex(@"^\s*[A-Za-z]+: Error: appError called: ")]
		private static partial Regex AppErrorRegex();

		[GeneratedRegex(@"^Assertion failed: ")]
		private static partial Regex AssertionFailedRegex();

		[GeneratedRegex("[Ee]rror:")]
		private static partial Regex ErrorRegex();

		[GeneratedRegex("[Ww]arning:")]
		private static partial Regex WarningRegex();

		public LogEventMatch? Match(ILogCursor cursor)
		{
			if (cursor.Contains("begin: stack for UAT"))
			{
				LogEventBuilder builder = new(cursor);
				for (int count = 0; count < 200; count++)
				{
					if (builder.Next.CurrentLine == null)
					{
						break;
					}
					builder.MoveNext();
					if (builder.Current.Contains("end: stack for UAT"))
					{
						return builder.ToMatch(LogEventPriority.BelowNormal, GetLogLevel(cursor), KnownLogEvents.Engine_Crash);
					}
				}
				// Found "begin: stack for UAT" but not the closing marker yet; return a partial
				// match so the parser waits for more data rather than falling through line-by-line.
				return builder.ToMatch(LogEventPriority.BelowNormal, GetLogLevel(cursor), KnownLogEvents.Engine_Crash, isComplete: false);
			}
			if (cursor.IsMatch(AppErrorRegex()))
			{
				LogEventBuilder builder = new(cursor);
				return builder.ToMatch(LogEventPriority.Normal, LogLevel.Error, KnownLogEvents.Engine_AppError);
			}
			if (cursor.IsMatch(AssertionFailedRegex()))
			{
				LogEventBuilder builder = new(cursor);
				return builder.ToMatch(LogEventPriority.Normal, LogLevel.Error, KnownLogEvents.Engine_AssertionFailed);
			}
			if (cursor.Contains("AutomationTool: Stack:"))
			{
				LogEventBuilder builder = new(cursor);
				while (builder.Current.Contains(1, "AutomationTool: Stack:"))
				{
					builder.MoveNext();
				}
				return builder.ToMatch(LogEventPriority.Low, LogLevel.Error, KnownLogEvents.AutomationTool_Crash);
			}

			Match? match;
			if (cursor.TryMatch(ExitCodeRegex(), out match))
			{
				LogEventBuilder builder = new(cursor);
				builder.Annotate("exitCode", match.Groups[1]);
				return builder.ToMatch(LogEventPriority.Low, LogLevel.Error, KnownLogEvents.AutomationTool_CrashExitCode);
			}
			return null;
		}

		static LogLevel GetLogLevel(ILogCursor cursor)
		{
			if (cursor.IsMatch(0, ErrorRegex()))
			{
				return LogLevel.Error;
			}
			else if (cursor.IsMatch(0, WarningRegex()))
			{
				return LogLevel.Warning;
			}
			else
			{
				return LogLevel.Information;
			}
		}
	}
}
