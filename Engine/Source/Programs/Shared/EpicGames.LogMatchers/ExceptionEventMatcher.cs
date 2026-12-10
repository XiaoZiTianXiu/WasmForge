// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using Microsoft.Extensions.Logging;
using System.Text.RegularExpressions;

namespace EpicGames.LogMatchers
{
	/// <summary>
	/// Matches a generic C# exception
	/// </summary>
	partial class ExceptionEventMatcher : ILogEventMatcher
	{
		[GeneratedRegex(@"^\s*Unhandled Exception: ")]
		private static partial Regex UnhandledExceptionRegex();

		[GeneratedRegex(@"^\s*at ")]
		private static partial Regex AtRegex();

		/// <inheritdoc/>
		public LogEventMatch? Match(ILogCursor cursor)
		{
			if (cursor.IsMatch(UnhandledExceptionRegex()))
			{
				LogEventBuilder builder = new(cursor);
				while (builder.Current.IsMatch(1, AtRegex()))
				{
					builder.MoveNext();
				}
				return builder.ToMatch(LogEventPriority.Low, LogLevel.Error, KnownLogEvents.Exception);
			}
			return null;
		}
	}
}
