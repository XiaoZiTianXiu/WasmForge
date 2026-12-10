// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using MongoDB.Bson;

namespace HordeServer.Logs
{
	/// <summary>
	/// Interface which provides issue identifiers for event ids in log documents
	/// </summary>
	public interface ILogExtIssueProvider
	{
		/// <summary>
		/// Gets an issue it for the given span
		/// </summary>
		/// <param name="spanId">Identifier for the span</param>
		/// <param name="cancellationToken">Cancellation token for the operation</param>
		/// <returns>Issue identifier</returns>
		public ValueTask<int?> GetIssueIdAsync(ObjectId spanId, CancellationToken cancellationToken = default);
	}
}
