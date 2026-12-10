// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Microsoft.AspNetCore.Http;

namespace HordeServer.Plugins
{
	/// <summary>
	/// Interface allowing plugins to modify API responses
	/// </summary>
	public interface IPluginResponseFilter
	{
		/// <summary>
		/// Apply any changes to the given response
		/// </summary>
		public void Apply(HttpContext context, object response);
	}
}
