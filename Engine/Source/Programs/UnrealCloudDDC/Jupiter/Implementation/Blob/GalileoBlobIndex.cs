// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;
using Jupiter.Common;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;

namespace Jupiter.Implementation.Blob;

/// <summary>
/// Temporary storage layer for coordinating blob index data between scylla and data store
/// </summary>
public class GalileoBlobIndex : IBlobIndex
{
	private readonly IOptionsMonitor<GalileoSettings> _settings;
	private readonly ILogger<GalileoBlobIndex> _logger;
	private readonly ScyllaBlobIndex _scyllaBlobIndex;
	private readonly DataStoreBlobIndex _datastoreBlobIndex;

	public GalileoBlobIndex(IServiceProvider provider, IOptionsMonitor<GalileoSettings> settings, ILogger<GalileoBlobIndex> logger)
	{
		_settings = settings;
		_logger = logger;
		_scyllaBlobIndex = ActivatorUtilities.CreateInstance<ScyllaBlobIndex>(provider);
		_datastoreBlobIndex = ActivatorUtilities.CreateInstance<DataStoreBlobIndex>(provider);
	}

	public async Task AddBlobToIndexAsync(NamespaceId ns, BlobId id, ulong rawSize, string? region = null, CancellationToken cancellationToken = default)
	{
		Task datastoreAdd = _datastoreBlobIndex.AddBlobToIndexAsync(ns, id, rawSize, region, cancellationToken);
		await _scyllaBlobIndex.AddBlobToIndexAsync(ns, id, rawSize, region, cancellationToken);
		try
		{
			await datastoreAdd;
		}
		catch (Exception e)
		{
			_logger.LogError(e, "Unhandled exception from datastore blob index, this will be ignored.");
		}
	}

	public async Task RemoveBlobFromRegionAsync(NamespaceId ns, BlobId id, string? region = null, CancellationToken cancellationToken = default)
	{
		Task datastoreRemove = _datastoreBlobIndex.RemoveBlobFromRegionAsync(ns, id, region, cancellationToken);
		await _scyllaBlobIndex.RemoveBlobFromRegionAsync(ns, id, region, cancellationToken);
		try
		{
			await datastoreRemove;
		}
		catch (Exception e)
		{
			_logger.LogError(e, "Unhandled exception from datastore blob index, this will be ignored.");
		}
	}

	public async Task RemoveBlobFromAllRegionsAsync(NamespaceId ns, BlobId id, CancellationToken cancellationToken = default)
	{
		Task datastoreRemove = _datastoreBlobIndex.RemoveBlobFromAllRegionsAsync(ns, id, cancellationToken);
		await _scyllaBlobIndex.RemoveBlobFromAllRegionsAsync(ns, id, cancellationToken);
		try
		{
			await datastoreRemove;
		}
		catch (Exception e)
		{
			_logger.LogError(e, "Unhandled exception from datastore blob index, this will be ignored.");
		}
	}

