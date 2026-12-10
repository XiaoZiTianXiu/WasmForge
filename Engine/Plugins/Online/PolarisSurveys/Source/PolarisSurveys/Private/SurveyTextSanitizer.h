// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

// Free text the user types (the NPS comment, the multi-select free-text field) is the only untrusted,
// free-form data the survey client emits. Before it leaves the client we normalize it. This is payload
// HYGIENE, not an injection defense:
//   - A client-side filter can't secure an untrusted client (an attacker just bypasses the UI and POSTs
//     directly), and stripping "SQL-looking" text would mangle legitimate feedback. Real injection safety
//     lives at the trust boundary: the analytics ingestion layer MUST use parameterized writes, and any
//     tool that renders a comment MUST escape on output.
// What this DOES guarantee:
//   - Nothing can break out of our JSON string or desync the HTTP request: control chars, CR/LF, and NUL
//     are stripped (and the payload itself is still built with a TJsonWriter, which escapes the rest).
//     Free text only ever rides in the JSON body, never a header/URL, so it can't inject headers.
//   - No zero-width / bidi-override characters (the "Trojan Source" trick) survive to make a comment render
//     deceptively in a downstream dashboard.
//   - A bounded length, so one answer can't bloat the payload.
// Normal Unicode - localized text, emoji - is preserved.

/** Default maximum length (in TCHAR code units) for a sanitized free-text answer. */
inline constexpr int32 SurveyFreeTextMaxLength = 1000;

/**
 * Normalize a free-text survey answer for transport: normalize CR/CRLF to '\n', strip control/NUL +
 * zero-width + bidi-override characters, trim surrounding whitespace, and clamp to MaxLength without
 * splitting a UTF-16 surrogate pair. Idempotent. '\n' and '\t' are preserved; MaxLength <= 0 disables the
 * clamp.
 */
FString SanitizeSurveyFreeText(const FString& In, int32 MaxLength = SurveyFreeTextMaxLength);
