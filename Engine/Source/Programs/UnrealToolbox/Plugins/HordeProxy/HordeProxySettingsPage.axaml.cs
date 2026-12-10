// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Avalonia.Controls;

namespace UnrealToolbox.Plugins.HordeProxy
{
	partial class HordeProxySettingsPage : UserControl
	{
		public HordeProxySettingsPage()
			: this(null)
		{
		}

		public HordeProxySettingsPage(HordeProxyPlugin? plugin)
		{
			InitializeComponent();

			DataContext = new HordeProxySettingsViewModel(plugin);
		}
	}
}