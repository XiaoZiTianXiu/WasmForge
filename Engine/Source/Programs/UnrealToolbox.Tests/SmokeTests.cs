// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using Avalonia;
using Avalonia.Headless.XUnit;
using FluentAvalonia.UI.Controls;
using Microsoft.Extensions.DependencyInjection;
using UnrealToolbox.Plugins.Artifacts;
using UnrealToolbox.Plugins.GitHubMarketplace;
using Xunit;

namespace UnrealToolbox.Tests
{
	/// <summary>
	/// Sanity tests that prove the UnrealToolbox.Tests pipeline is wired correctly.
	/// One plain xUnit fact (no Avalonia required) and one [AvaloniaFact] that asserts the
	/// headless platform is initialized. If either of these regresses, no UI-level assertion
	/// in the rest of the suite is trustworthy.
	/// </summary>
	public class SmokeTests
	{
		[Fact]
		public void PipelineRunsXUnitTests()
		{
			Assert.True(true);
		}

		[AvaloniaFact]
		public void PipelineHeadlessAvaloniaConfigured()
		{
			Assert.NotNull(Application.Current);
		}

		[AvaloniaFact]
		public void MigratedAvaloniaShellWindowsConstruct()
		{
			using ServiceProvider services = new ServiceCollection()
				.AddSingleton<IHordeClientProvider, NullHordeClientProvider>()
				.BuildServiceProvider();

			// Window construction forces AvaloniaXamlLoader to resolve the Avalonia 12
			// shell controls used by the windows.
			SettingsWindow settingsWindow = new SettingsWindow();
			using GeneralSettingsPage generalSettingsPage = new GeneralSettingsPage(new SettingsContext(settingsWindow, services));
			using ToolsView toolsView = new ToolsView();
			using ToolsWindow toolsWindow = new ToolsWindow();
			using MigrationWindow migrationWindow = new MigrationWindow();
			GitHubMarketplaceSettingsPage gitHubMarketplaceSettingsPage = new GitHubMarketplaceSettingsPage();
			DownloadOptionsWindow downloadOptionsWindow = new DownloadOptionsWindow();
			DownloadProgressWindow downloadProgressWindow = new DownloadProgressWindow();

			Assert.NotNull(generalSettingsPage);
			Assert.NotNull(toolsView);
			Assert.NotNull(toolsWindow);
			Assert.NotNull(migrationWindow);
			Assert.NotNull(gitHubMarketplaceSettingsPage);
			Assert.NotNull(downloadOptionsWindow);
			Assert.NotNull(downloadProgressWindow);
		}

		[AvaloniaFact]
		public void FluentAvaloniaPreviewControlsConstruct()
		{
			FAIconSource icon = new FASymbolIconSource { Symbol = FASymbol.Help };
			FANavigationView navigationView = new FANavigationView();
			FANavigationViewItem item = new FANavigationViewItem { Content = "General", IconSource = icon };
			FASymbolIcon symbolIcon = new FASymbolIcon { Symbol = FASymbol.Help };
			FAContentDialog dialog = new FAContentDialog();
			FAProgressRing progressRing = new FAProgressRing();

			navigationView.MenuItems.Add(item);

			Assert.Same(item, navigationView.MenuItems[0]);
			Assert.Equal(FASymbol.Help, symbolIcon.Symbol);
			Assert.Equal(FASymbol.Help, ((FASymbolIconSource)icon).Symbol);
			Assert.NotNull(dialog);
			Assert.NotNull(progressRing);
		}

		sealed class NullHordeClientProvider : IHordeClientProvider
		{
#pragma warning disable CS0067 // Smoke test provider never raises state changes.
			public event Action? OnStateChanged;
			public event Action? OnAccessTokenStateChanged;
#pragma warning restore CS0067

			public void Reset()
			{
			}

			public IHordeClientRef? GetClientRef()
				=> null;
		}
	}
}
