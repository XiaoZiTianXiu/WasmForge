// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.CompilerServices;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Jupiter.Implementation;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;

namespace Jupiter.DataStore;

public class FilesystemDataStoreTableLog : IDataStoreTableLog, IDisposable
{
	private readonly IOptionsMonitor<DataStoreSettings> _settings;
	private readonly IOptionsMonitor<GCSettings> _gcSettings;
	private readonly IDataStoreObjectStore _objectStore;
	private readonly ILogger<FilesystemDataStoreTableLog> _logger;
	private readonly KeyspaceId _keyspaceId;
	private readonly TableType _type;
	private readonly string _prefix;
	private readonly ReaderWriterLockSlim _rwLock;

	private FilesystemTableWriter? _currentLogWriter;
	private readonly string _remotePathBase;

	internal const int MaxObjectSize = 65536;
		
	public FilesystemDataStoreTableLog(IOptionsMonitor<DataStoreSettings> settings, IOptionsMonitor<GCSettings> gcSettings, IDataStoreObjectStore objectStore, ILogger<FilesystemDataStoreTableLog> logger, KeyspaceId keyspaceId, TableType type, string prefix)
	{
		_settings = settings;
		_gcSettings = gcSettings;
		_objectStore = objectStore;
		_logger = logger;
		_keyspaceId = keyspaceId;
		_type = type;
		_prefix = prefix;
		SegmentId = DataStoreSegmentId.NewId();
		_rwLock = new ReaderWriterLockSlim();
		_remotePathBase = $"Objects/{_type}/{_keyspaceId}/{_prefix}/";

	}

	protected virtual void Dispose(bool disposing)
	{
		if (disposing)
		{
			_rwLock.Dispose();
			_currentLogWriter?.Dispose();
		}
	}

	public void Dispose()
	{
		Dispose(true);
		GC.SuppressFinalize(this);
	}

	private FilesystemTableWriter GetFileWriter()
	{
		if (_currentLogWriter != null)
		{
			return _currentLogWriter;
		}

		FilesystemTableWriter writer = new FilesystemTableWriter(GetStateDirectory(), SegmentId);
		_currentLogWriter = writer;
		return _currentLogWriter;
	}

	public Task InsertAsync(DataStorePartitionKey key, byte[] data, CancellationToken cancellationToken = default)
	{
		if (data.Length > MaxObjectSize)
		{
			throw new NotImplementedException($"Objects needs to be smaller then {MaxObjectSize}");
		}

		try
		{
			_rwLock.EnterWriteLock();

			FilesystemTableWriter writer = GetFileWriter();
			writer.Insert(key, data);
		}
		finally
		{
			_rwLock.ExitWriteLock();
		}

		return Task.CompletedTask;
	}

	private static string GetRootDir(IOptionsMonitor<DataStoreSettings> settings)
	{
		return PathUtil.ResolvePath(settings.CurrentValue.RootDir);
	}

	internal DirectoryInfo GetStateDirectory()
	{
		return new DirectoryInfo(Path.Combine(GetRootDir(_settings), _type.ToString(), _keyspaceId.ToString(), _prefix));
	}

	private FileInfo GetFilePath(DataStoreSegmentId segment)
	{
		FileInfo fi = new FileInfo(Path.Combine(GetStateDirectory().FullName, segment.ToString() + ".bulk"));
		return fi;
	}

	/*private FileInfo GetFilePathIndex(CbObjectId generation)
	{
		string path = Path.ChangeExtension(GetStateDirectory().FullName, generation.ToString() + ".index");
		return new FileInfo(path);
	}*/

	public async IAsyncEnumerable<(DataStoreSegmentId, DataStorePartitionKey, byte[])> GetEntriesAsync(DataStoreSegmentId? startSegment = null, [EnumeratorCancellation] CancellationToken cancellationToken = default)
	{	
		DirectoryInfo di = GetStateDirectory();

		if (!di.Exists)
		{
			yield break;
		}

		Dictionary<DataStoreSegmentId, string> knownGenerations = new Dictionary<DataStoreSegmentId, string>();
			
		foreach (string fullpath in Directory.EnumerateFiles(di.FullName,"*.bulk"))
		{
			string filename = Path.GetFileName(fullpath);
			string s = filename.Substring(0, filename.Length - 5);
			DataStoreSegmentId segmentId = DataStoreSegmentId.Parse(s);

			knownGenerations[segmentId] = fullpath;
		}

		bool foundStartGeneration = false;
		foreach (KeyValuePair<DataStoreSegmentId, string> pair in knownGenerations.OrderByDescending(pair => pair.Key))
		{
			if (startSegment != null && !foundStartGeneration && !pair.Key.Equals(startSegment))
			{
				// Ignore each generation until we find the selected start generation
				continue;
			}

			foundStartGeneration = true;

			DataStoreSegmentId segmentId = pair.Key;

			const int BufferSize = 4096;
			FileStream? fs;

			try
			{
#pragma warning disable CA2000
				fs = new FileStream(pair.Value, FileMode.Open, FileAccess.Read, FileShare.Read, BufferSize, FileOptions.Asynchronous | FileOptions.SequentialScan);
#pragma warning restore CA2000
			}
			catch (IOException)
			{
				// if we can not access the file we ignore it as its being written by another instance
				continue;
			}

			await using DataStoreObjectStreamReader streamReader = new DataStoreObjectStreamReader(fs, FilesystemDataStoreTableLog.MaxObjectSize * 2, _keyspaceId, _type, _prefix, segmentId);

			if (cancellationToken.IsCancellationRequested)
			{
				yield break;
			}

			await foreach ((DataStorePartitionKey key, byte[] b) in streamReader.GetObjectBuffersAsync(cancellationToken))
			{
				yield return (segmentId, key, b);
			}

			await fs.DisposeAsync();
		}
	}

