// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using Microsoft.Extensions.Logging;
using System.Text.RegularExpressions;

namespace EpicGames.LogMatchers
{
	partial class SystemicEventMatcher : ILogEventMatcher
	{
		[GeneratedRegex(@"^\s*LogDerivedDataCache: Warning:")]
		private static partial Regex DdcRegex();

		[GeneratedRegex(@"^\s*ERROR: Error: EC_OK")]
		private static partial Regex PdbUtilRegex();

		[GeneratedRegex(@"^\s*ERROR:\s*$")]
		private static partial Regex PdbUtilSuffixRegex();

		[GeneratedRegex(@"RoboMerge\/gates.*already locked on Commit Server by buildmachine")]
		private static partial Regex RoboMergeRegex();

		[GeneratedRegex(@"ERROR: System\.IO\.IOException: Host is down")]
		private static partial Regex HostDownRegex();

		[GeneratedRegex(@"^\s*ERROR: Missing local or shared file list.*\.xml")]
		private static partial Regex MissingFileListRegex();

		[GeneratedRegex(@"UbaCache (.*) - Timed out after .* waiting for message response from server")]
		private static partial Regex UbaCacheResponseTimeoutRegex();

		public LogEventMatch? Match(ILogCursor cursor)
		{
			if (cursor.IsMatch(DdcRegex()))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.High, LogLevel.Information, KnownLogEvents.Systemic_SlowDDC);
			}
			if (cursor.IsMatch(PdbUtilRegex()))
			{
				LogEventBuilder builder = new(cursor);
				while (builder.Next.IsMatch(PdbUtilSuffixRegex()))
				{
					builder.MoveNext();
				}
				return builder.ToMatch(LogEventPriority.High, LogLevel.Information, KnownLogEvents.Systemic_PdbUtil);
			}
			if (cursor.Contains("failed to submit"))
			{
				if (cursor.CurrentLineNumber != cursor.MatchForwardsLimited(cursor.CurrentLineNumber, RoboMergeRegex(), 5))
				{
					return new LogEventBuilder(cursor).ToMatch(LogEventPriority.Low, LogLevel.Information, KnownLogEvents.Systemic_RoboMergeGateLocked);
				}
			}
			if (cursor.IsMatch(HostDownRegex()))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.Low, LogLevel.Information, KnownLogEvents.Systemic_HostDownIOException);
			}
			if (cursor.Contains("LogXGEController: Warning: XGEControlWorker.exe does not exist"))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.High, LogLevel.Information, KnownLogEvents.Systemic_MissingXgeControlWorker);
			}

			if (cursor.IsMatch(MissingFileListRegex()))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.High, LogLevel.Error, KnownLogEvents.Systemic_MissingFileList);
			}

			if (cursor.IsMatch(UbaCacheResponseTimeoutRegex()))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.High, LogLevel.Warning, KnownLogEvents.Systemic_UbaCacheResponseTimeout);
			}

			if (cursor.Contains("SignTool Error: The specified timestamp server either could not be reached or"))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.Normal, LogLevel.Information, KnownLogEvents.Systemic_SignToolTimeStampServer);
			}
			else if (cursor.Contains("SignTool Error: An error occurred while attempting to sign"))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.Normal, LogLevel.Information, KnownLogEvents.Systemic_SignTool);
			}
			if (cursor.Contains("SignTool Error: SignedCode::Sign returned error: 0x80090027"))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.Normal, LogLevel.Warning, KnownLogEvents.Systemic_SignTool);
			}

			// Common signing service issues, drop to a warning so they can still be tracked but tagg as systemic
			if (cursor.Contains("Error: SignerSign() failed"))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.Normal, LogLevel.Warning, KnownLogEvents.Systemic_SignTool);
			}
			if (cursor.Contains("SignTool Error: An unexpected internal error has occurred"))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.Normal, LogLevel.Warning, KnownLogEvents.Systemic_SignTool);
			}
			if (cursor.Contains("SignTool Error: No certificates were found that met all the given criteria."))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.Normal, LogLevel.Warning, KnownLogEvents.Systemic_SignTool);
			}
			if (cursor.Contains("SignTool Error: An error occurred while attempting to load the signing"))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.Normal, LogLevel.Warning, KnownLogEvents.Systemic_SignTool);
			}
			if (cursor.Contains("Attempting to fix RTService..."))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.Normal, LogLevel.Warning, KnownLogEvents.Systemic_SignTool);
			}
			if (cursor.Contains("Attempted fix to signing service failed, retry attempt"))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.Normal, LogLevel.Warning, KnownLogEvents.Systemic_SignTool);
			}
			if (cursor.Contains("RTService service in an unhealthy state, attempting remediation."))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.Normal, LogLevel.Warning, KnownLogEvents.Systemic_SignTool);
			}
			if (cursor.Contains("Unknown failure condition from signtool, assuming service is healthy."))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.Normal, LogLevel.Warning, KnownLogEvents.Systemic_SignTool);
			}
			if (cursor.Contains("RTService Service is not running, starting..."))
			{
				return new LogEventBuilder(cursor).ToMatch(LogEventPriority.Normal, LogLevel.Warning, KnownLogEvents.Systemic_SignTool);
			}

			return null;
		}
	}
}
