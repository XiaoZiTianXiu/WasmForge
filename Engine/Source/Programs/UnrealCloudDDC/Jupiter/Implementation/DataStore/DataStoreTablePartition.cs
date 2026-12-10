// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;
using OpenTelemetry.Trace;

namespace Jupiter.DataStore;

public readonly struct DataStorePartitionKey : IEquatable<DataStorePartitionKey>
{
	private static readonly ByteArrayComparer s_comparer = new ByteArrayComparer();
	public byte[] Bytes { get; }

	public DataStorePartitionKey(byte[] key)
	{
		Bytes = key;
	}

	public DataStorePartitionKey(ReadOnlyMemory<byte> mem)
	{
		Bytes = mem.ToArray();
	}

	public bool Equals(DataStorePartitionKey other)
	{
		return s_comparer.Equals(Bytes, other.Bytes);
	}

	public override bool Equals(object? obj)
	{
		return obj is DataStorePartitionKey other && Equals(other);
	}

	public override int GetHashCode()
	{
		return s_comparer.GetHashCode(Bytes);
	}

	public override string ToString()
	{
		return StringUtils.FormatAsHexString(Bytes);
	}

	public static bool operator ==(DataStorePartitionKey left, DataStorePartitionKey right)
	{
		return left.Equals(right);
	}

	public static bool operator !=(DataStorePartitionKey left, DataStorePartitionKey right)
	{
		return !(left == right);
	}
}

public record DataStorePartitionValue
{
	public DataStorePartitionValue(byte[] bytes, bool isFinalized, byte[]? sortKey = null)
	{
		sortKey ??= Array.Empty<byte>();

		{
			using Lock.Scope scope = _valueLock.EnterScope();
			Values ??= new SortedList<byte[], byte[]>(new ByteArrayComparer());
			Values[sortKey] = bytes;
		}
		IsFinalized = isFinalized;
	}

	public DataStorePartitionValue(byte[] bytes, bool isFinalized, DateTime creationTime, byte[]? sortKey = null) : this(bytes, isFinalized, sortKey)
	{
		CreationTime = creationTime;
	}

	public void AsObject<TObjectType>(out TObjectType record) where TObjectType : struct, IDataStoreTableObject<TObjectType>
	{
		if (!HasSingleValue)
		{
			throw new Exception("Required sort key");
		}

		lock (_valueLock)
		{
			TObjectType.Deserialize(Values.GetValueAtIndex(0), out record);
		}
	}

	public bool IsDeleted()
	{
		lock (_valueLock)
		{
			if (Values.Count == 0)
			{
				return true;
			}

			// if any sort key has a value then this partition value is valid
			foreach (KeyValuePair<byte[], byte[]> pair in Values)
			{
				if (pair.Value.Length != 0)
				{
					return false;
				}
			}

			return true;
		}
	}

	public byte[]? GetRow(byte[] sortKey)
	{
		lock (_valueLock)
		{
			if (Values.TryGetValue(sortKey, out byte[]? value))
			{
				return value;
			}
		}

		return null;
	}

	public byte[] GetFirstRow()
	{
		lock (_valueLock)
		{
			return Values.GetValueAtIndex(0);
		}
	}

	private bool HasSingleValue => Values.Count == 1;

	public DateTime CreationTime { get; init; } = DateTime.UtcNow;
	private SortedList<byte[], byte[]> Values { get; init; }
	public bool IsFinalized { get; init; }

	private readonly Lock _valueLock = new Lock();
}

public interface IDataStoreTableObject<TObjectType>
{
	static abstract byte[] Serialize(TObjectType self);
	static abstract void Deserialize(byte[] payload, out TObjectType record);
	static abstract bool HasSortKey();
	static abstract byte[] GetSortKey(TObjectType self);
}

