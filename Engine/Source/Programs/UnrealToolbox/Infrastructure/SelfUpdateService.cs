// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using EpicGames.Horde.Storage.Nodes;
using EpicGames.Horde.Tools;
using Microsoft.Extensions.Logging;
using System.Diagnostics;
using System.Diagnostics.CodeAnalysis;
using System.Reflection;
using System.Text.Json;

namespace UnrealToolbox
{
	class SelfUpdateState
	{
		class JsonState
		{
			public string? LaunchApp { get; set; }
			public string? LatestVersion { get; set; }
			public string? UpdateVersion { get; set; }
		}

		readonly string? _currentVersion;
		readonly DirectoryReference _baseDir;
		readonly JsonConfig<JsonState> _config;
		readonly string[] _args;
		readonly bool _isLaunchApp;

		public string? CurrentVersionString
			=> _currentVersion;

		public string? LatestVersion
			=> _config.Current.LatestVersion;

		public DirectoryReference LatestDir
			=> DirectoryReference.Combine(_baseDir, "Latest");

		public DirectoryReference UpdateDir
			=> DirectoryReference.Combine(_baseDir, "Update");

		public string? UpdateVersion
		{
			get => _config.Current.UpdateVersion;
			set => UpdateState(x => x.UpdateVersion = value);
		}

		public SelfUpdateState(DirectoryReference baseDir, string[] args)
		{
			_baseDir = baseDir;
			_config = new JsonConfig<JsonState>(FileReference.Combine(baseDir, "Update.json"));
			_config.LoadSettings();
			_args = args;

			FileReference currentAssembly = new FileReference(Assembly.GetExecutingAssembly().Location);
			_currentVersion = ReadVersion(currentAssembly.Directory);

			_isLaunchApp = !currentAssembly.IsUnderDirectory(_baseDir);
			if (_isLaunchApp && !String.Equals(_config.Current.LaunchApp, currentAssembly.FullName, StringComparison.OrdinalIgnoreCase))
			{
				UpdateState(x => x.LaunchApp = currentAssembly.FullName);
			}
		}

		public bool IsUpdatePending()
			=> !String.IsNullOrEmpty(_config.Current.UpdateVersion);

		void UpdateState(Action<JsonState> update)
		{
			JsonState curState = _config.Current;

			JsonState newState = new JsonState();
			newState.LaunchApp = curState.LaunchApp;
			newState.LatestVersion = curState.LatestVersion;
			newState.UpdateVersion = curState.UpdateVersion;
			update(newState);

			_config.UpdateSettings(newState);
		}

		public static SelfUpdateState? TryCreate(string appName, string[] args)
		{
			DirectoryReference? localAppData = DirectoryReference.GetSpecialFolder(Environment.SpecialFolder.LocalApplicationData);
			if (localAppData == null)
			{
				return null;
			}

			DirectoryReference baseDir = DirectoryReference.Combine(localAppData, "Epic Games", appName);
			return new SelfUpdateState(baseDir, args);
		}

		public bool TryLaunchLatest()
		{
			if (_isLaunchApp)
			{
				string launchApp = Assembly.GetExecutingAssembly().Location;
				if (!String.Equals(_config.Current.LaunchApp, launchApp, StringComparison.OrdinalIgnoreCase))
				{
					UpdateState(x => x.LaunchApp = launchApp);
				}

				string? updateVersion = _config.Current.UpdateVersion;
				if (!String.IsNullOrEmpty(updateVersion))
				{
					UpdateState(x => x.LatestVersion = null);
					ClearLatestDir();

					UpdateState(x => x.UpdateVersion = null);
					DirectoryReference.Move(UpdateDir, LatestDir);
					UpdateState(x => x.LatestVersion = updateVersion);
				}

				if (!String.IsNullOrEmpty(_config.Current.LatestVersion))
				{
					string fileName = Path.GetFileName(Assembly.GetExecutingAssembly().Location);
					FileReference executable = FileReference.Combine(LatestDir, fileName);
					if (FileReference.Exists(executable) && ShouldLaunchLatest(LatestDir))
					{
						return Launch(executable.FullName, _args);
					}
				}
			}
			else
			{
				string? updateVersion = _config.Current.UpdateVersion;
				if (!String.IsNullOrEmpty(updateVersion) && !String.IsNullOrEmpty(_config.Current.LaunchApp))
				{
					return Launch(_config.Current.LaunchApp, _args);
				}
			}
			return false;
		}

