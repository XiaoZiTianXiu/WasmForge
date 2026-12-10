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

namespace Jupiter.Implementation
{
	/// <summary>
	/// Temporary storage layer for coordinating data between scylla and data store
	/// </summary>
	public class GalileoReferencesStore : IReferencesStore
	{
		private readonly IOptionsMonitor<GalileoSettings> _settings;
		private readonly ILogger<GalileoReferencesStore> _logger;
		private readonly ScyllaReferencesStore _scyllaReferenceStore;
		private readonly DataStoreReferencesStore _datastoreReferenceStore;

		public GalileoReferencesStore(IServiceProvider provider, IOptionsMonitor<GalileoSettings> settings, ILogger<GalileoReferencesStore> logger)
		{
			_settings = settings;
			_logger = logger;
			_scyllaReferenceStore = ActivatorUtilities.CreateInstance<ScyllaReferencesStore>(provider);
			_datastoreReferenceStore = ActivatorUtilities.CreateInstance<DataStoreReferencesStore>(provider);
		}

		public async Task<RefRecord> GetAsync(NamespaceId ns, BucketId bucket, RefId key, IReferencesStore.FieldFlags fieldFlags, IReferencesStore.OperationFlags opFlags, CancellationToken cancellationToken = default)
		{
			// fetch the datastore record but ignore it, just making sure its present
			Task<RefRecord> datastoreGet = Task.FromResult<RefRecord>(null!);
			if (!_settings.CurrentValue.WriteOnly)
			{
				datastoreGet = _datastoreReferenceStore.GetAsync(ns, bucket, key, fieldFlags, opFlags, cancellationToken);
			}

			RefRecord refRecord = await _scyllaReferenceStore.GetAsync(ns, bucket, key, fieldFlags, opFlags, cancellationToken);

			try
			{
				if (!_settings.CurrentValue.WriteOnly)
				{
					RefRecord datastoreRecord = await datastoreGet;
					if (!refRecord.BlobIdentifier.Equals(datastoreRecord.BlobIdentifier))
					{
						_logger.LogWarning("Mismatching blob record between datastore ({DataStoreBlobIdentifier}) and scylla ({ScyllaBlobIdentifier})", datastoreRecord.BlobIdentifier, refRecord.BlobIdentifier);

						if (_settings.CurrentValue.Repair)
						{
							// we do not need to care if the payload is inlined or not, we want it to retain which ever form it is in for data store. If it references a blob it is up to the blob stores to make sure that it is correct in data store
							byte[] payload = refRecord.InlinePayload ?? Array.Empty<byte>();
							await _datastoreReferenceStore.PutAsync(ns, bucket, key, refRecord.BlobIdentifier, payload, refRecord.IsFinalized, allowOverwrite: true, cancellationToken: cancellationToken);
						}
					}
				}
			}
			catch (RefNotFoundException)
			{
				// ref did not exist in data store but did in scylla - we need to migrate it if configured to do so
				if (_settings.CurrentValue.Repair)
				{
					byte[] payload = refRecord.InlinePayload ?? Array.Empty<byte>();
					try
					{
						await _datastoreReferenceStore.PutAsync(ns, bucket, key, refRecord.BlobIdentifier, payload, refRecord.IsFinalized, allowOverwrite: true, cancellationToken: cancellationToken);
						_logger.LogInformation("Repaired {Ref} in {Namespace} and {Bucket}", key, ns, bucket);
					}
					catch (Exception e)
					{
						_logger.LogError(e, "Unhandled exception from datastore reference store while repairing ref, this ref will be ignored.");
					}
				}
			}
			catch (Exception e)
			{
				_logger.LogError(e, "Unhandled exception from datastore reference store, this will be ignored.");
			}

			return refRecord;
		}

