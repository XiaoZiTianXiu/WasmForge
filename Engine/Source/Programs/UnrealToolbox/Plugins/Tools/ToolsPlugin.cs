// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Diagnostics.CodeAnalysis;
using Avalonia.Controls;
using Avalonia.Threading;
using FluentAvalonia.UI.Controls;

namespace UnrealToolbox.Plugins.Tools
{
	class ToolsPlugin : ToolboxPluginBase
	{
		readonly IServiceProvider _serviceProvider;
		readonly IToolCatalog _toolCatalog;

		[SuppressMessage("Usage", "CA2213:Disposable fields should be disposed", Justification = "Avalonia Window has UI-thread affinity; Dispose must run inside Dispatcher.UIThread.InvokeAsync in DisposeAsync, which the analyzer's flow analysis can't see through.")]
		ToolsWindow? _toolsWindow;

		public override string Name => "Tools";

		public override FAIconSource Icon => new FASymbolIconSource() { Symbol = FASymbol.Library };

		public IToolCatalog ToolCatalog => _toolCatalog;

		public ToolsPlugin(IServiceProvider serviceProvider, IToolCatalog toolCatalog)
		{
			_serviceProvider = serviceProvider;
			_toolCatalog = toolCatalog;
		}

		public void OpenTools()
		{
			if (_toolsWindow == null || !_toolsWindow.IsVisible)
			{
				_toolsWindow = new ToolsWindow(_serviceProvider);
				_toolsWindow.Closed += (s, e) => _toolsWindow = null;
			}

			Program.BringWindowToFront(_toolsWindow);
		}

		public void OpenToolsForUgs()
		{
			OpenTools();
			_toolsWindow?.SelectSourceFilter(ToolSourceKind.UnrealGameSync);
		}

		public override bool HasSettingsPage()
			=> true;

		public override Control CreateSettingsPage(SettingsContext context)
			=> new ToolsSettingsPage(context);

		public override void PopulateContextMenu(NativeMenu contextMenu)
		{
			NativeMenuItem toolsMenuItem = new NativeMenuItem("Tools...");
			toolsMenuItem.Click += (s, e) => OpenTools();
			contextMenu.Items.Add(toolsMenuItem);
		}

		public override async ValueTask DisposeAsync()
		{
			await base.DisposeAsync();

			if (_toolsWindow != null)
			{
				await Dispatcher.UIThread.InvokeAsync(() =>
				{
					_toolsWindow.Close();
					_toolsWindow.Dispose();
					_toolsWindow = null;
				});
			}
		}
	}
}
