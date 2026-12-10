// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <netinet/tcp.h>
#include <netinet/in.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

bool CatFile(char* outBuffer, int bufferCapacity, const char* path)
{
	FILE *f = fopen(path, "r");
	if (!f)
		return false;
	bool res = fgets(outBuffer, bufferCapacity, f) != nullptr;
	fclose(f);
	return res;
}

bool UnixGetTcpAutoTuning(int* outReadMin, int* outReadDefault, int* outReadMax, int* outWriteMin, int* outWriteDefault, int* outWriteMax)
{
	char buffer[256];
	if (!CatFile(buffer, sizeof(buffer), "/proc/sys/net/core/rmem_max"))
		return false;
	int readMax = atoi(buffer);

	if (!CatFile(buffer, sizeof(buffer), "/proc/sys/net/core/wmem_max"))
		return false;
	int writeMax = atoi(buffer);

	if (!CatFile(buffer, sizeof(buffer), "/proc/sys/net/ipv4/tcp_rmem"))
		return false;
	if (sscanf(buffer, "%i %i %i", outReadMin, outReadDefault, outReadMax) != 3)
		return false;
	if (readMax < *outReadMax)
		*outReadMax = readMax;

	if (!CatFile(buffer, sizeof(buffer), "/proc/sys/net/ipv4/tcp_wmem"))
		return false;
	if (sscanf(buffer, "%i %i %i", outWriteMin, outWriteDefault, outWriteMax) != 3)
		return false;
	if (writeMax < *outWriteMax)
		*outWriteMax = writeMax;

	return true;
}
