// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading.Tasks;

using EpicGames.Core;
using EpicGames.Horde;
using EpicGames.OIDC;
using EpicGames.Perforce;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;

using UnrealGameSync;

namespace UnrealGameSyncCmd.Commands
{
	internal class ToolsCommandCommandOptions
	{
		[CommandLine("-Install=", ListSeparator = ',')]
		public List<string> Install { get; set; } = new List<string>();

		[CommandLine("-Uninstall=", ListSeparator = ',')]
		public List<string> Uninstall { get; set; } = new List<string>();

		[CommandLine("-List")]
		public bool List { get; set; }

		[CommandLine("-Update")]
		public bool Update { get; set; }

		[CommandLine("-CheckAvailableUpdates")]
		public bool CheckAvailableUpdates { get; set; }
	}

	internal class ToolsCommand : ICommand
	{
		public static async Task ExecuteAsync(ILogger logger, CommandLineArguments args, UserSettings? globalSettings)
		{
			if (!RuntimeInformation.IsOSPlatform(OSPlatform.Windows))
			{
				logger.LogInformation("This command is only available for Windows.");
				return;
			}

			args.TryGetPositionalArgument(out string? toolId);

			ToolsCommandCommandOptions options = args.ApplyTo<ToolsCommandCommandOptions>(logger);
			args.CheckAllArgumentsUsed();

			if (globalSettings == null)
			{
				logger.LogError("Could not retrieve user settings.");
				return;
			}

			using IPerforceConnection perforce = await PerforceConnection.CreateAsync(logger);

			DirectoryReference dataFolder = DirectoryReference.Combine(DirectoryReference.GetSpecialFolder(Environment.SpecialFolder.LocalApplicationData)!, "UnrealGameSync");
			DirectoryReference.CreateDirectory(dataFolder);

			// create a temporary service provider for the tool update monitor
			ServiceCollection services = new ServiceCollection();
			services.AddSingleton<IAsyncDisposer, AsyncDisposer>();
			services.AddSingleton(sp => TokenStoreFactory.CreateTokenStore());
			services.AddSingleton<OidcTokenManager>();

			LauncherSettings launcherSettings = new LauncherSettings();
			launcherSettings.Read();

			if (launcherSettings.HordeServer != null)
			{
				services.AddHorde(opt =>
				{
					opt.ServerUrl = new Uri(launcherSettings.HordeServer);
					opt.AllowAuthPrompt = false;
				});
			}

			ServiceProvider serviceProvider = services.BuildServiceProvider();

			using ToolUpdateMonitor toolUpdateMonitor =
				new ToolUpdateMonitor(perforce.Settings, dataFolder, globalSettings, logger, serviceProvider);

			// get the list of tools available
			logger.LogInformation("Retrieving tools information, please wait.");
			await toolUpdateMonitor.GetDataFromBackendAsync();

			// only list the tools
			if (options.List)
			{
				logger.LogInformation("Available Tools:");
				logger.LogInformation("");
				// Tab is the column delimiter so '|' can appear safely inside Name/Description
				// without shifting columns when the Toolbox parser splits the row.
				logger.LogInformation("  Id                                  \tName                                \tEnabled         \tDescription                                     \tDependencies");
				logger.LogInformation("  ------------------------------------\t------------------------------------\t----------------\t------------------------------------------------\t------------");

				IReadOnlyList<ToolInfo> enabled = toolUpdateMonitor.GetEnabledTools();
				Dictionary<Guid, string> idToName = toolUpdateMonitor.GetTools().ToDictionary(t => t.Id, t => t.Name);

				foreach (ToolInfo toolInfo in toolUpdateMonitor.GetTools().OrderBy(t => enabled.All(e => t.Id != e.Id)))
				{
					// Render dep names rather than GUIDs so the row is readable in a normal terminal;
					// names are also the wire contract the Toolbox parser keys off.
					string deps = String.Join(", ", toolInfo.DependsOnToolIds
						.Select(depId => idToName.TryGetValue(depId, out string? n) ? n : depId.ToString()));
					logger.LogInformation("  {Id,-36}\t{Name,-36}\t{Enabled,-16}\t{Description,-48}\t{Dependencies}", toolInfo.Id, toolInfo.Name, enabled.Any(t => t.Id == toolInfo.Id), toolInfo.Description, deps);
				}
			}

			// check for available updates
			if (options.CheckAvailableUpdates)
			{
				IReadOnlyList<ToolInfo> enabled = toolUpdateMonitor.GetEnabledTools();
				int updateCount = 0;
				foreach (ToolInfo toolInfo in toolUpdateMonitor.GetTools())
				{
					ToolInfo? existingTool = enabled.FirstOrDefault(x => x.Id == toolInfo.Id);
					if (existingTool == null)
					{
						logger.LogInformation("  {Id,-36}\t{Name,-36}\tNot installed", toolInfo.Id, toolInfo.Name);
					}
					else if (!String.Equals(existingTool.Revision, toolInfo.Revision, StringComparison.OrdinalIgnoreCase))
					{
						logger.LogInformation("  {Id,-36}\t{Name,-36}\tUpdate available", toolInfo.Id, toolInfo.Name);
						updateCount++;
					}
				}

				if (updateCount == 0)
				{
					logger.LogInformation("All enabled tools are up to date.");
				}
			}

			// update the list of enabled tools and update (this will update all the tools)
			if (options.Install.Any() || options.Uninstall.Any())
			{
				IReadOnlyDictionary<Guid, ToolInfo> tools = toolUpdateMonitor.GetTools().ToDictionary(t => t.Id);
				IReadOnlyList<ToolInfo> enabled = toolUpdateMonitor.GetEnabledTools();
				HashSet<Guid> newEnabledTools = new HashSet<Guid>(enabled.Select(t => t.Id));

				foreach (string id in options.Install.Select(id => id.Trim()))
				{
					if (Guid.TryParse(id, out Guid guid))
					{
						if (tools.TryGetValue(guid, out ToolInfo? toolInfo))
						{
							logger.LogInformation("Adding tool '{Id}' - '{Name}' to the list of enabled tools", id, toolInfo.Name);
							newEnabledTools.Add(guid);

							foreach (Guid dependsOnToolId in toolInfo.DependsOnToolIds)
							{
								if (tools.TryGetValue(dependsOnToolId, out ToolInfo? dependsOnToolInfo))
								{
									logger.LogInformation("Tool '{Id}' - '{Name}' will be installed as it is a dependency of '{ToolName}'", dependsOnToolId, dependsOnToolInfo.Name, toolInfo.Name);
								}
								else
								{
									logger.LogError("Could not install tool '{Id}' dependency '{DependsOnToolId}'", id, dependsOnToolId);
								}
							}
						}
						else
						{
							logger.LogError("Could not install tool '{Id}'", id);
						}
					}
					else
					{
						logger.LogError("'{Id}' is not a valid guid", id);
					}
				}

				foreach (string id in options.Uninstall.Select(id => id.Trim()))
				{
					if (Guid.TryParse(id, out Guid guid))
					{
						foreach (ToolInfo toolInfo in toolUpdateMonitor.GetTools())
						{
							if (toolInfo.Id == guid)
							{
								logger.LogInformation("Removing tool '{Id}' - '{Name}' from the list of enabled tools", id, toolInfo.Name);
								newEnabledTools.Remove(guid);
								break;
							}
						}

						if (newEnabledTools.Contains(guid))
						{
							logger.LogError("Could not uninstall tool '{Id}'", id);
						}
					}
					else
					{
						logger.LogError("'{Id}' is not a valid guid", id);
					}
				}

				// Validate no remaining enabled tool depends on an uninstalled tool
				List<ToolInfo> toolsList = toolUpdateMonitor.GetTools().ToList();
				foreach (string id in options.Uninstall.Select(id => id.Trim()))
				{
					if (Guid.TryParse(id, out Guid guid) && !newEnabledTools.Contains(guid) && tools.ContainsKey(guid))
					{
						HashSet<Guid> resolvedEnabled = new HashSet<Guid>();
						ToolUpdateMonitor.FindEnabledTools(newEnabledTools, toolsList, resolvedEnabled);
						if (resolvedEnabled.Contains(guid))
						{
							List<string> dependents = new List<string>();
							foreach (Guid enabledId in newEnabledTools)
							{
								if (tools.TryGetValue(enabledId, out ToolInfo? t) && t.DependsOnToolIds.Contains(guid))
								{
									dependents.Add(t.Name);
								}
							}
							logger.LogError("Cannot uninstall '{Name}': required by {Dependents}", tools[guid].Name, String.Join(", ", dependents));
							newEnabledTools.Add(guid);
						}
					}
				}

				if (!newEnabledTools.SequenceEqual(globalSettings.EnabledTools))
				{
					globalSettings.EnabledTools.Clear();
					globalSettings.EnabledTools.UnionWith(newEnabledTools);
					globalSettings.Save(logger);

					// Notify UGS GUI of changes via IPC
					foreach (string id in options.Install.Select(id => id.Trim()))
					{
						if (Guid.TryParse(id, out Guid guid) && newEnabledTools.Contains(guid))
						{
							ToolUpdateRequestHelper.Send(new ToolUpdateRequest(guid.ToString(), ToolUpdateAction.Installed));
						}
					}
					foreach (string id in options.Uninstall.Select(id => id.Trim()))
					{
						if (Guid.TryParse(id, out Guid guid) && !newEnabledTools.Contains(guid))
						{
							ToolUpdateRequestHelper.Send(new ToolUpdateRequest(guid.ToString(), ToolUpdateAction.Uninstalled));
						}
					}

					logger.LogInformation("Updating tools");
					await toolUpdateMonitor.UpdateToolsAsync();
				}
			}

			// update the all the enabled tools
			if (options.Update)
			{
				await toolUpdateMonitor.UpdateToolsAsync();
			}
		}
	}
}
