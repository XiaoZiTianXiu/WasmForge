// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Agents.Sessions;
using HordeServer.Utilities;

namespace HordeServer.Agents.Sessions
{
	/// <summary>
	/// Server helper methods for <see cref="SessionId"/>
	/// </summary>
	static class SessionIdUtils
	{
		/// <summary>
		/// Creates a new <see cref="SessionId"/>
		/// </summary>
		public static SessionId GenerateNewId() => new SessionId(BinaryIdUtils.CreateNew());
	}
}
