// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Avalonia.Controls;

namespace UnrealToolbox
{
	partial class GeneralSettingsPage : UserControl, IDisposable
	{
		readonly GeneralSettingsViewModel _viewModel;

		public GeneralSettingsPage()
			: this(SettingsContext.Default)
		{
		}

		public GeneralSettingsPage(SettingsContext context)
		{
			InitializeComponent();

			_viewModel = new GeneralSettingsViewModel(context);

			DataContext = _viewModel;
		}

		public void Dispose()
		{
			_viewModel.Dispose();
		}
	}
}
