// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Jobs.Bisect;
using HordeServer.Utilities;

namespace HordeServer.Jobs.Bisect
{
	/// <summary>
	/// Server helper methods for <see cref="BisectTaskId"/>
	/// </summary>
	static class BisectTaskIdUtils
	{
		/// <summary>
		/// Creates a new <see cref="BisectTaskId"/>
		/// </summary>
		public static BisectTaskId GenerateNewId() => new BisectTaskId(BinaryIdUtils.CreateNew());
	}
}
