// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Runtime.InteropServices;

namespace EpicGames.UBA.Impl
{
	/// <summary>
	/// Logger implementation which discards output
	/// </summary>
	internal class NullLogger : ILogger
	{
		#region DllImport
		[DllImport("UbaHost", CharSet = CharSet.Auto)]
		static extern nint LogWriter_GetNull();
		#endregion

		/// <inheritdoc/>
		public void BeginScope() { }

		/// <inheritdoc/>
		public void EndScope() { }

		/// <inheritdoc/>
		public void Log(LogEntryType type, string message) { }

		/// <inheritdoc/>
		public nint GetHandle() => LogWriter_GetNull();

		/// <inheritdoc/>
		public void Dispose()
		{
			Dispose(true);
			GC.SuppressFinalize(this);
		}

		/// <inheritdoc/>
		protected virtual void Dispose(bool disposing) { }
	}
}
