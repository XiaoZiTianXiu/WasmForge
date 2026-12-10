// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Reflection;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Markup.Xaml;
using Avalonia.Threading;
using Avalonia.Styling;
using EpicGames.Core;
using FluentAvalonia.Styling;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;
using Microsoft.Win32;
using UnrealToolbox.Plugins.Artifacts;
using UnrealToolbox.Plugins.GitHubMarketplace;
using UnrealToolbox.Plugins.HordeAgent;
using UnrealToolbox.Plugins.HordeProxy;
using UnrealToolbox.Plugins.Tools;

namespace UnrealToolbox
{
	/// <summary>
	/// Main application class
	/// </summary>
	public sealed partial class App : Application, IToolboxPluginHost, IAsyncDisposable
	{
		readonly ServiceProvider _serviceProvider;
		readonly JsonConfig<GeneralSettings> _generalConfig;
		readonly ILogger _logger;
		readonly ToolboxTelemetryEventBuilder _telemetryEventBuilder;
		readonly DateTimeOffset _startTimeUtc = DateTimeOffset.UtcNow;
		readonly bool _ugsMarketplaceEnabled;

		WindowIcon? _normalIcon;
		WindowIcon? _busyIcon;
		WindowIcon? _pausedIcon;
		WindowIcon? _errorIcon;
		DispatcherTimer? _retryUpdateTimer;

		SettingsWindow? _settingsWindow;

		Thread? _settingsThread;
		ManualResetEvent? _settingsThreadStop;
		int _appClosedTelemetryRecorded;

		/// <summary>
		/// Constructor
		/// </summary>
		public App()
		{
			DirectoryReference appDir = new DirectoryReference(AppContext.BaseDirectory);
			JsonConfig<DeploySettings> deployConfig = new JsonConfig<DeploySettings>(
				FileReference.Combine(appDir, "Deploy.json"));
			deployConfig.LoadSettings();

			JsonConfig<ToolMigrationSettings> migrationConfig = new JsonConfig<ToolMigrationSettings>(
				FileReference.Combine(appDir, "ToolMigrations.json"));
			migrationConfig.LoadSettings();
			IReadOnlyList<ToolMigrationEntry> migrationEntries = migrationConfig.Current.Migrations;

			_generalConfig = new JsonConfig<GeneralSettings>(
				FileReference.Combine(Program.DataDir, "GeneralSettings.json"));
			_generalConfig.LoadSettings();

			ServiceCollection serviceCollection = new ServiceCollection();
			serviceCollection.AddLogging(builder => builder.AddEpicDefault());
			serviceCollection.AddSingleton(deployConfig.Current.SelfUpdate);
			serviceCollection.AddSingleton<IToolboxTelemetry>(sp => ToolboxTelemetryFactory.Create(deployConfig.Current.Telemetry, sp.GetRequiredService<ILoggerFactory>()));
			serviceCollection.AddSingleton(sp => new ToolboxTelemetryEventBuilder(sp.GetRequiredService<IToolboxTelemetry>().SessionId, GetAppVersion(), deployConfig.Current.Telemetry.BuildChannel));
			serviceCollection.AddSingleton<ToolboxDiagnosticsInfoProvider>();
			serviceCollection.AddSingleton<IHordeClientProvider, HordeClientProvider>();
			if (deployConfig.Current.HordeMarketplace.Enabled)
			{
				serviceCollection.AddSingleton<IToolMarketplace, HordeToolMarketplace>();
			}

			serviceCollection.AddSingleton<ToolCatalog>();
			serviceCollection.AddSingleton<IToolCatalog, ToolCatalog>(sp => sp.GetRequiredService<ToolCatalog>());
			serviceCollection.AddSingleton<IToolboxPluginHost>(this);
			serviceCollection.AddSingleton<SelfUpdateService>();
			serviceCollection.AddSingleton<ToolboxNotificationManager>();

			// Configure plugins
			serviceCollection.AddSingleton<IToolboxPlugin, ArtifactsPlugin>();
			if (deployConfig.Current.HordeAgent.Enabled)
			{
				serviceCollection.AddSingleton<IToolboxPlugin, HordeAgentPlugin>();
			}
			if (deployConfig.Current.HordeProxy.Enabled)
			{
				serviceCollection.AddSingleton<IToolboxPlugin, HordeProxyPlugin>();
			}

			serviceCollection.AddSingleton<ToolsPlugin>();
			serviceCollection.AddSingleton<IToolboxPlugin>(sp => sp.GetRequiredService<ToolsPlugin>());

			if (deployConfig.Current.GitHubMarketplace.Enabled)
			{
				serviceCollection.AddSingleton(deployConfig.Current.GitHubMarketplace);
				serviceCollection.AddSingleton<GitHubTokenStore>();
				serviceCollection.AddSingleton<GitHubTokenResolver>();
				serviceCollection.AddSingleton<GitHubToolMarketplace>();
				serviceCollection.AddSingleton<IToolMarketplace>(sp => sp.GetRequiredService<GitHubToolMarketplace>());
				serviceCollection.AddSingleton<IToolboxPlugin, GitHubMarketplacePlugin>();
			}

			_ugsMarketplaceEnabled = OperatingSystem.IsWindows() && deployConfig.Current.UnrealGameSyncMarketplace.Enabled;
			if (_ugsMarketplaceEnabled)
			{
				serviceCollection.AddSingleton(deployConfig.Current.UnrealGameSyncMarketplace);
				serviceCollection.AddSingleton<UnrealGameSyncInterop>();
				serviceCollection.AddSingleton<UnrealGameSyncMarketplace>();
				serviceCollection.AddSingleton<IToolMarketplace>(sp => sp.GetRequiredService<UnrealGameSyncMarketplace>());
			}

			serviceCollection.AddSingleton<IReadOnlyList<ToolMigrationEntry>>(migrationEntries);
			serviceCollection.AddSingleton(_generalConfig);

			_serviceProvider = serviceCollection.BuildServiceProvider();
			_logger = _serviceProvider.GetRequiredService<ILogger<App>>();
			IToolboxTelemetry telemetry = _serviceProvider.GetRequiredService<IToolboxTelemetry>();
			_telemetryEventBuilder = _serviceProvider.GetRequiredService<ToolboxTelemetryEventBuilder>();

			_logger.LogInformation("Telemetry session id: {TelemetrySessionId}", telemetry.SessionId);
			RecordAppProcessStarted();
		}

