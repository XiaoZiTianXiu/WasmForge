// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;

namespace EpicGames.Horde.Projects
{
	/// <summary>
	/// Collection of projects
	/// </summary>
	public interface IProjectCollection
	{
		/// <summary>
		/// Retrieve information about a specific project
		/// </summary>
		/// <param name="projectId">Id of the project to get information about</param>
		/// <param name="cancellationToken">Cancellation token for the operation</param>
		/// <returns>Information about the requested project</returns>
		Task<IProject> GetAsync(ProjectId projectId, CancellationToken cancellationToken = default);

		/// <summary>
		/// Query all the projects
		/// </summary>
		/// <param name="cancellationToken">Cancellation token for the operation</param>
		/// <returns>Information about all the projects</returns>
		Task<IReadOnlyList<IProject>> GetAllAsync(CancellationToken cancellationToken = default);
	}
}
