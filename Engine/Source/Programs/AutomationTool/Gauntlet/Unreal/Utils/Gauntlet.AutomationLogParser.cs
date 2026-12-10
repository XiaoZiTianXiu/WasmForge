// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.IO;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading.Tasks;

namespace Gauntlet
{
	/// <summary>
	/// Helper class for parsing AutomationTest results from either an UnrealLogParser or log contents
	/// </summary>
	public class AutomationLogParser
	{
		protected UnrealLogParser Parser;

		public string AutomationReportPath { get; protected set; } = "";

		public string AutomationReportURL { get; protected set; } = "";

		/// <summary>
		/// Returns entries in the log file related to automation
		/// </summary>
		public IEnumerable<UnrealLog.LogEntry> AutomationLogEntries { get; protected set; }
	
		/// <summary>
		/// Returns warning/errors in the logfile related to automation
		/// </summary>
		public IEnumerable<UnrealLog.LogEntry> AutomationWarningsAndErrors
		{
			get
			{
				return AutomationLogEntries.Where(E => E.Level == UnrealLog.LogLevel.Error || E.Level == UnrealLog.LogLevel.Warning);
			}
		}

		/// <summary>
		/// Constructor that uses an existing log parser
		/// </summary>
		/// <param name="InParser"></param>
		public AutomationLogParser(UnrealLogParser InParser)
		{
			Parser = InParser;

			IEnumerable<Match> ReportPathMatch = Parser.GetAllMatches(@"LogAutomationController.+Report can be opened.+'(.+)'");

			if (ReportPathMatch.Any())
			{
				AutomationReportPath = Path.GetFullPath(ReportPathMatch.First().Groups[1].ToString());
			}
			IEnumerable<Match> ReportUrlMatch = Parser.GetAllMatches(@"LogAutomationController.+Report can be viewed.+'(.+)'");

			if (ReportUrlMatch.Any())
			{
				AutomationReportURL = ReportUrlMatch.First().Groups[1].ToString();
			}

			AutomationLogEntries = Parser.LogEntries.Where(
										E => E.Category.StartsWith("Automation", StringComparison.OrdinalIgnoreCase)
										|| E.Category.StartsWith("FunctionalTest", StringComparison.OrdinalIgnoreCase)
										)
									.ToArray();
		}

		/// <summary>
		/// Constructor that takes raw log contents
		/// </summary>
		/// <param name="InContents"></param>
		public AutomationLogParser(string InContents)
				: this(new UnrealLogParser(InContents))
		{
		}

		/// <summary>
		/// Constructor that takes UnrealLog instance
		/// </summary>
		/// <param name="InLog"></param>
		public AutomationLogParser(UnrealLog InLog)
				: this(InLog.GetParser())
		{
		}

		/// <summary>
		/// Returns all results found in our construction content.
		/// </summary>
		/// <returns></returns>
		public IEnumerable<UnrealAutomatedTestResult> GetResults()
		{
			if (CachedResults == null)
			{
				CachedResults = ParseResults();
			}

			return CachedResults;
		}

		private IReadOnlyList<UnrealAutomatedTestResult> CachedResults;

