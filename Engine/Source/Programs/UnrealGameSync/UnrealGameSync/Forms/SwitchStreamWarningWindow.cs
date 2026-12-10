// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Windows.Forms;

namespace UnrealGameSync.Forms
{
	public partial class SwitchStreamWarningWindow : ThemedForm
	{
		public SwitchStreamWarningWindow(List<string> openedFiles)
		{
			InitializeComponent();

			foreach (string openedFile in openedFiles)
			{
				OpenedFiles.Items.Add(openedFile);
			}
		}

		private void OkButton_Click(object sender, EventArgs e)
		{
			DialogResult = DialogResult.OK;
		}

		private void CancButton_Click(object sender, EventArgs e)
		{
			DialogResult = DialogResult.Cancel;
		}
	}
}