		void ClearLatestDir()
		{
			if (DirectoryReference.Exists(LatestDir))
			{
				FileUtils.ForceDeleteDirectory(LatestDir);
				return;
			}

			FileReference asFile = new FileReference(LatestDir.FullName);
			if (FileReference.Exists(asFile))
			{
				FileReference.Delete(asFile);
			}
		}

		static bool TryParseVersion(string? version, [NotNullWhen(true)] out VersionNumber? versionNumber)
		{
			if (version == null)
			{
				versionNumber = null;
				return false;
			}

			version = version.Replace("-PF-", ".", StringComparison.OrdinalIgnoreCase);
			version = version.Replace("-", ".", StringComparison.Ordinal);

			return VersionNumber.TryParse(version, out versionNumber);
		}

		bool ShouldLaunchLatest(DirectoryReference latestDir)
			=> ShouldUpdateTo(ReadVersion(latestDir));

		/// <summary>
		/// Test whether the current instance should update to the given version
		/// </summary>
		public bool ShouldUpdateTo(string? version)
		{
			// If this build is not versioned, do not upgrade
			VersionNumber? currentVersionNumber;
			if (!TryParseVersion(_currentVersion, out currentVersionNumber))
			{
				return false;
			}

			// If the other build is not versioned, do not upgrade
			VersionNumber? latestVersionNumber;
			if (!TryParseVersion(version, out latestVersionNumber))
			{
				return false;
			}

			// Otherwise, only upgrade if the latest version is newer
			return latestVersionNumber > currentVersionNumber;
		}

		class VersionFile
		{
			public string? Version { get; set; }
		}

		static string? ReadVersion(DirectoryReference dir)
		{
			FileReference file = FileReference.Combine(dir, "Version.json");
			if (!FileReference.Exists(file))
			{
				return null;
			}

			string? version;
			try
			{
				byte[] versionData = FileReference.ReadAllBytes(file);
				VersionFile? versionFile = JsonSerializer.Deserialize<VersionFile>(versionData, new JsonSerializerOptions { PropertyNameCaseInsensitive = true });
				version = versionFile?.Version;
			}
			catch
			{
				return null;
			}

			return version;
		}

		static bool Launch(string executable, string[] args)
		{
			using Process process = new Process();
			if (executable.EndsWith(".dll", StringComparison.OrdinalIgnoreCase))
			{
				string baseExecutable = executable.Substring(0, executable.Length - 4);
				if (OperatingSystem.IsWindows())
				{
					baseExecutable += ".exe";
				}

				if (File.Exists(baseExecutable))
				{
					process.StartInfo.FileName = baseExecutable;
				}
				else
				{
					process.StartInfo.FileName = "dotnet";
					process.StartInfo.ArgumentList.Add(executable);
				}
			}
			else
			{
				process.StartInfo.FileName = executable;
			}

			foreach (string arg in args)
			{
				process.StartInfo.ArgumentList.Add(arg);
			}

			return process.Start();
		}
	}

	class SelfUpdateService : IAsyncDisposable
	{
		readonly IHordeClientProvider _hordeClientProvider;
		readonly BackgroundTask _backgroundTask;
		readonly ToolId _toolId;
		readonly ILogger _logger;
		readonly IToolboxTelemetry _telemetry;
		readonly ToolboxTelemetryEventBuilder _telemetryEventBuilder;

		public event Action? OnUpdateReady;

