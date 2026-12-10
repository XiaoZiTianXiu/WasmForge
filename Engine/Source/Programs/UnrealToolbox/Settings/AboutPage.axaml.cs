// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Diagnostics;
using Avalonia.Controls;
using Avalonia.Input.Platform;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;

namespace UnrealToolbox
{
	partial class AboutPage : UserControl
	{
		readonly ToolboxDiagnosticsInfoProvider? _diagnosticsInfoProvider;
		readonly ILogger<AboutPage>? _logger;

		public AboutPage()
			: this(SettingsContext.Default)
		{
		}

		public AboutPage(SettingsContext context)
		{
			InitializeComponent();
			_diagnosticsInfoProvider = context.ServiceProvider.GetService<ToolboxDiagnosticsInfoProvider>();
			_logger = context.ServiceProvider.GetService<ILogger<AboutPage>>();

			_versionText.Text = App.GetAppVersion();
			_telemetrySessionText.Text = _diagnosticsInfoProvider?.TelemetrySessionId ?? "Unavailable";
			_copyDiagnosticsInfoButton.Click += async (sender, args) => await CopyDiagnosticsInfoAsync();

			string settingsDir = Program.DataDir.FullName;
			_settingsDirButton.Click += (sender, args) => OpenFolder(settingsDir);
			_settingsDirButton.Content = settingsDir;

			if (Program.LogFile != null)
			{
				string logFile = Program.LogFile.FullName;
				_logFileButton.Click += (sender, args) => OpenFile(logFile);
				_logFileButton.Content = logFile;
			}
		}

		async Task CopyDiagnosticsInfoAsync()
		{
			if (_diagnosticsInfoProvider == null)
			{
				return;
			}

			TopLevel? topLevel = TopLevel.GetTopLevel(this);
			if (topLevel?.Clipboard != null)
			{
				try
				{
					await topLevel.Clipboard.SetTextAsync(_diagnosticsInfoProvider.GetCopyText());
				}
				catch (Exception ex)
				{
					_logger?.LogWarning(ex, "Failed to copy diagnostics info to clipboard: {Message}", ex.Message);
				}
			}
		}

		private static void OpenFolder(string path)
		{
			if (OperatingSystem.IsWindows())
			{
				Process.Start("explorer.exe", path);
			}
			else if (OperatingSystem.IsLinux())
			{
				Process.Start("xdg-open", path);
			}
			else if (OperatingSystem.IsMacOS())
			{
				Process.Start("open", path);
			}
		}

		private static void OpenFile(string path)
		{
			if (OperatingSystem.IsWindows())
			{
				Process.Start(new ProcessStartInfo(path) { UseShellExecute = true });
			}
			else if (OperatingSystem.IsLinux())
			{
				Process.Start("xdg-open", path);
			}
			else if (OperatingSystem.IsMacOS())
			{
				Process.Start("open", path);
			}
		}
	}
}
