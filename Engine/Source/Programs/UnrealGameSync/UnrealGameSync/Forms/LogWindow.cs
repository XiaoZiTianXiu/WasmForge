// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealGameSync
{
	public partial class LogWindow : ThemedForm
	{
		public LogWindow(string text)
		{
			InitializeComponent();

			LogTextBox.Text = text;
			LogTextBox.Select(text.Length, 0);
		}
	}
}