internal class DataStoreTablePartition<TObjectType> : IDisposable where TObjectType : struct, IDataStoreTableObject<TObjectType>
{
	private readonly ILogger<DataStoreTablePartition<TObjectType>> _logger;
	private readonly Tracer _tracer;
	private readonly KeyspaceId _keyspaceId;
	private readonly TableType _type;
	private readonly string _prefix;
	private readonly Func<KeyspaceId, TObjectType, Task>? _onObjectWritten;
	private readonly ConcurrentDictionary<DataStorePartitionKey, DataStorePartitionValue> _values = new ConcurrentDictionary<DataStorePartitionKey, DataStorePartitionValue>(Environment.ProcessorCount, capacity: 4096);
	private readonly IDataStoreTableLog _tableLog;
	private DataStoreSegmentId? _lastHydratedSegment;
	private bool _isHydrated;
	private readonly ManualResetEventSlim _hydrationInProgress= new ManualResetEventSlim(false);

	public DataStoreTablePartition(IServiceProvider provider, KeyspaceId keyspaceId, TableType type, string prefix, Func<KeyspaceId, TObjectType, Task>? onObjectWritten = null)
	{
		_logger = provider.GetRequiredService<ILogger<DataStoreTablePartition<TObjectType>>>();
		_tracer = provider.GetRequiredService<Tracer>();
		_keyspaceId = keyspaceId;
		_type = type;
		_prefix = prefix;
		_onObjectWritten = onObjectWritten;
		_tableLog = provider.GetRequiredService<IDataStoreTableLogService>().GetLogFor(keyspaceId, type, prefix);
	}

	public bool IsEmpty => _values.IsEmpty;

	public async Task<bool> EnsureHydrationAsync(CancellationToken token)
	{
		// ReSharper disable once InconsistentlySynchronizedField
		if (_isHydrated)
		{
			return false;
		}

		if (_hydrationInProgress.IsSet)
		{
			while (_hydrationInProgress.IsSet)
			{
				_hydrationInProgress.Wait(TimeSpan.FromMilliseconds(10), token);
				await Task.Yield();
			}
		}
		else
		{
			_hydrationInProgress.Set();
		}

		if (!_isHydrated)
		{
			try
			{
				using TelemetrySpan scope = _tracer.BuildDataStoreSpan("datastore.hydrate");
				await HydratePartitionAsync(cancellationToken: token);
				return true;
			}
			finally
			{
				_isHydrated = true;
				_hydrationInProgress.Reset();
			}
		}

		return false;
	}

	private async Task RehydratePartitionAsync(CancellationToken token)
	{
		_isHydrated = false;
		_values.Clear();
		_lastHydratedSegment = null;
		await EnsureHydrationAsync(token);
	}

	private async Task HydratePartitionAsync(bool incremental = false, CancellationToken cancellationToken = default(CancellationToken))
	{
		try
		{
			DataStoreSegmentId? startSegment = incremental ? _lastHydratedSegment : null;
			await foreach ((DataStoreSegmentId segmentId, DataStorePartitionKey key, byte[] b) in _tableLog.GetEntriesAsync(startSegment: startSegment, cancellationToken: cancellationToken))
			{
				DateTimeOffset time = segmentId.AsTimeOffset();
				if (b.Length == 0)
				{
					// tombstone found - this entry was deleted
					_values.TryRemove(key, out _);
				}
				else
				{
					_values.AddOrUpdate(key, new DataStorePartitionValue(b, isFinalized: true, time.DateTime), (_, _) => new DataStorePartitionValue(b, isFinalized: true, time.DateTime));
				}

				_lastHydratedSegment = segmentId;
			}

			_isHydrated = true;
		}
		catch (InvalidStreamException e)
		{
			_logger.LogError(e, "Invalid stream when parsing table log {Type} {Keyspace} {Prefix}", _type, _keyspaceId, _prefix);
		}
	}

