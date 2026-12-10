// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Avalonia.Controls;

namespace UnrealToolbox
{
	partial class ToolsWindow : Window, IDisposable
	{
		readonly ToolsView? _toolsView;

		public ToolsWindow()
			: this(null!)
		{ }

		public ToolsWindow(IServiceProvider serviceProvider)
		{
			InitializeComponent();

			if (serviceProvider != null)
			{
				_toolsView = new ToolsView(serviceProvider);
				_toolsHost.Content = _toolsView;
			}
		}

		protected override void OnOpened(EventArgs e)
		{
			base.OnOpened(e);
			_toolsView?.FocusSearch();
		}

		public void SelectSourceFilter(ToolSourceKind kind)
		{
			_toolsView?.SelectSourceFilter(kind);
		}

		public void Dispose()
		{
			_toolsView?.Dispose();
		}
	}
}
