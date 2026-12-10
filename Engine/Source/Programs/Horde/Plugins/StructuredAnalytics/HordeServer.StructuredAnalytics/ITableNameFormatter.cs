// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace HordeServer.Analytics
{
	/// <summary>
	/// Interface for formatting table names for different database backends.
	/// Implementations provide database-specific quoting and formatting rules.
	/// </summary>
	public interface ITableNameFormatter
	{
		/// <summary>
		/// Formats a fully qualified table name for the target database.
		/// </summary>
		/// <param name="schema">The schema/database name (e.g., "ingest").</param>
		/// <param name="tableName">The table name (e.g., "horde.state_job_summary").</param>
		/// <returns>The properly formatted and quoted table name for the target database.</returns>
		string FormatTableName(string? schema, string tableName);
	}
}
