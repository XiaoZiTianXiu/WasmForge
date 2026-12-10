// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using EpicGames.Horde.Issues.Handlers;
using Microsoft.Extensions.Logging;
using System;
using System.Text.RegularExpressions;

#pragma warning disable MA0016

namespace EpicGames.LogMatchers
{
	/// <summary>
	/// Matcher for World Leak Errors
	/// 
	/// </summary>
	public partial class WorldLeakEventMatcher : ILogEventMatcher
	{
		/// <summary>
		/// Regex pattern that matches Report Start
		/// </summary>
		public static readonly Regex ReportStartPattern = ReportStartRegex();

		[GeneratedRegex(@"^====Fatal World Leaks====$", RegexOptions.Multiline | RegexOptions.ExplicitCapture)]
		private static partial Regex ReportStartRegex();

		/// <summary>
		/// Regex pattern that matches Report End
		/// </summary>
		public static readonly Regex ReportEndPattern = ReportEndRegex();

		[GeneratedRegex(@"^====End Fatal World Leaks====$", RegexOptions.Multiline | RegexOptions.ExplicitCapture)]
		private static partial Regex ReportEndRegex();

		/// <summary>
		/// Regex pattern that matches callstacks reported during leak reports
		/// </summary>
		public static readonly Regex ReportCallstackPattern = ReportCallstackRegex();

		[GeneratedRegex(
			@"^[\s]*\^\s" +
			@"(?<Symbol>.+?)\s" +
			@"\[(?<SourceFile>(\/|\w:).+?)" +
			@"(:(?<Line>\d+?))?\]", RegexOptions.Multiline | RegexOptions.ExplicitCapture)]
		private static partial Regex ReportCallstackRegex();

		/// <summary>
		/// Regex pattern that matches the underlining of the reference preventing the object from being GC'd
		/// </summary>
		public static readonly Regex ReportLingeringReferenceUnderlinePattern = ReportLingeringReferenceUnderlineRegex();

		[GeneratedRegex(@"^\s*\^+\s*$", RegexOptions.Multiline | RegexOptions.ExplicitCapture)]
		private static partial Regex ReportLingeringReferenceUnderlineRegex();

		/// <summary>
		/// Regex pattern that matches leaking reference chain text
		/// </summary>
		public static readonly Regex ReportLingeringReference = ReportLingeringReferenceRegex();

		[GeneratedRegex(@"^\s*\->\s*(?<ObjectText>.+)$", RegexOptions.Multiline | RegexOptions.ExplicitCapture)]
		private static partial Regex ReportLingeringReferenceRegex();

		/// <summary>
		/// Regex pattern that matches reference chain text
		/// </summary>
		public static readonly Regex ReportBodyPattern = ReportBodyRegex();

		[GeneratedRegex(@"^\s*(?<ObjectFlags>((\([\w\s]+\)\s))+)?\s*(?<ObjectText>(.+)\s/(.)+/(.)+)$", RegexOptions.Multiline | RegexOptions.ExplicitCapture)]
		private static partial Regex ReportBodyRegex();

		/// <inheritdoc/> 
		public LogEventMatch? Match(ILogCursor cursor)
		{
			Match? match;
			bool bFoundLingeringReference = false;
			bool bFoundFirstObject = false;
			if (cursor.TryMatch(ReportStartPattern, out _))
			{
				EventId eventId = KnownLogEvents.WorldLeak;
				LogLevel reportLevel = LogLevel.Error;

				LogEventBuilder builder = new(cursor);

				builder.MoveNext();

				while (builder.Current.CurrentLine != null)
				{
					if (builder.Current.TryMatch(ReportCallstackPattern, out match))
					{
						do
						{
							builder.AnnotateSymbol(match!.Groups["Symbol"]);
							builder.AnnotateSourceFile(match.Groups["SourceFile"], "");
							builder.TryAnnotate(match.Groups["Line"], LogEventMarkup.LineNumber);

							builder.MoveNext();
						} while (builder.Current.TryMatch(ReportCallstackPattern, out match));

						// Minor speed up to avoid checking k conditions below when we know they will all fail
						if (builder.Current.CurrentLine == null)
						{
							return null;
						}
					}

					// Don't use else if as its possible the callstack walking above ended with
					// a non-callstack line that we need to try matching for the cases below
					if (!bFoundLingeringReference && builder.Next != null && builder.Next.TryMatch(ReportLingeringReferenceUnderlinePattern, out _))
					{
						// If we found the underline pattern, the current line should be our lingering reference
						if (builder.Current.TryMatch(ReportLingeringReference, out match))
						{
							if (match.Groups.TryGetValue("ObjectText", out Group? group) && !String.IsNullOrEmpty(group.Value))
							{
								builder.Annotate(group, WorldLeakIssueHandler.LingeringReference);
								bFoundLingeringReference = true;
							}
						}
					}
					else if (builder.Current.IsMatch(ReportEndPattern))
					{
						return builder.ToMatch(LogEventPriority.High, reportLevel, eventId);
					}
					else if (!bFoundFirstObject && builder.Current.TryMatch(ReportBodyPattern, out match))
					{
						// optional
						if (match.Groups.TryGetValue("ObjectFlags", out Group? objectFlagGroup) && !String.IsNullOrEmpty(objectFlagGroup.Value))
						{
							builder.TryAnnotate(objectFlagGroup, WorldLeakIssueHandler.ObjectFlags);
						}
						if (match.Groups.TryGetValue("ObjectText", out Group? objectTextGroup) && !String.IsNullOrEmpty(objectTextGroup.Value))
						{
							builder.TryAnnotate(objectTextGroup, WorldLeakIssueHandler.ObjectText);
							bFoundFirstObject = true;
						}
					}
					builder.MoveNext();
				}
			}

			return null;
		}
	}
}
