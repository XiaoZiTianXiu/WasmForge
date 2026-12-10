// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EnvDTE;
using EnvDTE80;
using Microsoft.VisualStudio.Shell;
using Microsoft.VisualStudio.Debugger.Interop;
using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Threading;
using System.ComponentModel.Design;

namespace UnrealVS
{
	[global::System.Diagnostics.CodeAnalysis.SuppressMessageAttribute("", "VSTHRD010")]
	internal class WatchQuickAdd : IDisposable
	{
		private const int WatchQuickAddButtonID = 0x3200;

		private const string UnrealVsFolderName = ".vs\\unrealvs";
		private const string LocalFileName = "watch.local.json";
		private const string EmbeddedResourceName = "UnrealVS.Resources.watch";

		private readonly OleMenuCommand MenuCommand;
		private ContextMenu ActiveMenu;

		private class SettingsFile
		{
			public List<WatchGroup> Groups { get; set; }
			public List<ConfigSuffixeItem> ConfigSuffixes { get; set; }
		}

		private class WatchGroup
		{
			public string Name { get; set; }
			public List<WatchItem> Items { get; set; }
		}

		private class WatchItem
		{
			public string Name { get; set; }
			public string Expression { get; set; }
			public string Module { get; set; }
		}
		
		private class ConfigSuffixeItem
		{
			public string Configuration { get; set; }
			public string Suffix { get; set; }
		}

		private class WatchExpressionData
		{
			public string Expression { get; set; }
		}

		public WatchQuickAdd()
		{
			MenuCommand = new OleMenuCommand(OnExecute, new CommandID(GuidList.UnrealVSCmdSet, WatchQuickAddButtonID));
			MenuCommand.Text = "Quick Add Watch - Quickly add predefined watch expressions. Configure custom watches in Tools > Options > Unreal Engine > Watch Quick Add";
			MenuCommand.BeforeQueryStatus += OnBeforeQueryStatus;
			UnrealVSPackage.Instance.MenuCommandService.AddCommand(MenuCommand);
		}

		public void Dispose() { }

		private void OnBeforeQueryStatus(object Sender, EventArgs E)
		{
			ThreadHelper.ThrowIfNotOnUIThread();

			bool bVisible = false;
			if (UnrealVSPackage.Instance.OptionsPage.WatchQuickAddEnabled)
			{
				try
				{
					DTE2 Dte2 = UnrealVSPackage.Instance.DTE2;
					EnvDTE.Window ActiveWindow = Dte2.ActiveWindow;
					if (ActiveWindow != null && ActiveWindow.Caption == "Watch 1")
					{
						bVisible = true;
					}
				}
				catch (Exception Ex)
				{
					Logging.WriteLine($"WatchQuickAdd: Failed to check active window: {Ex.Message}");
				}
			}

			MenuCommand.Visible = bVisible;
			MenuCommand.Enabled = bVisible;
		}

		// Returns path to <SolutionDir>/.unrealvs/watch.local.json, ensuring the file exists.
		// Creates it from the embedded resource if absent.
		private string GetOrCreateLocalFilePath()
		{
			ThreadHelper.ThrowIfNotOnUIThread();

			string SolutionPath = UnrealVSPackage.Instance.SolutionFilepath;
			if (string.IsNullOrEmpty(SolutionPath))
			{
				return null;
			}

			string UnrealVsDir = Path.Combine(Path.GetDirectoryName(SolutionPath), UnrealVsFolderName);
			string LocalFilePath = Path.Combine(UnrealVsDir, LocalFileName);

			if (!File.Exists(LocalFilePath))
			{
				try
				{
					Directory.CreateDirectory(UnrealVsDir);
					string DefaultContent = ReadEmbeddedResource(EmbeddedResourceName);
					if (DefaultContent != null)
					{
						File.WriteAllText(LocalFilePath, DefaultContent);
					}
				}
				catch (Exception Ex)
				{
					Logging.WriteLine($"WatchQuickAdd: Failed to create local file: {Ex.Message}");
					return null;
				}
			}

			return LocalFilePath;
		}

		private static string ReadEmbeddedResource(string ResourceName)
		{
			Assembly Assembly = typeof(WatchQuickAdd).Assembly;
			using (Stream Stream = Assembly.GetManifestResourceStream(ResourceName))
			{
				if (Stream == null)
				{
					return null;
				}
				using (StreamReader Reader = new StreamReader(Stream))
				{
					return Reader.ReadToEnd();
				}
			}
		}

