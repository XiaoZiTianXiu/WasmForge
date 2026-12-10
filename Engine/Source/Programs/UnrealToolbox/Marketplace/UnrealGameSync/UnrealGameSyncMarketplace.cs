// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using EpicGames.Core;
using EpicGames.Horde;
using EpicGames.Horde.Tools;
using Microsoft.Extensions.Logging;

#nullable enable

namespace UnrealToolbox
{
	/// <summary>
	/// <see cref="IToolMarketplace"/> implementation that discovers tools
	/// by delegating to the <c>ugs tools</c> CLI command.
	/// </summary>
	class UnrealGameSyncMarketplace : IToolMarketplace, IAsyncDisposable
	{
		readonly UnrealGameSyncMarketplaceDeploySettings _deploySettings;
		readonly UnrealGameSyncInterop _interop;
		readonly JsonConfig<UnrealGameSyncMarketplaceSettings> _config;
		readonly ILogger _logger;
		readonly BackgroundTask _monitorTask;

		List<ParsedToolInfo>? _cachedTools;
		HashSet<Guid> _enabledToolGuids = new HashSet<Guid>();

		/// <inheritdoc/>
		public event Action? OnStateChanged;

		/// <inheritdoc/>
		public bool IsConfigured => true;

		/// <summary>
		/// Deploy settings for this marketplace.
		/// </summary>
		public UnrealGameSyncMarketplaceDeploySettings DeploySettings => _deploySettings;

		/// <summary>
		/// Current marketplace settings.
		/// </summary>
		public UnrealGameSyncMarketplaceSettings Settings => _config.Current;

		/// <summary>
		/// The interop layer for communicating with the UGS CLI.
		/// </summary>
		public UnrealGameSyncInterop Interop => _interop;

		public UnrealGameSyncMarketplace(UnrealGameSyncMarketplaceDeploySettings deploySettings, UnrealGameSyncInterop interop, ILogger<UnrealGameSyncMarketplace> logger)
		{
			_deploySettings = deploySettings;
			_interop = interop;
			_logger = logger;
			_config = new JsonConfig<UnrealGameSyncMarketplaceSettings>(FileReference.Combine(Program.DataDir, "UnrealGameSyncMarketplace.json"));
			_config.LoadSettings();
			_monitorTask = BackgroundTask.StartNew(MonitorToolStatesAsync);
		}

		/// <inheritdoc/>
		public async ValueTask DisposeAsync()
		{
			await _monitorTask.DisposeAsync();
		}

		async Task MonitorToolStatesAsync(CancellationToken cancellationToken)
		{
			while (!cancellationToken.IsCancellationRequested)
			{
				try
				{
					List<ParsedToolInfo> tools = await _interop.ListToolsAsync(cancellationToken);
					HashSet<Guid> currentEnabled = new HashSet<Guid>();
					foreach (ParsedToolInfo tool in tools)
					{
						if (tool.Enabled)
						{
							currentEnabled.Add(tool.ToolGuid);
						}
					}

					if (!currentEnabled.SetEquals(_enabledToolGuids))
					{
						_enabledToolGuids = currentEnabled;
						OnStateChanged?.Invoke();
					}
				}
				catch (OperationCanceledException) when (cancellationToken.IsCancellationRequested)
				{
					throw;
				}
				catch (Exception ex)
				{
					_logger.LogDebug(ex, "Error monitoring UGS tool states: {Message}", ex.Message);
				}

				await Task.Delay(TimeSpan.FromSeconds(30), cancellationToken);
			}
		}

		/// <summary>
		/// Updates the marketplace settings, writes to disk, and fires <see cref="OnStateChanged"/>.
		/// </summary>
		public void UpdateSettings(UnrealGameSyncMarketplaceSettings settings)
		{
			if (_config.UpdateSettings(settings))
			{
				OnStateChanged?.Invoke();
			}
		}

		/// <inheritdoc/>
		public async Task<IReadOnlyList<MarketplaceTool>> GetToolsAsync(CancellationToken cancellationToken)
		{
			if (_config.LoadSettings())
			{
				OnStateChanged?.Invoke();
			}

			try
			{
				List<ParsedToolInfo> tools = await _interop.ListToolsAsync(cancellationToken);
				if (tools.Count > 0)
				{
					_cachedTools = tools;
					_enabledToolGuids = new HashSet<Guid>(tools.Where(t => t.Enabled).Select(t => t.ToolGuid));
				}
			}
			catch (Exception ex)
			{
				_logger.LogWarning(ex, "Error discovering tools via ugs tools -List: {Message}", ex.Message);
			}

			HashSet<Guid> updatesAvailable = new HashSet<Guid>();
			try
			{
				List<ParsedToolUpdateInfo> updates = await _interop.CheckAvailableUpdatesAsync(cancellationToken);
				foreach (ParsedToolUpdateInfo update in updates)
				{
					if (!update.IsNewInstall)
					{
						updatesAvailable.Add(update.ToolGuid);
					}
				}
			}
			catch (Exception ex)
			{
				_logger.LogWarning(ex, "Error checking for tool updates via ugs tools -CheckAvailableUpdates: {Message}", ex.Message);
			}

			IReadOnlyList<MarketplaceTool> result = BuildMarketplaceTools(_cachedTools, updatesAvailable, _interop);

			return result;
		}