	public async Task<bool> BlobExistsInRegionAsync(NamespaceId ns, BlobId blobIdentifier, string? region = null, CancellationToken cancellationToken = default)
	{
		Task<bool> datastoreExists = Task.FromResult(false);
		if (!_settings.CurrentValue.WriteOnly)
		{
			datastoreExists = _datastoreBlobIndex.BlobExistsInRegionAsync(ns, blobIdentifier, region, cancellationToken);
		}

		bool exists = await _scyllaBlobIndex.BlobExistsInRegionAsync(ns, blobIdentifier, region, cancellationToken);

		if (!_settings.CurrentValue.WriteOnly)
		{
			try
			{
				bool existedInDataStore = await datastoreExists;

				if (exists != existedInDataStore)
				{
					_logger.LogWarning("Mismatching state for Blob {Blob} in {Namespace}. Scylla: {ScyllaState} DataStore: {DataStoreState}", blobIdentifier, ns, exists, existedInDataStore);

					if (_settings.CurrentValue.Repair && !existedInDataStore)
					{
						ulong rawSize = 0; // we are unable to determine rawsize as the Scylla tables do not store it
						await _datastoreBlobIndex.AddBlobToIndexAsync(ns, blobIdentifier, rawSize, cancellationToken: cancellationToken);
						_logger.LogInformation("Repaired {Blob} in {Namespace}", blobIdentifier, ns);
					}
				}
			}
			catch (Exception e)
			{
				_logger.LogError(e, "Unhandled exception from datastore blob index, this will be ignored.");
			}
		}

		return exists;
	}
	public async Task<List<string>> GetBlobRegionsAsync(NamespaceId ns, BlobId blob, CancellationToken cancellationToken = default)
	{
		Task datastoreRegions = _settings.CurrentValue.WriteOnly ? Task.CompletedTask : _datastoreBlobIndex.GetBlobRegionsAsync(ns, blob, cancellationToken);

		List<string> regions = await _scyllaBlobIndex.GetBlobRegionsAsync(ns, blob, cancellationToken);

		try
		{
			await datastoreRegions;
		}
		catch (Exception e)
		{
			_logger.LogError(e, "Unhandled exception from datastore blob index, this will be ignored.");
		}

		return regions;
	}

	public IAsyncEnumerable<(NamespaceId, BlobId)> GetAllBlobsAsync(CancellationToken cancellationToken = default)
	{
		return _scyllaBlobIndex.GetAllBlobsAsync(cancellationToken);
	}

	public IAsyncEnumerable<(NamespaceId, BaseBlobReference)> GetAllBlobReferencesAsync(CancellationToken cancellationToken = default)
	{
		return _scyllaBlobIndex.GetAllBlobReferencesAsync(cancellationToken);
	}

	public IAsyncEnumerable<BaseBlobReference> GetBlobReferencesAsync(NamespaceId ns, BlobId id, CancellationToken cancellationToken = default)
	{
		return _scyllaBlobIndex.GetBlobReferencesAsync(ns, id, cancellationToken);
	}

	public Task AddRefToBlobsAsync(NamespaceId ns, BucketId bucket, RefId key, BlobId[] blobs, CancellationToken cancellationToken = default)
	{
		return _scyllaBlobIndex.AddRefToBlobsAsync(ns, bucket, key, blobs, cancellationToken);
	}

	public Task RemoveReferencesAsync(NamespaceId ns, BlobId id, List<BaseBlobReference>? referencesToRemove, CancellationToken cancellationToken = default)
	{
		return _scyllaBlobIndex.RemoveReferencesAsync(ns, id, referencesToRemove, cancellationToken);
	}

	public Task AddBlobReferencesAsync(NamespaceId ns, BlobId blob, BlobId blobThatReferences, CancellationToken cancellationToken = default)
	{
		return _scyllaBlobIndex.AddBlobReferencesAsync(ns, blob, blobThatReferences, cancellationToken);
	}

	public Task AddBlobToBucketListAsync(NamespaceId ns, BucketId bucket, RefId key, BlobId blobId, long blobSize, CancellationToken cancellationToken = default)
	{
		return _scyllaBlobIndex.AddBlobToBucketListAsync(ns, bucket, key, blobId, blobSize, cancellationToken);
	}

	public Task RemoveBlobFromBucketListAsync(NamespaceId ns, BucketId bucket, RefId key, List<BlobId> blobIds, CancellationToken cancellationToken = default)
	{
		return _scyllaBlobIndex.RemoveBlobFromBucketListAsync(ns, bucket, key, blobIds, cancellationToken);
	}

	public Task<BucketStats> CalculateBucketStatisticsAsync(NamespaceId ns, BucketId bucket, CancellationToken cancellationToken = default)
	{
		return _scyllaBlobIndex.CalculateBucketStatisticsAsync(ns, bucket, cancellationToken);
	}

	public bool SupportsBlobReferenceTracking { get; } = true;
}