		public SelfUpdateService(IHordeClientProvider hordeClientProvider, SelfUpdateDeploySettings settings, ILogger<SelfUpdateService> logger, IToolboxTelemetry telemetry, ToolboxTelemetryEventBuilder telemetryEventBuilder)
		{
			if (String.IsNullOrWhiteSpace(settings.ToolId))
			{
				throw new InvalidOperationException("Self-update tool id must be configured.");
			}

			_hordeClientProvider = hordeClientProvider;
			_backgroundTask = new BackgroundTask(CheckForUpdatesAsync);
			_toolId = new ToolId(settings.ToolId);
			_logger = logger;
			_telemetry = telemetry;
			_telemetryEventBuilder = telemetryEventBuilder;
		}

		public void Start()
		{
			_backgroundTask.Start();
		}

		public async ValueTask DisposeAsync()
		{
			await _backgroundTask.DisposeAsync();
		}

		async Task CheckForUpdatesAsync(CancellationToken cancellationToken)
		{
			for (; ; )
			{
				try
				{
					await CheckForUpdateAsync(cancellationToken);
				}
				catch (OperationCanceledException)
				{
					throw;
				}
				catch (Exception ex)
				{
					_logger.LogError(ex, "Error checking for updates: {Message}", ex.Message);
				}
				await Task.Delay(TimeSpan.FromMinutes(10.0), cancellationToken);
			}
		}

		async Task CheckForUpdateAsync(CancellationToken cancellationToken)
		{
			SelfUpdateState? selfUpdate = Program.Update;
			if (selfUpdate == null)
			{
				return;
			}

			string? fromVersion = selfUpdate.CurrentVersionString;
			long checkStartTimestamp = Stopwatch.GetTimestamp();

			using IHordeClientRef? clientRef = _hordeClientProvider.GetClientRef();
			if (clientRef == null)
			{
				RecordSelfUpdateStage(ToolboxTelemetrySelfUpdateStage.Check, false, fromVersion, null, GetElapsedMilliseconds(checkStartTimestamp), ToolboxTelemetryErrorKind.Auth);
				_ = _telemetry.FlushAsync(TimeSpan.FromSeconds(2), CancellationToken.None);
				return;
			}

			ITool? tool;
			try
			{
				tool = await clientRef.Client.Tools.GetAsync(_toolId, cancellationToken);
			}
			catch (OperationCanceledException)
			{
				throw;
			}
			catch (Exception ex)
			{
				RecordSelfUpdateStage(ToolboxTelemetrySelfUpdateStage.Check, false, fromVersion, null, GetElapsedMilliseconds(checkStartTimestamp), ClassifySelfUpdateError(ex));
				_ = _telemetry.FlushAsync(TimeSpan.FromSeconds(2), CancellationToken.None);
				throw;
			}

			if (tool == null || tool.Deployments.Count == 0)
			{
				RecordSelfUpdateStage(ToolboxTelemetrySelfUpdateStage.Check, false, fromVersion, null, GetElapsedMilliseconds(checkStartTimestamp), ToolboxTelemetryErrorKind.MissingFile);
				_ = _telemetry.FlushAsync(TimeSpan.FromSeconds(2), CancellationToken.None);
				return;
			}

			IToolDeployment deployment = tool.Deployments[^1];
			_logger.LogInformation("Latest deployment is {Id} ({Version})", deployment.Id, deployment.Version);
			RecordSelfUpdateStage(ToolboxTelemetrySelfUpdateStage.Check, true, fromVersion, deployment.Version, GetElapsedMilliseconds(checkStartTimestamp), ToolboxTelemetryErrorKind.None);

			string updateVersion = deployment.Id.ToString();
			if (!String.Equals(updateVersion, selfUpdate.LatestVersion, StringComparison.OrdinalIgnoreCase) 
				&& !String.Equals(updateVersion, selfUpdate.UpdateVersion, StringComparison.OrdinalIgnoreCase)
				&& selfUpdate.ShouldUpdateTo(deployment.Version))
			{
				long downloadStartTimestamp = Stopwatch.GetTimestamp();
				try
				{
					selfUpdate.UpdateVersion = null;

					DirectoryReference updateDir = selfUpdate.UpdateDir;
					DirectoryReference.CreateDirectory(updateDir);

					FileUtils.ForceDeleteDirectoryContents(updateDir);

					await deployment.Content.ExtractAsync(updateDir.ToDirectoryInfo(), new ExtractOptions(), _logger, cancellationToken);

					selfUpdate.UpdateVersion = updateVersion;
					_logger.LogInformation("Extracted {UpdateVersion} to {UpdateDir}", updateVersion, updateDir);
					RecordSelfUpdateStage(ToolboxTelemetrySelfUpdateStage.Download, true, fromVersion, deployment.Version, GetElapsedMilliseconds(downloadStartTimestamp), ToolboxTelemetryErrorKind.None);
				}
				catch (OperationCanceledException)
				{
					throw;
				}
				catch (Exception ex)
				{
					RecordSelfUpdateStage(ToolboxTelemetrySelfUpdateStage.Download, false, fromVersion, deployment.Version, GetElapsedMilliseconds(downloadStartTimestamp), ClassifySelfUpdateError(ex));
					_ = _telemetry.FlushAsync(TimeSpan.FromSeconds(2), CancellationToken.None);
					throw;
				}
			}

			if (selfUpdate.IsUpdatePending())
			{
				_logger.LogInformation("Triggering update to {UpdateVersion}", selfUpdate.UpdateVersion);
				RecordSelfUpdateStage(ToolboxTelemetrySelfUpdateStage.Relaunch, true, fromVersion, deployment.Version, durationMs: 0, ToolboxTelemetryErrorKind.None);
				await _telemetry.FlushAsync(TimeSpan.FromSeconds(2), CancellationToken.None);
				OnUpdateReady?.Invoke();
			}
		}

