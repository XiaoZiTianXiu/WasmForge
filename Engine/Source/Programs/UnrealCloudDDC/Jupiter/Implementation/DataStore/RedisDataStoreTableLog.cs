// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Jupiter.Common;
using Jupiter.DataStore;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;
using OpenTelemetry.Trace;
using StackExchange.Redis;

namespace Jupiter.Implementation;

public class RedisDataStoreTableLog : IDataStoreTableLog, IDisposable
{
	private readonly FilesystemDataStoreTableLog _filesystemTableLog;
	private readonly IOptionsMonitor<DataStoreSettings> _settings;
	private readonly IConnectionMultiplexer _redisConnection;
	private readonly ILogger<RedisDataStoreTableLog> _logger;
	private readonly Tracer _tracer;
	private readonly ICloudEventPublisher _cloudEventPublisher;
	private readonly ICloudEventSource _cloudEventSource;
	private DataStoreSegmentId? _currentSegmentId;
	public RedisDataStoreTableLog(IServiceProvider provider, IOptionsMonitor<DataStoreSettings> settings, IConnectionMultiplexer redisConnection, ILogger<RedisDataStoreTableLog> logger, Tracer tracer, ICloudEventPublisher cloudEventPublisher, ICloudEventSource cloudEventSource, KeyspaceId keyspaceId, TableType type, string prefix)
	{
		_filesystemTableLog = ActivatorUtilities.CreateInstance<FilesystemDataStoreTableLog>(provider, keyspaceId, type, prefix);

		_settings = settings;
		_redisConnection = redisConnection;
		_logger = logger;
		_tracer = tracer;
		_cloudEventPublisher = cloudEventPublisher;
		_cloudEventSource = cloudEventSource;
		Keyspace = keyspaceId;
		Type = type;
		Prefix = prefix;

		_cloudEventSource.OnNewDataStoreSegmentId += OnNewSegmentId;
	}

	public void Dispose()
	{
		Dispose(true);
		GC.SuppressFinalize(this);
	}

	protected virtual void Dispose(bool disposing)
	{
		if (disposing)
		{
			_filesystemTableLog.Dispose();
		}
	}

	private void OnNewSegmentId(DataStoreNewSegmentIdMessage obj)
	{
		if (obj.KeyspaceId.Equals(Keyspace) && obj.Type.Equals(Type) && obj.Prefix.Equals(Prefix, StringComparison.OrdinalIgnoreCase))
		{
			_currentSegmentId = obj.NewSegmentId;
			_filesystemTableLog.SegmentId = obj.NewSegmentId;
		}
	}

	public async Task InsertAsync(DataStorePartitionKey key, byte[] data, CancellationToken cancellationToken = default)
	{
		IDatabase db = _redisConnection.GetDatabase();

		_currentSegmentId ??= await AllocateSegmentIdAsync();
		HashEntry[] entries = [new HashEntry(key.Bytes, data)];

		await QueryRedisWithRetriesAsync(async () =>
		{
			// insert cache of value used for consistent requests that can not wait for the flush via object store
			Task cacheInsert = db.StringSetAsync(BuildRedisKey(Keyspace, Type, Prefix, key), data, expiry: TimeSpan.FromSeconds(_settings.CurrentValue.PendingValueTTLSeconds));

			// we assume something will flush this hashset into S3 within 30 minutes thus a longer TTL then normal but still a TTL
			RedisKey hashSetKey = BuildRedisKeyForSegment(Keyspace, Type, Prefix, _currentSegmentId.Value);
			// This is not technically the feature we need but its the closest one StackExchange has to the version that adds HSETEX
			bool supportsCombinedHashSetExpiry = false;
			try
			{
				supportsCombinedHashSetExpiry = new RedisFeatures(_redisConnection.GetServers().First().Version).SetWithValueCheck;
			}
			catch (Exception)
			{
				// if we fail to determine which version is being used we revert to the most commonly supported but less efficient options
			}
			
			if (supportsCombinedHashSetExpiry)
			{
				await db.HashFieldSetAndSetExpiryAsync(hashSetKey, entries, expiry: TimeSpan.FromMinutes(30));
			}
			else
			{
				// avoid using HSETEX as this is only available in redis 8+ or valkey 9+
				await db.HashSetAsync(hashSetKey, entries);
				await db.KeyExpireAsync(hashSetKey, expiry: TimeSpan.FromMinutes(30));
			}

			await cacheInsert;
		});
	}

