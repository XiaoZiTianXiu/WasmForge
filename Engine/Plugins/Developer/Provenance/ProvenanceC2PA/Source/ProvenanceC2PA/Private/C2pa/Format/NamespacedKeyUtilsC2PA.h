// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "Containers/StringFwd.h"

/**
 * The naming the specification imposes on anything we invent a key or a label for.
 *
 * Not guarded on the library being present, unlike most of this folder: it is a rule about strings, and what needs it
 * most is the recording that happens before anything is handed to the library at all.
 */
namespace UE::ProvenanceC2PA::NamespacedKeyUtils
{
/**
 * @return Whether InName reads as a label the standard would accept.
 *
 * Section 6.2.1: period-separated components each matching [a-zA-Z][a-zA-Z0-9_-]*.
 *
 * Worth checking rather than trusting wherever a caller names something, because the library validates none of it. A
 * custom data identifier has to pass because it completes a key in a signed manifest, which has to stay conformant. An
 * ingredient identifier has to pass for a reason of ours rather than the standard's - it is a build time key and a
 * metadata value rather than a label anything signs - so that the names in a manifest stay legible and one identifier
 * cannot be mistaken for a URI, a path or a list.
 */
bool IsValidLabel(FStringView InName);
}

