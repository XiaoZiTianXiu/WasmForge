// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Text.RegularExpressions;
using EpicGames.Core;
using Microsoft.Extensions.Logging;

namespace EpicGames.LogMatchers
{
	/// <summary>
	/// Matches events formatted as UE log channel output by the localization commandlet
	/// </summary>
	partial class LocalizationEventMatcher : ILogEventMatcher
	{
		[GeneratedRegex(
			@"^(\s*)" +
			@"(?:\[[\d\.\-: ]+\])*" +
			@"(?<channel>LogLocTextHelper|LogGatherTextFromSourceCommandlet):\s*" +
			@"(?<severity>Error|Warning|Display):\s+" +
			@"(?<file>([a-zA-Z]:)?[^:/\\]*[/\\][^:]+[^\)])" +
			@"(?:\((?<line>\d+)\))?" +
			@":")]
		private static partial Regex PatternRegex();

		[GeneratedRegex(@": See conflicting location\.\s*$")]
		private static partial Regex TrailingRegex();

		/// <inheritdoc/>
		public LogEventMatch? Match(ILogCursor input)
		{
			Match? match;
			if (input.TryMatch(PatternRegex(), out match))
			{
				LogLevel level = match.Groups["severity"].Value switch
				{
					"Error" => LogLevel.Error,
					"Warning" => LogLevel.Warning,
					_ => LogLevel.Information,
				};

				LogEventBuilder builder = new(input);
				Annotate(builder, match);

				if (builder.IsNextLineAligned() && builder.Next.TryMatch(PatternRegex(), out match) && builder.Next.IsMatch(TrailingRegex()))
				{
					builder.MoveNext();
					Annotate(builder, match);
				}

				return builder.ToMatch(LogEventPriority.High, level, KnownLogEvents.Engine_Localization);
			}
			return null;
		}

		static void Annotate(LogEventBuilder builder, Match match)
		{
			builder.Annotate(match.Groups["channel"], LogEventMarkup.Channel);
			builder.Annotate(match.Groups["severity"], LogEventMarkup.Severity);
			builder.AnnotateSourceFile(match.Groups["file"], "Engine");
			builder.Annotate(match.Groups["line"], LogEventMarkup.LineNumber);
		}
	}
}
