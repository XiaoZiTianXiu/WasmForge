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
	partial class SourceFileLineEventMatcher : ILogEventMatcher
	{
		const string SeverityPattern =
			"(?<severity>ERROR|WARNING)";

		const string FilePattern =
			@"(?<file>" +
				// optional drive letter
				@"(?:[a-zA-Z]:)?" +
				// any non-colon character
				@"[^:(\s]+" +
				// any filename character (not whitespace or slash)
				@"[^:(\s\\/]" +
			@")";

		const string LinePattern =
			@"(?<line>\d+)";

		[GeneratedRegex(@"^\s*" + SeverityPattern + ": " + FilePattern + @"(?:\(" + LinePattern + @"\))?: ")]
		private static partial Regex PatternRegex();

		[GeneratedRegex("copyright")]
		private static partial Regex CopyrightRegex();

		/// <inheritdoc/>
		public LogEventMatch? Match(ILogCursor input)
		{
			Match? match;
			if (input.TryMatch(PatternRegex(), out match))
			{
				LogLevel level = GetLogLevelFromSeverity(match);

				LogEventBuilder builder = new(input);

				builder.AnnotateSourceFile(match.Groups["file"], "");
				builder.Annotate(match.Groups["severity"], LogEventMarkup.Severity);
				builder.TryAnnotate(match.Groups["line"], LogEventMarkup.LineNumber);

				EventId eventId;
				if (input.IsMatch(CopyrightRegex()))
				{
					eventId = KnownLogEvents.AutomationTool_MissingCopyright;
				}
				else
				{
					eventId = KnownLogEvents.AutomationTool_SourceFileLine;
				}

				return builder.ToMatch(LogEventPriority.AboveNormal, level, eventId);
			}
			return null;
		}

		static LogLevel GetLogLevelFromSeverity(Match match)
		{
			string severity = match.Groups["severity"].Value;
			if (severity.Equals("WARNING", StringComparison.Ordinal))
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
