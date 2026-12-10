// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Text.RegularExpressions;
using EpicGames.Core;
using Microsoft.Extensions.Logging;

namespace EpicGames.LogMatchers
{
	/// <summary>
	/// Matcher for Gradle errors
	/// </summary>
	partial class GradleEventMatcher : ILogEventMatcher
	{
		[GeneratedRegex(@"^\s*FAILURE:")]
		private static partial Regex FailureRegex();

		[GeneratedRegex(@"^\s*$")]
		private static partial Regex BlankRegex();

		[GeneratedRegex(@"^(\s*)\*")]
		private static partial Regex IndentRegex();

		public LogEventMatch? Match(ILogCursor cursor)
		{
			if (cursor.IsMatch(FailureRegex()))
			{
				int maxOffset = 1;
				for (; ; )
				{
					int newMaxOffset = maxOffset;
					while (cursor.IsMatch(newMaxOffset, BlankRegex()))
					{
						newMaxOffset++;
					}

					Match? match;
					if (!cursor.TryMatch(newMaxOffset, IndentRegex(), out match))
					{
						break;
					}
					maxOffset = newMaxOffset + 1;

					while (cursor.IsMatch(maxOffset, new Regex($"^{match.Groups[1].Value}")))
					{
						maxOffset++;
					}
				}

				LogEventBuilder builder = new(cursor, maxOffset);
				return builder.ToMatch(LogEventPriority.Normal, LogLevel.Error, KnownLogEvents.AutomationTool);
			}

			return null;
		}
	}
}

