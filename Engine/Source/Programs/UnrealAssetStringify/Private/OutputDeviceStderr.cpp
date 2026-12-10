// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OutputDeviceStderr.h"

#include "CoreGlobals.h"
#include "Misc/OutputDeviceHelper.h"
#include "Misc/StringBuilder.h"

FStderrOutput::~FStderrOutput()
{
	fflush(stderr);
}

void FStderrOutput::Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category)
{
	Serialize(V, Verbosity, Category, -1.0);
}

void FStderrOutput::Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category, const double Time)
{
	if((Verbosity & ELogVerbosity::VerbosityMask) > ELogVerbosity::Display)
	{
		return;
	}

	// Format the line the same way the standard console device would
	// ("Category: Verbosity: message"), into a UTF-8 buffer we own.
	TUtf8StringBuilder<512> Line;
	FOutputDeviceHelper::AppendFormatLogLine(Line, Verbosity, Category, V, GPrintLogTimes, Time);
	Line.AppendChar(UTF8CHAR('\n'));

	// stderr is put into binary mode in main, so the UTF-8 bytes can be written
	// directly on every platform:
	fwrite(Line.GetData(), sizeof(UTF8CHAR), Line.Len(), stderr);
}