		public async Task PutAsync(NamespaceId ns, BucketId bucket, RefId key, BlobId blobHash, byte[] blob, bool isFinalized, bool allowOverwrite = false, CancellationToken cancellationToken = default)
		{
			// forward all writes to datastore but keep everything in scylla as well so that we can read from there
			// write to scylla first so that any conflicting writes reported by scylla takes president, reduces noise when data store detects conflicts
			await _scyllaReferenceStore.PutAsync(ns, bucket, key, blobHash, blob, isFinalized, allowOverwrite, cancellationToken);

			try
			{
				await _datastoreReferenceStore.PutAsync(ns, bucket, key, blobHash, blob, isFinalized, allowOverwrite, cancellationToken);
			}
			catch (RefAlreadyExistsException e)
			{
				_logger.LogWarning(e, "Ref already existed in datastore but was different. Indicates replication mismatch.");
			}
			catch (Exception e)
			{
				_logger.LogError(e, "Unhandled exception from datastore reference store, this will be ignored.");
			}
		}

		public async Task FinalizeAsync(NamespaceId ns, BucketId bucket, RefId key, BlobId blobIdentifier, CancellationToken cancellationToken = default)
		{
			// forward all writes to datastore but keep everything in scylla as well so that we can read from there
			Task datastoreFinalize = _datastoreReferenceStore.FinalizeAsync(ns, bucket, key, blobIdentifier, cancellationToken);

			await _scyllaReferenceStore.FinalizeAsync(ns, bucket, key, blobIdentifier, cancellationToken);

			try
			{
				await datastoreFinalize;
			}
			catch (Exception e)
			{
				_logger.LogError(e, "Unhandled exception from datastore reference store, this will be ignored.");
			}
		}

		public Task<DateTime?> GetLastAccessTimeAsync(NamespaceId ns, BucketId bucket, RefId key, CancellationToken cancellationToken = default)
		{
			return _scyllaReferenceStore.GetLastAccessTimeAsync(ns, bucket, key, cancellationToken);
		}

		public Task UpdateLastAccessTimeAsync(NamespaceId ns, BucketId bucket, RefId key, DateTime newLastAccessTime, CancellationToken cancellationToken = default)
		{
			return _scyllaReferenceStore.UpdateLastAccessTimeAsync(ns, bucket, key, newLastAccessTime, cancellationToken);
		}

		public IAsyncEnumerable<(NamespaceId, BucketId, RefId, DateTime)> GetRecordsAsync(CancellationToken cancellationToken = default)
		{
			return _scyllaReferenceStore.GetRecordsAsync(cancellationToken);
		}

		public IAsyncEnumerable<(NamespaceId, BucketId, RefId)> GetRecordsWithoutAccessTimeAsync(CancellationToken cancellationToken = default)
		{
			return _scyllaReferenceStore.GetRecordsWithoutAccessTimeAsync(cancellationToken);
		}

		public IAsyncEnumerable<NamespaceId> GetNamespacesAsync(CancellationToken cancellationToken = default)
		{
			return _scyllaReferenceStore.GetNamespacesAsync(cancellationToken);
		}

		public IAsyncEnumerable<BucketId> GetBucketsAsync(NamespaceId ns, CancellationToken cancellationToken = default)
		{
			return _scyllaReferenceStore.GetBucketsAsync(ns, cancellationToken);
		}

		public Task<bool> DeleteAsync(NamespaceId ns, BucketId bucket, RefId key, CancellationToken cancellationToken = default)
		{
			return _scyllaReferenceStore.DeleteAsync(ns, bucket, key, cancellationToken);
		}

		public Task<long> DropNamespaceAsync(NamespaceId ns, CancellationToken cancellationToken = default)
		{
			return _scyllaReferenceStore.DropNamespaceAsync(ns, cancellationToken);
		}

		public Task<long> DeleteBucketAsync(NamespaceId ns, BucketId bucket, CancellationToken cancellationToken = default)
		{
			return _scyllaReferenceStore.DeleteBucketAsync(ns, bucket, cancellationToken);
		}

		public Task UpdateTTL(NamespaceId ns, BucketId bucket, RefId refId, uint ttl, CancellationToken cancellationToken = default)
		{
			return _scyllaReferenceStore.UpdateTTL(ns, bucket, refId, ttl, cancellationToken);
		}

		public Task CleanupTrackedStateAsync()
		{
			return _scyllaReferenceStore.CleanupTrackedStateAsync();
		}
	}
}