	public Task<byte[]?> ReadRecentValueAsync(DataStorePartitionKey key)
	{
		// file system table does not track recent values
		return Task.FromResult<byte[]?>(null);
	}

	public async Task FlushAsync()
	{
		DataStoreSegmentId oldSegment = SegmentId;

		try
		{
			_rwLock.EnterWriteLock();

			_currentLogWriter?.Flush();
			_currentLogWriter?.Dispose();
			_currentLogWriter = null;

			// if we attempt to write more data we should use a new segment, allocating the id now but not actually creating it until we have data
			SegmentId = DataStoreSegmentId.NewId();
		}
		finally
		{
			_rwLock.ExitWriteLock();
		}

		await UploadLogSegmentAsync(oldSegment, CancellationToken.None);
	}

	public async Task DownloadLogSegmentAsync(DataStoreSegmentId segmentId, CancellationToken cancellationToken)
	{
		string s = segmentId.ToString() + ".bulk";

		DirectoryInfo stateDirectory = GetStateDirectory();
		if (!stateDirectory.Exists)
		{
			Directory.CreateDirectory(stateDirectory.FullName);
		}

		FileInfo fi = new FileInfo(Path.Combine(stateDirectory.FullName, s));
		string remotePath = _remotePathBase + s;
		if (!await _objectStore.GetFileAsync(_keyspaceId, remotePath, fi, cancellationToken))
		{
			throw new Exception($"Failed to download missing remote file {fi.Name} from location {remotePath}");
		}
	}

	public async Task UploadLogSegmentAsync(DataStoreSegmentId segmentId, CancellationToken cancellationToken)
	{
		string s = segmentId.ToString() + ".bulk";

		DirectoryInfo stateDirectory = GetStateDirectory();
		if (!stateDirectory.Exists)
		{
			Directory.CreateDirectory(stateDirectory.FullName);
		}

		FileInfo fi = new FileInfo(Path.Combine(stateDirectory.FullName, s));

		if (fi.Exists && fi.Length != 0)
		{
			// upload to object store for backup
			await _objectStore.PutFileAsync(_keyspaceId, fi, _remotePathBase + fi.Name, CancellationToken.None);
		}
	}

