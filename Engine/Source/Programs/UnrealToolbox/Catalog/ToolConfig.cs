// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Diagnostics;

namespace UnrealToolbox
{
	/// <summary>
	/// Configuration for a tool that can be shown in the launcher
	/// </summary>
	public class ToolConfig
	{
		/// <summary>
		/// Popup menu item for the tool
		/// </summary>
		public ToolMenuItem? PopupMenu { get; set; }

		/// <summary>
		/// Whether the install/uninstall for this tool needs to be triggered manually
		/// </summary>
		public bool ManualInstall { get; set; }
		
		/// <summary>
		/// Whether the install/uninstall for this tool needs administrator or root privileges
		/// </summary>
		public bool RequiresElevation { get; set; } = false;
		
		/// <summary>
		/// Whether the install/uninstall process window should be hidden
		/// </summary>
		public bool Hidden { get; set; } = false;

		/// <summary>
		/// Relative path to an image displayed for this tool in the catalog UI.
		/// </summary>
		public string? Icon { get; set; }

		/// <summary>
		/// Command to run when installing
		/// </summary>
		public ToolCommand? InstallCommand { get; set; }

		/// <summary>
		/// Command to run when uninstalling
		/// </summary>
		public ToolCommand? UninstallCommand { get; set; }

		/// <summary>
		/// Command to run when launching the tool
		/// </summary>
		public ToolCommand? RunCommand { get; set; }
	}

	/// <summary>
	/// Menu item for the tool
	/// </summary>
	public class ToolMenuItem
	{
		/// <summary>
		/// Text to display for the menu item. If null, or a sequence of hyphens, will create a menu separator.
		/// </summary>
		public string? Label { get; set; }

		/// <summary>
		/// Command to run when the menu item is clicked. Will be executed in the root directory of the downloaded tool.
		/// </summary>
		public ToolCommand? Command { get; set; }

		/// <summary>
		/// Child menu items. Cannot be specified at the same time as a tool.
		/// </summary>
		public List<ToolMenuItem>? Children { get; set; }
	}

	/// <summary>
	/// Command to run for a menu item.
	/// </summary>
	public class ToolCommand
	{
		/// <summary>
		/// Executable to run
		/// </summary>
		public string FileName { get; set; } = "cmd.exe";

		/// <summary>
		/// Command line arguments for the tool
		/// </summary>
		public List<string>? Arguments { get; set; }

		/// <summary>
		/// Launches the command as a fire-and-forget process in the given working directory.
		/// </summary>
		public void Launch(string workingDir)
		{
			string fileName = Path.Combine(workingDir, FileName);
			if (!File.Exists(fileName))
			{
				fileName = FileName;
			}

			ProcessStartInfo startInfo = new ProcessStartInfo(fileName);
			if (Arguments != null)
			{
				foreach (string argument in Arguments)
				{
					startInfo.ArgumentList.Add(argument);
				}
			}
			startInfo.WorkingDirectory = workingDir;
			Process.Start(startInfo);
		}
	}
}