		internal static string GetAppVersion()
			=> Program.Update?.CurrentVersionString ?? "unknown";

		internal static void ApplyTheme(AppTheme theme)
		{
			Application? app = Current;
			if (app == null)
			{
				return;
			}

			FluentAvaloniaTheme? faTheme = app.Styles.OfType<FluentAvaloniaTheme>().FirstOrDefault();
			if (faTheme == null)
			{
				return;
			}

			if (theme == AppTheme.System)
			{
				faTheme.PreferSystemTheme = true;
				app.RequestedThemeVariant = ThemeVariant.Default;
			}
			else
			{
				faTheme.PreferSystemTheme = false;
				app.RequestedThemeVariant = theme == AppTheme.Dark ? ThemeVariant.Dark : ThemeVariant.Light;
			}
		}

		/// <inheritdoc/>
		public async ValueTask DisposeAsync()
		{
			await RecordAppClosedAsync();

			if (_settingsThreadStop != null)
			{
				_settingsThreadStop.Set();
				_settingsThread?.Join();
				_settingsThreadStop.Dispose();
				_settingsThreadStop = null;
			}
			await _serviceProvider.DisposeAsync();
		}

		/// <inheritdoc/>
		public override void Initialize()
		{
			AvaloniaXamlLoader.Load(this);

			ApplyTheme(_generalConfig.Current.Theme);

			_normalIcon = (WindowIcon)Resources["StatusNormal"]!;
			_busyIcon = (WindowIcon)Resources["StatusBusy"]!;
			_pausedIcon = (WindowIcon)Resources["StatusPaused"]!;
			_errorIcon = (WindowIcon)Resources["StatusError"]!;

			RefreshPlugins();
			UpdateMenu();

			ToolCatalog toolCatalog = _serviceProvider.GetRequiredService<ToolCatalog>();
			toolCatalog.OnItemsChanged += UpdateMenu;
			toolCatalog.Start();
			ObserveStartupCompletion(toolCatalog);

			SelfUpdateService selfUpdateService = _serviceProvider.GetRequiredService<SelfUpdateService>();
			selfUpdateService.OnUpdateReady += UpdateReady;
			selfUpdateService.Start();

			ToolboxNotificationManager notificationManager = _serviceProvider.GetRequiredService<ToolboxNotificationManager>();
			notificationManager.Start();

			_settingsThreadStop = new ManualResetEvent(false);
			_settingsThread = new Thread(WaitForEvents);
			_settingsThread.Start();

			RegisterProtocolHandlers();
		}