	public async Task ReconcileLogEntriesAsync(bool allowUploads = true, CancellationToken cancellationToken = default)
	{
		Dictionary<string, long> knownRemoteFiles = new Dictionary<string, long>(StringComparer.OrdinalIgnoreCase);
		await foreach (DataStoreFile file in _objectStore.EnumerateFilesAsync(_keyspaceId, _remotePathBase, cancellationToken))
		{
			knownRemoteFiles.Add(file.Path, file.Size);
		}

		List<FileInfo> filesToUpload = new List<FileInfo>();
		List<FileInfo> filesToDownload = new List<FileInfo>();

		DirectoryInfo stateDirectory = GetStateDirectory();
		foreach (KeyValuePair<string, long> knownRemoteFile in knownRemoteFiles)
		{
			string remoteFileName = knownRemoteFile.Key;
			long size = knownRemoteFile.Value;

			FileInfo fi = new FileInfo(Path.Combine(stateDirectory.FullName, remoteFileName));
			if (!fi.Exists || fi.Length != size)
			{
				filesToDownload.Add(fi);
			}
		}

		if (stateDirectory.Exists && allowUploads)
		{
			foreach (FileInfo localFile in stateDirectory.EnumerateFiles())
			{
				// skip uploading the log file we are currently writing to
				if (string.Equals(Path.GetFileNameWithoutExtension(localFile.FullName), SegmentId.ToString(), StringComparison.OrdinalIgnoreCase))
				{
					continue;
				}

				// skip empty files
				if (localFile.Length == 0)
				{
					continue;
				}

				// do not upload files which are up for GC as they may have been removed from object store on purpose
				if (!IsLocalFileAlive(localFile.LastWriteTimeUtc))
				{
					continue;
				}

				bool shouldUpload = false;
				if (knownRemoteFiles.TryGetValue(localFile.Name, out long fileSize))
				{
					// check if the known file size matches what we have, if it does not then schedule it for upload
					FileInfo fi = new FileInfo(Path.Combine(stateDirectory.FullName, localFile.Name));

					if (fi.Length != fileSize)
					{
						shouldUpload = true;
					}
				}
				else
				{
					// file does not exist on object store
					shouldUpload = true;
				}

				if (shouldUpload)
				{
					filesToUpload.Add(localFile);
				}
			}
		}

		if (filesToDownload.Count != 0 || filesToUpload.Count != 0)
		{
			_logger.LogInformation("Found {CountMissing} missing segments and {CountLocalOnly} local segments for {Prefix} in {Keyspace} of type {Type}. Reconciling differences.", filesToDownload.Count, filesToUpload.Count, _prefix, _keyspaceId, _type);
		}
		Task uploadTask = Parallel.ForEachAsync(filesToUpload, cancellationToken, async (fi, token) =>
		{
			await _objectStore.PutFileAsync(_keyspaceId, fi, _remotePathBase + fi.Name, token);
		});

		Task downloadTask = Parallel.ForEachAsync(filesToDownload, cancellationToken, async (fi, token) =>
		{
			string remotePath = _remotePathBase + fi.Name;
			if (!await _objectStore.GetFileAsync(_keyspaceId, remotePath, fi, token))
			{
				throw new Exception($"Failed to download missing remote file {fi.Name} from location {remotePath}");
			}
		});

		await Task.WhenAll(uploadTask, downloadTask);
	}

	public async Task DropPartitionAsync(CancellationToken cancellationToken)
	{
		// flush any pending writes and stop the writer to drop the current in flight writes
		_currentLogWriter?.Close();

		// drop the local state
		DirectoryInfo stateDirectory = GetStateDirectory();
		if (stateDirectory.Exists)
		{
			stateDirectory.Delete(true);
		}

		// drop the state from the object store
		await _objectStore.DeleteFilesAsync(_keyspaceId, _remotePathBase, cancellationToken);
	}

	public async Task<bool> RunGarbageCollectionAsync(CancellationToken cancellationToken)
	{
		int countOfDeletedSegments = 0;
		{
			// check the local storage for files to GC
			DirectoryInfo stateDirectory = GetStateDirectory();

			if (stateDirectory.Exists)
			{
				foreach (FileInfo localFile in stateDirectory.EnumerateFiles())
				{
					if (IsLocalFileAlive(localFile.LastWriteTimeUtc))
					{
						continue;
					}

					_logger.LogInformation("Garbage collected local segment {Type} {Keyspace} {Prefix} {Path} {CreationTimeUtc}", Type, Keyspace, Prefix, localFile.Name, localFile.LastWriteTimeUtc);
					localFile.Delete();
					Interlocked.Increment(ref countOfDeletedSegments);
				}
			}
		}

		{
			// check the object store for files to GC
			// check out of date files in the object store and trigger clean up of them
			await foreach (DataStoreFile file in _objectStore.EnumerateFilesAsync(_keyspaceId, _remotePathBase, cancellationToken))
			{
				if (IsLocalFileAlive(file.LastModifiedUtc))
				{
					continue;
				}

				_logger.LogInformation("Garbage collected object store segment {Type} {Keyspace} {Prefix} {Path} {CreationTimeUtc}", Type, Keyspace, Prefix, file.Path, file.LastModifiedUtc);
				await _objectStore.DeleteFilesAsync(_keyspaceId, _remotePathBase + file.Path, cancellationToken);
				Interlocked.Increment(ref countOfDeletedSegments);
			}
		}

		if (countOfDeletedSegments != 0)
		{
			_logger.LogInformation("Garbage collect ran on table {Type} {Keyspace} {Prefix} and removed {Count} segments", Type, Keyspace, Prefix, countOfDeletedSegments);
		}

		return countOfDeletedSegments != 0;
	}

	public TableType Type => _type;

	public KeyspaceId Keyspace => _keyspaceId;
	public string Prefix => _prefix;
	public bool ReadRecentValueSupported { get; } = false;
	public DataStoreSegmentId SegmentId { get; set; }

	private bool IsLocalFileAlive(DateTime lastAccessTimeUtc)
	{
		if (lastAccessTimeUtc > DateTime.UtcNow.AddDays(-1 * _gcSettings.CurrentValue.LastAccessCutoff.TotalDays))
		{
			return true;
		}

		return false;
	}

