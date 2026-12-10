// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Text.RegularExpressions;
using EpicGames.Core;
using Microsoft.Extensions.Logging;

namespace EpicGames.LogMatchers
{
	/// <summary>
	/// Matches Verse build diagnostics emitted by Solaris via the LogVerseBuild category
	/// (SolBuildDiagnostic.cpp's UE_LOGFMT_NSLOC calls). Annotates the .verse source file and
	/// stamps KnownLogEvents.Verse_Build so VerseBuildIssueHandler can produce file-scoped
	/// Horde issues.
	/// </summary>
	partial class VerseBuildEventMatcher : ILogEventMatcher
	{
		const string Prefix = @"^\s*LogVerseBuild:\s+(?<severity>Error|Warning):\s+";

		const string FilePattern =
			@"(?<file>" +
				// optional drive letter
				@"(?:[a-zA-Z]:)?" +
				// any non-paren non-whitespace path characters ending in .verse
				@"[^()\s]+?\.verse" +
			@")";

		// SolBuildDiagnostic.cpp emits the location as "(rowX,colX, rowY,colY)". Whitespace
		// between the row/col pairs is real; tolerate it being absent for forward-compatibility.
		const string LocationPattern =
			@"\(" +
				@"(?<line>\d+),(?<column>\d+)" +
				@",\s*" +
				@"(?<maxline>\d+),(?<maxcolumn>\d+)" +
			@"\)";

		[GeneratedRegex(Prefix)]
		private static partial Regex PatternRegex();

		[GeneratedRegex(Prefix + FilePattern + LocationPattern)]
		private static partial Regex PatternWithFileRegex();

		/// <inheritdoc/>
		public LogEventMatch? Match(ILogCursor input)
		{
			if (input.TryMatch(PatternRegex(), out Match? severityMatch))
			{
				LogLevel level = severityMatch.Groups["severity"].Value.Equals("Warning", System.StringComparison.Ordinal)
					? LogLevel.Warning
					: LogLevel.Error;

				LogEventBuilder builder = new(input);
				builder.Annotate(severityMatch.Groups["severity"], LogEventMarkup.Severity);

				if (input.TryMatch(PatternWithFileRegex(), out Match? fileMatch))
				{
					builder.AnnotateSourceFile(fileMatch.Groups["file"], "");
					builder.TryAnnotate(fileMatch.Groups["line"], LogEventMarkup.LineNumber);
					builder.TryAnnotate(fileMatch.Groups["column"], LogEventMarkup.ColumnNumber);
					builder.TryAnnotate(fileMatch.Groups["maxline"], LogEventMarkup.LineNumber);
					builder.TryAnnotate(fileMatch.Groups["maxcolumn"], LogEventMarkup.ColumnNumber);
				}

				return builder.ToMatch(LogEventPriority.High, level, KnownLogEvents.Verse_Build);
			}
			return null;
		}
	}
}