	public async Task<byte[]?> ReadRecentValueAsync(DataStorePartitionKey key)
	{
		IDatabase db = _redisConnection.GetDatabase();
		RedisValue value = await db.StringGetAsync(BuildRedisKey(Keyspace, Type, Prefix, key));

		if (!value.HasValue)
		{
			return null;
		}

		return value;
	}

	public async Task FlushAsync()
	{
		// no segment currently being written
		if (_currentSegmentId == null)
		{
			return;
		}

		DataStoreSegmentId oldSegmentId = _currentSegmentId.Value;
		IDatabase db = _redisConnection.GetDatabase();

		RedisKey lockKey = BuildRedisKeyForSegmentFlushLock(Keyspace, Type, Prefix, oldSegmentId);
		string identity = System.Net.Dns.GetHostName();
		bool lockAcquired = false;

		bool segmentWasWritten = false;
		try
		{
			double lockDurationMinutes = 2.0;
			// we hold the lock for 2 minutes, thus assume that this flush always is faster than that. we should extend the lock if that isn't the case
			lockAcquired = await db.LockTakeAsync(lockKey, identity, TimeSpan.FromMinutes(lockDurationMinutes));
			if (!lockAcquired)
			{
				// something else is processing this segment
				return;
			}

			DateTime lockedAcquiredAt = DateTime.Now;

			// we allocate the new segment id so that any write that happens goes to this new segment before we start flushing
			DataStoreSegmentId newSegmentId = await AllocateSegmentIdAsync(force: true);
			_currentSegmentId = newSegmentId;

			{
				// we wait a while to make sure any write that needed to happen has happened
				await Task.Delay(TimeSpan.FromMilliseconds(100));

				using TelemetrySpan scope = _tracer.StartActiveSpan("datastore.flush_segment").SetAttribute("operation.name", "datastore.flush_segment").SetAttribute("resource.name", oldSegmentId.ToString()).
					SetAttribute("keyspace", Keyspace.ToString()).SetAttribute("type", Type.ToString()).SetAttribute("prefix", Prefix);

				_logger.LogDebug("Attempting to move segment {SegmentId} from Redis to Object Store for Keyspace {Type} {Keyspace} {Prefix}", oldSegmentId, Type, Keyspace, Prefix);
				DirectoryInfo baseDirectory = _filesystemTableLog.GetStateDirectory();
				using FilesystemTableWriter tempTableLog = new FilesystemTableWriter(baseDirectory, oldSegmentId);

				bool tableItemFound = false;
				// Read all the redis values and insert them into the filesystem log
				await foreach (HashEntry v in db.HashScanAsync(BuildRedisKeyForSegment(Keyspace, Type, Prefix, oldSegmentId)))
				{
					if (!v.Name.HasValue)
					{
						continue;
					}
					if (!v.Value.HasValue)
					{
						continue;
					}

					DataStorePartitionKey key = new DataStorePartitionKey((byte[])v.Name!);
					byte[] data = v.Value!;
					tempTableLog.Insert(key, data, forceFlush: false);

					tableItemFound = true;
				}

				if (tableItemFound)
				{
					_logger.LogInformation("Moving segment {SegmentId} from Redis to Object Store for Keyspace {Type} {Keyspace} {Prefix}", oldSegmentId, Type, Keyspace, Prefix);
					tempTableLog.Flush();

					await _filesystemTableLog.UploadLogSegmentAsync(oldSegmentId, cancellationToken: CancellationToken.None);

					segmentWasWritten = true;
				}

				// we have finished processing this segment so we can delete it
				await db.KeyDeleteAsync(BuildRedisKeyForSegment(Keyspace, Type, Prefix, oldSegmentId));

				if (DateTime.Now - lockedAcquiredAt > TimeSpan.FromMinutes(lockDurationMinutes))
				{
					_logger.LogWarning("Redis lock was held for more then the lock expire duration of {Duration} minutes. Increase the lock duration.", lockDurationMinutes);
				}
			}
		}
		finally
		{
			if (lockAcquired)
			{
				await db.LockReleaseAsync(lockKey, identity);
			}
		}

		if (segmentWasWritten)
		{
			// publish that the segment is now flushed and ready to be consumed
			await _cloudEventPublisher.PublishMessageAsync(new DataStoreNewSegmentMessage(Keyspace, Type, Prefix, oldSegmentId));
		}
	}

