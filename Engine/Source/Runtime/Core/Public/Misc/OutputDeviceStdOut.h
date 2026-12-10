// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/OutputDevice.h"

#include <stdio.h> // UE 5.9: FILE

class FCbWriter;

class FOutputDeviceStdOutput final : public FOutputDevice
{
public:
	CORE_API FOutputDeviceStdOutput();

	/**
	 * UE 5.9: the same JSON-lines records into a file instead of stdout (-JsonLog=<path>), every verbosity, no console
	 * handling. Nothing is written when the file cannot be opened.
	 */
	CORE_API explicit FOutputDeviceStdOutput(const TCHAR* JsonFilePath);
	CORE_API ~FOutputDeviceStdOutput();

	bool CanBeUsedOnAnyThread() const final { return true; }
	bool CanBeUsedOnPanicThread() const final { return true; }

	void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) final
	{
		Serialize(V, Verbosity, Category, -1.0);
	}

	void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category, double Time) final;
	void SerializeRecord(const UE::FLogRecord& Record) final;

private:
	void SerializeAsText(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category, double Time);
	void SerializeRecordAsText(const UE::FLogRecord& Record);

	void SerializeAsJson(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category, double Time);
	void SerializeRecordAsJson(const UE::FLogRecord& Record);

	void WriteAsJson(const FCbWriter& Writer);

private:
	ELogVerbosity::Type AllowedLogVerbosity = ELogVerbosity::Display;
	bool bIsConsoleOutput = false;
	bool bIsJsonOutput = false;
	FILE* JsonFile = nullptr; // UE 5.9: -JsonLog=<path>
};
