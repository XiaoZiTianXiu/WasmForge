// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Avalonia.Controls;
using Avalonia.Interactivity;

namespace UnrealToolboxExampleApplication;

public partial class UpdateDialog : Window
{
	public UpdateDialog()
	{
		InitializeComponent();
	}

	void OnYesClicked(object? sender, RoutedEventArgs e)
	{
		Close(true);
	}

	void OnNoClicked(object? sender, RoutedEventArgs e)
	{
		Close(false);
	}
}