		void RecordAppProcessStarted()
		{
			Dictionary<string, object?> properties = new Dictionary<string, object?>
			{
				["os"] = GetOsName(),
				["platformRid"] = PlatformRidHelper.HostPlatformRids.FirstOrDefault(x => x != "any") ?? "any",
			};

			IToolboxTelemetry telemetry = _serviceProvider.GetRequiredService<IToolboxTelemetry>();
			telemetry.Record(_telemetryEventBuilder.Create(ToolboxTelemetryEventNames.AppProcessStarted, properties));
		}

		static string GetOsName()
		{
			if (OperatingSystem.IsWindows())
			{
				return "windows";
			}
			if (OperatingSystem.IsMacOS())
			{
				return "macos";
			}
			if (OperatingSystem.IsLinux())
			{
				return "linux";
			}

			return "unknown";
		}

		void ObserveStartupCompletion(ToolCatalog toolCatalog)
		{
			_ = toolCatalog.InitialRefreshTask.ContinueWith(task =>
			{
				ToolCatalogRefreshSummary summary;
				if (task.IsCompletedSuccessfully)
				{
					summary = task.Result;
				}
				else if (task.IsCanceled)
				{
					summary = ToolCatalogRefreshSummary.Skipped;
				}
				else
				{
					summary = ToolCatalogRefreshSummary.Failed(ToolboxTelemetryErrorKind.Unknown);
				}

				RecordAppStartupCompleted(summary);
			}, TaskScheduler.Default);
		}

		void RecordAppStartupCompleted(ToolCatalogRefreshSummary catalogSummary)
		{
			if (Volatile.Read(ref _appClosedTelemetryRecorded) != 0)
			{
				return;
			}

			Dictionary<string, object?> properties = new Dictionary<string, object?>
			{
				["durationMs"] = Math.Max(0, (long)(DateTimeOffset.UtcNow - _startTimeUtc).TotalMilliseconds),
				["startupCatalogState"] = catalogSummary.StartupCatalogState,
				["startupFailureKind"] = catalogSummary.ErrorKind,
				["enabledPlugins"] = _serviceProvider.GetServices<IToolboxPlugin>().Select(plugin => plugin.GetType().Name).ToArray(),
				["enabledSources"] = _serviceProvider.GetServices<IToolMarketplace>().Select(marketplace => marketplace.GetType().Name).ToArray(),
			};

			IToolboxTelemetry telemetry = _serviceProvider.GetRequiredService<IToolboxTelemetry>();
			telemetry.Record(_telemetryEventBuilder.Create(ToolboxTelemetryEventNames.AppStartupCompleted, properties));
			if (catalogSummary.StartupCatalogState != ToolboxTelemetryStartupCatalogState.Success)
			{
				_ = telemetry.FlushAsync(TimeSpan.FromSeconds(2), CancellationToken.None);
			}
		}

		async Task RecordAppClosedAsync()
		{
			if (Interlocked.Exchange(ref _appClosedTelemetryRecorded, 1) != 0)
			{
				return;
			}

			Dictionary<string, object?> properties = new Dictionary<string, object?>
			{
				["uptimeSeconds"] = Math.Max(0, (long)(DateTimeOffset.UtcNow - _startTimeUtc).TotalSeconds),
				["shutdownReason"] = "normal",
				["pendingUpdateOnClose"] = Program.Update?.IsUpdatePending() ?? false,
			};

			IToolboxTelemetry telemetry = _serviceProvider.GetRequiredService<IToolboxTelemetry>();
			telemetry.Record(_telemetryEventBuilder.Create(ToolboxTelemetryEventNames.AppClosed, properties));
			await telemetry.FlushAsync(TimeSpan.FromSeconds(2), CancellationToken.None);
		}

