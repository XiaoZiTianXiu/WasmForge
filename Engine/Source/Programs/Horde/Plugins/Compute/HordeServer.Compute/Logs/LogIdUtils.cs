// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Logs;
using HordeServer.Utilities;

namespace HordeServer.Logs
{
	/// <summary>
	/// Server helper methods for <see cref="LogId"/>
	/// </summary>
	public static class LogIdUtils
	{
		/// <summary>
		/// Creates a new <see cref="LogId"/>
		/// </summary>
		public static LogId GenerateNewId() => new LogId(BinaryIdUtils.CreateNew());
	}
}
