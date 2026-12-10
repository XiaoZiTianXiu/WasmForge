// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using Microsoft.Extensions.Logging;
using System.Text.RegularExpressions;

namespace EpicGames.LogMatchers
{
	partial class MsTestEventMatcher : ILogEventMatcher
	{
		[GeneratedRegex(@"^  \s*Failed [A-Za-z0-9_]+ (?:\(.*\) )?\[\d+ (?:s|ms)\]$")]
		private static partial Regex FailedRegex();

		[GeneratedRegex(@"^  \s*(?:Error Message|Stack Trace):$")]
		private static partial Regex DetailRegex();

		public LogEventMatch? Match(ILogCursor cursor)
		{
			if (cursor.IsMatch(FailedRegex()))
			{
				int lineCount = 1;
				while (cursor.IsMatch(lineCount, DetailRegex()) || cursor.IsHanging(lineCount, cursor.CurrentLine))
				{
					lineCount++;
				}
				while (lineCount > 0 && cursor.IsBlank(lineCount - 1))
				{
					lineCount--;
				}

				if (lineCount > 1)
				{
					LogEventBuilder builder = new(cursor, lineCount);
					return builder.ToMatch(LogEventPriority.High, LogLevel.Error, KnownLogEvents.MSTest);
				}
			}
			return null;
		}
	}
}
