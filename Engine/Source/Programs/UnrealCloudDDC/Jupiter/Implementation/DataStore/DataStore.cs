// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using System.Threading;
using System.Threading.Tasks;
using OpenTelemetry.Trace;

namespace Jupiter.DataStore;

public class DataStoreSettings
{
	public string RootDir { get; set; } = "";
	public bool Enabled { get; set; } = false;
	/// <summary>
	/// Lifetime of value cache, needs to be long enough to cover all pending writes thus should be at least the polling frequency of the DataStoreTableLogService
	/// </summary>
	public double PendingValueTTLSeconds { get; set; } = 60 * 60.0; // 60 minutes
}

public record DataStoreFile(string Path, long Size, DateTime LastModifiedUtc)
{
}

public interface IDataStoreObjectStore
{
	Task PutFileAsync(KeyspaceId keyspace, FileInfo localPath, string remotePath, CancellationToken cancellationToken);
	IAsyncEnumerable<(KeyspaceId keyspace, string prefix)> EnumeratePrefixesAsync(TableType typeName, CancellationToken cancellationToken);
	Task<bool> GetFileAsync(KeyspaceId keyspace, string remotePath, FileInfo localFile, CancellationToken token);
	IAsyncEnumerable<DataStoreFile> EnumerateFilesAsync(KeyspaceId keyspace, string remotePath, CancellationToken cancellationToken);
	Task DeleteFilesAsync(KeyspaceId keyspace, string remotePath, CancellationToken cancellationToken);
}

public static class DataStoreTraceExtensions
{
	private static readonly Tracer s_dataStoreTracer = TracerProvider.Default.GetTracer(DataStoreServiceName);

	private const string DataStoreServiceName = "DataStore";

	[System.Diagnostics.CodeAnalysis.SuppressMessage("Style", "IDE0060:Remove unused parameter", Justification = "Useful to create from the tracer in case we want to use that context")]
	public static TelemetrySpan BuildDataStoreSpan(this Tracer tracer, string spanName)
	{
		return s_dataStoreTracer.StartActiveSpan(spanName, parentContext: Tracer.CurrentSpan.Context).SetAttribute("type", "db").SetAttribute("operation.name", spanName).SetAttribute("service.name", DataStoreServiceName);
	}
}