	public static IEnumerable<KeyspaceId> GetKeyspaces(IOptionsMonitor<DataStoreSettings> settings, TableType type)
	{
		DirectoryInfo di = new DirectoryInfo(Path.Combine(GetRootDir(settings), type.ToString()));

		if (!di.Exists)
		{
			yield break;
		}

		foreach (DirectoryInfo d in di.EnumerateDirectories())
		{
			yield return new KeyspaceId(d.Name);
		}
	}

	public static IEnumerable<(KeyspaceId, string)> EnumeratePrefixes(IOptionsMonitor<DataStoreSettings> settings, TableType type, CancellationToken cancellationToken)
	{
		foreach (KeyspaceId ns in GetKeyspaces(settings, type))
		{
			if (cancellationToken.IsCancellationRequested)
			{
				yield break;
			}

			foreach (DirectoryInfo prefixDirectory in new DirectoryInfo(Path.Combine(GetRootDir(settings), type.ToString(), ns.ToString())).EnumerateDirectories())
			{
				if (cancellationToken.IsCancellationRequested)
				{
					yield break;
				}

				yield return (ns, prefixDirectory.Name);
			}
		}
	}
}

internal class FilesystemTableWriter : IDisposable
{
	private FileStream? _currentLogWriter;
	private readonly DataStoreSegmentId _segmentId;
	private readonly DirectoryInfo _baseDirectory;

	public FilesystemTableWriter(DirectoryInfo baseDirectory, DataStoreSegmentId segmentId)
	{
		_baseDirectory = baseDirectory;
		_segmentId = segmentId;
	}

	public void Dispose()
	{
		_currentLogWriter?.Dispose();
	}

	private FileStream GetLogFileStream()
	{
		if (_currentLogWriter != null)
		{
			return _currentLogWriter;
		}

		FileInfo currentLogFile = new FileInfo(Path.Combine(_baseDirectory.FullName, _segmentId.ToString() + ".bulk"));

		if (!currentLogFile.Directory!.Exists)
		{
			Directory.CreateDirectory(currentLogFile.Directory.FullName);
		}
		_currentLogWriter = currentLogFile.Open(FileMode.Create, FileAccess.Write, FileShare.Read);
		CbObjectStreamHeader header = new CbObjectStreamHeader();
		header.WriteToStream(_currentLogWriter);
		return _currentLogWriter;
	}

	public void Insert(DataStorePartitionKey key, byte[] data, bool forceFlush = true)
	{
		FileStream logWriter = GetLogFileStream();

		WriteObjectEntry(logWriter, key, data);
		// TODO: It is slow to flush on every insert but if we do not there is risk of data loss...
#pragma warning disable CA1849
		if (forceFlush)
		{
			logWriter.Flush();
		}
#pragma warning restore CA1849
		//IndexEntry index = new IndexEntry(key, (uint)data.Length, offset);

		// TODO: Write index to index file
	}

	private static void WriteObjectEntry(Stream s, DataStorePartitionKey key, byte[] data)
	{
		using BinaryWriter bw = new BinaryWriter(s, Encoding.ASCII, leaveOpen: true);
		if (key.Bytes.Length != 20)
		{
			throw new Exception("Keys are assumed to be 20 bytes");
		}
		bw.Write(key.Bytes);
		bw.Write(data.Length);
		bw.Write(data);
	}

	/*[StructLayout(LayoutKind.Explicit)]
	internal record struct IndexEntry
	{
		// 32 byte record
		// 20 byte key
		[FieldOffset(0)] private uint _keyA;
		[FieldOffset(4)] private ulong _keyB;
		[FieldOffset(12)] private ulong _keyC;
		// 4 byte length
		[FieldOffset(20)] private uint _length;
		// 8 byte offset
		[FieldOffset(24)] private ulong _offset;

		public IndexEntry(DataStorePartitionKey key, uint length, ulong offset)
		{
			byte[] keyBytes = key.Bytes;
			Debug.Assert(keyBytes.Length == 20);
			_keyA = BitConverter.ToUInt32(keyBytes.AsSpan(0, 4));
			_keyB = BitConverter.ToUInt64(keyBytes.AsSpan(4, 8));
			_keyC = BitConverter.ToUInt64(keyBytes.AsSpan(12, 8));
			_length = length;
			_offset = offset;
		}

		public uint Length => _length;

		public ulong Offset => _offset;
	}*/

	public void Flush()
	{
		if (_currentLogWriter == null || _currentLogWriter.Position == 0L)
		{
			// nothing written to this log yet so no need to flush it
			return;
		}

		_currentLogWriter.Dispose();
		_currentLogWriter = null;
	}

	public void Close()
	{
		_currentLogWriter?.Close();
		_currentLogWriter?.Dispose();
		_currentLogWriter = null;
	}
}