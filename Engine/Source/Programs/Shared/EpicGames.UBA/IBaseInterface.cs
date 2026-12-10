// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace EpicGames.UBA
{
	/// <summary>
	/// Base interface for all classes that have unmanaged resources.
	/// </summary>
	public interface IBaseInterface : IDisposable
	{
		/// <summary>
		/// Returns the handle to an unmanaged object
		/// </summary>
		/// <returns>An unmanaged handle</returns>
		public abstract IntPtr GetHandle();

		static IBaseInterface()
		{
			Utils.IsAvailable();
		}
	}
}