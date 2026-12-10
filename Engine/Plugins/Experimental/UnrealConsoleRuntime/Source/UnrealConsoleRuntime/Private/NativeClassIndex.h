// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/CString.h"
#include "UObject/NameTypes.h"

/*
 * Native-class index: which UNLOADED module defines a given UHT class? Modular builds publish
 * the mapping at build time - UHT's ClassManifest exporter feeds a BuildId-stamped .uclasses
 * manifest beside each binaries directory's .modules file. The index enumerates unloaded
 * modules by reading the .modules manifests directly (the public form of the module manager's own enumeration -
 * FModuleManager keeps its path lookup private) and takes their classes from those manifests.
 * A module no manifest covers is unknown. No module gets loaded. This answers the question
 * the deferred-script registry cannot: a BARE class name (no /Script/ package in sight) that
 * fails to resolve is indistinguishable from a typo without knowing which module would
 * define it.
 *
 * NOT SUPPORTED: types in modules built without a manifest, typically binary-only plugins
 * built elsewhere (Marketplace/Fab, vendor drops) by a UBT that didn't write .uclasses. Their
 * types can't be found by name, so a caller must name the module (Module.Class,
 * /Script/Module.Class). Covering them would mean reading class names out of the binaries
 * themselves; a Windows-only PE export scan that did this was dropped when this came over
 * from Dev-AI-Experiments (CL 57065261 there) and could be revived per platform if needed.
 * The index logs how many unloaded modules it couldn't cover.
 *
 * Built lazily on the first query - a bare-name miss is rare, and module DLLs do not change
 * under a running process, so the index is built once and never refreshed. It therefore covers
 * every module the manifests describe, loaded or not, and the loaded ones are filtered out at
 * QUERY time: a module loaded when the index was built may be unloaded by the time it is asked
 * about, and an index that had skipped it could never answer for it. Game thread only.
 *
 * A monolithic build has one .uclasses beside the executable, listing every linked module. When the program
 * delays compiled-in types (see SetDelayCompiledInTypesOfUnloadedModules and EnableForDelayedCompiledInTypes),
 * their types register when their module loads, so the same answer applies: load the module to get the type.
 * Otherwise every type is registered at startup and the index is empty.
 */
namespace UE::UnrealConsole::NativeClassIndex
{
	/**
	 * Fills OutModules with the not-currently-loaded modules that define class ClassName (the
	 * UHT class name WITHOUT the U/A prefix, matched case-insensitively) and returns OutModules.Num().
	 * Adds nothing, with no side effects, off the game thread.
	 */
	int32 FindModulesForClass(const FString& ClassName, TArray<FName>& OutModules);

	/**
	 * As FindModulesForClass, for any reflected type: classes, structs and enums by UHT name (classes and
	 * structs without their U/A/F prefix, enums with their E), and dynamic delegate signatures by their path
	 * within the module's package (Foo__DelegateSignature for FFoo, Owner:Foo__DelegateSignature when declared in
	 * class Owner). For callers that have only a bare name and no idea what kind of type it is. CaseSensitive matches only the exact UHT spelling, for callers whose own lookup is
	 * case-sensitive and would otherwise start a module for a name it then can't find.
	 */
	int32 FindModulesForType(const FString& TypeName, TArray<FName>& OutModules, ESearchCase::Type SearchCase = ESearchCase::IgnoreCase);

	/** As FindModulesForType, case-sensitive and for enums only (UHT name, E prefix included) */
	int32 FindModulesForEnum(const FString& EnumName, TArray<FName>& OutModules);

	/**
	 * Adds the UHT engine names of the classes, structs and enums whose ScriptName meta-data exposes them under
	 * ScriptName (case-sensitive), deprecated aliases included, whether or not their module is loaded. Types
	 * without ScriptName are exposed under their engine name and aren't listed. Returns OutEngineNames.Num().
	 * Adds nothing off the game thread.
	 */
	int32 FindEngineNamesForScriptName(const FString& ScriptName, TArray<FString>& OutEngineNames);

	/**
	 * Whether a class, struct or enum with this UHT engine name has ScriptName meta-data, so script layers expose it
	 * only under its script names. False off the game thread.
	 */
	bool HasScriptName(const FString& EngineName);

#if IS_MONOLITHIC
	/**
	 * Called before the program delays compiled-in types: returns whether the monolithic executable has a readable,
	 * non-empty native-class manifest beside it, and if so lets the index answer from it. Without it a type whose
	 * registration is delayed can't be found by name, so its registration shouldn't be delayed. The index stays empty
	 * unless this returned true, since with every type registered at startup it has nothing to add. The manifest isn't
	 * parsed here; one that doesn't parse leaves the index empty, with a warning.
	 */
	bool EnableForDelayedCompiledInTypes();
#endif
}