		void RecordSelfUpdateStage(ToolboxTelemetrySelfUpdateStage stage, bool success, string? fromVersion, string? toVersion, long durationMs, ToolboxTelemetryErrorKind errorKind)
		{
			RecordSelfUpdateStage(_telemetry, _telemetryEventBuilder, _logger, stage, success, fromVersion, toVersion, durationMs, errorKind);
		}

		internal static void RecordSelfUpdateStage(IToolboxTelemetry telemetry, ToolboxTelemetryEventBuilder telemetryEventBuilder, ILogger logger, ToolboxTelemetrySelfUpdateStage stage, bool success, string? fromVersion, string? toVersion, long durationMs, ToolboxTelemetryErrorKind errorKind)
		{
			try
			{
				Dictionary<string, object?> properties = new Dictionary<string, object?>
				{
					["stage"] = stage,
					["success"] = success,
					["fromVersion"] = fromVersion,
					["toVersion"] = toVersion,
					["durationMs"] = durationMs,
					["errorKind"] = errorKind,
				};

				telemetry.Record(telemetryEventBuilder.Create(ToolboxTelemetryEventNames.SelfUpdateStageCompleted, properties));
			}
			catch (Exception ex)
			{
				logger.LogWarning(ex, "Failed to record self-update telemetry stage");
			}
		}

		static long GetElapsedMilliseconds(long startTimestamp)
		{
			return Math.Max(0, (long)Stopwatch.GetElapsedTime(startTimestamp).TotalMilliseconds);
		}

		internal static ToolboxTelemetryErrorKind ClassifySelfUpdateError(Exception ex)
		{
			if (ex is TimeoutException)
			{
				return ToolboxTelemetryErrorKind.Timeout;
			}
			if (ex is HttpRequestException)
			{
				return ToolboxTelemetryErrorKind.Network;
			}
			if (ex is UnauthorizedAccessException)
			{
				return ToolboxTelemetryErrorKind.Auth;
			}

			return ToolboxTelemetryErrorKind.Unknown;
		}
	}
}