		void RegisterProtocolHandlers()
		{
			List<string> protocols = new List<string>();
			foreach (IToolboxPlugin plugin in _serviceProvider.GetServices<IToolboxPlugin>())
			{
				protocols.AddRange(plugin.UrlProtocols);
			}

			if (OperatingSystem.IsWindows())
			{
				string exeFile = Path.ChangeExtension(Assembly.GetExecutingAssembly().Location, ".exe");
				foreach (string protocol in protocols)
				{
					using (RegistryKey baseKey = Registry.CurrentUser.CreateSubKey("SOFTWARE\\Classes\\horde-artifact"))
					{
						baseKey.SetValue(null, $"URL:{protocol} protocol");
						baseKey.SetValue("URL Protocol", "");

						using (RegistryKey iconKey = baseKey.CreateSubKey("DefaultIcon"))
						{
							iconKey.SetValue(null, $"\"{exeFile}\",0");
						}

						using (RegistryKey commandKey = baseKey.CreateSubKey("shell\\open\\command"))
						{
							commandKey.SetValue(null, $"\"{exeFile}\" -url=\"%1\" -quiet");
						}
					}
				}
			}
		}

		private void WaitForEvents()
		{
			if (!OperatingSystem.IsWindows())
			{
				return; // Named global events are not currently supported on other platforms
			}

			using EventWaitHandle closeEvent = new EventWaitHandle(false, EventResetMode.AutoReset, Program.CloseEventName);
			using EventWaitHandle refreshEvent = new EventWaitHandle(false, EventResetMode.AutoReset, Program.RefreshEventName);
			using EventWaitHandle settingsEvent = new EventWaitHandle(false, EventResetMode.AutoReset, Program.SettingsEventName);
			using EventWaitHandle commandEvent = new EventWaitHandle(false, EventResetMode.AutoReset, Program.CommandEventName);
			using EventWaitHandle? toolsEvent = _ugsMarketplaceEnabled ? new EventWaitHandle(false, EventResetMode.AutoReset, Program.ToolsEventName) : null;
			using EventWaitHandle? toolsUgsEvent = _ugsMarketplaceEnabled ? new EventWaitHandle(false, EventResetMode.AutoReset, Program.ToolsUgsEventName) : null;

			List<WaitHandle> waitHandles = new List<WaitHandle>();
			waitHandles.Add(closeEvent);
			waitHandles.Add(refreshEvent);
			waitHandles.Add(settingsEvent);
			waitHandles.Add(commandEvent);

			int toolsEventIndex = -1;
			if (toolsEvent != null)
			{
				toolsEventIndex = waitHandles.Count;
				waitHandles.Add(toolsEvent);
			}

			int toolsUgsEventIndex = -1;
			if (toolsUgsEvent != null)
			{
				toolsUgsEventIndex = waitHandles.Count;
				waitHandles.Add(toolsUgsEvent);
			}

			int stopIndex = waitHandles.Count;
			waitHandles.Add(_settingsThreadStop!);

			WaitHandle[] handleArray = waitHandles.ToArray();
			for (; ; )
			{
				int index = WaitHandle.WaitAny(handleArray);
				if (index == 0)
				{
					Dispatcher.UIThread.Post(() => CloseMainThread());
				}
				else if (index == 1)
				{
					Dispatcher.UIThread.Post(() => RefreshPlugins());
				}
				else if (index == 2)
				{
					Dispatcher.UIThread.Post(() => OpenSettings());
				}
				else if (index == 3)
				{
					Dispatcher.UIThread.Post(() => ExecuteCommands());
				}
				else if (index == toolsEventIndex)
				{
					Dispatcher.UIThread.Post(() => _serviceProvider.GetRequiredService<ToolsPlugin>().OpenTools());
				}
				else if (index == toolsUgsEventIndex)
				{
					Dispatcher.UIThread.Post(() => _serviceProvider.GetRequiredService<ToolsPlugin>().OpenToolsForUgs());
				}
				else if (index == stopIndex)
				{
					break;
				}
			}
		}

		void CloseMainThread()
		{
			((IClassicDesktopStyleApplicationLifetime)ApplicationLifetime!).Shutdown();
		}

		void ExecuteCommands()
		{
			List<Command> commands = CommandHelper.DequeueAll();
			foreach (Command command in commands)
			{
				try
				{
					ExecuteCommand(command);
				}
				catch (Exception ex)
				{
					_logger.LogError(ex, "Error executing command: {Message}", ex.Message);
				}
			}
		}

		void ExecuteCommand(Command command)
		{
			if (command.Type == CommandType.OpenUrl)
			{
				Uri url = new Uri(command.Argument!);
				foreach (IToolboxPlugin plugin in _serviceProvider.GetServices<IToolboxPlugin>())
				{
					if (plugin.HandleUrl(url))
					{
						break;
					}
				}
			}
		}

