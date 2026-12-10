// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Text.RegularExpressions;
using EpicGames.Core;
using Microsoft.Extensions.Logging;

namespace EpicGames.LogMatchers
{
	partial class XoreaxEventMatcher : ILogEventMatcher
	{
		public const string PropertyName = "name";
		public const string PropertyAgent = "agent";
		public const string PropertyDuration = "duration";
		public const string PropertyStartTime = "startTime";

		[GeneratedRegex(@"\(BuildService.exe\) is not running")]
		private static partial Regex BuildServiceRegex();

		[GeneratedRegex(@"BUILD FAILED: (.*)xgConsole\.exe(.*)")]
		private static partial Regex XgConsoleRegex();

		[GeneratedRegex(@"^\s*--------------------Build System Error")]
		private static partial Regex BuildSystemErrorRegex();

		[GeneratedRegex(@"^(\s*)--------------------")]
		private static partial Regex BuildSystemErrorEndRegex();

		[GeneratedRegex(@"^\s*--------------------Build System Warning[- ]")]
		private static partial Regex BuildSystemWarningRegex();

		[GeneratedRegex(@"^(\s*)([^ ].*):")]
		private static partial Regex BuildSystemWarningNextRegex();

		[GeneratedRegex(@"^\d+ build system warning\(s\):")]
		private static partial Regex BuildSystemWarningSummaryRegex();

		[GeneratedRegex(@"^(\s*-\s*)([^ ].*)")]
		private static partial Regex BuildSystemWarningSummaryNextRegex();

		[GeneratedRegex(@"^\s*WARNING: \d+ items \([^\)]*\) removed from the cache due to reaching the cache size limit")]
		private static partial Regex CacheWarningRegex();

		[GeneratedRegex(@"^\s*WARNING: Several items removed from the cache due to reaching the cache size limit")]
		private static partial Regex CacheWarning2Regex();

		[GeneratedRegex(@"^\s*WARNING: The Build Cache is close to full")]
		private static partial Regex CacheWarning3Regex();

		[GeneratedRegex("Failed to connect to Coordinator")]
		private static partial Regex FailedToConnectCoordinatorRegex();

		[GeneratedRegex("Failed to connect to Primary Coordinator")]
		private static partial Regex FailedToConnectPrimaryCoordinatorRegex();

		public LogEventMatch? Match(ILogCursor cursor)
		{
			if (cursor.IsMatch(CacheWarningRegex()) || cursor.IsMatch(CacheWarning2Regex()) || cursor.IsMatch(CacheWarning3Regex()))
			{
				LogEventBuilder builder = new(cursor);
				return builder.ToMatch(LogEventPriority.High, LogLevel.Information, KnownLogEvents.Systemic_Xge_CacheLimit);
			}

			if (cursor.IsMatch(BuildServiceRegex()))
			{
				LogEventBuilder builder = new(cursor);
				return builder.ToMatch(LogEventPriority.High, LogLevel.Information, KnownLogEvents.Systemic_Xge_ServiceNotRunning);
			}

			if (cursor.IsMatch(XgConsoleRegex()))
			{
				LogEventBuilder builder = new(cursor);
				return builder.ToMatch(LogEventPriority.High, LogLevel.Error, KnownLogEvents.Systemic_Xge_BuildFailed);
			}

			if (cursor.IsMatch(BuildSystemErrorRegex()))
			{
				LogEventBuilder builder = new(cursor);
				builder.MoveNext();

				for (int idx = 0; idx < 100; idx++)
				{
					if (builder.Current.IsMatch(idx, BuildSystemErrorEndRegex()))
					{
						builder.MoveNext(idx);
						break;
					}
				}

				return builder.ToMatch(LogEventPriority.High, LogLevel.Error, KnownLogEvents.Systemic_Xge);
			}

			if (cursor.IsMatch(BuildSystemWarningRegex()))
			{
				LogEventBuilder builder = new(cursor);
				if (builder.Next.TryMatch(BuildSystemWarningNextRegex(), out Match? prefix))
				{
					builder.MoveNext();

					string message = prefix.Groups[2].Value;

					EventId eventId = KnownLogEvents.Systemic_Xge;
					if (FailedToConnectCoordinatorRegex().IsMatch(message) || FailedToConnectPrimaryCoordinatorRegex().IsMatch(message))
					{
						eventId = KnownLogEvents.Systemic_Xge_Standalone;
					}

					Regex prefixPattern = new($"^{Regex.Escape(prefix.Groups[1].Value)}\\s");
					while (builder.Next.IsMatch(prefixPattern))
					{
						builder.MoveNext();
					}

					return builder.ToMatch(LogEventPriority.High, LogLevel.Information, eventId);
				}
			}

			if (cursor.IsMatch(BuildSystemWarningSummaryRegex()))
			{
				LogEventBuilder builder = new(cursor);
				if (builder.Next.TryMatch(BuildSystemWarningSummaryNextRegex(), out Match? prefix))
				{
					builder.MoveNext();

					string message = prefix.Groups[2].Value;

					EventId eventId = KnownLogEvents.Systemic_Xge;
					if (FailedToConnectPrimaryCoordinatorRegex().IsMatch(message))
					{
						eventId = KnownLogEvents.Systemic_Xge_Standalone;
					}

					Regex prefixPattern = new($"^{Regex.Escape(prefix.Groups[1].Value)}\\s");
					while (builder.Next.IsMatch(prefixPattern))
					{
						builder.MoveNext();
					}

					return builder.ToMatch(LogEventPriority.High, LogLevel.Information, eventId);
				}
			}

			return null;
		}
	}
}
