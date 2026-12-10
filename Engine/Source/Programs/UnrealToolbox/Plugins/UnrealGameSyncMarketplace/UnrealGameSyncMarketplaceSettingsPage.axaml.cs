// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Avalonia.Controls;

namespace UnrealToolbox.Plugins.UnrealGameSyncMarketplace
{
	partial class UnrealGameSyncMarketplaceSettingsPage : UserControl
	{
		public UnrealGameSyncMarketplaceSettingsPage()
			: this(null)
		{
		}

		public UnrealGameSyncMarketplaceSettingsPage(UnrealGameSyncMarketplacePlugin? _)
		{
			InitializeComponent();

			DataContext = new UnrealGameSyncMarketplaceSettingsViewModel();
		}
	}
}
