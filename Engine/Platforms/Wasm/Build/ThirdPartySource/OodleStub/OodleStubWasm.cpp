// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The Oodle SDK has no WebAssembly build. These stubs satisfy the link and fail
// loudly: every call prints "LogWasm: Error: Oodle stub called: <function>" and returns failure. The web build cooks Zlib
// containers and uncompressed shader code, so no stub should ever run (the harness checks the log for the line).

#include "oodle2.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OODLE_STUB_CALLED() printf("LogWasm: Error: Oodle stub called: %s\n", __func__)

extern "C" {

OOFUNC1 void OOFUNC2 OodleCore_Plugins_SetAllocators(t_fp_OodleCore_Plugin_MallocAligned*, t_fp_OodleCore_Plugin_Free*) {}
OOFUNC1 void OOFUNC2 OodleCore_Plugins_SetJobSystem(t_fp_OodleCore_Plugin_RunJob*, t_fp_OodleCore_Plugin_WaitJob*) {}
OOFUNC1 void OOFUNC2 OodleCore_Plugins_SetJobSystemAndCount(t_fp_OodleCore_Plugin_RunJob*, t_fp_OodleCore_Plugin_WaitJob*, int) {}
OOFUNC1 t_fp_OodleCore_Plugin_Printf* OOFUNC2 OodleCore_Plugins_SetPrintf(t_fp_OodleCore_Plugin_Printf*) { return nullptr; }
OOFUNC1 t_fp_OodleCore_Plugin_DisplayAssertion* OOFUNC2 OodleCore_Plugins_SetAssertion(t_fp_OodleCore_Plugin_DisplayAssertion*) { return nullptr; }
OOFUNC1 void OOFUNC2 Oodle_GetConfigValues(OodleConfigValues* ptr) { if (ptr) { memset(ptr, 0, sizeof(*ptr)); } }
OOFUNC1 void OOFUNC2 Oodle_SetConfigValues(const OodleConfigValues*) {}
OOFUNC1 void OOFUNC2 Oodle_SetUsageWarnings(Oodle_UsageWarnings) {}
OOFUNC1 OO_BOOL OOFUNC2 Oodle_CheckVersion(OO_U32, OO_U32* pOodleLibVersion) { if (pOodleLibVersion) { *pOodleLibVersion = 0; } return 1; }
OOFUNC1 void OOFUNC2 Oodle_LogHeader(void) {}

OOFUNC1 OO_SINTa OOFUNC2 OodleLZ_Compress(OodleLZ_Compressor, const void*, OO_SINTa, void*, OodleLZ_CompressionLevel,
	const OodleLZ_CompressOptions*, const void*, const void*, void*, OO_SINTa)
{
	OODLE_STUB_CALLED();
	return OODLELZ_FAILED;
}

OOFUNC1 OO_SINTa OOFUNC2 OodleLZ_Decompress(const void*, OO_SINTa, void*, OO_SINTa, OodleLZ_FuzzSafe, OodleLZ_CheckCRC,
	OodleLZ_Verbosity, void*, OO_SINTa, OodleDecompressCallback*, void*, void*, OO_SINTa, OodleLZ_Decode_ThreadPhase)
{
	OODLE_STUB_CALLED();
	return OODLELZ_FAILED;
}

OOFUNC1 OO_SINTa OOFUNC2 OodleLZ_GetCompressedBufferSizeNeeded(OodleLZ_Compressor, OO_SINTa rawSize) { return rawSize + 274 * ((rawSize + 0x3FFFF) / 0x40000) + 64; }
OOFUNC1 OO_SINTa OOFUNC2 OodleLZ_GetDecodeBufferSize(OodleLZ_Compressor, OO_SINTa rawSize, OO_BOOL) { return rawSize + 64; }
OOFUNC1 OO_SINTa OOFUNC2 OodleLZ_GetInPlaceDecodeBufferSize(OodleLZ_Compressor, OO_SINTa compLen, OO_SINTa rawLen) { return rawLen + 64; }
OOFUNC1 OO_SINTa OOFUNC2 OodleLZ_GetCompressScratchMemBound(OodleLZ_Compressor, OodleLZ_CompressionLevel, OO_SINTa, const OodleLZ_CompressOptions*) { return 0; }
OOFUNC1 OO_SINTa OOFUNC2 OodleLZ_GetCompressScratchMemBoundEx(OodleLZ_Compressor, OodleLZ_CompressionLevel, OodleLZ_CompressScratchMemBoundType, OO_SINTa, const OodleLZ_CompressOptions*) { return 0; }
OOFUNC1 OO_SINTa OOFUNC2 OodleLZ_GetCompressedStepForRawStep(const void*, OO_SINTa, OO_SINTa, OO_SINTa, OO_SINTa*, OO_BOOL*) { OODLE_STUB_CALLED(); return 0; }
OOFUNC1 OodleLZ_Compressor OOFUNC2 OodleLZ_GetAllChunksCompressor(const void*, OO_SINTa, OO_SINTa) { OODLE_STUB_CALLED(); return OodleLZ_Compressor_Invalid; }
OOFUNC1 OodleLZ_Compressor OOFUNC2 OodleLZ_GetFirstChunkCompressor(const void*, OO_SINTa, OO_BOOL*) { OODLE_STUB_CALLED(); return OodleLZ_Compressor_Invalid; }
OOFUNC1 OodleLZ_Compressor OOFUNC2 OodleLZ_GetChunkCompressor(const void*, OO_SINTa, OO_BOOL*) { OODLE_STUB_CALLED(); return OodleLZ_Compressor_Invalid; }
OOFUNC1 OO_S32 OOFUNC2 OodleLZ_ThreadPhased_BlockDecoderMemorySizeNeeded(void) { return 0; }
OOFUNC1 OO_S32 OOFUNC2 OodleLZDecoder_MemorySizeNeeded(OodleLZ_Compressor, OO_SINTa) { return 0; }

OOFUNC1 const OodleLZ_CompressOptions* OOFUNC2 OodleLZ_CompressOptions_GetDefault(OodleLZ_Compressor, OodleLZ_CompressionLevel)
{
	static OodleLZ_CompressOptions Options = {};
	return &Options;
}
OOFUNC1 void OOFUNC2 OodleLZ_CompressOptions_Validate(OodleLZ_CompressOptions*) {}

OOFUNC1 const char* OOFUNC2 OodleLZ_CompressionLevel_GetName(OodleLZ_CompressionLevel) { return "Stub"; }
OOFUNC1 const char* OOFUNC2 OodleLZ_Compressor_GetName(OodleLZ_Compressor) { return "Stub"; }
OOFUNC1 const char* OOFUNC2 OodleLZ_Jobify_GetName(OodleLZ_Jobify) { return "Stub"; }

OOFUNC1 OO_S32 OOFUNC2 OodleLZ_MakeSeekChunkLen(OO_S64, OO_S32) { return 1 << 18; }
OOFUNC1 OO_S32 OOFUNC2 OodleLZ_GetNumSeekChunks(OO_S64 rawLen, OO_S32 seekChunkLen) { return seekChunkLen > 0 ? OO_S32((rawLen + seekChunkLen - 1) / seekChunkLen) : 0; }
OOFUNC1 OO_SINTa OOFUNC2 OodleLZ_GetSeekTableMemorySizeNeeded(OO_S32, OodleLZSeekTable_Flags) { return 0; }
OOFUNC1 OO_BOOL OOFUNC2 OodleLZ_FillSeekTable(OodleLZ_SeekTable*, OodleLZSeekTable_Flags, OO_S32, const void*, OO_SINTa, const void*, OO_SINTa) { OODLE_STUB_CALLED(); return 0; }
OOFUNC1 OodleLZ_SeekTable* OOFUNC2 OodleLZ_CreateSeekTable(OodleLZSeekTable_Flags, OO_S32, const void*, OO_SINTa, const void*, OO_SINTa) { OODLE_STUB_CALLED(); return nullptr; }
OOFUNC1 void OOFUNC2 OodleLZ_FreeSeekTable(OodleLZ_SeekTable*) {}
OOFUNC1 OO_BOOL OOFUNC2 OodleLZ_CheckSeekTableCRCs(const void*, OO_SINTa, const OodleLZ_SeekTable*) { return 0; }
OOFUNC1 OO_S32 OOFUNC2 OodleLZ_FindSeekEntry(OO_S64, const OodleLZ_SeekTable*) { return -1; }
OOFUNC1 OO_S64 OOFUNC2 OodleLZ_GetSeekEntryPackedPos(OO_S32, const OodleLZ_SeekTable*) { return 0; }

} // extern "C"
