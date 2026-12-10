// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Avalonia.Controls;

namespace UnrealToolbox.Plugins.GitHubMarketplace
{
	partial class GitHubMarketplaceSettingsPage : UserControl
	{
		public GitHubMarketplaceSettingsPage()
			: this(SettingsContext.Default, null)
		{
		}

		public GitHubMarketplaceSettingsPage(SettingsContext context, GitHubMarketplacePlugin? plugin)
		{
			InitializeComponent();

			DataContext = new GitHubMarketplaceSettingsViewModel(context, plugin);
		}
	}
}
