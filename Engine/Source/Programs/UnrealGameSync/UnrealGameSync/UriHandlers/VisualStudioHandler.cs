// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Microsoft.Extensions.Logging.Abstractions;

namespace UnrealGameSync
{
	/// <summary>
	/// VisualStudio Uri Handler
	/// </summary>
	static class VisualStudioHandler
	{
		[UriHandler(true)]
		public static UriResult VsOpen(string depotPath, int line = -1)
		{
			string tempFileName = P4Automation.PrintToTempFile(null, depotPath, NullLogger.Instance).GetAwaiter().GetResult();

			string? errorMessage;
			if (!VisualStudioAutomation.OpenFile(tempFileName, out errorMessage, line))
			{
				return new UriResult() { Error = errorMessage ?? "Unknown Visual Studio Error" };
			}

			return new UriResult() { Success = true };
		}
	}
}