		static IReadOnlyList<MarketplaceTool> BuildMarketplaceTools(List<ParsedToolInfo>? tools, HashSet<Guid> updatesAvailable, UnrealGameSyncInterop interop)
		{
			if (tools == null || tools.Count == 0)
			{
				return Array.Empty<MarketplaceTool>();
			}

			List<MarketplaceTool> result = new List<MarketplaceTool>();
			ToolSourceInfo source = new ToolSourceInfo(ToolSourceKind.UnrealGameSync, "UnrealGameSync");
			string ugsExe = interop.UgsExe;

			foreach (ParsedToolInfo info in tools)
			{
				// Capture for closure
				Guid toolGuid = info.ToolGuid;

				// Determine deployment IDs based on install/update state:
				// - Enabled with update: latest != current -> UI shows "Update available"
				// - Enabled without update: latest == current -> UI shows "Installed"
				// - Not enabled: only latest, no current -> UI shows "Install"
				bool hasUpdate = updatesAvailable.Contains(info.ToolGuid);
				ToolDeploymentId latestDeploymentId;
				if (info.Enabled && hasUpdate)
				{
					latestDeploymentId = SynthesizeDeploymentId($"ugs:{info.ToolGuid}:latest");
				}
				else
				{
					latestDeploymentId = SynthesizeDeploymentId($"ugs:{info.ToolGuid}");
				}

				MarketplaceToolDeployment deployment = new MarketplaceToolDeployment(latestDeploymentId, info.ToolGuid.ToString())
				{
					ExtractAsync = async (DirectoryInfo targetDir, CancellationToken ct) =>
					{
						await interop.InstallToolAsync(toolGuid, ct);

						// Write Toolbox.json so the catalog can uninstall via ugs later
						WriteToolboxConfig(targetDir, toolGuid, ugsExe);
					}
				};

				// For tools already enabled in UGS, create CurrentDeployment so the catalog
				// recognizes them as installed.
				CurrentToolDeploymentInfo? currentDeployment = null;
				if (info.Enabled)
				{
					ToolDeploymentId currentDeploymentId;
					if (hasUpdate)
					{
						currentDeploymentId = SynthesizeDeploymentId($"ugs:{info.ToolGuid}:current");
					}
					else
					{
						currentDeploymentId = SynthesizeDeploymentId($"ugs:{info.ToolGuid}");
					}

					DirectoryReference toolDir = DirectoryReference.Combine(ToolCatalog.GetToolsDir(), info.Id.ToString(), currentDeploymentId.ToString());
					DirectoryReference.CreateDirectory(toolDir);
					WriteToolboxConfig(toolDir.ToDirectoryInfo(), toolGuid, ugsExe);
					ToolConfig toolConfig = new ToolConfig();
					toolConfig.Hidden = true;
					toolConfig.UninstallCommand = CreateUninstallCommand(toolGuid, ugsExe);
					currentDeployment = new CurrentToolDeploymentInfo(currentDeploymentId, info.ToolGuid.ToString(), toolDir, toolConfig);
				}

				List<ToolId> depIds = new List<ToolId>();
				foreach (string depName in info.DependencyNames)
				{
					StringId sanitized = StringId.Sanitize(depName);
					if (!sanitized.IsEmpty)
					{
						depIds.Add(new ToolId(sanitized));
					}
				}

				result.Add(new MarketplaceTool(info.Id, info.Name, info.Description, null, deployment, source, currentDeployment, depIds));
			}

			return result;
		}

		/// <summary>
		/// Creates a <see cref="ToolCommand"/> that runs <c>ugs tools -Uninstall</c>.
		/// </summary>
		static ToolCommand CreateUninstallCommand(Guid toolGuid, string ugsExe)
		{
			ToolCommand command = new ToolCommand();
			command.FileName = ugsExe;
			command.Arguments = new List<string>
			{
				"tools",
				$"-Uninstall={toolGuid}"
			};
			return command;
		}

		/// <summary>
		/// Writes a <c>Toolbox.json</c> to the tool directory with the uninstall command
		/// so the catalog can run <c>ugs tools -Uninstall</c> when the user uninstalls.
		/// </summary>
		static void WriteToolboxConfig(DirectoryInfo targetDir, Guid toolGuid, string ugsExe)
		{
			ToolConfig config = new ToolConfig();
			config.Hidden = true;
			config.UninstallCommand = CreateUninstallCommand(toolGuid, ugsExe);

			JsonSerializerOptions options = new JsonSerializerOptions();
			options.PropertyNamingPolicy = JsonNamingPolicy.CamelCase;
			options.WriteIndented = true;
			options.DefaultIgnoreCondition = System.Text.Json.Serialization.JsonIgnoreCondition.WhenWritingNull;

			string json = JsonSerializer.Serialize(config, options);
			File.WriteAllText(Path.Combine(targetDir.FullName, "Toolbox.json"), json);
		}

		static ToolDeploymentId SynthesizeDeploymentId(string input)
		{
			byte[] bytes = Encoding.UTF8.GetBytes(input);
#pragma warning disable CA5351 // MD5 is used here for ID synthesis, not for security
			byte[] hash = MD5.HashData(bytes);
#pragma warning restore CA5351
			return new ToolDeploymentId(new BinaryId(hash.AsSpan(0, BinaryId.NumBytes)));
		}
	}
}