	public async Task InsertAsync(DataStorePartitionKey key, TObjectType record, bool isFinalized, CancellationToken cancellationToken)
	{
		using TelemetrySpan scope = _tracer.BuildDataStoreSpan("datastore.insert_record");
		await EnsureHydrationAsync(cancellationToken);

		bool hasSortKey = TObjectType.HasSortKey();
		byte[] payload = TObjectType.Serialize(record);
		
		// only commit to the log if this record is finalized
		// we have to always commit values to the log even if they are not finalized as they are needed in redis to be able to finalize a put from a separate pod
		// TODO: Could we insert it only into the value cache of redis while avoiding commiting it to log? That way its automatically only short lived
		//if (isFinalized)
		{
			bool writeToLog = true;
			bool forceWriteToLog = false;
			if (_values.TryGetValue(key, out DataStorePartitionValue? value))
			{
				byte[] oldPayload;
				if (hasSortKey)
				{
					byte[] sortKey = TObjectType.GetSortKey(record);
					byte[]? p = value.GetRow(sortKey);

					if (p != null)
					{
						oldPayload = p;
					}
					else
					{
						// if we had no payload then we should always refresh
						forceWriteToLog = true;
						oldPayload = null!;
					}
				}
				else
				{
					oldPayload = value.GetFirstRow();
				}

				// do not update the log entry if the object is the same, and we have recently written it and it was already finalized
				if (!forceWriteToLog && !ShouldRefresh(value.CreationTime) && ByteArrayComparer.Default.Equals(payload, oldPayload) && value.IsFinalized)
				{
					writeToLog = false;
				}
			}

			if (writeToLog)
			{
				using TelemetrySpan _ = _tracer.BuildDataStoreSpan("datastore.update_log");
				await _tableLog.InsertAsync(key, payload, cancellationToken: cancellationToken);

				if (_onObjectWritten != null)
				{
					await _onObjectWritten.Invoke(_keyspaceId, record);
				}
			}
		}

		_values.AddOrUpdate(key, new DataStorePartitionValue(payload, isFinalized), (_, _) => new DataStorePartitionValue(payload, isFinalized));
	}

	private async Task RefreshAsync(DataStorePartitionKey key, DataStorePartitionValue partitionValue, bool isFinalized, CancellationToken cancellationToken)
	{
		await EnsureHydrationAsync(cancellationToken);

		if (!isFinalized)
		{
			throw new Exception("Refreshing non-finalized records is not supported");
		}

		// TODO: Refresh all sort key permutations of the value
		byte[] payload = partitionValue.GetFirstRow();
		bool writeToLog = true;
		if (_values.TryGetValue(key, out DataStorePartitionValue? value))
		{
			// do not update the log entry if the object is the same, and we have recently written it and it was already finalized
			if (!ShouldRefresh(value.CreationTime) && ByteArrayComparer.Default.Equals(payload, value.GetFirstRow()) && value.IsFinalized)
			{
				writeToLog = false;
			}
		}

		if (writeToLog)
		{
			using TelemetrySpan scope = _tracer.BuildDataStoreSpan("datastore.update_log");
			Task? onObjectWrittenTask = null;
			if (_onObjectWritten != null)
			{
				TObjectType.Deserialize(payload, out TObjectType record);
				onObjectWrittenTask = _onObjectWritten.Invoke(_keyspaceId, record);
			}
			await _tableLog.InsertAsync(key, payload, cancellationToken: cancellationToken);
			if (onObjectWrittenTask != null)
			{
				await onObjectWrittenTask;
			}
		}

		_values.AddOrUpdate(key, new DataStorePartitionValue(payload, isFinalized), (_, _) => new DataStorePartitionValue(payload, isFinalized));
	}

	private static bool ShouldRefresh(DateTime creationTime)
	{
		if (creationTime < DateTime.Now.AddDays(-7))
		{
			// if the record is more than 7 days old we touch it to make sure its kept alive
			return true;
		}

		return false;
	}

	public async Task EnsureRefreshAsync(DataStorePartitionKey key, CancellationToken cancellationToken)
	{
		await EnsureHydrationAsync(cancellationToken);
		if (_values.TryGetValue(key, out DataStorePartitionValue? value))
		{
			await RefreshAsync(key, value, isFinalized: true, cancellationToken);
		}
	}

