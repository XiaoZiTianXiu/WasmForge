// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Avalonia.Controls;
using Microsoft.Extensions.DependencyInjection;

namespace UnrealToolbox.Plugins.Tools
{
	partial class ToolsSettingsPage : UserControl, IDisposable
	{
		readonly ToolsView? _toolsView;

		public ToolsSettingsPage()
			: this(SettingsContext.Default)
		{
		}

		public ToolsSettingsPage(SettingsContext context)
		{
			InitializeComponent();

			// Only embed the tools view when the real service provider (with IToolCatalog) is available;
			// the design-time SettingsContext.Default provides an empty container.
			if (context.ServiceProvider.GetService<IToolCatalog>() != null)
			{
				_toolsView = new ToolsView(context.ServiceProvider);
				_toolsHost.Content = _toolsView;
			}
		}

		public void Dispose()
		{
			_toolsView?.Dispose();
		}
	}
}
