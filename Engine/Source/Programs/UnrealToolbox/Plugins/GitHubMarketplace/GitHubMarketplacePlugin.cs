// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Avalonia.Controls;
using FluentAvalonia.UI.Controls;

namespace UnrealToolbox.Plugins.GitHubMarketplace
{
	class GitHubMarketplacePlugin : ToolboxPluginBase
	{
		public GitHubToolMarketplace Marketplace { get; }

		public GitHubTokenStore TokenStore { get; }

		public GitHubMarketplaceDeploySettings DeploySettings { get; }

		public override string Name => "GitHub Marketplaces";

		public override FAIconSource Icon => new FASymbolIconSource() { Symbol = FASymbol.Globe };

		public GitHubMarketplacePlugin(GitHubToolMarketplace marketplace, GitHubTokenStore tokenStore, GitHubMarketplaceDeploySettings deploySettings)
		{
			Marketplace = marketplace;
			TokenStore = tokenStore;
			DeploySettings = deploySettings;
		}

		public override bool HasSettingsPage()
			=> true;

		public override Control CreateSettingsPage(SettingsContext context)
			=> new GitHubMarketplaceSettingsPage(context, this);
	}
}