		// Loads and merges all JSON files. On conflict (same group + item name), most recently modified file wins.
		private SettingsFile LoadMergedSettings()
		{
			ThreadHelper.ThrowIfNotOnUIThread();

			// Collect all file paths with their write times
			List<string> Files = new List<string>();

			string LocalPath = GetOrCreateLocalFilePath();
			if (LocalPath != null && File.Exists(LocalPath))
			{
				Files.Add(LocalPath);
			}

			string AdditionalFiles = UnrealVSPackage.Instance.OptionsPage.WatchQuickAddAdditionalFiles;
			if (!string.IsNullOrWhiteSpace(AdditionalFiles))
			{
				foreach (string Entry in AdditionalFiles.Split(';'))
				{
					string FilePath = Entry.Trim();
					if (!string.IsNullOrEmpty(FilePath) && File.Exists(FilePath))
					{
						Files.Add(FilePath);
					}
				}
			}

			if (Files.Count == 0)
			{
				Logging.WriteLine("WatchQuickAdd: No watch configuration files found. Check Tools > Options > Unreal Engine > Watch Quick Add settings.");
				return null;
			}

			// Merge: track group order and item order by first appearance; values updated by later files
			List<string> GroupOrder = new List<string>();
			Dictionary<string, List<string>> ItemOrder = new Dictionary<string, List<string>>(StringComparer.OrdinalIgnoreCase);
			Dictionary<string, Dictionary<string, WatchItem>> Merged = new Dictionary<string, Dictionary<string, WatchItem>>(StringComparer.OrdinalIgnoreCase);

			// Track config suffixes: order by first appearance, values updated by later files
			List<string> ConfigSuffixOrder = new List<string>();
			Dictionary<string, ConfigSuffixeItem> MergedConfigSuffixes = new Dictionary<string, ConfigSuffixeItem>(StringComparer.OrdinalIgnoreCase);

			JsonSerializerOptions JsonOptions = new JsonSerializerOptions { PropertyNameCaseInsensitive = true };

			foreach (string FilePath in Files)
			{
				SettingsFile Parsed = null;
				try
				{
					Parsed = JsonSerializer.Deserialize<SettingsFile>(File.ReadAllText(FilePath), JsonOptions);
				}
				catch (Exception Ex)
				{
					Logging.WriteLine($"WatchQuickAdd: Failed to parse '{FilePath}': {Ex.Message}");
					continue;
				}

				if (Parsed == null)
				{
					continue;
				}

				if (Parsed.Groups != null)
				{
					foreach (WatchGroup Group in Parsed.Groups)
					{
						if (string.IsNullOrEmpty(Group.Name))
						{
							continue;
						}

						if (!Merged.ContainsKey(Group.Name))
						{
							GroupOrder.Add(Group.Name);
							Merged[Group.Name] = new Dictionary<string, WatchItem>(StringComparer.OrdinalIgnoreCase);
							ItemOrder[Group.Name] = new List<string>();
						}

						Dictionary<string, WatchItem> GroupItems = Merged[Group.Name];

						if (Group.Items == null)
						{
							continue;
						}

						foreach (WatchItem Item in Group.Items)
						{
							if (string.IsNullOrEmpty(Item.Name))
							{
								continue;
							}

							if (!GroupItems.ContainsKey(Item.Name))
							{
								ItemOrder[Group.Name].Add(Item.Name);
							}

							// Later (newer) file overwrites earlier
							GroupItems[Item.Name] = Item;
						}
					}
				}

				if (Parsed.ConfigSuffixes != null)
				{
					foreach (ConfigSuffixeItem ConfigSuffix in Parsed.ConfigSuffixes)
					{
						if (string.IsNullOrEmpty(ConfigSuffix.Configuration))
						{
							continue;
						}

						if (!MergedConfigSuffixes.ContainsKey(ConfigSuffix.Configuration))
						{
							// New configuration: insert at the beginning
							ConfigSuffixOrder.Insert(0, ConfigSuffix.Configuration);
						}

						// Later (newer) file overwrites earlier
						MergedConfigSuffixes[ConfigSuffix.Configuration] = ConfigSuffix;
					}
				}
			}

			// Reconstruct final settings preserving order
			SettingsFile Result = new SettingsFile
			{
				Groups = new List<WatchGroup>(),
				ConfigSuffixes = new List<ConfigSuffixeItem>(),
			};
			foreach (string GroupName in GroupOrder)
			{
				WatchGroup ResultGroup = new WatchGroup { Name = GroupName, Items = new List<WatchItem>() };
				foreach (string ItemName in ItemOrder[GroupName])
				{
					ResultGroup.Items.Add(Merged[GroupName][ItemName]);
				}
				Result.Groups.Add(ResultGroup);
			}
			foreach (string ConfigName in ConfigSuffixOrder)
			{
				Result.ConfigSuffixes.Add(MergedConfigSuffixes[ConfigName]);
			}

			return Result;
		}

