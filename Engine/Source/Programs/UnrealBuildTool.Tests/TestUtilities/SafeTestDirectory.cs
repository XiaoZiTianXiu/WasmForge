// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.IO;

namespace UnrealBuildTool.Tests.TestUtilities
{
	internal class SafeTestDirectory : IDisposable
	{
		internal string TemporaryDirectory { get; private set; }
		private bool _wasFolderCreated = false;

		private SafeTestDirectory(string temporaryDirectory, bool wasFolderCreated = false)
		{
			TemporaryDirectory = temporaryDirectory;
			_wasFolderCreated = wasFolderCreated;
		}

		internal static SafeTestDirectory CreateTestDirectory(string absoluteDirectoryPath)
		{
			SafeTestDirectory returnDirectory = new(absoluteDirectoryPath);
			if (!Directory.Exists(absoluteDirectoryPath))
			{
				Directory.CreateDirectory(absoluteDirectoryPath);
				returnDirectory._wasFolderCreated = true;
			}

			return returnDirectory;
		}

		public void Dispose()
		{
			if (_wasFolderCreated && !String.IsNullOrEmpty(TemporaryDirectory) && Directory.Exists(TemporaryDirectory))
			{
				try
				{
					Directory.Delete(TemporaryDirectory, true);
				}
				catch (Exception)
				{
					// Swallow exception
				}
			}
		}
	}
}
