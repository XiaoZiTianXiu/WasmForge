// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SQLiteDatabaseConnection.h"
#include "SQLiteResultSet.h"

bool FSQLiteDatabaseConnection::Execute(const TCHAR* CommandString, FSQLiteResultSet*& RecordSet)
{
	RecordSet = nullptr;

	if (Database.IsValid())
	{
		// Compile the statement/query
		FSQLitePreparedStatement PreparedStatement = Database.PrepareStatement(CommandString);
		if (PreparedStatement.IsValid())
		{
			// Initialize records from compiled query
			RecordSet = new FSQLiteResultSet(MoveTemp(PreparedStatement));
			return true;
		}
	}

	return false;
}

bool FSQLiteDatabaseConnection::Execute(const TCHAR* CommandString)
{
	return Database.IsValid() && Database.Execute(CommandString);
}

bool FSQLiteDatabaseConnection::Execute(const TCHAR* CommandString, FDataBaseRecordSet*& RecordSet)
{
	return Execute(CommandString, (FSQLiteResultSet*&)RecordSet);
}

void FSQLiteDatabaseConnection::Close()
{
	Database.Close();
}

bool FSQLiteDatabaseConnection::Open(const TCHAR* ConnectionString, const TCHAR* RemoteConnectionIP, const TCHAR* RemoteConnectionStringOverride)
{
	return Database.Open(ConnectionString);
}

FString FSQLiteDatabaseConnection::GetLastError()
{
	return Database.GetLastError();
}