		private IReadOnlyList<UnrealAutomatedTestResult> ParseResults()
		{
			// Walk the automation channel once, in log order, pairing Started/Completed lines per test path and attaching the
			// BeginEvents/EndEvents block that follows a completion. Pairing in order keeps repeated runs of the same test
			// (retries, reruns) separate instead of all collapsing onto the first one.
			// [00:10:54.148]   LogAutomationController: Display: Test Started. Name={ST_PR04} Path={Project.Functional Tests./Game/Tests/Rendering/PlanarReflection.ST_PR04}
			// [2019.04.30-18.49.51:329][244]LogAutomationController: Display: Test Completed. Result={Success} Name={ST_PR04} Path={Project.Functional Tests./Game/Tests/Rendering/PlanarReflection.ST_PR04}
			// [2019.04.30-18.49.51:330] [244] LogAutomationController: BeginEvents: Project.Functional Tests./Game/Tests/Rendering/PlanarReflection.ST_PR04
			// [2019.04.30 - 18.49.51:331][244] LogAutomationController: Screenshot 'ST_PR04' was similar!  Global Difference = 0.001377, Max Local Difference = 0.037953
			// [2019.04.30 - 18.49.51:332][244]LogAutomationController: EndEvents: Project.Functional Tests./Game/Tests/Rendering/PlanarReflection.ST_PR04
			Regex StartRegex = new Regex(@"LogAutomationController.+Test Started\. Name={(.+?)}\s+Path={(.+?)}");
			Regex CompleteRegex = new Regex(@"LogAutomationController.+Test Completed\. Result={(.+?)}\s+Name={(.+?)}\s+Path={(.+?)}");
			const string BeginEventsToken = "BeginEvents: ";

			string[] AutomationChannel = Parser.GetLogChannel("AutomationController").ToArray();

			Func<string, string> SantizeLine = (L) =>
			{
				L = L.Replace(": Error: ", ": ");
				L = L.Replace(": Warning: ", ": ");
				L = L.Replace("LogAutomationController: ", "");

				return L;
			};

			List<UnrealAutomatedTestResult> Results = new List<UnrealAutomatedTestResult>();

			// Started but not yet completed results per test path, most recent last
			Dictionary<string, List<UnrealAutomatedTestResult>> OpenResults = new Dictionary<string, List<UnrealAutomatedTestResult>>();

			// Most recently completed result per test path that has not had its events block attached yet
			Dictionary<string, UnrealAutomatedTestResult> AwaitingEvents = new Dictionary<string, UnrealAutomatedTestResult>();

			for (int Index = 0; Index < AutomationChannel.Length; Index++)
			{
				string Line = AutomationChannel[Index];

				if (Line.Contains("Test Started."))
				{
					Match StartMatch = StartRegex.Match(Line);
					if (StartMatch.Success)
					{
						UnrealAutomatedTestResult Result = new UnrealAutomatedTestResult();
						Result.TestDisplayName = StartMatch.Groups[1].ToString();
						Result.FullTestPath = StartMatch.Groups[2].ToString();
						Result.State = TestStateType.InProcess;

						if (!OpenResults.TryGetValue(Result.FullTestPath, out List<UnrealAutomatedTestResult> Open))
						{
							Open = new List<UnrealAutomatedTestResult>();
							OpenResults.Add(Result.FullTestPath, Open);
						}

						Open.Add(Result);
						Results.Add(Result);
					}
				}
				else if (Line.Contains("Test Completed."))
				{
					Match CompleteMatch = CompleteRegex.Match(Line);
					if (CompleteMatch.Success
						&& OpenResults.TryGetValue(CompleteMatch.Groups[3].ToString(), out List<UnrealAutomatedTestResult> Open)
						&& Open.Count > 0)
					{
						// Pair with the most recent start; an earlier start that never completed stays incomplete
						UnrealAutomatedTestResult Result = Open[Open.Count - 1];
						Open.RemoveAt(Open.Count - 1);

						switch (CompleteMatch.Groups[1].ToString().ToLower())
						{
						case "skipped":
							Result.State = TestStateType.Skipped;
							break;
						case "success":
							Result.State = TestStateType.Success;
							break;
						default:
							Result.State = TestStateType.Fail;
							break;
						}

						AwaitingEvents[Result.FullTestPath] = Result;
					}
				}
				else
				{
					int TokenIndex = Line.IndexOf(BeginEventsToken, StringComparison.Ordinal);
					if (TokenIndex < 0)
					{
						continue;
					}

					string TestPath = Line.Substring(TokenIndex + BeginEventsToken.Length).Trim();
					AwaitingEvents.TryGetValue(TestPath, out UnrealAutomatedTestResult EventsResult);
					AwaitingEvents.Remove(TestPath);

					// Consume the whole block, even if there is no result to attach it to
					while (++Index < AutomationChannel.Length)
					{
						string Event = AutomationChannel[Index];

						if (Event.Contains("EndEvents"))
						{
							break;
						}

						// Truncated block (no EndEvents): do not swallow the next test's start/completion lines
						if (Event.Contains("Test Started.") || Event.Contains("Test Completed."))
						{
							Index--;
							break;
						}

						if (EventsResult != null)
						{
							EventType EventType = Event.Contains(": Error: ") ? EventType.Error : Event.Contains(": Warning: ") ? EventType.Warning : EventType.Info;

							EventsResult.AddEvent(EventType, SantizeLine(Event));
						}
					}
				}
			}

			// Anything that never completed is still in process
			foreach (UnrealAutomatedTestResult Incomplete in Results.Where(R => R.State == TestStateType.InProcess))
			{
				Incomplete.AddEvent(EventType.Error, string.Format("Test {0} incomplete.", Incomplete.TestDisplayName));
			}

			return Results;
		}
	}
}