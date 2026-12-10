// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 * Priority rule definition for IoStore requests.
 *
 * Rules are evaluated against request metadata to compute dynamic priorities.
 * Higher priority requests are processed first by the backend.
 *
 * Config format:
 *   +Rules=(RuleName="Name", Expression="condition", BasePriority=1000, PriorityBoost=0, bEnabled=true, bContinueRules=false, Order=0, Category="", Description="", RequiredMetadata="Asset.Type")
 *
 * Quoted string values support backslash escapes:
 *   \"  → literal double-quote
 *   \\  → literal backslash
 * (Any other backslash is passed through verbatim.)
 *
 * The legacy key `Name=` is accepted as an alias for `RuleName=` for backwards compatibility.
 */
struct FIoStorePriorityRule
{
	/** Human-readable name for debugging and analytics. */
	FString RuleName;

	/**
	 * Expression condition evaluated against request metadata.
	 * When this expression evaluates to true, the priority is applied.
	 *
	 * Supported operators:
	 *   Comparison: <, <=, >, >=, ==, !=
	 *   Logical:    AND, OR, NOT (or &&, ||, !)
	 *   Arithmetic: +, -, *, /, ^ (power)
	 *   Grouping:   ( )
	 */
	FString Expression;

	/**
	 * Base priority value to assign when condition matches.
	 * Standard ranges: Min=-2147483648, Low=-1073741824, Medium=0, High=1073741823, Max=2147483647.
	 */
	int32 BasePriority = 0;

	/**
	 * Additional boost added to the request's current priority when the rule matches.
	 * Use for relative adjustments that stack with other rules.
	 */
	int32 PriorityBoost = 0;

	/** Whether this rule is currently active. */
	bool bEnabled = true;

	/**
	 * If true, continue evaluating subsequent rules even after this rule matches.
	 * If false, stop evaluation after this rule matches (first match wins).
	 */
	bool bContinueRules = false;

	/** Rule evaluation order (lower values evaluated first). */
	int32 Order = 0;

	/** Description for designers explaining what this rule does. */
	FString Description;

	/** Analytics category for grouping rule match statistics. */
	FString Category;

	/**
	 * Comma-separated list of required metadata keys.
	 * Rule is skipped if any required metadata is missing from the context.
	 * Example: "Asset.Type,Asset.SizeKB"
	 */
	FString RequiredMetadata;

	/** Import from text (called by config parser). Format: (RuleName="X", Expression="Y", ...).
	 *  See the file-level Config format example above for the canonical key set;
	 *  the legacy alias `Name=` is also accepted for backwards compatibility.
	 */
	bool ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText);

	/** Export to text (for debugging/saving). */
	bool ExportTextItem(FString& ValueStr, FIoStorePriorityRule const& DefaultValue, UObject* Parent, int32 PortFlags, UObject* ExportRootScope) const;
};
