// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Avalonia.Controls;
using FluentAvalonia.UI.Controls;
using UnrealToolboxExampleApplication.Pages;

namespace UnrealToolboxExampleApplication;

public partial class MainWindow : Window
{
	readonly Dictionary<string, UserControl> _pageCache = new Dictionary<string, UserControl>();

	public MainWindow()
	{
		InitializeComponent();

		_navView.MenuItems.Add(new FANavigationViewItem() { Content = "Welcome", IconSource = new FASymbolIconSource() { Symbol = FASymbol.Home }, Tag = "Welcome" });
		_navView.MenuItems.Add(new FANavigationViewItem() { Content = "Project Setup", IconSource = new FASymbolIconSource() { Symbol = FASymbol.Code }, Tag = "ProjectSetup" });
		_navView.MenuItems.Add(new FANavigationViewItem() { Content = "Toolbox.json Reference", IconSource = new FASymbolIconSource() { Symbol = FASymbol.Document }, Tag = "ToolboxJson" });
		_navView.MenuItems.Add(new FANavigationViewItem() { Content = "Install & Uninstall", IconSource = new FASymbolIconSource() { Symbol = FASymbol.Sync }, Tag = "InstallUninstall" });
		_navView.MenuItems.Add(new FANavigationViewItem() { Content = "Publishing to Horde", IconSource = new FASymbolIconSource() { Symbol = FASymbol.Globe }, Tag = "Publishing" });
		_navView.MenuItems.Add(new FANavigationViewItem() { Content = "This Example", IconSource = new FASymbolIconSource() { Symbol = FASymbol.Important }, Tag = "ThisExample" });

		_navView.SelectionChanged += NavView_SelectionChanged;
		_navView.SelectedItem = _navView.MenuItems[0];
	}

	void NavView_SelectionChanged(object? sender, FANavigationViewSelectionChangedEventArgs e)
	{
		if (_navView.SelectedItem is FANavigationViewItem nvi)
		{
			string? tag = nvi.Tag as string;
			if (tag != null)
			{
				_navView.Content = GetOrCreatePage(tag);
			}
		}
	}

	UserControl GetOrCreatePage(string tag)
	{
		if (!_pageCache.TryGetValue(tag, out UserControl? page))
		{
			page = tag switch
			{
				"Welcome" => new WelcomePage(),
				"ProjectSetup" => new ProjectSetupPage(),
				"ToolboxJson" => new ToolboxJsonPage(),
				"InstallUninstall" => new InstallUninstallPage(),
				"Publishing" => new PublishingPage(),
				"ThisExample" => new ThisExamplePage(),
				_ => new WelcomePage()
			};
			_pageCache.Add(tag, page);
		}
		return page;
	}
}