	private async Task<DataStoreSegmentId> AllocateSegmentIdAsync(bool force = false)
	{
		IDatabase db = _redisConnection.GetDatabase();
		DataStoreSegmentId foundSegmentId;
		bool newSegmentAllocated = false;
		TimeSpan segmentIdTTL = TimeSpan.FromMinutes(15);

		RedisKey redisKey = BuildRedisKeyForCurrentSegment(Keyspace, Type, Prefix);
		if (force)
		{
			// force is set - we just overwrite whatever segment is in use
			DataStoreSegmentId newSegmentId = DataStoreSegmentId.NewId();
			await db.StringSetAsync(redisKey, newSegmentId.ToString(), expiry: segmentIdTTL);
			foundSegmentId = newSegmentId;
			newSegmentAllocated = true;
		}
		else
		{
			RedisValue existingSegment = await db.StringGetAsync(redisKey);
			if (existingSegment.IsNull)
			{
				DataStoreSegmentId newSegmentId = DataStoreSegmentId.NewId();
				// TODO: Compare and swap requires redis 8.4 which AWS does not yet support
				//await db.StringSetAsync(redisKey, newSegmentId.ToString(), expiry: segmentIdTTL, when: ValueCondition.Equal(RedisValue.Null));
				await db.StringGetSetAsync(redisKey, newSegmentId.ToString());
				if (existingSegment.IsNull)
				{
					// old value was null, we replaced it with our value
					foundSegmentId = newSegmentId;
					// update the TTL as GetSet does not support specifying a TTL, can be removed once we can do compare and swap
					await db.StringGetSetExpiryAsync(redisKey, expiry: segmentIdTTL);
				}
				else
				{
					// value changed as we were attempting to set a new value use the old value and reset it
					await db.StringSetAsync(redisKey, existingSegment, expiry: segmentIdTTL);
					foundSegmentId = DataStoreSegmentId.Parse(existingSegment.ToString());
				}
				newSegmentAllocated = true;
			}
			else
			{
				foundSegmentId = DataStoreSegmentId.Parse(existingSegment.ToString());
			}
		}

		if (newSegmentAllocated)
		{
			// publish the new segment id so that any new writes start happening against this new segment
			DataStoreNewSegmentIdMessage message = new DataStoreNewSegmentIdMessage(Keyspace, Type, Prefix, foundSegmentId);
			await _cloudEventPublisher.PublishMessageAsync(message);
		}

		return foundSegmentId;
	}

	public Task DownloadLogSegmentAsync(DataStoreSegmentId segmentId, CancellationToken cancellationToken)
	{
		return _filesystemTableLog.DownloadLogSegmentAsync(segmentId, cancellationToken);
	}

