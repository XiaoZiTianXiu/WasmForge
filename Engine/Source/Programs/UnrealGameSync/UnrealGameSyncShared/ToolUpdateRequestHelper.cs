// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Threading;

namespace UnrealGameSync
{
	/// <summary>
	/// Provides cross-process IPC for tool update requests between UnrealGameSync and external processes.
	/// Uses a mutex-protected JSON file to pass requests and a named event to signal the listener.
	/// </summary>
	public static class ToolUpdateRequestHelper
	{
		/// <summary>
		/// Named event used to signal that new tool update requests are available.
		/// </summary>
		public const string EventName = "UnrealGameSync-ToolUpdateRequest";

		const string MutexName = "UnrealGameSync-ToolUpdateRequestMutex";

		static readonly JsonSerializerOptions s_jsonOptions = CreateJsonOptions();

		static JsonSerializerOptions CreateJsonOptions()
		{
			JsonSerializerOptions options = new JsonSerializerOptions();
			options.PropertyNamingPolicy = JsonNamingPolicy.CamelCase;
			options.PropertyNameCaseInsensitive = true;
			options.Converters.Add(new JsonStringEnumConverter());
			return options;
		}

		static string GetRequestFilePath()
		{
			string localAppData = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
			return Path.Combine(localAppData, "Epic Games", "UnrealGameSync", "ToolUpdateRequests.json");
		}

		/// <summary>
		/// Writes a request to the file and signals the named event.
		/// </summary>
		public static void Send(ToolUpdateRequest request)
		{
			Enqueue(request);
			Signal();
		}

		/// <summary>
		/// Writes a request to the shared file (does not signal the event).
		/// </summary>
		public static void Enqueue(ToolUpdateRequest request)
		{
			RunUnderMutex(() =>
			{
				List<ToolUpdateRequest> requests = ReadRequests();
				requests.Add(request);
				WriteRequests(requests);
			});
		}

		/// <summary>
		/// Reads and removes all pending requests from the shared file.
		/// </summary>
		public static List<ToolUpdateRequest> DequeueAll()
		{
			List<ToolUpdateRequest>? requests = null;
			RunUnderMutex(() =>
			{
				requests = ReadRequests();
				string requestFile = GetRequestFilePath();
				if (File.Exists(requestFile))
				{
					File.Delete(requestFile);
				}
			});
			return requests ?? new List<ToolUpdateRequest>();
		}

		/// <summary>
		/// Signals the named event if a listener exists. Returns true if the event was signaled.
		/// </summary>
		public static bool Signal()
		{
			if (OperatingSystem.IsWindows() && EventWaitHandle.TryOpenExisting(EventName, out EventWaitHandle? handle))
			{
				using (handle)
				{
					handle.Set();
				}
				return true;
			}
			return false;
		}

		static void RunUnderMutex(Action action)
		{
			using Mutex mutex = new Mutex(false, MutexName);
			try
			{
				mutex.WaitOne();
			}
			catch (AbandonedMutexException)
			{
				// Ignore
			}

			try
			{
				action();
			}
			finally
			{
				mutex.ReleaseMutex();
			}
		}

		static List<ToolUpdateRequest> ReadRequests()
		{
			string requestFile = GetRequestFilePath();
			if (File.Exists(requestFile))
			{
				try
				{
					byte[] data = File.ReadAllBytes(requestFile);
					return JsonSerializer.Deserialize<List<ToolUpdateRequest>>(data, s_jsonOptions) ?? new List<ToolUpdateRequest>();
				}
				catch
				{
					return new List<ToolUpdateRequest>();
				}
			}
			return new List<ToolUpdateRequest>();
		}

		static void WriteRequests(List<ToolUpdateRequest> requests)
		{
			string requestFile = GetRequestFilePath();
			string? directory = Path.GetDirectoryName(requestFile);
			if (directory != null)
			{
				Directory.CreateDirectory(directory);
			}
			byte[] data = JsonSerializer.SerializeToUtf8Bytes(requests, s_jsonOptions);
			File.WriteAllBytes(requestFile, data);
		}
	}
}
