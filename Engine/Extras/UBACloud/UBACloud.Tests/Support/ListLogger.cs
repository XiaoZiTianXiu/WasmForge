// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Microsoft.Extensions.Logging;

namespace UBACloud.Tests.Support
{
	/// <summary>
	/// One captured log call: the formatted message and the structured fields of its message template.
	/// </summary>
	public sealed record LogEntry(LogLevel Level, string Message, IReadOnlyDictionary<string, object?> Fields)
	{
		/// <summary>
		/// A field rendered as the console formatter does, or null when the template has no such placeholder.
		/// </summary>
		public string? Field(string name) => Fields.TryGetValue(name, out object? value) ? Convert.ToString(value, System.Globalization.CultureInfo.InvariantCulture) : null;
	}

	/// <summary>
	/// Logger that appends every call to a list, which several loggers may share to keep their order.
	/// </summary>
	public sealed class ListLogger<T> : ILogger<T>
	{
		/// <summary>
		/// Creates a logger appending to <paramref name="entries"/>.
		/// </summary>
		public ListLogger(List<LogEntry> entries)
		{
			Entries = entries;
		}

		/// <summary>
		/// Captured calls, oldest first.
		/// </summary>
		public List<LogEntry> Entries { get; }

		/// <inheritdoc/>
		public IDisposable? BeginScope<TState>(TState state) where TState : notnull => null;

		/// <inheritdoc/>
		public bool IsEnabled(LogLevel logLevel) => true;

		/// <inheritdoc/>
		public void Log<TState>(LogLevel logLevel, EventId eventId, TState state, Exception? exception, Func<TState, Exception?, string> formatter)
		{
			Dictionary<string, object?> fields = new Dictionary<string, object?>(StringComparer.Ordinal);
			if (state is IEnumerable<KeyValuePair<string, object?>> pairs)
			{
				foreach (KeyValuePair<string, object?> pair in pairs)
				{
					fields[pair.Key] = pair.Value;
				}
			}
			lock (Entries)
			{
				Entries.Add(new LogEntry(logLevel, formatter(state, exception), fields));
			}
		}
	}
}
