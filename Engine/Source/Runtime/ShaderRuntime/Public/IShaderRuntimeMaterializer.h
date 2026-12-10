// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RHIDefinitions.h"

struct FShaderRuntimeCanonicalTable
{
	virtual ~FShaderRuntimeCanonicalTable() = default;
};

struct FShaderRuntimeMaterializationInfo
{
	/** Frequency of the shader */
	EShaderFrequency Frequency = SF_NumBits;
	
	/** If true, source scanning assumes byte aligned records */
	bool bSourceByteAlignedRecords = false;
	
	/** If true, produces byte aligned records */
	bool bDestByteAlignedRecords = false;
	
	/** Should the resulting shader be signed? */
	bool bSign = true;
};

class IShaderRuntimeMaterializer
{
public:
	virtual ~IShaderRuntimeMaterializer() = default;

	/**
	 * Create a new canonical table, canonical tables store common-form identities discovered through dematerialization
	 */
	virtual FShaderRuntimeCanonicalTable* CreateCanonicalTable() = 0;

	/**
	 * Dematerialize a shader, this removes common-form identities through the given canonical table
	 * @param ShaderCode Shader to be de-materialized
	 * @param Table Table to de-materialize against, may be committed
	 * @param Info General materialization info
	 * @param Out Destination byte-code
	 * @return Success code
	 */
	virtual bool Dematerialize(const TConstArrayView<uint8>& ShaderCode, FShaderRuntimeCanonicalTable* Table, const FShaderRuntimeMaterializationInfo& Info, TArray<uint8>& Out) = 0;

	/**
	 * Materialize a shader, this reconstructs common-form identities through the given canonical table
	 * @param ShaderCode Shader to be materialized
	 * @param Table Table to de-materialize against, may be committed
	 * @param Info General materialization info
	 * @param Out Destination byte-code
	 * @return Success code
	 */
	virtual bool Materialize(const TConstArrayView<uint8>& ShaderCode, FShaderRuntimeCanonicalTable* Table, const FShaderRuntimeMaterializationInfo& Info, TArray<uint8>& Out) = 0;

	/**
	 * Merge a set of canonical tables, merging occurs through canonical identities
	 */
	virtual void Merge(FShaderRuntimeCanonicalTable* Dest, TConstArrayView<FShaderRuntimeCanonicalTable*> Tables) = 0;

	/**
	 * Prune a canonical table against the respective budget
	 */
	virtual void Prune(FShaderRuntimeCanonicalTable* Dest, FShaderRuntimeCanonicalTable* Source) = 0;

	/**
	 * Commit a canonical table, this basically freezes its contents,
	 * successive materialization will not insert new canonicals.
	 */
	virtual void Commit(FShaderRuntimeCanonicalTable* Table) = 0;

	/**
	 * Destroy a canonical table
	 */
	virtual void Discard(FShaderRuntimeCanonicalTable* Table) = 0;

	/**
	 * Serialize a canonical table
	 * @param Ar Destination archive
	 */
	virtual void Serialize(FShaderRuntimeCanonicalTable* Table, FArchive& Ar) = 0;

	/**
	 * Dump a canonical table to log
	 * @param Table Table to dump
	 * @param bVerbose If true, performs a detailed dump of table contents
	 */
	virtual void Dump(FShaderRuntimeCanonicalTable* Table, bool bVerbose) = 0;

	/**
	 * Dump all canonical tables to log
	 * @param bVerbose If true, performs a detailed dump of table contents
	 */
	virtual void Dump(bool bVerbose) = 0;

	/**
	 * Clear any internal state
	 */
	virtual void Clear() = 0;
};