	public async Task<DataStorePartitionValue?> FindAsync(DataStorePartitionKey key, bool consistentRead, CancellationToken cancellationToken)
	{
		bool shouldAttemptConsistentRead = consistentRead && _tableLog.ReadRecentValueSupported;
		Task<byte[]?> readTask = shouldAttemptConsistentRead ? _tableLog.ReadRecentValueAsync(key) : Task.FromResult<byte[]?>(null);
		await EnsureHydrationAsync(cancellationToken);
		if (_values.TryGetValue(key, out DataStorePartitionValue? value))
		{
			// object was requested, refresh it if we last read it a while ago to make sure it stays alive
			bool shouldRefresh = ShouldRefresh(value.CreationTime);
			
			try
			{
				if (shouldRefresh)
				{
					await RefreshAsync(key, value, isFinalized: true, cancellationToken);
				}
			}
			catch (Exception)
			{
				// invalid object, ignore it
				return null;
			}

			if (shouldAttemptConsistentRead)
			{
				// old value exists but consistent read was requested so we use the recent value if present as that should always be more up to date
				byte[]? recentValue = await readTask;
				if (recentValue != null)
				{
					// if we had an old value we just assume the finalization is the same
					return new DataStorePartitionValue(recentValue, isFinalized: value.IsFinalized);
				}
				// if the partition hasn't been changed recently we return the value we have in our local lookup
			}

			if (value.IsDeleted())
			{
				return null;
			}
			return value;
		}

		// no old value found
		if (shouldAttemptConsistentRead)
		{
			// consistent read requested - we check to see if this was recently written
			byte[]? recentValue = await readTask;
			if (recentValue != null)
			{
				// no old value found which means it is likely not finalized, but technically it could be and we just haven't read it back from object store yet
				return new DataStorePartitionValue(recentValue, isFinalized: false);
			}
		}

		return null;
	}

	public async Task DeleteAsync(DataStorePartitionKey key, CancellationToken cancellationToken)
	{
		using TelemetrySpan scope = _tracer.BuildDataStoreSpan("datastore.delete_record");
		await EnsureHydrationAsync(cancellationToken);
		// insert the delete record into the log
		await _tableLog.InsertAsync(key, Array.Empty<byte>(), cancellationToken: cancellationToken);

		_values.TryRemove(key, out _);
	}

	public async IAsyncEnumerable<(DataStorePartitionKey, DataStorePartitionValue)> EnumerateRecordsAsync([EnumeratorCancellation] CancellationToken cancellationToken)
	{
		await EnsureHydrationAsync(cancellationToken);

		foreach (KeyValuePair<DataStorePartitionKey, DataStorePartitionValue> pair in _values)
		{
			DataStorePartitionValue value = pair.Value;
			DataStorePartitionKey key = pair.Key;

			yield return (key, value);
		}
	}

	public async Task<long> DropPartitionAsync(CancellationToken cancellationToken)
	{
		await _tableLog.DropPartitionAsync(cancellationToken);
		long countOfEntries = _values.Keys.Count;
		_values.Clear();
		return countOfEntries;
	}

	public async Task RunGarbageCollectionAsync(CancellationToken cancellationToken)
	{
		bool gcHappened = await _tableLog.RunGarbageCollectionAsync(cancellationToken);

		if (gcHappened)
		{
			await RehydratePartitionAsync(cancellationToken);
		}
	}

	public void Dispose()
	{
		_hydrationInProgress.Dispose();
	}

	public async Task IncrementallyHydrateAsync(DataStoreSegmentId _, CancellationToken cancellationToken)
	{
		bool hydrationHappened = await EnsureHydrationAsync(cancellationToken);
		if (hydrationHappened)
		{
			// we were not hydrated at all so this hydration will have included the latest segment
			return;
		}

		// Hydrate the new segment
		// We are not passing in the new segment as we need to hydrate everything up to it and its unlikely we have a newer segment that we wouldn't want to hydrate
		await HydratePartitionAsync(incremental: true, cancellationToken);
	}
}