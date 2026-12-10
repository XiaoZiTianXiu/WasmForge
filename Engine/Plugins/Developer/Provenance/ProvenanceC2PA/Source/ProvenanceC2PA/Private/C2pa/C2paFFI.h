// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

#if WITH_C2PA

// c2pa.h is cbindgen output and declares its enumerators unscoped: Start, Current, End, Reading,
// Thumbnail, DataHash and friends would otherwise land in the global namespace of every translation
// unit that includes it. Containing it in a namespace is safe because everything callable is
// declared extern "C", so the symbols stay unmangled and still resolve against the import library.
//
// The C standard headers c2pa.h pulls in are included here first, at global scope, so that their
// include guards make them no-ops inside the namespace below.
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

THIRD_PARTY_INCLUDES_START
namespace C2paFFI
{
#include "c2pa.h"

// cbindgen writes the deprecation of c2pa_builder_from_json/from_archive, c2pa_reader_from_stream/
// from_manifest_data_and_stream and c2pa_signer_from_settings between 'extern' and the return type. Per the standard,
// that attribute appertains to the function being declared - but MSVC's parser misfiles it onto the C2paBuilder/
// C2paReader/C2paSigner struct tag instead, so naming the tag anywhere warns, even where nothing deprecated is called.
// This is an MSVC parsing quirk, not standard behavior, and GCC/Clang do not reproduce it.
//
// Deprecation is a property of the specific declared name, not of the type it denotes, so a using-alias to a
// deprecated name is not itself deprecated - that part is standard, documented behavior on every compiler. Aliasing
// the tags here, the one place their names have to appear, therefore keeps MSVC's misattribution from spreading:
// using FC2paBuilder/FC2paReader/FC2paSigner elsewhere avoids the warning entirely. If a future MSVC version fixes the
// misattribution, these aliases become harmless no-ops rather than something that could silently break.
PRAGMA_DISABLE_DEPRECATION_WARNINGS
using FC2paBuilder = C2paBuilder;
using FC2paReader = C2paReader;
using FC2paSigner = C2paSigner;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
}
THIRD_PARTY_INCLUDES_END

#endif // WITH_C2PA
