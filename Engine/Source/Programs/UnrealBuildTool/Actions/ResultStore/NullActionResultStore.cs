// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Threading;
using System.Threading.Tasks;

namespace UnrealBuildTool.Actions.ResultStore;

internal class NullActionResultStore : IActionResultStore
{

	/// <inheritdoc />
	public Task<ActionResult?> LoadResultAsync(LinkedAction action, CancellationToken cancellationToken)
	{
		return Task.FromResult<ActionResult?>(null);
	}

	public Task<ActionResultManifest?> LoadManifestAsync(OriginalTargetDescriptor targetDescriptor, CancellationToken cancellationToken = default)
	{
		return Task.FromResult<ActionResultManifest?>(null);
	}

	/// <inheritdoc />
	public Task StoreResultAsync(LinkedAction action, ActionResult result, CancellationToken cancellationToken)
	{
		return Task.CompletedTask;
	}

	/// <inheritdoc />
	public ValueTask DisposeAsync()
	{
		return ValueTask.CompletedTask;
	}
}