		private void UpdateReady()
		{
			Dispatcher.UIThread.Post(() => UpdateReadyMainThread());
		}

		void UpdateReadyMainThread()
		{
			if (AllWindowsClosed())
			{
				_logger.LogInformation("Shutting down to install update");
				((IClassicDesktopStyleApplicationLifetime)ApplicationLifetime!).Shutdown();
			}
			else if (_retryUpdateTimer == null)
			{
				_logger.LogInformation("Scheduling update when settings window closes");
				_retryUpdateTimer = new DispatcherTimer(TimeSpan.FromSeconds(30.0), DispatcherPriority.Default, (_, _) => UpdateReadyMainThread());
			}
		}

		bool AllWindowsClosed()
		{
			IClassicDesktopStyleApplicationLifetime? lifetime = ApplicationLifetime as IClassicDesktopStyleApplicationLifetime;
			if (lifetime != null && lifetime.Windows.Count == 0)
			{
				return true;
			}
			else
			{
				return false;
			}
		}

		private void UpdateMenu()
		{
			NativeMenuItem settingsMenuItem = new NativeMenuItem("Settings...");
			settingsMenuItem.Click += TrayIcon_Settings;

			NativeMenuItem exitMenuItem = new NativeMenuItem("Exit");
			exitMenuItem.Click += TrayIcon_Exit;

			NativeMenu contextMenu = new NativeMenu();

			TrayIcon trayIcon = TrayIcon.GetIcons(this)![0];
			trayIcon.Menu = contextMenu;

			foreach (IToolboxPlugin plugin in _serviceProvider.GetServices<IToolboxPlugin>())
			{
				plugin.PopulateContextMenu(contextMenu);
			}

			if (contextMenu.Items.Count > 0)
			{
				contextMenu.Items.Add(new NativeMenuItemSeparator());
			}

			contextMenu.Items.Add(settingsMenuItem);
			contextMenu.Items.Add(exitMenuItem);
		}

		private void RefreshPlugins()
		{
			bool update = false;
			foreach (IToolboxPlugin plugin in _serviceProvider.GetServices<IToolboxPlugin>())
			{
				update |= plugin.Refresh();
			}
			if (update)
			{
				UpdateMenu();
				_settingsWindow?.Refresh();
			}
		}

		private void TrayIcon_Click(object? sender, EventArgs e)
		{
			RefreshPlugins();
			OpenSettings();
		}

		private void TrayIcon_Settings(object? sender, EventArgs e)
		{
			OpenSettings();
		}

		private void OpenSettings()
		{
			if (_settingsWindow == null)
			{
				_settingsWindow = new SettingsWindow(_serviceProvider);
				_settingsWindow.Closed += SettingsWindow_Closed;
			}

			Program.BringWindowToFront(_settingsWindow);
		}

		private void SettingsWindow_Closed(object? sender, EventArgs e)
		{
			_settingsWindow = null;
		}

		private void TrayIcon_Exit(object? sender, EventArgs e)
		{
			((IClassicDesktopStyleApplicationLifetime)ApplicationLifetime!).Shutdown();
		}

		/// <inheritdoc/>
		public void UpdateStatus()
		{
			Dispatcher.UIThread.Post(() => UpdateStatusMainThread());
		}

		private void UpdateStatusMainThread()
		{
			TrayAppPluginState state = TrayAppPluginState.Undefined;
			List<string> messages = new List<string>();

			foreach (IToolboxPlugin plugin in _serviceProvider.GetServices<IToolboxPlugin>())
			{
				ToolboxPluginStatus status = plugin.GetStatus();

				if (status.State >= state)
				{
					if (status.State > state)
					{
						messages.Clear();
						state = status.State;
					}
					if (status.Message != null)
					{
						messages.Add(status.Message);
					}
				}
			}

			TrayIcon trayIcon = TrayIcon.GetIcons(this)![0];
			trayIcon!.Icon = state switch
			{
				TrayAppPluginState.Busy => _busyIcon,
				TrayAppPluginState.Paused => _pausedIcon,
				TrayAppPluginState.Error => _errorIcon,
				_ => _normalIcon
			};
			trayIcon.ToolTipText = String.Join("\n", messages);
		}
	}
}