	public async Task DropPartitionAsync(CancellationToken cancellationToken)
	{
		IDatabase db = _redisConnection.GetDatabase();

		// loop over all recent values in redis and delete them so that any subsequent request does not find them
		StringBuilder sb = new StringBuilder(128);
		sb.Append("v.");
		sb.Append(Type);
		sb.Append('.');
		sb.Append(Keyspace);
		sb.Append('.');
		sb.Append(Prefix);
		sb.Append('.');
		sb.Append('*');

		// we assume each server are redundant copies of each other
		IServer server = _redisConnection.GetServers().First();
		await foreach (RedisKey key in server.KeysAsync(db.Database, new RedisValue(sb.ToString())).WithCancellation(cancellationToken))
		{
			// drop all recent values for this key
			await db.KeyDeleteAsync(key);
		}

		await _filesystemTableLog.DropPartitionAsync(cancellationToken);
	}

	public Task ReconcileLogEntriesAsync(bool allowUploads = true, CancellationToken cancellationToken = default)
	{
		return _filesystemTableLog.ReconcileLogEntriesAsync(allowUploads: false, cancellationToken);
	}

	public IAsyncEnumerable<(DataStoreSegmentId, DataStorePartitionKey, byte[])> GetEntriesAsync(DataStoreSegmentId? startSegment = null, CancellationToken cancellationToken = default)
	{
		return _filesystemTableLog.GetEntriesAsync(startSegment, cancellationToken);
	}

	public Task<bool> RunGarbageCollectionAsync(CancellationToken cancellationToken)
	{
		return _filesystemTableLog.RunGarbageCollectionAsync(cancellationToken);
	}

	private static RedisKey BuildRedisKey(KeyspaceId keyspace, TableType type, string prefix, DataStorePartitionKey key)
	{
		StringBuilder sb = new StringBuilder(128);
		sb.Append("v.");
		sb.Append(type);
		sb.Append('.');
		sb.Append(keyspace);
		sb.Append('.');
		sb.Append(prefix);
		sb.Append('.');
		sb.Append(key);

		return sb.ToString();
	}

	private static RedisKey BuildRedisKeyForSegment(KeyspaceId keyspace, TableType type, string prefix, DataStoreSegmentId currentSegmentId)
	{
		StringBuilder sb = new StringBuilder(128);
		sb.Append("s.");
		sb.Append(type);
		sb.Append('.');
		sb.Append(keyspace);
		sb.Append('.');
		sb.Append(prefix);
		sb.Append('.');
		sb.Append(currentSegmentId);

		return sb.ToString();
	}

	private static RedisKey BuildRedisKeyForCurrentSegment(KeyspaceId keyspace, TableType type, string prefix)
	{
		StringBuilder sb = new StringBuilder(128);
		sb.Append("current.");
		sb.Append(type);
		sb.Append('.');
		sb.Append(keyspace);
		sb.Append('.');
		sb.Append(prefix);

		return sb.ToString();
	}

	private static RedisKey BuildRedisKeyForSegmentFlushLock(KeyspaceId keyspace, TableType type, string prefix, DataStoreSegmentId segmentId)
	{
		StringBuilder sb = new StringBuilder(128);
		sb.Append("flush.");
		sb.Append(type);
		sb.Append('.');
		sb.Append(keyspace);
		sb.Append('.');
		sb.Append(prefix);
		sb.Append('.');
		sb.Append(segmentId);
		return sb.ToString();
	}
	private static async Task QueryRedisWithRetriesAsync(Func<Task> action)
	{
		const int MaxRetries = 3;
		Exception? lastException = null;
		for (int i = 0; i < MaxRetries; i++)
		{
			lastException = null;
			try
			{
				await action();
				break;
			}
			catch (RedisTimeoutException e)
			{
				// we retry on timeouts
				lastException = e;
			}
			catch (RedisException e)
			{
				// unknown exception so we just give up without any more retries
				lastException = e;
				break;
			}
		}

		if (lastException != null)
		{
			throw new RemoteServiceException("Exception raised from redis", lastException);
		}
	}

	public TableType Type { get; }
	public KeyspaceId Keyspace { get; }
	public string Prefix { get; }
	public bool ReadRecentValueSupported { get; } = true;
}