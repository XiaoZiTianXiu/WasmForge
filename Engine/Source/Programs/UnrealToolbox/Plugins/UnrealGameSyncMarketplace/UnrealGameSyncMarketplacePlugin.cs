// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Avalonia.Controls;
using FluentAvalonia.UI.Controls;

namespace UnrealToolbox.Plugins.UnrealGameSyncMarketplace
{
	class UnrealGameSyncMarketplacePlugin : ToolboxPluginBase
	{
		public global::UnrealToolbox.UnrealGameSyncMarketplace Marketplace { get; }

		public override string Name => "UnrealGameSync Marketplace";

		public override FAIconSource Icon => new FASymbolIconSource() { Symbol = FASymbol.Shop };

		public UnrealGameSyncMarketplacePlugin(global::UnrealToolbox.UnrealGameSyncMarketplace marketplace)
		{
			Marketplace = marketplace;
		}

		public override bool HasSettingsPage()
			=> true;

		public override Control CreateSettingsPage(SettingsContext context)
			=> new UnrealGameSyncMarketplaceSettingsPage(this);
	}
}
