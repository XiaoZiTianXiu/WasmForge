// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net.Http;

namespace EpicGames.Horde
{
	/// <summary>
	/// Provides access to a <see cref="HttpMessageHandler"/> instances for Horde with a default resiliance pipeline.
	/// </summary>
	public interface IHordeHttpMessageHandler
	{
		/// <summary>
		/// Instance of the http message handler
		/// </summary>
		HttpMessageHandler Instance { get; }
	}
}
