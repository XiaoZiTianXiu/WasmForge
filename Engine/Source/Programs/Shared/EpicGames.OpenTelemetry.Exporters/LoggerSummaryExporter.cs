// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Diagnostics;
using System.Text;
using EpicGames.Core;
using Microsoft.Extensions.Logging;
using OpenTelemetry;
using OpenTelemetry.Trace;

namespace EpicGames.OpenTelemetry.Exporters;

/// <summary>
/// Exporter that prints a textual timing summary to the given logger.
/// </summary>
/// <param name="logger">The logger to print the summary to.</param>
/// <param name="maxDepth">The max depth of spans to include in the summary.</param>
/// <param name="logLevel">The log level to print at.</param>
public class LoggerSummaryExporter(ILogger logger, int maxDepth, LogLevel logLevel = LogLevel.Information) : BaseExporter<Activity>
{
	/// <summary>
	/// The log level to print at - customizable after construction, to allow for customization based on e.g. program success / failure.
	/// </summary>
	public LogLevel LogLevel { get; set; } = logLevel;

	/// <inheritdoc/>
	public override ExportResult Export(in Batch<Activity> batch)
	{
		lock (_lock)
		{
			foreach (Activity activity in batch)
			{
				_activities.Add(activity);
			}
		}

		return ExportResult.Success;
	}

	/// <inheritdoc/>
	protected override bool OnForceFlush(int timeoutMilliseconds)
	{
		if (!_lock.TryEnter(timeoutMilliseconds))
		{
			return false;
		}

		try
		{
			Print();
		}
		finally
		{
			_lock.Exit();
		}

		return true;
	}

	/// <inheritdoc/>
	protected override bool OnShutdown(int timeoutMilliseconds)
	{
		return ForceFlush(timeoutMilliseconds) && base.OnShutdown(timeoutMilliseconds);
	}

	private readonly ILogger _logger = logger;
	private readonly int _maxDepth = maxDepth;
	private readonly List<Activity> _activities = [];
	private readonly Lock _lock = new();

	private void Print()
	{
		// Print the start time
		_logger.Log(LogLevel, "");
		_logger.Log(LogLevel, "Timeline:");

		Dictionary<Activity, List<Activity>> parentToChildren = [];
		List<Activity> roots = [];
		// There's a possibility that Print gets called due to shutdown before all spans have been exported, so fix up the data here.
		HashSet<Activity> allActivities = [];

		foreach (Activity activity in _activities)
		{
			Activity? currentActivity = activity;
			while (currentActivity is not null)
			{
				if (!allActivities.Add(currentActivity))
				{
					break;
				}

				parentToChildren[currentActivity] = [];
				if (currentActivity.Parent is null)
				{
					roots.Add(currentActivity);
					break;
				}

				currentActivity = currentActivity.Parent;
			}
		}

		foreach (Activity activity in allActivities)
		{
			if (activity.Parent is not null)
			{
				parentToChildren[activity.Parent].Add(activity);
			}
		}

		DateTime startTime = Process.GetCurrentProcess().StartTime.ToUniversalTime();

		foreach (Activity activity in roots)
		{
			PrintInner(0, activity);
		}

		return;

		void PrintInner(int depth, Activity currentActivity)
		{
			if (depth == _maxDepth)
			{
				return;
			}

			StringBuilder prefix = new();

			List<Activity> activityChain = [];
			Activity? parentActivity = currentActivity.Parent;
			while (parentActivity != null)
			{
				activityChain.Add(parentActivity);
				parentActivity = parentActivity.Parent;
			}
			// Reverse the chain as we want to go from root downwards.
			activityChain.Reverse();

			foreach (Activity activity in activityChain)
			{
				prefix.Append($" {FormatTime(activity.StartTimeUtc - startTime),7}          ");
			}

			prefix.Append($"[{FormatTime(currentActivity.StartTimeUtc - startTime),7}]");

			if (currentActivity.Duration == TimeSpan.Zero)
			{
				prefix.Append(" ------ ");
			}
			else
			{
				prefix.Append($"{"+" + FormatTime(currentActivity.Duration),8}");
			}

			_logger.Log(LogLevel, "{Prefix} {Label}", prefix.ToString(), currentActivity.DisplayName);

			List<Activity> children = parentToChildren[currentActivity];
			children.SortBy(x => x.StartTimeUtc);

			foreach (Activity child in children)
			{
				PrintInner(depth + 1, child);
			}
		}
	}

	private static string FormatTime(TimeSpan time)
	{
		int totalMilliseconds = (int)time.TotalMilliseconds;
		return $"{totalMilliseconds / 1000}.{totalMilliseconds % 1000:000}";
	}
}

/// <summary>
/// Extensions for the logger summary exporter.
/// </summary>
public static class LoggerSummaryExporterExtensions
{
#pragma warning disable CA1034 // Incorrectly reported for new extension syntax in dotnet 10
	extension(TracerProviderBuilder builder)
#pragma warning restore CA1034
	{
		/// <summary>
		/// Add a logger summary exporter to the given tracer builder provider.
		/// </summary>
		public TracerProviderBuilder AddLoggerSummaryExporter(ILogger logger, int maxDepth, LogLevel logLevel = LogLevel.Information)
		{
#pragma warning disable CA2000 // Type is owned by the service provider, should not be disposed.
			LoggerSummaryExporter exporter = new(logger, maxDepth, logLevel);
#pragma warning restore CA2000
			return builder.AddProcessor(sp => new SimpleActivityExportProcessor(exporter));
		}
	}
}