		// Builds the final expression, prepending a scope context operator if the item has a Module field.
		private string BuildModuleExpression(SettingsFile Settings, WatchItem Item)
		{
			ThreadHelper.ThrowIfNotOnUIThread();

			if (string.IsNullOrEmpty(Item.Module))
			{
				return Item.Expression;
			}

			string Config = "Development";
			try
			{
				var ActiveConfig = UnrealVSPackage.Instance.DTE2.Solution.SolutionBuild.ActiveConfiguration;
				string ActiveConfigName = ActiveConfig.Name;
				if (!string.IsNullOrEmpty(ActiveConfigName))
				{
					// Active config name is in format "Configuration|Platform" e.g. "Development|Win64"
					string[] ConfigParts = ActiveConfigName.Split('|');
					if (ConfigParts.Length > 0)
					{
						Config = ConfigParts[0];
					}
				}
			}
			catch (Exception Ex)
			{
				Logging.WriteLine($"WatchQuickAdd: Failed to resolve active configuration for '{Item.Module}': {Ex.Message}");
			}

			// Build DLL name based on configuration
			string DllName = "UnrealEditor-" + Item.Module;
			string Suffix = "";
			string ConfigLower = Config.ToLower();

			// Find matching suffix from settings
			if (Settings?.ConfigSuffixes != null)
			{
				foreach (var ConfigSuffix in Settings.ConfigSuffixes)
				{
					if (!string.IsNullOrEmpty(ConfigSuffix.Configuration) &&
						ConfigLower.Contains(ConfigSuffix.Configuration.ToLower()))
					{
						Suffix = ConfigSuffix.Suffix;
						break;
					}
				}
			}

			if (!string.IsNullOrEmpty(Suffix))
			{
				DllName += Suffix;
			}

			DllName += ".dll";

			return $"{DllName}!{Item.Expression}";
		}

		private void OnExecute(object Sender, EventArgs E)
		{
			ThreadHelper.ThrowIfNotOnUIThread();

			SettingsFile Settings = LoadMergedSettings();
			if (Settings?.Groups == null || Settings.Groups.Count == 0)
			{
				return;
			}

			ActiveMenu = new ContextMenu();

			foreach (WatchGroup Group in Settings.Groups)
			{
				MenuItem SubMenu = new MenuItem
				{
					Header = Group.Name,
					FontWeight = FontWeights.Bold,
				};

				if (Group.Items != null)
				{
					foreach (WatchItem Item in Group.Items)
					{
						if (!string.IsNullOrEmpty(Item.Module))
						{
							// Create a submenu with both module-scoped and bare expression options
							MenuItem ItemMenu = new MenuItem
							{
								Header = Item.Name,
							};

							string ModuleScoped = BuildModuleExpression(Settings, Item);
							MenuItem ModularItem = new MenuItem
							{
								Header = "Modular",
								Tag = new WatchExpressionData { Expression = ModuleScoped },
							};
							ModularItem.Click += OnWatchItemClick;
							ItemMenu.Items.Add(ModularItem);

							MenuItem MonolithicItem = new MenuItem
							{
								Header = "Monolithic",
								Tag = new WatchExpressionData { Expression = Item.Expression },
							};
							MonolithicItem.Click += OnWatchItemClick;
							ItemMenu.Items.Add(MonolithicItem);

							SubMenu.Items.Add(ItemMenu);
						}
						else
						{
							// No module, just add the bare expression
							MenuItem MenuItemEntry = new MenuItem
							{
								Header = Item.Name,
								Tag = new WatchExpressionData { Expression = Item.Expression },
							};
							MenuItemEntry.Click += OnWatchItemClick;
							SubMenu.Items.Add(MenuItemEntry);
						}
					}
				}

				ActiveMenu.Items.Add(SubMenu);
			}

			ActiveMenu.IsOpen = true;
		}

		private void OnWatchItemClick(object Sender, RoutedEventArgs E)
		{
			ThreadHelper.ThrowIfNotOnUIThread();

			WatchExpressionData ExpressionData = ((MenuItem)Sender).Tag as WatchExpressionData;
			if (ExpressionData == null || string.IsNullOrEmpty(ExpressionData.Expression))
			{
				return;
			}

			AddWatchExpression(ExpressionData.Expression);
		}

		private void AddWatchExpression(string Expression)
		{
			ThreadHelper.ThrowIfNotOnUIThread();

			try
			{
				DTE2 Dte2 = UnrealVSPackage.Instance.DTE2;
				Dte2.ExecuteCommand("Debug.AddWatch", Expression);
			}
			catch (Exception Ex)
			{
				Logging.WriteLine($"WatchQuickAdd: Error in AddWatchExpression: {Ex.Message}");
				throw;
			}
		}
	}
}
