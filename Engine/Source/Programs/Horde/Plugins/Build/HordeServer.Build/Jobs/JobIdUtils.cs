// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Jobs;
using HordeServer.Utilities;

namespace HordeServer.Jobs
{
	/// <summary>
	/// Utility methods for <see cref="JobId"/>
	/// </summary>
	public static class JobIdUtils
	{
		/// <summary>
		/// Creates a new, random JobId
		/// </summary>
		public static JobId GenerateNewId()
		{
			return new JobId(BinaryIdUtils.CreateNew());
		}
	}
}
